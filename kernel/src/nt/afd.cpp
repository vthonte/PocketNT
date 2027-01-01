// Sockets over the host's. A request that cannot finish at once goes on a list that one host thread,
// the network thread, works on: it polls the sockets and completes requests as Windows does, with the
// status block, the event, an APC, and a packet to the file's completion port.
//
// Lock order: net_mutex(), then wait_mutex().
#include "afd.hpp"

#include <arpa/inet.h>

#include <fcntl.h>
#include <ifaddrs.h>
#include <limits.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <utility>
#include <vector>

#include "../boot.hpp"
#include "../log.hpp"
#include "../object.hpp"
#include "../syscall.hpp"
#include "../thread.hpp"
#include "../vm.hpp"
#include "alpc.hpp"
#include "nsi.hpp"

namespace pn {

using Clock = std::chrono::steady_clock;

// Events of AFD_POLL and WSAEventSelect.
constexpr u32 EV_RECEIVE = 1, EV_OOB = 2, EV_SEND = 4, EV_DISCONNECT = 8, EV_ABORT = 0x10, EV_LOCAL_CLOSE = 0x20,
              EV_CONNECT = 0x40, EV_ACCEPT = 0x80, EV_CONNECT_FAIL = 0x100;

constexpr NTSTATUS S_PENDING = 0x103, S_CANCELLED = 0xC0000120, S_NOT_READY = 0xC00000A3, S_BUFFER_OVERFLOW = 0x80000005,
                   S_REFUSED = 0xC0000236, S_RESET = 0xC000020D, S_IO_TIMEOUT = 0xC00000B5, S_INVALID_CONNECTION = 0xC0000140,
                   S_SHUT_DOWN = 0xC00000B0, S_PORT_UNREACHABLE = 0xC000023F;

struct Endpoint {
    ~Endpoint() {
        if (listed >= 0) unlist();
        for (auto& [seq, fd] : accepted) ::close(fd);
        if (fd >= 0) ::close(fd);
    }
    int fd = -1;
    int family = AF_INET, type = SOCK_STREAM, proto = 0;  // the host's
    bool bound = false, listening = false, connected = false, nonblocking = false, connecting = false;
    bool v6only_set = false;  // guest explicitly called setsockopt(IPPROTO_IPV6, IPV6_V6ONLY)
    bool send_closed = false, receive_closed = false;
    bool closed = false;  // the last handle is gone
    int came_back = 0;    // the host's error for a datagram that was sent: the next receive gives it to the program
    bool tell_refused = true;  // SIO_UDP_CONNRESET: also when nobody listens where it went
    NTSTATUS connect_status = 0;
    std::string context;  // mswsock's own
    int listed = -1;      // its row in the session's table
    void list();          // tells the table where it listens or is connected now
    void unlist();
    u32 next_sequence = 1;
    std::map<u32, int> accepted;  // connections reported but not yet given a socket

    // WSAEventSelect
    std::shared_ptr<Event> event;
    u32 mask = 0;
    u32 recorded = 0;   // happened and not yet enumerated
    u32 silenced = 0;   // recorded; again only after the call that re-enables it
    NTSTATUS status[13] = {};

    bool stream() const { return type == SOCK_STREAM; }
};

// Android does not let apps read Linux' tables of connections, and those do not say which program has one. Programs ask for that
// (netstat; Steam, before it trusts who connects to it), so the session has a table of its own.
namespace {
constexpr u32 kSockets = 4096;
struct SocketTable {
    win32k::ShmLock lock;
    i32 owner[kSockets];  // the host's process, 0: free
    ListedSocket row[kSockets];
};
SocketTable& socket_table() { return win32k::shared_state<SocketTable>(win32k::SLOT_SOCKETS); }
bool lives(i32 host_pid) { return kill(host_pid, 0) == 0 || errno == EPERM; }
}  // namespace

void Endpoint::list() {
    if (closed || fd < 0 || (family != AF_INET && family != AF_INET6)) return;
    ListedSocket r;
    r.pid = process().pid, r.tcp = stream(), r.listening = listening;
    socklen_t len = sizeof r.local;
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&r.local), &len) != 0) return;
    len = sizeof r.remote;
    if (!connected || getpeername(fd, reinterpret_cast<sockaddr*>(&r.remote), &len) != 0) r.remote = {}, r.remote.sin6_family = r.local.sin6_family;
    SocketTable& t = socket_table();
    std::lock_guard lk(t.lock);
    static u32 next;
    for (u32 i = 0; listed < 0 && i < kSockets; ++i, ++next)
        if (i32& o = t.owner[next % kSockets]; !o || !lives(o)) o = getpid(), listed = static_cast<int>(next % kSockets);
    if (listed >= 0) t.row[listed] = r;
}

void Endpoint::unlist() {
    SocketTable& t = socket_table();
    std::lock_guard lk(t.lock);
    if (t.owner[listed] == getpid()) t.owner[listed] = 0;
    listed = -1;
}

std::vector<ListedSocket> listed_sockets() {
    std::vector<ListedSocket> out;
    SocketTable& t = socket_table();
    std::lock_guard lk(t.lock);
    for (u32 i = 0; i < kSockets; ++i)
        if (t.owner[i] && lives(t.owner[i])) out.push_back(t.row[i]);
    return out;
}

namespace {

struct Request {
    std::shared_ptr<Endpoint> ep;
    std::weak_ptr<File> file;
    std::shared_ptr<Object> port;
    u64 port_key = 0;
    std::shared_ptr<Event> event;
    std::weak_ptr<Thread> thread;
    u64 apc = 0, apc_ctx = 0;
    LateStatus iosb;
    short events = 0;  // for ep's socket
    std::vector<std::pair<std::shared_ptr<Endpoint>, short>> others;  // AFD_POLL's
    bool timed = false;
    Clock::time_point deadline;
    // Tries once; true when the request is finished. `end`: it has to finish now, with this status.
    std::function<bool(NTSTATUS& s, u64& info, NTSTATUS end)> attempt;
    bool done = false;
    bool sync_wait = false;
    NTSTATUS result = 0;
};

struct Net {
    std::recursive_mutex mu;  // recursive: what is done under it may let go of a file for good, see afd_closed()
    std::list<std::shared_ptr<Request>> requests;
    std::vector<std::weak_ptr<Endpoint>> selects;
    std::vector<pollfd> fds;             // what the thread is polling
    std::condition_variable_any polled;  // it no longer is
    int wake = -1;
    bool started = false;
};

Net& net() {
    static Net& n = *new Net;
    return n;
}

NTSTATUS net_status(int e) {
    switch (e) {
        case 0: return st::SUCCESS;
        case EAGAIN: return S_NOT_READY;
        case ECONNREFUSED: return S_REFUSED;
        case ECONNRESET: case EPIPE: return S_RESET;
        case ETIMEDOUT: return S_IO_TIMEOUT;
        case ENETUNREACH: case ENETDOWN: return 0xC000023C;
        case EHOSTUNREACH: return 0xC000023D;
        case EADDRINUSE: return 0xC000020A;
        case EADDRNOTAVAIL: return 0xC0000207;
        case EAFNOSUPPORT: case EPROTONOSUPPORT: return st::NOT_SUPPORTED;
        case ENOTCONN: return S_INVALID_CONNECTION;
        case EISCONN: return 0xC000023B;
        case EACCES: case EPERM: return st::ACCESS_DENIED;
        case EMSGSIZE: return 0xC0000206;
        case EFAULT: return st::ACCESS_VIOLATION;
        case ENOBUFS: case ENOMEM: return 0xC000009A;
        case ECONNABORTED: return 0xC0000241;
        case EINVAL: return st::INVALID_PARAMETER;
        default: return st::UNSUCCESSFUL;
    }
}

// ---- addresses: the layouts agree except for the number of IPv6 -----------------------------

constexpr u16 kWinInet6 = 23;

bool address_in(u64 p, sockaddr_storage& a, socklen_t& len) {
    std::memset(&a, 0, sizeof a);
    u16 fam = *gp<u16>(p);
    if (fam == 2 || fam == 0) len = sizeof(sockaddr_in);
    else if (fam == kWinInet6) len = sizeof(sockaddr_in6);
    else return false;
    std::memcpy(&a, gp<void>(p), len);
    a.ss_family = fam == kWinInet6 ? AF_INET6 : AF_INET;
    return true;
}

// The IPv4 address in it, which may be inside an IPv6 one (::ffff:a.b.c.d), or null.
in_addr* v4_of(sockaddr_storage& a) {
    if (a.ss_family == AF_INET) return &reinterpret_cast<sockaddr_in&>(a).sin_addr;
    auto& v6 = reinterpret_cast<sockaddr_in6&>(a).sin6_addr;
    if (a.ss_family != AF_INET6 || !IN6_IS_ADDR_V4MAPPED(&v6)) return nullptr;
    return reinterpret_cast<in_addr*>(&v6.s6_addr[12]);
}

// The name server of nt/dns.cpp has a port it may use; programs see it at the usual one.
void readdress(sockaddr_storage& a, u32 ip, u16 port, u32 to_ip, u16 to_port) {
    in_addr* at = v4_of(a);
    auto& p = reinterpret_cast<sockaddr_in&>(a).sin_port;  // at the same place in both
    if (!at || at->s_addr != htonl(ip) || p != htons(port)) return;
    at->s_addr = htonl(to_ip);
    p = htons(to_port);
}
void to_name_server(sockaddr_storage& a, int sock_type) {
    if (sock_type == SOCK_DGRAM) readdress(a, kNameServer, 53, INADDR_LOOPBACK, name_server_port());
}
void from_name_server(sockaddr_storage& a, int sock_type) {
    if (sock_type == SOCK_DGRAM) readdress(a, INADDR_LOOPBACK, name_server_port(), kNameServer, 53);
}

u32 address_out(const sockaddr_storage& a, u64 p, u32 room) {
    u32 n = a.ss_family == AF_INET6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
    sockaddr_storage b = a;
    b.ss_family = a.ss_family == AF_INET6 ? kWinInet6 : 2;
    if (a.ss_family != AF_INET6) std::memset(reinterpret_cast<char*>(&b) + 8, 0, 8);
    if (p) std::memcpy(gp<void>(p), &b, std::min(n, room));
    return std::min(n, room);
}

std::string address_text(const sockaddr_storage& a) {
    char buf[80];
    if (a.ss_family == AF_INET6) {
        char ip[INET6_ADDRSTRLEN] = {};
        auto& v6 = reinterpret_cast<const sockaddr_in6&>(a);
        const char* s = inet_ntop(AF_INET6, &v6.sin6_addr, ip, sizeof ip);
        return std::string("[") + (s ? s : "v6") + "]:" + std::to_string(ntohs(v6.sin6_port));
    }
    auto& v4 = reinterpret_cast<const sockaddr_in&>(a);
    auto* b = reinterpret_cast<const u8*>(&v4.sin_addr);
    std::snprintf(buf, sizeof buf, "%u.%u.%u.%u:%u", b[0], b[1], b[2], b[3], ntohs(v4.sin_port));
    return buf;
}

// ---- completion ---------------------------------------------------------------------------

void finish(Request& r, NTSTATUS s, u64 info) {  // net_mutex may be held, wait_mutex not
    auto f = r.file.lock();
    std::lock_guard lk(wait_mutex());
    r.iosb.put(s, info);
    if (r.event) r.event->set(true);
    if (f) f->io_done = true;
    if (r.apc) {
        if (auto th = r.thread.lock()) th->apcs.push_back(Apc{r.apc, r.apc_ctx, r.iosb.at, 0});
    } else if (r.port && r.apc_ctx) {
        iocp_post(r.port.get(), r.port_key, r.apc_ctx, s, info);
    }
    r.done = true;
    r.result = s;
    if (r.apc) return wake_waiters();
    // The event and the port have woken theirs. Not everyone: a service's threads all wait, and its sockets are busy.
    if (f) wake_object(*f);
    if (r.sync_wait) wait_cv().notify_all();
}

// ---- state of a socket as events ------------------------------------------------------------

void wake_net();

// Nobody listens where a datagram went. Linux says so in the next call for the socket, whichever that is: a send fails then and sends
// nothing. And until somebody was told, poll() returns at once. On Windows a receive says so, and none if the program does not want that.
void keep_error(Endpoint& ep, int e) {
    if (!e || (e == ECONNREFUSED && !ep.tell_refused)) return;
    ep.came_back = e;
    wake_net();  // for a receive that waits already
}

// What is true of the socket now, out of `want`.
u32 current_events(Endpoint& ep, u32 want, NTSTATUS& status) {
    status = st::SUCCESS;
    if (ep.closed) return EV_LOCAL_CLOSE;
    u32 got = 0;
    if (ep.connect_status) {
        if (want & EV_CONNECT_FAIL) {
            status = ep.connect_status;
            return EV_CONNECT_FAIL;
        }
        return 0;
    }
    if (ep.stream() && !ep.listening && !ep.connected) return 0;
    if (ep.connected && ep.stream()) got |= want & EV_CONNECT;
    pollfd p{ep.fd, POLLIN | POLLOUT | POLLPRI | POLLRDHUP, 0};
    if (::poll(&p, 1, 0) < 0) return got;
    if (!ep.stream() && (p.revents & POLLERR)) {
        int e = 0;
        socklen_t len = sizeof e;
        getsockopt(ep.fd, SOL_SOCKET, SO_ERROR, &e, &len);
        keep_error(ep, e);
        if (::poll(&p, 1, 0) < 0) return got;
    }
    if (ep.came_back) got |= want & EV_RECEIVE;
    if (ep.listening) {
        if (p.revents & POLLIN) got |= want & EV_ACCEPT;  // not those in `accepted`, which somebody is about to take
        return got;
    }
    if ((p.revents & POLLOUT) && !(p.revents & POLLERR)) got |= want & EV_SEND;
    if (p.revents & POLLPRI) got |= want & EV_OOB;
    if (p.revents & (POLLIN | POLLHUP | POLLERR | POLLRDHUP)) {
        char b;
        ssize_t n = ep.stream() ? ::recv(ep.fd, &b, 1, MSG_PEEK | MSG_DONTWAIT) : 1;
        if (n > 0 && (p.revents & POLLIN)) got |= want & EV_RECEIVE;
        else if (n == 0) got |= want & EV_DISCONNECT;
        else if (n < 0 && errno != EAGAIN) {
            status = net_status(errno);
            got |= want & EV_ABORT;
        }
    }
    return got;
}

short poll_bits(const Endpoint& ep, u32 events) {
    if (ep.closed || ep.fd < 0) return 0;
    if (ep.stream() && !ep.listening && !ep.connected) return 0;  // Linux calls an idle socket hung up
    short b = 0;
    if (events & (EV_RECEIVE | EV_DISCONNECT | EV_ABORT | EV_ACCEPT)) b |= POLLIN | POLLRDHUP;
    if (events & EV_SEND) b |= POLLOUT;
    if (events & EV_OOB) b |= POLLPRI;
    return b;
}

int event_bit(u32 e) { return __builtin_ctz(e); }

// Records what happened for WSAEventSelect. net().mu held.
bool update_select(Endpoint& ep) {
    if (!ep.mask || !ep.event || ep.closed) return false;
    u32 open = ep.mask & ~ep.silenced;
    if (!open) return false;
    NTSTATUS s;
    u32 now = current_events(ep, open, s) & open;
    if (!now) return false;
    for (u32 e = now; e; e &= e - 1) ep.status[event_bit(e)] = (e & -e) & (EV_ABORT | EV_CONNECT_FAIL) ? s : st::SUCCESS;
    ep.recorded |= now;
    ep.silenced |= now;
    std::lock_guard lk(wait_mutex());
    ep.event->set(true);
    return true;
}

void rearm(Endpoint& ep, u32 events);

// ---- the network thread --------------------------------------------------------------------

void wake_net() {
    if (net().wake >= 0) eventfd_write(net().wake, 1);
}

void* net_main(void*) {
    Net& n = net();
    std::vector<pollfd>& fds = n.fds;
    for (;;) {
        bool timed = false;
        Clock::time_point next;
        {
            std::lock_guard lk(n.mu);
            fds.assign(1, pollfd{n.wake, POLLIN, 0});
            for (auto& r : n.requests) {
                if (r->ep && r->events && r->ep->fd >= 0) fds.push_back({r->ep->fd, r->events, 0});
                for (auto& [ep, ev] : r->others)
                    if (short b = poll_bits(*ep, static_cast<u16>(ev))) fds.push_back({ep->fd, b, 0});
                if (r->timed && (!timed || r->deadline < next)) next = r->deadline, timed = true;
            }
            std::erase_if(n.selects, [](auto& w) { auto e = w.lock(); return !e || !e->mask || e->closed; });
            for (auto& w : n.selects)
                if (auto e = w.lock())
                    if (short b = poll_bits(*e, e->mask & ~e->silenced)) fds.push_back({e->fd, b, 0});
        }
        int ms = -1;
        if (timed) {
            auto left = std::chrono::duration_cast<std::chrono::milliseconds>(next - Clock::now()).count();
            ms = static_cast<int>(std::clamp<int64_t>(left + 1, 0, 3600000));
        }
        int ready = ::poll(fds.data(), fds.size(), ms);
        bool woken = fds[0].revents != 0;
        if (woken) {
            eventfd_t v;
            eventfd_read(n.wake, &v);
        }
        bool progress = false;
        std::vector<std::shared_ptr<Request>> gone;  // released outside the lock
        {
            std::lock_guard lk(n.mu);
            fds.clear();
            n.polled.notify_all();
            auto now = Clock::now();
            std::vector<std::pair<Endpoint*, short>> blocked;  // requests of one direction keep their order
            for (auto it = n.requests.begin(); it != n.requests.end();) {
                auto& r = *it;
                NTSTATUS s = st::SUCCESS;
                u64 info = 0;
                NTSTATUS end = r->ep && r->ep->closed ? S_CANCELLED : r->timed && now >= r->deadline ? st::TIMEOUT : 0;
                std::pair<Endpoint*, short> key{r->ep.get(), r->events};
                bool wait = !end && r->ep && r->events && std::find(blocked.begin(), blocked.end(), key) != blocked.end();
                if (!wait && r->attempt(s, info, end)) {
                    finish(*r, s, info);
                    gone.push_back(r);
                    it = n.requests.erase(it);
                    progress = true;
                    continue;
                }
                if (r->ep && r->events) blocked.push_back(key);
                ++it;
            }
            for (auto& w : n.selects)
                if (auto e = w.lock()) progress |= update_select(*e);
        }
        // Something the host calls ready and nobody could use: do not spin on it.
        if (ready > 0 && !woken && !progress) ::usleep(5000);
    }
    return nullptr;
}

void start_net() {  // net().mu held
    Net& n = net();
    if (!n.started) {
        n.started = true;
        n.wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_t t;
        if (pthread_create(&t, &attr, net_main, nullptr) != 0) fatal("cannot start the network thread");
        pthread_attr_destroy(&attr);
    }
    wake_net();
}

void rearm(Endpoint& ep, u32 events) {
    if (!(ep.silenced & events)) return;
    ep.silenced &= ~events;
    if (ep.mask) wake_net();
}

// ---- requests -----------------------------------------------------------------------------

struct Io {
    Call& c;
    const std::shared_ptr<File>& f;
    u64 event, apc, apc_ctx, iosb;
    std::shared_ptr<Request> make() const {
        auto r = std::make_shared<Request>();
        r->ep = f->sock;
        r->file = f;
        r->port = f->port;
        r->port_key = f->port_key;
        r->apc = apc;
        r->apc_ctx = apc_ctx;
        r->iosb.at = iosb;
        if (c.th) r->thread = std::static_pointer_cast<Thread>(c.th->shared_from_this());
        NTSTATUS s;
        if (event) r->event = ref_as<Event>(event, ObjType::Event, s);
        return r;
    }
};

// Tries a request at once and queues it if it has to wait. may_wait false: "not ready" instead.
NTSTATUS submit(const Io& io, const std::shared_ptr<Request>& r, bool may_wait) {
    Net& n = net();
    {
        std::unique_lock lk(n.mu);
        {
            std::lock_guard g(wait_mutex());
            if (r->event) r->event->set(false);
            io.f->io_done = false;
        }
        bool behind = r->events && std::any_of(n.requests.begin(), n.requests.end(), [&](auto& o) {
            return o->ep == r->ep && o->events == r->events;
        });
        NTSTATUS s = st::SUCCESS;
        u64 info = 0;
        if (!behind && r->attempt(s, info, r->ep && r->ep->closed ? S_CANCELLED : 0)) {
            lk.unlock();
            // Errors that come back at once complete nothing; the caller has the status.
            if (s >= 0xC0000000) return s;
            if (r->port && (io.f->port_flags & 1)) r->port.reset();  // no packet when it succeeds at once
            finish(*r, s, info);
            return s;
        }
        if (!may_wait) return S_NOT_READY;
        if (io.f->synchronous()) r->sync_wait = true;
        else r->iosb.pend();
        n.requests.push_back(r);
        start_net();
    }
    if (!io.f->synchronous()) return S_PENDING;
    std::unique_lock lk(wait_mutex());
    wait_cv().wait(lk, [&] { return r->done; });
    return r->result;
}

NTSTATUS done(const Io& io, NTSTATUS s, u64 info = 0) {
    if (s >= 0xC0000000) return s;
    auto r = io.make();
    if (io.f->port_flags & 1) r->port.reset();
    finish(*r, s, info);
    return s;
}

struct Buffers {
    std::vector<iovec> v;
    size_t total = 0;
    void skip(size_t n) {
        size_t i = 0;
        while (i < v.size() && n >= v[i].iov_len) n -= v[i++].iov_len;
        v.erase(v.begin(), v.begin() + static_cast<long>(i));
        if (n && !v.empty()) {
            v[0].iov_base = static_cast<char*>(v[0].iov_base) + n;
            v[0].iov_len -= n;
        }
    }
};

// What comes with a request is the program's own, and that of a 32-bit one has pointers, handles and sizes of 32 bits. Fields are
// named by where they are in the one and in the other.
struct Fields {
    u64 at;
    u32 dword(u32 off, u32 off32) const { return *gp<u32>(at + (g_wow ? off32 : off)); }
    u64 word(u32 off, u32 off32) const { return g_wow ? *gp<u32>(at + off32) : *gp<u64>(at + off); }
};

Buffers buffers_of(u64 array, u32 count) {  // WSABUF {ULONG len; CHAR* buf}
    Buffers b;
    for (u32 i = 0; i < count && i < IOV_MAX; ++i) {
        const Fields one{array + (g_wow ? 8ull : 16ull) * i};
        const u32 len = one.dword(0, 0);
        b.v.push_back({gp<void>(one.word(8, 4)), len});
        b.total += len;
    }
    return b;
}

constexpr u32 AFD_OVERLAPPED = 2;
constexpr u32 TDI_EXPEDITED = 0x40, TDI_PEEK = 0x80;

struct Receive {
    Buffers b;
    u32 flags = 0;
    u64 address = 0, address_len = 0, control = 0, control_len = 0, flags_out = 0;
};

NTSTATUS receive(const Io& io, Receive rx, bool may_wait) {
    auto r = io.make();
    Endpoint& ep0 = *r->ep;
    if (ep0.receive_closed) return S_SHUT_DOWN;
    if (ep0.stream() && !ep0.connected) return S_INVALID_CONNECTION;
    if (!ep0.stream() && !ep0.bound && !ep0.connected) return st::INVALID_PARAMETER;
    bool oob = rx.flags & TDI_EXPEDITED;
    r->events = oob ? POLLPRI : POLLIN;
    bool wait = may_wait;
    r->attempt = [ep = r->ep, rx, oob](NTSTATUS& s, u64& info, NTSTATUS end) mutable {
        if (end) {
            s = end;
            return true;
        }
        if (ep->stream() && rx.b.total == 0) {  // only asks to be told about data
            pollfd p{ep->fd, POLLIN, 0};
            return ::poll(&p, 1, 0) > 0;
        }
        sockaddr_storage from{};
        msghdr m{};
        m.msg_iov = rx.b.v.data();
        m.msg_iovlen = rx.b.v.size();
        m.msg_name = &from;
        m.msg_namelen = sizeof from;
        alignas(cmsghdr) char control[256];
        if (rx.control_len) m.msg_control = control, m.msg_controllen = sizeof control;
        ssize_t n;
        bool refused;
        do {
            if (ep->came_back) n = -1, errno = std::exchange(ep->came_back, 0);
            else n = ::recvmsg(ep->fd, &m, MSG_DONTWAIT | (rx.flags & TDI_PEEK ? MSG_PEEK : 0) | (oob ? MSG_OOB : 0));
            refused = n < 0 && errno == ECONNREFUSED && !ep->stream();
        } while (refused && !ep->tell_refused);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) return false;
            s = refused ? S_PORT_UNREACHABLE : net_status(errno);
            if (!ep->stream()) rearm(*ep, EV_RECEIVE);  // the socket goes on, and a datagram may be there
            return true;
        }
        info = static_cast<u64>(n);
        if (m.msg_flags & MSG_TRUNC) s = S_BUFFER_OVERFLOW;
        if (rx.address && m.msg_namelen) {
            from_name_server(from, ep->type);
            u32 room = rx.address_len ? *gp<u32>(rx.address_len) : 28;
            u32 len = address_out(from, rx.address, room);
            if (rx.address_len) *gp<u32>(rx.address_len) = len;
        }
        if (!ep->stream()) PN_TRACE("    fd %d receives %zd bytes from %s", ep->fd, n, address_text(from).c_str());
        const u32 head = g_wow ? 12 : 16, word = g_wow ? 4 : 8;
        u32 used = 0, room = rx.control_len ? *gp<u32>(rx.control_len) : 0;
        for (cmsghdr* h = CMSG_FIRSTHDR(&m); h; h = CMSG_NXTHDR(&m, h)) {
            // WSACMSGHDR {SIZE_T length; INT level, type}, the data at 16 (12); the index is a ULONG in both.
            u32 level, n;
            u8 data[20];
            if (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_PKTINFO) {
                auto* i = reinterpret_cast<in_pktinfo*>(CMSG_DATA(h));
                level = 0, n = 8;
                std::memcpy(data, &i->ipi_addr, 4), std::memcpy(data + 4, &i->ipi_ifindex, 4);
            } else if (h->cmsg_level == IPPROTO_IPV6 && h->cmsg_type == IPV6_PKTINFO) {
                level = 41, n = 20;
                std::memcpy(data, CMSG_DATA(h), 20);
            } else {
                continue;
            }
            if (used + head + n > room) {
                s = S_BUFFER_OVERFLOW;
                break;
            }
            u64 at = rx.control + used;
            if (g_wow) *gp<u32>(at) = head + n;
            else *gp<u64>(at) = head + n;
            *gp<u32>(at + word) = level, *gp<u32>(at + word + 4) = 19;
            std::memcpy(gp<void>(at + head), data, n);
            used = std::min((used + head + n + word - 1) & ~(word - 1), room);
        }
        if (rx.control_len) *gp<u32>(rx.control_len) = used;
        if (rx.flags_out) *gp<u32>(rx.flags_out) = s == S_BUFFER_OVERFLOW ? 0x100 : 0;  // MSG_TRUNC
        rearm(*ep, EV_RECEIVE | EV_OOB);
        return true;
    };
    NTSTATUS s = submit(io, r, wait);
    if (s == S_NOT_READY) {
        std::lock_guard lk(net().mu);
        rearm(ep0, EV_RECEIVE);
    }
    return s;
}

NTSTATUS transmit(const Io& io, Buffers b, u32 flags, u64 to, bool may_wait) {
    auto r = io.make();
    Endpoint& ep0 = *r->ep;
    if (ep0.send_closed) return S_SHUT_DOWN;
    if (ep0.stream() && !ep0.connected) return S_INVALID_CONNECTION;
    sockaddr_storage a{};
    socklen_t len = 0;
    if (to && !address_in(to, a, len)) return 0xC0000207;
    to_name_server(a, ep0.type);
    r->events = POLLOUT;
    // A socket that does not wait takes what fits.
    r->attempt = [ep = r->ep, b, flags, a, len, sent = u64{0}, left = u64{b.total}, may_wait](NTSTATUS& s, u64& info, NTSTATUS end) mutable {
        if (end) {
            s = end;
            info = sent;
            return true;
        }
        for (;;) {
            msghdr m{};
            m.msg_iov = b.v.data();
            m.msg_iovlen = b.v.size();
            if (len) m.msg_name = &a, m.msg_namelen = len;
            ssize_t n = ::sendmsg(ep->fd, &m, MSG_DONTWAIT | MSG_NOSIGNAL | (flags & 0x20 ? MSG_OOB : 0));
            if (len) PN_TRACE("    fd %d sends to %s: %zd", ep->fd, address_text(a).c_str(), n);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == ECONNREFUSED && !ep->stream()) {  // of one before; this one has not been sent
                keep_error(*ep, errno);
                continue;
            }
            if (n < 0) {
                if (errno == EAGAIN) {
                    if (sent && !may_wait) break;
                    return false;
                }
                s = net_status(errno);
                return true;
            }
            sent += static_cast<u64>(n);
            left -= static_cast<u64>(n);
            ep->bound = true;
            if (!ep->stream() || !left) break;
            b.skip(static_cast<size_t>(n));
        }
        info = sent;
        return true;
    };
    NTSTATUS s = submit(io, r, may_wait);
    if (s == S_NOT_READY) {
        std::lock_guard lk(net().mu);
        rearm(ep0, EV_SEND);
    }
    return s;
}

NTSTATUS connect_to(const Io& io, const std::shared_ptr<Endpoint>& ep, u64 address, Buffers first) {
    sockaddr_storage a;
    socklen_t len;
    if (!address_in(address, a, len)) return 0xC0000207;
    PN_INFO("[net] connect to %s", address_text(a).c_str());
    to_name_server(a, ep->type);
    auto r = io.make();
    r->ep = ep;
    r->events = POLLOUT;
    r->attempt = [ep, a, len, first, begun = false](NTSTATUS& s, u64& info, NTSTATUS end) mutable {
        int e = 0;
        if (end) {
            s = end;
            return true;
        }
        if (!begun) {
            begun = true;
            ep->connect_status = 0;
            if (::connect(ep->fd, reinterpret_cast<sockaddr*>(&a), len) != 0) {
                if (errno == EINPROGRESS) {
                    ep->connecting = true;
                    return false;
                }
                e = errno;
            }
        } else {
            pollfd p{ep->fd, POLLOUT, 0};
            if (::poll(&p, 1, 0) <= 0) return false;
            socklen_t el = sizeof e;
            getsockopt(ep->fd, SOL_SOCKET, SO_ERROR, &e, &el);
        }
        ep->connecting = false;
        ep->silenced &= ~(EV_CONNECT | EV_CONNECT_FAIL);
        s = net_status(e);
        if (e) {
            PN_INFO("[net] connect to %s: %s", address_text(a).c_str(), strerror(e));
            ep->connect_status = s;
            return true;
        }
        ep->connected = ep->bound = true;
        ep->list();
        if (first.total) {  // ConnectEx's data
            msghdr m{};
            m.msg_iov = first.v.data();
            m.msg_iovlen = first.v.size();
            ssize_t n = ::sendmsg(ep->fd, &m, MSG_NOSIGNAL);
            info = n > 0 ? static_cast<u64>(n) : 0;
        }
        return true;
    };
    NTSTATUS s = submit(io, r, true);
    if (ep->mask) wake_net();
    return s;
}

int accept_one(Endpoint& ep, sockaddr_storage& from) {
    socklen_t len = sizeof from;
    return ::accept4(ep.fd, reinterpret_cast<sockaddr*>(&from), &len, SOCK_CLOEXEC | SOCK_NONBLOCK);
}

void give_connection(File& f, int fd) {  // the socket that was opened for it becomes the connection
    Endpoint& e = *f.sock;
    if (e.fd < 0) {
        e.fd = fd;
    } else {
        dup3(fd, e.fd, O_CLOEXEC);
        ::close(fd);
    }
    f.fd = e.fd;
    e.connected = e.bound = true;
    e.list();
}

// ---- options ------------------------------------------------------------------------------

struct Option {
    u32 level, name;
    int host_level, host_name;
};
const Option kOptions[] = {
    {0xFFFF, 0x0002, SOL_SOCKET, SO_ACCEPTCONN}, {0xFFFF, 0x0004, SOL_SOCKET, SO_REUSEADDR},
    {0xFFFF, 0x0008, SOL_SOCKET, SO_KEEPALIVE},  {0xFFFF, 0x0010, SOL_SOCKET, SO_DONTROUTE},
    {0xFFFF, 0x0020, SOL_SOCKET, SO_BROADCAST},  {0xFFFF, 0x0080, SOL_SOCKET, SO_LINGER},
    {0xFFFF, 0x0100, SOL_SOCKET, SO_OOBINLINE},  {0xFFFF, 0x1001, SOL_SOCKET, SO_SNDBUF},
    {0xFFFF, 0x1002, SOL_SOCKET, SO_RCVBUF},     {0xFFFF, 0x1005, SOL_SOCKET, SO_SNDTIMEO},
    {0xFFFF, 0x1006, SOL_SOCKET, SO_RCVTIMEO},   {0xFFFF, 0x1007, SOL_SOCKET, SO_ERROR},
    {0xFFFF, 0x1008, SOL_SOCKET, SO_TYPE},
    {0, 3, IPPROTO_IP, IP_TOS},                  {0, 4, IPPROTO_IP, IP_TTL},
    {0, 10, IPPROTO_IP, IP_MULTICAST_TTL},       {0, 11, IPPROTO_IP, IP_MULTICAST_LOOP},
    {0, 12, IPPROTO_IP, IP_ADD_MEMBERSHIP},      {0, 13, IPPROTO_IP, IP_DROP_MEMBERSHIP},
    {0, 19, IPPROTO_IP, IP_PKTINFO},
    {6, 1, IPPROTO_TCP, TCP_NODELAY},            {6, 3, IPPROTO_TCP, TCP_KEEPIDLE},
    {6, 4, IPPROTO_TCP, TCP_MAXSEG},             {6, 16, IPPROTO_TCP, TCP_KEEPCNT},
    {6, 17, IPPROTO_TCP, TCP_KEEPINTVL},
    {41, 4, IPPROTO_IPV6, IPV6_UNICAST_HOPS},    {41, 9, IPPROTO_IPV6, IPV6_MULTICAST_IF},
    {41, 10, IPPROTO_IPV6, IPV6_MULTICAST_HOPS}, {41, 11, IPPROTO_IPV6, IPV6_MULTICAST_LOOP},
    {41, 12, IPPROTO_IPV6, IPV6_JOIN_GROUP},     {41, 13, IPPROTO_IPV6, IPV6_LEAVE_GROUP},
    {41, 19, IPPROTO_IPV6, IPV6_RECVPKTINFO},    {41, 27, IPPROTO_IPV6, IPV6_V6ONLY},
    {41, 39, IPPROTO_IPV6, IPV6_TCLASS},
};

int wsa_error(int e) {
    switch (e) {
        case 0: return 0;
        case EACCES: case EPERM: return 10013;       // WSAEACCES
        case EFAULT: return 10014;                   // WSAEFAULT
        case EINVAL: return 10022;                   // WSAEINVAL
        case EAGAIN: return 10035;                   // WSAEWOULDBLOCK
        case EINPROGRESS: return 10036;              // WSAEINPROGRESS
        case EALREADY: return 10037;                 // WSAEALREADY
        case EMSGSIZE: return 10040;                 // WSAEMSGSIZE
        case EPROTONOSUPPORT: return 10043;          // WSAEPROTONOSUPPORT
        case EAFNOSUPPORT: return 10047;             // WSAEAFNOSUPPORT
        case EADDRINUSE: return 10048;               // WSAEADDRINUSE
        case EADDRNOTAVAIL: return 10049;            // WSAEADDRNOTAVAIL
        case ENETDOWN: return 10050;                 // WSAENETDOWN
        case ENETUNREACH: return 10051;              // WSAENETUNREACH
        case ECONNABORTED: return 10053;             // WSAECONNABORTED
        case ECONNRESET: case EPIPE: return 10054;   // WSAECONNRESET
        case ENOBUFS: case ENOMEM: return 10055;     // WSAENOBUFS
        case EISCONN: return 10056;                  // WSAEISCONN
        case ENOTCONN: return 10057;                 // WSAENOTCONN
        case ETIMEDOUT: return 10060;                // WSAETIMEDOUT
        case ECONNREFUSED: return 10061;             // WSAECONNREFUSED
        case EHOSTUNREACH: return 10065;             // WSAEHOSTUNREACH
        default: return e;
    }
}

// The least room for datagrams that wait to be read. Windows counts only their data: its 64 KB hold 656 of 100 bytes. Linux counts the
// memory they lie in, some 4 KB for each that came by Wi-Fi, so its default holds about 50 of any size, and the rest of a burst was lost.
constexpr int kDatagramRoom = 4 << 20;

const Option* option_of(u32 level, u32 name) {
    for (auto& o : kOptions)
        if (o.level == level && o.name == name) return &o;
    return nullptr;
}

// How good an address is to connect to: those with a route first, then by the precedence RFC 6724 gives their prefix.
int preference(sockaddr_storage a, socklen_t len) {
    int rank = 35;  // IPv4
    if (a.ss_family == AF_INET6) {
        auto& v6 = reinterpret_cast<sockaddr_in6&>(a);
        const u8* b = v6.sin6_addr.s6_addr;
        if (!v6.sin6_port) v6.sin6_port = htons(9);
        rank = IN6_IS_ADDR_LOOPBACK(&v6.sin6_addr)            ? 50
               : IN6_IS_ADDR_V4MAPPED(&v6.sin6_addr)          ? 35
               : b[0] == 0x20 && b[1] == 0x02                 ? 30
               : b[0] == 0x20 && b[1] == 0x01 && !b[2] && !b[3] ? 5
               : (b[0] & 0xFE) == 0xFC                        ? 3
                                                              : 40;
    } else if (!reinterpret_cast<sockaddr_in&>(a).sin_port) {
        reinterpret_cast<sockaddr_in&>(a).sin_port = htons(9);
    }
    const int s = ::socket(a.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return rank;
    const bool route = ::connect(s, reinterpret_cast<sockaddr*>(&a), len) == 0;  // sends nothing
    ::close(s);
    return route ? 100 + rank : rank;
}

NTSTATUS transport_ioctl(const Io& io, Endpoint& ep, u64 in, u32 in_len, u64 out, u32 out_len) {
    // {Type, Level, IoControlCode, BOOLEAN EndpointIoctl, InputBuffer, InputBufferLength}
    if (in_len < (g_wow ? 0x18 : 0x20)) return st::INVALID_PARAMETER;
    u32 kind = *gp<u32>(in), level = *gp<u32>(in + 4), code = *gp<u32>(in + 8);
    const u64 data = Fields{in}.word(16, 16), data_len = Fields{in}.word(24, 20);
    const Option* o = option_of(level, code);
    if (kind == 1) {  // setsockopt
        if (!o) {
            PN_INFO("[net] setsockopt %x:%x ignored", level, code);
            return done(io, st::SUCCESS);
        }
        if (o->host_level == SOL_SOCKET && (o->host_name == SO_RCVTIMEO || o->host_name == SO_SNDTIMEO)) {
            if (!data || data_len < 4) return st::INVALID_PARAMETER;
            const u32 ms = *gp<u32>(data);
            timeval tv{static_cast<time_t>(ms / 1000), static_cast<suseconds_t>((ms % 1000) * 1000)};
            if (setsockopt(ep.fd, o->host_level, o->host_name, &tv, sizeof tv) != 0) return net_status(errno);
            return done(io, st::SUCCESS);
        }
        if (o->host_level == SOL_SOCKET && o->host_name == SO_LINGER) {
            if (!data || data_len < 4) return st::INVALID_PARAMETER;
            struct linger l{static_cast<int>(*gp<u16>(data)), static_cast<int>(*gp<u16>(data + 2))};
            if (setsockopt(ep.fd, o->host_level, o->host_name, &l, sizeof l) != 0) return net_status(errno);
            return done(io, st::SUCCESS);
        }
        int v = data && data_len >= 4 ? *gp<int>(data) : data && data_len ? *gp<u8>(data) : 0;
        if (o->host_level == SOL_SOCKET && o->host_name == SO_RCVBUF && ep.type == SOCK_DGRAM) v = std::max(v, kDatagramRoom);
        const void* p = data && data_len > 4 ? gp<void>(data) : &v;
        socklen_t n = data && data_len > 4 ? static_cast<socklen_t>(data_len) : sizeof v;
        if (setsockopt(ep.fd, o->host_level, o->host_name, p, n) != 0) return net_status(errno);
        if (o->host_level == IPPROTO_IPV6 && o->host_name == IPV6_V6ONLY) ep.v6only_set = true;
        return done(io, st::SUCCESS);
    }
    if (kind == 2) {  // getsockopt
        if (!o) {
            PN_INFO("[net] getsockopt %x:%x not supported", level, code);
            return st::NOT_SUPPORTED;
        }
        if (o->host_level == SOL_SOCKET && (o->host_name == SO_RCVTIMEO || o->host_name == SO_SNDTIMEO)) {
            timeval tv{};
            socklen_t n = sizeof tv;
            if (getsockopt(ep.fd, o->host_level, o->host_name, &tv, &n) != 0) return net_status(errno);
            u32 ms = static_cast<u32>(tv.tv_sec * 1000 + tv.tv_usec / 1000);
            u32 w = std::min<u32>(out_len, 4);
            if (out && w) std::memcpy(gp<void>(out), &ms, w);
            return done(io, st::SUCCESS, w);
        }
        if (o->host_level == SOL_SOCKET && o->host_name == SO_LINGER) {
            struct linger l{};
            socklen_t n = sizeof l;
            if (getsockopt(ep.fd, o->host_level, o->host_name, &l, &n) != 0) return net_status(errno);
            u16 win[2] = {static_cast<u16>(l.l_onoff), static_cast<u16>(l.l_linger)};
            u32 w = std::min<u32>(out_len, 4);
            if (out && w) std::memcpy(gp<void>(out), win, w);
            return done(io, st::SUCCESS, w);
        }
        int v = 0;
        socklen_t n = sizeof v;
        if (getsockopt(ep.fd, o->host_level, o->host_name, &v, &n) != 0) return net_status(errno);
        if (o->host_level == SOL_SOCKET && (o->host_name == SO_SNDBUF || o->host_name == SO_RCVBUF))
            v /= 2;  // Linux reports twice what was set
        if (o->host_level == SOL_SOCKET && o->host_name == SO_ERROR)
            v = wsa_error(v);
        u32 w = std::min<u32>(out_len, 4);
        if (out && w) std::memcpy(gp<void>(out), &v, w);
        return done(io, st::SUCCESS, w);
    }
    switch (code) {
        case 0x98000004: {  // SIO_KEEPALIVE_VALS {onoff, time, interval} in ms
            if (!data || data_len < 12) return st::INVALID_PARAMETER;
            int on = *gp<u32>(data) != 0;
            int idle = std::max<int>(1, *gp<u32>(data + 4) / 1000), every = std::max<int>(1, *gp<u32>(data + 8) / 1000);
            setsockopt(ep.fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
            setsockopt(ep.fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
            setsockopt(ep.fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof every);
            return done(io, st::SUCCESS);
        }
        case 0xC8000014: {  // SIO_ROUTING_INTERFACE_QUERY: the local address that reaches another
            sockaddr_storage a;
            socklen_t len;
            if (!data || data_len < 16 || !address_in(data, a, len)) return st::INVALID_PARAMETER;
            int s = ::socket(a.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
            if (s < 0) return net_status(errno);
            if (!reinterpret_cast<sockaddr_in&>(a).sin_port) reinterpret_cast<sockaddr_in&>(a).sin_port = htons(9);
            int rc = ::connect(s, reinterpret_cast<sockaddr*>(&a), len), e = errno;
            len = sizeof a;
            if (rc == 0) getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
            ::close(s);
            if (rc != 0) return net_status(e);
            reinterpret_cast<sockaddr_in&>(a).sin_port = 0;
            return done(io, st::SUCCESS, address_out(a, out, out_len));
        }
        case 0xC8000019: {  // SIO_ADDRESS_LIST_SORT {int count; {sockaddr_in6*; int length}[]}: the best to connect to first
            const u32 head = g_wow ? 4 : 8, each = g_wow ? 8 : 16;
            if (!data || data_len < head) return st::INVALID_PARAMETER;
            const u64 count = *gp<u32>(data);
            if (count > (data_len - head) / each) return st::INVALID_PARAMETER;
            if (!out || out_len < head + count * each) return st::BUFFER_TOO_SMALL;
            std::vector<std::pair<int, std::string>> all;
            for (u64 i = 0; i < count; ++i) {
                const Fields e{data + head + i * each};
                sockaddr_storage a;
                socklen_t len;
                if (e.dword(8, 4) < 16 || !address_in(e.word(0, 0), a, len)) return st::INVALID_PARAMETER;
                all.push_back({preference(a, len), std::string(gp<char>(e.at), each)});
            }
            std::stable_sort(all.begin(), all.end(), [](auto& x, auto& y) { return x.first > y.first; });
            *gp<u32>(out) = static_cast<u32>(count);
            for (u64 i = 0; i < count; ++i) std::memcpy(gp<void>(out + head + i * each), all[i].second.data(), each);
            return done(io, st::SUCCESS, head + count * each);
        }
        case 0x4004747B: {  // SIO_IDEAL_SEND_BACKLOG_QUERY
            if (out_len < 4) return st::BUFFER_TOO_SMALL;
            *gp<u32>(out) = 0x10000;
            return done(io, st::SUCCESS, 4);
        }
        case 0x9800000C: case 0x98000010: case 0x9800000F: case 0x88000009:  // UDP reset reports, loopback fast path
        case 0x98000011: case 0x98000017:  // the first retransmission's time, how often to acknowledge: Linux decides
        case 0x98000016:                   // SIO_TCP_SET_ICW (_WSAIOW(IOC_VENDOR, 22)): initial congestion window, Linux decides
        case 0x98000022:                   // SIO_SET_COMPATIBILITY_MODE (_WSAIOW(IOC_VENDOR, 34)): Linux decides
            return done(io, st::SUCCESS);
        default: break;
    }
    PN_INFO("[net] ioctl kind %u level %x code %x not supported", kind, level, code);
    return st::INVALID_DEVICE_REQUEST;
}

NTSTATUS poll_request(const Io& io, u64 in, u32 in_len, u64 out, u32 out_len) {
    // {LARGE_INTEGER Timeout; ULONG NumberOfHandles; BOOLEAN Unique; {HANDLE, ULONG events, NTSTATUS}[]}
    if (in_len < 16) return st::INVALID_PARAMETER;
    u32 n = *gp<u32>(in + 8);
    const u32 each = g_wow ? 12 : 16;
    if (in_len < 16 + u64{each} * n || out_len < 16) return st::INVALID_PARAMETER;
    struct Item {
        u64 handle;
        u32 want;
        std::shared_ptr<Endpoint> ep;
    };
    std::vector<Item> items;
    auto r = io.make();
    r->ep.reset();
    for (u32 i = 0; i < n; ++i) {
        const Fields e{in + 16 + u64{each} * i};
        const u64 h = e.word(0, 0);
        const u32 want = e.dword(8, 4);
        NTSTATUS s;
        auto f = ref_as<File>(h, ObjType::File, s);
        if (!f || !f->sock) return st::INVALID_HANDLE;
        items.push_back({h, want, f->sock});
        r->others.emplace_back(f->sock, static_cast<short>(want));
    }
    int64_t t = *gp<int64_t>(in);
    if (t != INT64_MAX && t != INT64_MIN) {
        r->timed = true;
        int64_t rel = t <= 0 ? -t : std::max<int64_t>(0, t - static_cast<int64_t>(system_time_100ns()));
        r->deadline = Clock::now() + std::chrono::nanoseconds(std::min<int64_t>(rel, 864000000000ll * 365) * 100);
        if (rel == 0) r->deadline = Clock::now();
    }
    r->attempt = [items, out, out_len, each, deadline = r->deadline, timed = r->timed](NTSTATUS& s, u64& info, NTSTATUS end) {
        u32 got = 0;
        if (end != S_CANCELLED)
            for (auto& i : items) {
                NTSTATUS es;
                u32 ev = current_events(*i.ep, i.want, es);
                if (!ev || out_len < 16 + u64{each} * (got + 1)) continue;
                const u64 e = out + 16 + u64{each} * got++;
                if (g_wow) *gp<u32>(e) = static_cast<u32>(i.handle);
                else *gp<u64>(e) = i.handle;
                *gp<u32>(e + each - 8) = ev;
                *gp<u32>(e + each - 4) = es;
            }
        if (!got && !end && !(timed && Clock::now() >= deadline)) return false;
        *gp<u32>(out + 8) = got;
        info = 16 + u64{each} * got;
        s = end == S_CANCELLED ? end : got ? st::SUCCESS : st::TIMEOUT;
        return true;
    };
    return submit(io, r, true);
}

}  // namespace

// ---- the device ---------------------------------------------------------------------------

NTSTATUS afd_open(const std::u16string& name, u64 ea, u32 ea_len, std::shared_ptr<File>& out) {
    auto ep = std::make_shared<Endpoint>();
    // FILE_FULL_EA_INFORMATION {Next, Flags, NameLength, ValueLength, Name...} "AfdOpenPacketXX"
    bool packet = ea && ea_len >= 8 + 16 + 24 && gp<u8>(ea)[5] == 15;
    if (packet) {
        u64 v = ea + 8 + 16;  // {EndpointFlags, GroupID, AddressFamily, SocketType, Protocol, NameLength, ...}
        int fam = *gp<int>(v + 8), type = *gp<int>(v + 12), proto = *gp<int>(v + 16);
        ep->family = fam == kWinInet6 ? AF_INET6 : fam == 2 ? AF_INET : -1;
        ep->type = type == 1 ? SOCK_STREAM : type == 2 ? SOCK_DGRAM : type == 3 ? SOCK_RAW : -1;
        ep->proto = proto;
        if (ep->family < 0 || ep->type < 0) {
            PN_INFO("[net] socket family %d type %d not supported", fam, type);
            return st::NOT_SUPPORTED;
        }
        // Raw sockets need rights nobody has here; for pings the host has a kind that does not.
        bool icmp = proto == IPPROTO_ICMP || proto == IPPROTO_ICMPV6;
        ep->fd = ::socket(ep->family, (ep->type == SOCK_RAW && icmp ? SOCK_DGRAM : ep->type) | SOCK_CLOEXEC | SOCK_NONBLOCK, proto);
        if (ep->fd < 0) {
            PN_INFO("[net] socket(%d, %d, %d): %s", fam, type, proto, strerror(errno));
            return net_status(errno);
        }
        int on = 1;
        if (ep->family == AF_INET6) setsockopt(ep->fd, IPPROTO_IPV6, IPV6_V6ONLY, &on, sizeof on);
        // Windows does not keep a port busy for old connections.
        if (ep->type == SOCK_STREAM) setsockopt(ep->fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
        if (ep->type == SOCK_DGRAM) setsockopt(ep->fd, SOL_SOCKET, SO_RCVBUF, &kDatagramRoom, sizeof kDatagramRoom);
    }
    out = std::make_shared<File>();
    out->dev = Device::Afd;
    out->fd = ep->fd;
    out->owns_fd = false;  // the endpoint does
    out->sock = ep;
    PN_TRACE("    afd %s: fd %d", narrow(name).c_str(), ep->fd);
    return st::SUCCESS;
}

void afd_closed(File& f) {
    // Whoever still waits on the socket learns about it from the network thread, which drops it then.
    if (f.sock.use_count() == 1 && f.sock->fd < 0) return;
    Net& n = net();
    std::lock_guard lk(n.mu);
    if (f.sock->closed) return;
    f.sock->closed = true;
    if (n.started) wake_net();
}

void afd_close(const std::shared_ptr<File>& f, bool moved) {
    Endpoint& ep = *f->sock;
    Net& n = net();
    if (!moved) afd_cancel(f, 0, nullptr);
    if (f->dev != Device::Afd) return;
    std::map<u32, int> accepted;
    {
        std::unique_lock lk(n.mu);
        if (ep.closed || (moved && std::any_of(n.requests.begin(), n.requests.end(), [&](auto& r) { return r->ep == f->sock; }))) return;
        ep.closed = true;
        if (ep.listed >= 0) ep.unlist();
        ep.accepted.swap(accepted);
        if (n.started) wake_net();
        // Linux keeps a socket open while somebody polls it.
        n.polled.wait(lk, [&] { return std::none_of(n.fds.begin(), n.fds.end(), [&](auto& p) { return p.fd == ep.fd; }); });
    }
    for (auto& [seq, fd] : accepted) ::close(fd);
    // Who still has the endpoint finds a socket that can do nothing under the same number.
    static const int nothing = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (ep.fd >= 0 && nothing >= 0) dup3(nothing, ep.fd, O_CLOEXEC);
}

bool afd_cancel(const std::shared_ptr<File>& f, u64 iosb, Thread* thread) {
    std::vector<std::shared_ptr<Request>> found;
    {
        std::lock_guard lk(net().mu);
        auto& all = net().requests;
        for (auto it = all.begin(); it != all.end();) {
            auto& r = *it;
            if (!r->file.owner_before(f) && !f.owner_before(r->file) && (!iosb || r->iosb.at == iosb) && (!thread || r->thread.lock().get() == thread)) {
                found.push_back(r);
                it = all.erase(it);
            } else {
                ++it;
            }
        }
        for (auto& r : found) {
            NTSTATUS s = S_CANCELLED;
            u64 info = 0;
            r->attempt(s, info, S_CANCELLED);
            finish(*r, S_CANCELLED, info);
        }
    }
    return !found.empty();
}

NTSTATUS afd_read_write(Call& c, const std::shared_ptr<File>& f, bool write) {
    if (!f->sock || f->fd < 0) return st::INVALID_DEVICE_REQUEST;
    Io io{c, f, c.arg(1), c.arg(2), c.arg(3), c.arg(4)};
    Buffers b;
    b.v.push_back({gp<void>(c.arg(5)), c.arg32(6)});
    b.total = c.arg32(6);
    if (write) return transmit(io, b, 0, 0, true);
    Receive rx;
    rx.b = b;
    return receive(io, rx, true);
}

NTSTATUS afd_ioctl(Call& c, const std::shared_ptr<File>& f, u64 event, u64 apc, u64 apc_ctx, u64 iosb, u32 code, u64 in,
                   u32 in_len, u64 out, u32 out_len) {
    Io io{c, f, event, apc, apc_ctx, iosb};
    auto ep = f->sock;
    u32 op = (code >> 2) & 0x3FF;
    if ((code >> 12) != 0x12) return st::INVALID_DEVICE_REQUEST;
    const Fields p{in};
    auto too_short = [&](u32 size, u32 size32) { return in_len < (g_wow ? size32 : size); };
    bool needs_socket = op != 1 && op != 9 && op != 49;
    if (needs_socket && ep->fd < 0) return st::INVALID_PARAMETER;
    switch (op) {
        case 0: {  // AFD_BIND {ULONG ShareAccess; SOCKADDR}
            sockaddr_storage a;
            socklen_t len;
            if (in_len < 4 + 16 || !address_in(in + 4, a, len)) return 0xC0000207;
            if (a.ss_family == AF_INET6 && in_len < 4 + sizeof(sockaddr_in6)) return 0xC0000207;
            if (*gp<u32>(in) == 1 && !ep->stream()) {
                int on = 1;
                setsockopt(ep->fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
            }
            // Linux rejects binding an IPv4-mapped IPv6 address (::ffff:a.b.c.d) with EINVAL when IPV6_V6ONLY is set.
            // Clear PocketNT's default IPV6_V6ONLY unless the program explicitly configured it.
            if (a.ss_family == AF_INET6 && ep->family == AF_INET6 && !ep->bound && !ep->v6only_set &&
                IN6_IS_ADDR_V4MAPPED(&reinterpret_cast<sockaddr_in6&>(a).sin6_addr)) {
                int off = 0;
                setsockopt(ep->fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof off);
            }
            if (::bind(ep->fd, reinterpret_cast<sockaddr*>(&a), len) != 0) {
                PN_INFO("[net] bind to %s: %s", address_text(a).c_str(), strerror(errno));
                return net_status(errno);
            }
            ep->bound = true;
            if (!ep->stream()) ep->list();
            len = sizeof a;
            getsockname(ep->fd, reinterpret_cast<sockaddr*>(&a), &len);
            return done(io, st::SUCCESS, out ? address_out(a, out, out_len) : 0);
        }
        case 1: {  // AFD_CONNECT {BOOLEAN SanActive; HANDLE RootEndpoint; HANDLE ConnectEndpoint; SOCKADDR}
            if (too_short(24 + 16, 12 + 16)) return st::INVALID_PARAMETER;
            std::shared_ptr<Endpoint> target = ep;
            if (ep->fd < 0) {  // through the helper device, for a socket that does not wait
                NTSTATUS s;
                auto t = ref_as<File>(p.word(16, 8), ObjType::File, s);
                if (!t || !t->sock) return st::INVALID_HANDLE;
                target = t->sock;
            }
            return connect_to(io, target, in + (g_wow ? 12 : 24), {});
        }
        case 49: {  // AFD_SUPER_CONNECT {BOOLEAN SanActive; SOCKADDR}: ConnectEx, with data to send
            if (in_len < 4 + 16) return st::INVALID_PARAMETER;
            Buffers b;
            if (out && out_len) b.v.push_back({gp<void>(out), out_len}), b.total = out_len;
            auto family_at = [&](u64 o) { return in_len >= o + 16 && (*gp<u16>(in + o) == 2 || *gp<u16>(in + o) == kWinInet6); };
            // Or a TRANSPORT_ADDRESS {ULONG count = 1; USHORT length; the address}, for a socket bound to any address.
            u64 at = in + (family_at(2) ? 2 : !family_at(4) && *gp<u32>(in + 4) == 1 && family_at(10) ? 10 : 4);
            return connect_to(io, ep, at, b);
        }
        case 2: {  // AFD_START_LISTEN {BOOLEAN SanActive; ULONG Backlog; BOOLEAN DelayedAcceptance}
            if (in_len < 8) return st::INVALID_PARAMETER;
            if (::listen(ep->fd, static_cast<int>(std::min<u32>(*gp<u32>(in + 4), 4096))) != 0) return net_status(errno);
            std::lock_guard lk(net().mu);
            ep->listening = true;
            ep->list();
            if (ep->mask) wake_net();
            return done(io, st::SUCCESS);
        }
        case 3: case 36: {  // AFD_WAIT_FOR_LISTEN -> {LONG Sequence; SOCKADDR}
            if (!ep->listening) return st::INVALID_PARAMETER;
            auto r = io.make();
            r->events = POLLIN;
            r->attempt = [ep, out, out_len](NTSTATUS& s, u64& info, NTSTATUS end) {
                if (end) {
                    s = end;
                    return true;
                }
                sockaddr_storage from{};
                int fd = accept_one(*ep, from);
                if (fd < 0) {
                    if (errno == EAGAIN || errno == EINTR || errno == ECONNABORTED) return false;
                    s = net_status(errno);
                    return true;
                }
                u32 seq = ep->next_sequence++;
                ep->accepted[seq] = fd;
                *gp<u32>(out) = seq;
                info = 4 + address_out(from, out + 4, out_len - 4);
                rearm(*ep, EV_ACCEPT);
                return true;
            };
            return submit(io, r, !ep->nonblocking);
        }
        case 4: {  // AFD_ACCEPT {BOOLEAN SanActive; LONG Sequence; HANDLE AcceptHandle}
            if (too_short(16, 12)) return st::INVALID_PARAMETER;
            NTSTATUS s;
            auto t = ref_as<File>(p.word(8, 8), ObjType::File, s);
            if (!t || !t->sock) return st::INVALID_HANDLE;
            std::lock_guard lk(net().mu);
            auto it = ep->accepted.find(*gp<u32>(in + 4));
            if (it == ep->accepted.end()) return st::INVALID_PARAMETER;
            give_connection(*t, it->second);
            ep->accepted.erase(it);
            return done(io, st::SUCCESS);
        }
        case 32: {  // AFD_SUPER_ACCEPT {BOOLEAN, BOOLEAN, HANDLE; ULONG data, local, remote}: AcceptEx
            if (too_short(28, 20) || !ep->listening) return st::INVALID_PARAMETER;
            NTSTATUS s;
            auto t = ref_as<File>(p.word(8, 4), ObjType::File, s);
            if (!t || !t->sock) return st::INVALID_HANDLE;
            u32 data = p.dword(16, 8), local = p.dword(20, 12), remote = p.dword(24, 16);
            if (out_len < static_cast<u64>(data) + local + remote) return st::BUFFER_TOO_SMALL;
            auto r = io.make();
            r->events = POLLIN;
            r->attempt = [ep, t, out, data, local, remote, r = r.get(), have = false](NTSTATUS& s, u64& info, NTSTATUS end) mutable {
                if (end || ep->closed) {
                    s = end ? end : S_CANCELLED;
                    return true;
                }
                if (!have) {
                    sockaddr_storage from{}, here{};
                    int fd = accept_one(*ep, from);
                    if (fd < 0) return false;
                    give_connection(*t, fd);
                    socklen_t len = sizeof here;
                    getsockname(t->fd, reinterpret_cast<sockaddr*>(&here), &len);
                    // GetAcceptExSockaddrs finds each address at the start of its part, and its length in the part's last two bytes.
                    // The 32-bit one finds a TRANSPORT_ADDRESS {LONG count; USHORT length without the family; address}, the local
                    // one after another number.
                    auto put = [&](const sockaddr_storage& a, u64 at, u32 room, u32 before) {
                        if (room <= before + 2) return;
                        if (!g_wow) {
                            *gp<u16>(at + room - 2) = address_out(a, at, room - 2);
                            return;
                        }
                        *gp<u32>(at + before - 6) = 1;
                        *gp<u16>(at + before - 2) = address_out(a, at + before, room - before) - 2;
                    };
                    put(here, out + data, local, g_wow ? 10 : 0);
                    put(from, out + data + local, remote, g_wow ? 6 : 0);
                    have = true;
                }
                if (data) {
                    // It is finished once the first data are there, which can take as long as the other side likes: browsers connect
                    // ahead. Meanwhile it waits for the new connection, and the next request can have the next one.
                    r->ep = t->sock;
                    about_to_write(out, data);
                    ssize_t n = ::recv(t->fd, gp<void>(out), data, MSG_DONTWAIT);
                    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return false;
                    info = n > 0 ? static_cast<u64>(n) : 0;
                }
                return true;
            };
            return submit(io, r, true);
        }
        case 5: {  // AFD_RECEIVE {WSABUF*, count, AfdFlags, TdiFlags}
            if (too_short(20, 16)) return st::INVALID_PARAMETER;
            Receive rx;
            rx.b = buffers_of(p.word(0, 0), p.dword(8, 4));
            rx.flags = p.dword(16, 12);
            return receive(io, std::move(rx), !ep->nonblocking || (p.dword(12, 8) & AFD_OVERLAPPED));
        }
        case 6: case 51: {  // AFD_RECEIVE_DATAGRAM {..., void* Address, ULONG* Length}, _MESSAGE {..., control, length, flags}
            if (too_short(40, 24)) return st::INVALID_PARAMETER;
            Receive rx;
            rx.b = buffers_of(p.word(0, 0), p.dword(8, 4));
            rx.flags = p.dword(16, 12);
            rx.address = p.word(24, 16);
            rx.address_len = p.word(32, 20);
            if (op == 51 && !too_short(64, 36)) {
                rx.control = p.word(40, 24);
                rx.control_len = p.word(48, 28);
                rx.flags_out = p.word(56, 32);
            }
            return receive(io, std::move(rx), !ep->nonblocking || (p.dword(12, 8) & AFD_OVERLAPPED));
        }
        case 7:  // AFD_SEND {WSABUF*, count, AfdFlags, TdiFlags}
            if (too_short(20, 16)) return st::INVALID_PARAMETER;
            return transmit(io, buffers_of(p.word(0, 0), p.dword(8, 4)), p.dword(16, 12), 0,
                            !ep->nonblocking || (p.dword(12, 8) & AFD_OVERLAPPED));
        case 8: {  // AFD_SEND_DATAGRAM: ... the address' length at 88, itself at 96
            if (too_short(104, 56)) return st::INVALID_PARAMETER;
            return transmit(io, buffers_of(p.word(0, 0), p.dword(8, 4)), 0, p.word(96, 52),
                            !ep->nonblocking || (p.dword(12, 8) & AFD_OVERLAPPED));
        }
        case 52:  // AFD_SEND_MESSAGE {WSABUF*, count, AfdFlags, TdiFlags, address, length, control, length}
            if (too_short(56, 32)) return st::INVALID_PARAMETER;
            return transmit(io, buffers_of(p.word(0, 0), p.dword(8, 4)), p.dword(16, 12), p.word(24, 16),
                            !ep->nonblocking || (p.dword(12, 8) & AFD_OVERLAPPED));
        case 9: return poll_request(io, in, in_len, out, out_len);
        case 10: {  // AFD_PARTIAL_DISCONNECT {ULONG Mode; LARGE_INTEGER Timeout}
            u32 mode = *gp<u32>(in);
            std::lock_guard lk(net().mu);
            if (mode & 4) {  // abort: the other side gets a reset
                linger l{1, 0};
                setsockopt(ep->fd, SOL_SOCKET, SO_LINGER, &l, sizeof l);
                ep->send_closed = ep->receive_closed = true;
            }
            if (mode & 1) {
                ::shutdown(ep->fd, SHUT_WR);
                ep->send_closed = true;
            }
            if (mode & 2) ep->receive_closed = true;
            if (mode & 8) {
                sockaddr none{};
                none.sa_family = AF_UNSPEC;
                ::connect(ep->fd, &none, sizeof none);
                ep->connected = false;
            }
            return done(io, st::SUCCESS);
        }
        case 11: case 15: {  // the socket's address, the other side's
            sockaddr_storage a{};
            socklen_t len = sizeof a;
            int rc = op == 11 ? getsockname(ep->fd, reinterpret_cast<sockaddr*>(&a), &len)
                              : getpeername(ep->fd, reinterpret_cast<sockaddr*>(&a), &len);
            if (rc != 0) return net_status(errno);
            if (op == 15) from_name_server(a, ep->type);
            return done(io, st::SUCCESS, address_out(a, out, out_len));
        }
        case 12: {  // AFD_QUERY_RECEIVE_INFO -> {BytesAvailable, ExpeditedBytesAvailable}
            int n = 0;
            ::ioctl(ep->fd, FIONREAD, &n);
            if (out_len < 8) return st::BUFFER_TOO_SMALL;
            *gp<u32>(out) = static_cast<u32>(n);
            *gp<u32>(out + 4) = 0;
            return done(io, st::SUCCESS, 8);
        }
        case 13:  // AFD_QUERY_HANDLES -> {address, connection}: handles to a TDI transport, which there is not
            if (out_len < (g_wow ? 8 : 16)) return st::BUFFER_TOO_SMALL;
            std::memset(gp<void>(out), 0, g_wow ? 8 : 16);
            return done(io, st::SUCCESS, g_wow ? 8 : 16);
        case 14: {  // AFD_SET_INFORMATION {ULONG Type; pad; value}
            u32 type = *gp<u32>(in);
            if (type == 2) ep->nonblocking = gp<u8>(in + 8)[0] != 0;
            else if (type == 6 || type == 7) {
                int v = *gp<int>(in + 8);
                if (type == 6 && ep->type == SOCK_DGRAM) v = std::max(v, kDatagramRoom);
                setsockopt(ep->fd, SOL_SOCKET, type == 6 ? SO_RCVBUF : SO_SNDBUF, &v, sizeof v);
            } else if (type == 11) {  // SIO_UDP_CONNRESET
                std::lock_guard lk(net().mu);
                ep->tell_refused = gp<u8>(in + 8)[0] != 0;
            }
            return done(io, st::SUCCESS);
        }
        case 30: {  // AFD_GET_INFORMATION
            u32 type = *gp<u32>(in);
            if (out_len < 16) return st::BUFFER_TOO_SMALL;
            u64 v = 0;
            int n = 0;
            socklen_t nl = sizeof n;
            if (type == 2) v = ep->nonblocking;
            else if (type == 3 || type == 5) v = ep->stream() ? 0xFFFFFFFF : 65507;
            else if (type == 6 || type == 7) {
                getsockopt(ep->fd, SOL_SOCKET, type == 6 ? SO_RCVBUF : SO_SNDBUF, &n, &nl);
                v = static_cast<u32>(n / 2);
            } else if (type == 8) {
                v = ep->connected ? 0 : 0xFFFFFFFF;  // seconds connected
            }
            *gp<u32>(out) = type;
            *gp<u64>(out + 8) = v;
            return done(io, st::SUCCESS, 16);
        }
        case 16: {  // AFD_GET_CONTEXT
            u32 n = std::min<u32>(out_len, ep->context.size());
            if (n) std::memcpy(gp<void>(out), ep->context.data(), n);
            return done(io, n < ep->context.size() ? S_BUFFER_OVERFLOW : st::SUCCESS, ep->context.size());
        }
        case 17:  // AFD_SET_CONTEXT
            ep->context.assign(gp<char>(in), in_len);
            return done(io, st::SUCCESS);
        case 33: {  // AFD_EVENT_SELECT {HANDLE Event; ULONG Events}
            NTSTATUS s;
            std::shared_ptr<Event> ev;
            if (u64 h = p.word(0, 0)) {
                ev = ref_as<Event>(h, ObjType::Event, s);
                if (!ev) return s;
            }
            std::lock_guard lk(net().mu);
            ep->event = ev;
            ep->mask = ev ? p.dword(8, 4) : 0;
            ep->recorded = ep->silenced = 0;
            if (ep->mask) {
                auto& all = net().selects;  // each socket once: some programs ask anew after every datagram
                if (std::none_of(all.begin(), all.end(), [&](auto& w) { return w.lock() == ep; })) all.push_back(ep);
                start_net();
            }
            return done(io, st::SUCCESS);
        }
        case 34: {  // AFD_ENUM_NETWORK_EVENTS -> {ULONG Events; NTSTATUS[13]}; the input "buffer" is an event to reset
            if (out_len < 4 + 13 * 4) return st::BUFFER_TOO_SMALL;
            std::lock_guard lk(net().mu);
            if (in) {
                NTSTATUS s;
                if (auto ev = ref_as<Event>(in, ObjType::Event, s)) {
                    std::lock_guard g(wait_mutex());
                    ev->set(false);
                }
            }
            *gp<u32>(out) = ep->recorded;
            for (int i = 0; i < 13; ++i) *gp<u32>(out + 4 + 4 * i) = ep->status[i];
            ep->recorded = 0;
            return done(io, st::SUCCESS, 56);
        }
        case 47: return transport_ioctl(io, *ep, in, in_len, out, out_len);
        case 50: {  // AFD_SUPER_DISCONNECT: DisconnectEx
            {
                std::lock_guard lk(net().mu);
                ::shutdown(ep->fd, SHUT_WR);
                ep->send_closed = true;
            }
            // Never at once, as the other side has to answer first: programs take success at once for the end, and free what the packet
            // that follows it is about.
            auto r = io.make();
            r->attempt = [asked = true](NTSTATUS& s, u64&, NTSTATUS end) mutable {
                s = end;
                return !std::exchange(asked, false);
            };
            return submit(io, r, true);
        }
        case 39: return done(io, st::SUCCESS);
        case 44: {  // AFD_ADDRESS_LIST_QUERY {USHORT family} -> TRANSPORT_ADDRESS {LONG count; {USHORT length; address}[]}
            if (out_len < 4) return st::BUFFER_TOO_SMALL;
            const u16 wanted = in_len >= 2 ? *gp<u16>(in) : 0;
            PN_TRACE("[net] addresses of family %u, %u bytes in, room for %u", wanted, in_len, out_len);
            ifaddrs* list = nullptr;
            if (getifaddrs(&list) != 0) return net_status(errno);
            u32 count = 0, at = 4;
            bool all = true;
            for (ifaddrs* i = list; i; i = i->ifa_next) {
                if (!i->ifa_addr || !(i->ifa_flags & IFF_UP) || i->ifa_flags & IFF_LOOPBACK) continue;
                const int family = i->ifa_addr->sa_family;
                if (family != AF_INET && family != AF_INET6) continue;
                if (wanted && wanted != (family == AF_INET ? 2 : kWinInet6)) continue;
                const u32 size = family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6);
                ++count;
                if (at + 2 + size > out_len) all = false;
                if (!all) continue;
                sockaddr_storage a{};
                std::memcpy(&a, i->ifa_addr, size);
                address_out(a, out + at + 2, size);
                *gp<u16>(out + at) = static_cast<u16>(size - 2);  // the family is not counted
                at += 2 + size;
            }
            freeifaddrs(list);
            *gp<u32>(out) = count;
            return done(io, all ? st::SUCCESS : st::BUFFER_OVERFLOW, at);  // some only want to know how many there are
        }
        case 43: case 45: {  // address and routing changes: there are none to report
            auto r = io.make();
            r->attempt = [](NTSTATUS& s, u64&, NTSTATUS end) {
                s = end;
                return end != 0;
            };
            return submit(io, r, !ep->nonblocking || apc_ctx);
        }
        default: break;
    }
    PN_INFO("[net] afd request %u (0x%x) not supported", op, code);
    if (g_verbose >= 2)
        for (u32 i = 0; i + 8 <= in_len && i < 0x90; i += 16)
            logf("    +%02x: %016llx %016llx", i, (unsigned long long)*gp<u64>(in + i), i + 16 <= in_len ? (unsigned long long)*gp<u64>(in + i + 8) : 0);
    return st::INVALID_DEVICE_REQUEST;
}

void attach_endpoint(File& f, int fd) {
    auto ep = std::make_shared<Endpoint>();
    ep->fd = fd;
    ep->connected = true;
    f.fd = fd;
    f.owns_fd = false;
    f.sock = ep;
}

void attach_watch(File& f, int fd) {
    auto ep = std::make_shared<Endpoint>();
    ep->fd = fd;
    ep->connected = true;
    f.sock = ep;
}

void drain_watch(File& f) {
    char buf[4096];
    while (::read(f.sock->fd, buf, sizeof buf) > 0) {}
}

int watch_fd(const File& f) { return f.sock->fd; }

void retry_io() {
    std::lock_guard lk(net().mu);
    wake_net();
}

NTSTATUS submit_io(Call& c, const std::shared_ptr<File>& f, short events, IoAttempt attempt) {
    Io io{c, f, c.arg(1), c.arg(2), c.arg(3), c.arg(4)};
    auto r = io.make();
    r->events = events;
    r->attempt = std::move(attempt);
    return submit(io, r, true);
}

std::string afd_encode(const File& f) {
    const Endpoint& e = *f.sock;
    char head[8] = {static_cast<char>(e.family), static_cast<char>(e.type), static_cast<char>(e.proto),
                    static_cast<char>(e.bound | e.listening << 1 | e.connected << 2 | e.nonblocking << 3)};
    return std::string(head, sizeof head) + e.context;
}

void afd_decode(File& f, const std::string& s) {
    auto ep = std::make_shared<Endpoint>();
    ep->fd = f.fd;
    f.owns_fd = false;
    if (s.size() >= 8) {
        ep->family = s[0], ep->type = s[1], ep->proto = static_cast<u8>(s[2]);
        ep->bound = s[3] & 1, ep->listening = s[3] & 2, ep->connected = s[3] & 4, ep->nonblocking = s[3] & 8;
        ep->context = s.substr(8);
        if (ep->listening || ep->connected) ep->list();
    }
    f.sock = ep;
}

}  // namespace pn
