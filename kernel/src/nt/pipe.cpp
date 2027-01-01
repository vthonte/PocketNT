// Named pipes, anonymous ones included (CreatePipe makes a named pipe with a made-up name).
//
// A pipe is a pair of connected Unix sockets, so an end handed to another process is just a
// descriptor. Names are the host's abstract socket names, which every process of the session sees and
// which go away with the process that holds them. The n-th instance of a pipe has two:
//   pocketnt-pipe.<session>.<hash of the name>.<n>    taken as long as the instance exists
//   the same with "+" at the end                      listened on while a client may connect
// While an end listens, its descriptor is the listening socket. A process that gets it then, by inheritance or by DuplicateHandle, gets a
// channel to the one that it comes from: whoever takes the client sends the others its socket over that.
// A pipe whose type is "message" uses SOCK_SEQPACKET, which keeps messages apart.
//
// Lock order: PipeInstance::mu is a leaf, taken inside the network thread's.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

#include "../file.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../thread.hpp"
#include "../win32k/session.hpp"
#include "afd.hpp"
#include "token.hpp"

namespace pn {

constexpr NTSTATUS PIPE_NOT_AVAILABLE = 0xC00000AC, PIPE_CONNECTED = 0xC00000B2,
                   PIPE_LISTENING = 0xC00000B3, PIPE_EMPTY = 0xC00000D9, PIPE_DISCONNECTED = 0xC00000B0, PIPE_CLOSING = 0xC00000B1,
                   PIPE_IS_BROKEN = 0xC000014B, INSTANCE_NOT_AVAILABLE = 0xC00000AB, WAIT_TIMED_OUT = 0xC00000B5,
                   MESSAGE_CUT = 0x80000005;

enum class PipeState : u8 { Disconnected = 1, Listening = 2, Connected = 3 };  // as FilePipeLocalInformation has them

struct PipeInstance {
    std::mutex mu;
    PipeState state = PipeState::Listening;
    std::string address;   // of the instance; empty for an anonymous pipe
    int marker = -1;       // holds that address
    int client_fd = -1;    // an anonymous pipe's other end, until it is opened
    bool messages = false;
    u32 max_instances = 0;
    u32 in_quota = 0, out_quota = 0;
    std::vector<int> peers;  // channels to the other processes that have it, while it listens

    ~PipeInstance() {
        for (int p : peers) ::close(p);
        if (client_fd >= 0) ::close(client_fd);
        if (marker >= 0) ::close(marker);
    }
};

namespace {

constexpr const char16_t* kRoot = u"\\Device\\NamedPipe\\";
constexpr u32 kMaxInstances = 254;
std::atomic<u32> g_serial{0};
// Anonymous pipes are opened by the process that made them, by the name we made up.
std::mutex g_anonymous_mu;
std::map<std::u16string, std::weak_ptr<PipeInstance>> g_anonymous;

// Other names of the pipe of lsass, as the registry has them for the driver (Services\Npfs\Aliases).
std::u16string folded(const std::u16string& name) {
    std::u16string up = fold(name);
    for (const char16_t* alias : {u"LSARPC", u"SAMR", u"NETLOGON"})
        if (up == alias) up = u"LSASS";
    return up;
}

std::string address_base(const std::u16string& name) {
    static const u64 session = [] {
        struct stat sb;
        return fstat(win32k::kSessionFd, &sb) == 0 ? static_cast<u64>(sb.st_ino) : static_cast<u64>(getpid());
    }();
    u64 h = 0xCBF29CE484222325;
    for (char16_t ch : folded(name)) h = (h ^ ch) * 0x100000001B3;
    char buf[80];
    std::snprintf(buf, sizeof buf, "pocketnt-pipe.%llx.%016llx.", static_cast<unsigned long long>(session),
                  static_cast<unsigned long long>(h));
    return buf;
}

socklen_t fill_address(sockaddr_un& a, const std::string& name) {
    std::memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    std::memcpy(a.sun_path + 1, name.data(), name.size());
    return static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + name.size());
}

// A socket with that address, or -1 with errno.
int bound_socket(int type, const std::string& name) {
    int s = ::socket(AF_UNIX, type | SOCK_CLOEXEC, 0);
    if (s < 0) return -1;
    sockaddr_un a;
    socklen_t n = fill_address(a, name);
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), n) == 0) return s;
    int e = errno;
    ::close(s);
    errno = e;
    return -1;
}
bool address_taken(const std::string& name) {
    int s = bound_socket(SOCK_DGRAM, name);
    if (s >= 0) ::close(s);
    return s < 0 && errno == EADDRINUSE;
}

// The names of the session's pipes, for who lists them: an address has only a hash of one. A name stays when its pipe is gone, until
// its place is needed.
struct PipeNames {
    win32k::ShmLock lock;
    u32 count = 0;
    struct Name {
        u16 length;
        u16 top;  // one more than the highest number that an instance has had
        char16_t text[256];
        u16 secured;  // bytes of its security descriptor; 0: none was given
        u8 security[1022];
        std::u16string str() const { return std::u16string(text, length); }
    } names[512];
    static void put_security(Name& n, const std::string& sd) {
        const bool fits = sd.size() <= sizeof n.security;
        if (!fits) PN_INFO("[pipe] the security descriptor of %s is not kept (%zu bytes)", narrow(n.str()).c_str(), sd.size());
        n.secured = fits ? static_cast<u16>(sd.size()) : 0;
        std::memcpy(n.security, sd.data(), n.secured);
    }

    u32 find(const std::u16string& name) const {  // count if it is not there
        const std::u16string up = folded(name);
        u32 at = 0;
        while (at < count && folded(names[at].str()) != up) ++at;
        return at;
    }
};

u32 instances(const std::u16string& name, u32 top) {
    const std::string base = address_base(name);
    u32 n = 0;
    for (u32 i = 0; i < top; ++i) n += address_taken(base + std::to_string(i));
    return n;
}

// How many numbers a client has to look at. The one that listens can be behind many that are free: they were of clients that have gone.
u32 numbers(const std::u16string& name) {
    PipeNames& all = win32k::shared_state<PipeNames>(win32k::SLOT_PIPES);
    all.lock.lock();
    const u32 at = all.find(name);
    // The list has an end, so a pipe can be there without being in it. If there is room, it is one that is only being made.
    const u32 top = at < all.count ? all.names[at].top : name.size() > 256 || all.count == std::size(all.names) ? kMaxInstances : 4;
    all.lock.unlock();
    return top;
}

void remember_name(const std::u16string& name, u32 number, const std::string& security = {}) {
    if (name.empty() || name.size() > 256) return;
    PipeNames& all = win32k::shared_state<PipeNames>(win32k::SLOT_PIPES);
    all.lock.lock();
    u32 at = all.find(name);
    if (at < all.count) {
        PipeNames::Name& n = all.names[at];
        const u32 top = std::max<u32>(n.top, number + 1);
        if (instances(name, top) > 1) {  // it stays as its first instance has it
            n.top = static_cast<u16>(top);
            all.lock.unlock();
            return;
        }
    }
    if (at == std::size(all.names)) {
        at = 0;
        while (at < all.count && instances(all.names[at].str(), all.names[at].top)) ++at;
    }
    if (at < std::size(all.names)) {
        std::memcpy(all.names[at].text, name.data(), name.size() * 2);
        all.names[at].length = static_cast<u16>(name.size());
        all.names[at].top = static_cast<u16>(number + 1);
        PipeNames::put_security(all.names[at], security);
        all.count = std::max(all.count, at + 1);
    }
    all.lock.unlock();
}

void size_buffers(int fd, bool messages) {
    if (!messages) return;  // a message has to fit
    int n = 1 << 20;
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &n, sizeof n);
}

int listener(const std::string& address, bool messages) {
    // A client that waits for the name may hold it for a moment.
    for (int i = 0; i < 200; ++i) {
        int s = bound_socket((messages ? SOCK_SEQPACKET : SOCK_STREAM) | SOCK_NONBLOCK, address + "+");
        if (s >= 0) {
            ::listen(s, 0);
            return s;
        }
        if (errno != EADDRINUSE) return -1;
        ::usleep(500);
    }
    return -1;
}

bool listens(const std::string& address) {
    for (int i = 0; i < 20; ++i) {  // a client that waits for the name may hold it for a moment
        bool taken = false;
        for (int type : {SOCK_STREAM, SOCK_SEQPACKET}) {  // each type has names of its own
            int s = bound_socket(type, address + "+");
            if (s < 0) taken = true;
            else ::close(s);
        }
        if (!taken) return false;
        ::usleep(500);
    }
    return true;
}

// An instance from another process does not hold its address: a later one may have it by now. Clients look at all of them.
bool own_address(PipeInstance& p, const std::u16string& name) {
    if (p.marker >= 0) return true;
    const std::string base = address_base(name);
    for (u32 i = 0; i < kMaxInstances; ++i) {
        const std::string address = base + std::to_string(i);
        int s = bound_socket(SOCK_DGRAM, address);
        if (s < 0) continue;
        if (listens(address)) {
            ::close(s);
            continue;
        }
        p.marker = s;
        p.address = address;
        remember_name(name, i);
        return true;
    }
    return false;
}

std::shared_ptr<File> pipe_file(int fd, const std::u16string& name, u32 options, bool messages) {
    auto f = make_fd_file(-1, false, Device::Pipe);
    attach_endpoint(*f, fd);
    f->nt_path = kRoot + name;
    f->options = options;
    f->messages = messages;
    return f;
}

bool send_fd(int channel, int fd) {
    char ch = 0;
    iovec v{&ch, 1};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &v;
    m.msg_iovlen = 1;
    m.msg_control = control;
    m.msg_controllen = sizeof control;
    cmsghdr* h = CMSG_FIRSTHDR(&m);
    h->cmsg_level = SOL_SOCKET;
    h->cmsg_type = SCM_RIGHTS;
    h->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(h), &fd, sizeof fd);
    return ::sendmsg(channel, &m, MSG_DONTWAIT | MSG_NOSIGNAL) == 1;
}

int receive_fd(int channel) {
    char ch;
    iovec v{&ch, 1};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &v;
    m.msg_iovlen = 1;
    m.msg_control = control;
    m.msg_controllen = sizeof control;
    if (::recvmsg(channel, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC) != 1) return -1;
    cmsghdr* h = CMSG_FIRSTHDR(&m);
    if (!h || h->cmsg_type != SCM_RIGHTS) return -1;
    int fd;
    std::memcpy(&fd, CMSG_DATA(h), sizeof fd);
    return fd;
}

// Takes the client that waits at a listening server end, if there is one, or gets it from another process that has the same end.
bool accept_client(File& f) {
    if (!f.pipe) return true;
    std::lock_guard lk(f.pipe->mu);
    auto& peers = f.pipe->peers;
    if (f.pipe->state != PipeState::Listening) return f.pipe->state == PipeState::Connected;
    int s = -1, from = -1;
    for (int tries = 0;; ++tries) {
        s = ::accept4(f.fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (s >= 0 || peers.empty()) break;
        const bool taken = errno == EINVAL;  // it was shut down: somebody has the client, and is about to send it
        for (int p : peers)
            if (s < 0 && (s = receive_fd(p)) >= 0) from = p;
        if (s >= 0) break;
        if (tries >= (taken ? 1000 : 2)) {
            if (taken) f.pipe->state = PipeState::Disconnected;
            break;
        }
        ::usleep(taken ? 1000 : 100);
    }
    if (s < 0) return false;
    // No other client may come to it, and whoever waits for this one wakes up.
    if (from < 0 && !peers.empty()) ::shutdown(f.fd, SHUT_RDWR);
    fcntl(s, F_SETFL, 0);
    size_buffers(s, f.messages);
    for (int p : peers) {
        if (p != from) send_fd(p, s);
        ::close(p);
    }
    peers.clear();
    ::dup3(s, f.fd, O_CLOEXEC);  // which stops the listening
    ::close(s);
    f.pipe->state = PipeState::Connected;
    return true;
}

NTSTATUS not_connected(File& f) {
    if (accept_client(f)) return st::SUCCESS;
    std::lock_guard lk(f.pipe->mu);
    return f.pipe->state == PipeState::Listening ? PIPE_LISTENING : PIPE_DISCONNECTED;
}

// How many bytes the next message has, -1 for none yet, -2 for a broken pipe.
long next_message(int fd) {
    char ch;
    for (;;) {
        ssize_t n = ::recv(fd, &ch, 1, MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT);
        if (n > 0) return n;
        if (n == 0) return -2;
        if (errno != EINTR) return errno == EAGAIN ? -1 : -2;
    }
}

// ---- long writes --------------------------------------------------------------------------
// On Windows all of what one call writes is there for a reader at once, however much it is, and programs rely on it: they read a
// length and then take what one more call gives for the whole. A Linux socket gets long data in pieces. So who writes some says so
// here, and a reader that got less than it wants waits for the rest.

//
// It is the other way round for a read that waits already when somebody writes: it ends with what that one write brings, even if the
// next one follows at once. Git reads a line that way, two bytes at a time, and lost the first byte of what came behind it. A socket
// does not say where a write ends, so who waits says so here, too, and the first to write leaves its length there.

struct PipeWrites {
    struct Slot {
        std::atomic<i32> pid;  // of the host; 0: free
        std::atomic<u64> pipe;
    } slot[256];
    struct Waiting {  // all but the lock is under the lock
        i32 pid;
        u32 first;  // how much the first write brings, 0 before it
        u64 pipe;
    };
    struct Bucket {
        std::atomic<i32> lock;  // the host's id of the process that has it
        Waiting reader[4];
    } bucket[256];
};
constexpr u32 kOnePiece = 2048;  // Linux does not split what is this short

PipeWrites& pipe_writes() { return win32k::shared_state<PipeWrites>(win32k::SLOT_PIPE_WRITES); }

// A connection and its direction, the same number at both ends. 0 if it has no address.
u64 direction_of(const File& f, bool writes) {
    sockaddr_un a;
    socklen_t n = sizeof a;
    const bool server = f.pipe != nullptr;
    if ((server ? ::getsockname : ::getpeername)(f.fd, reinterpret_cast<sockaddr*>(&a), &n) != 0) return 0;
    const size_t head = offsetof(sockaddr_un, sun_path);
    if (n <= head + 1) return 0;
    u64 h = 0xCBF29CE484222325;
    for (size_t i = 1; i < n - head; ++i) h = (h ^ static_cast<u8>(a.sun_path[i])) * 0x100000001B3;
    return (h << 1 | (server == writes)) | u64{1} << 63;
}

class LongWrite {
public:
    LongWrite(const File& f, u32 len) {
        const u64 pipe = len > kOnePiece && !f.messages ? direction_of(f, true) : 0;
        if (!pipe) return;
        for (auto& s : pipe_writes().slot) {
            i32 old = s.pid.load();
            if (old && (::kill(old, 0) == 0 || errno == EPERM)) continue;
            if (!s.pid.compare_exchange_strong(old, getpid())) continue;
            s.pipe.store(pipe);
            mine_ = &s;
            return;
        }
    }
    ~LongWrite() {
        if (!mine_) return;
        mine_->pipe.store(0);
        mine_->pid.store(0);
    }
    LongWrite(const LongWrite&) = delete;
    LongWrite& operator=(const LongWrite&) = delete;

private:
    PipeWrites::Slot* mine_ = nullptr;
};

bool process_gone(i32 pid) { return ::kill(pid, 0) != 0 && errno == ESRCH; }

// Held for a look and a call that does not wait. The innermost lock.
class WaitingLock {
public:
    explicit WaitingLock(u64 pipe) : b_(pipe_writes().bucket[(pipe ^ pipe >> 17) % std::size(pipe_writes().bucket)]) {
        for (u32 n = 1;; ++n) {
            i32 owner = 0;
            if (b_.lock.compare_exchange_weak(owner, getpid(), std::memory_order_acquire)) return;
            if (n % 64 == 0) sched_yield();
            if (n % 65536 == 0 && owner && process_gone(owner)) b_.lock.compare_exchange_strong(owner, 0);
        }
    }
    ~WaitingLock() { b_.lock.store(0, std::memory_order_release); }
    WaitingLock(const WaitingLock&) = delete;
    WaitingLock& operator=(const WaitingLock&) = delete;
    PipeWrites::Waiting* find(u64 pipe) {
        for (auto& w : b_.reader)
            if (w.pid && w.pipe == pipe) return &w;
        return nullptr;
    }
    PipeWrites::Waiting* add(u64 pipe) {
        if (auto* w = find(pipe); w && !process_gone(w->pid)) return nullptr;  // two that read at once: either may get it
        for (auto& w : b_.reader)
            if (!w.pid || w.pipe == pipe || process_gone(w.pid)) return w = {getpid(), 0, pipe}, &w;
        return nullptr;
    }

private:
    PipeWrites::Bucket& b_;
};

// A read from a pipe of bytes, which may have to wait.
class WaitingRead {
public:
    explicit WaitingRead(const File& f) : pipe_(f.messages ? 0 : direction_of(f, false)) {}
    ~WaitingRead() {
        if (!mine_) return;
        WaitingLock lk(pipe_);
        mine_->pid = 0;
    }
    WaitingRead(const WaitingRead&) = delete;
    WaitingRead& operator=(const WaitingRead&) = delete;

    // As recv. len becomes less if the write that ended the wait is shorter.
    ssize_t take(int fd, void* to, u32& len) {
        if (!pipe_) return ::recv(fd, to, len, MSG_DONTWAIT);
        WaitingLock lk(pipe_);
        if (mine_ && mine_->first) len = std::min(len, mine_->first);
        const ssize_t n = ::recv(fd, to, len, MSG_DONTWAIT);
        const int error = errno;
        if (n < 0 && error == EAGAIN) {
            if (!mine_) mine_ = lk.add(pipe_);
        } else if (mine_ && !(n < 0 && error == EINTR)) {
            mine_->pid = 0;
            mine_ = nullptr;
        }
        errno = error;
        return n;
    }

private:
    const u64 pipe_;
    PipeWrites::Waiting* mine_ = nullptr;
};

// The first piece of a write, as send. Who waits for it learns how long all of it is.
ssize_t begin_write(const File& f, const void* from, u32 len) {
    const u64 pipe = f.messages ? 0 : direction_of(f, true);
    if (!pipe) return ::send(f.fd, from, len, MSG_DONTWAIT | MSG_NOSIGNAL);
    WaitingLock lk(pipe);
    const ssize_t n = ::send(f.fd, from, len, MSG_DONTWAIT | MSG_NOSIGNAL);
    const int error = errno;
    if (auto* w = n > 0 ? lk.find(pipe) : nullptr; w && !w->first) w->first = len;
    errno = error;
    return n;
}

// Whether somebody is at it. Not for the network thread if it is this process: it would wait for itself.
bool being_written(u64 pipe, bool sync) {
    for (auto& s : pipe_writes().slot)
        if (s.pipe.load() == pipe) {
            const i32 pid = s.pid.load();
            if (pid && (sync || pid != getpid())) return true;
        }
    return false;
}

void rest_of_write(File& f, u64 buf, u32 len, u64& got, bool sync) {
    const u64 pipe = direction_of(f, false);
    // The writer runs: whenever the socket is full there is something to read. The limit is for one that was stopped or killed.
    for (int idle = 0; pipe && got < len && idle < 100;) {
        const bool more = being_written(pipe, sync);  // looked at first: what was written before it ended is there
        const ssize_t n = ::recv(f.fd, gp<void>(buf + got), len - got, MSG_DONTWAIT);
        if (n > 0) {
            got += static_cast<u64>(n), idle = 0;
            continue;
        }
        if (n == 0 || !more) return;
        pollfd p{f.fd, POLLIN, 0};
        if (::poll(&p, 1, 1) == 0) ++idle;
    }
}

bool read_once(File& f, u64 buf, u32 len, NTSTATUS& s, u64& info, bool sync, WaitingRead* waiting = nullptr) {
    std::lock_guard lk(f.mu);
    s = st::SUCCESS;
    if (!f.rest.empty()) {
        info = std::min<size_t>(len, f.rest.size());
        std::memcpy(gp<void>(buf), f.rest.data(), info);
        f.rest.erase(0, info);
        if (!f.rest.empty() && f.read_messages) s = MESSAGE_CUT;
        return true;
    }
    if (f.messages) {
        long size = next_message(f.fd);
        if (size == -1) return false;
        if (size == -2) return s = PIPE_IS_BROKEN, true;
        if (static_cast<u64>(size) > len) {
            std::string whole(static_cast<size_t>(size), 0);
            ssize_t n = ::recv(f.fd, whole.data(), whole.size(), MSG_DONTWAIT);
            if (n < static_cast<ssize_t>(len)) return n < 0 && errno == EAGAIN ? false : (s = PIPE_IS_BROKEN, true);
            std::memcpy(gp<void>(buf), whole.data(), len);
            f.rest.assign(whole, len, static_cast<size_t>(n) - len);
            info = len;
            if (f.read_messages) s = MESSAGE_CUT;
            return true;
        }
    } else if (!len) {  // asks whether there is anything
        long size = next_message(f.fd);
        if (size == -2) s = PIPE_IS_BROKEN;
        return size != -1;
    }
    for (;;) {
        ssize_t n = waiting ? waiting->take(f.fd, gp<void>(buf), len) : ::recv(f.fd, gp<void>(buf), len, MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return false;
        if (n <= 0) s = n < 0 && errno == EFAULT ? st::ACCESS_VIOLATION : PIPE_IS_BROKEN;
        else info = static_cast<u64>(n);
        if (info && info < len && !f.messages) rest_of_write(f, buf, len, info, sync);
        return true;
    }
}

bool write_once(File& f, u64 buf, u32 len, u64& sent, NTSTATUS& s) {
    s = st::SUCCESS;
    while (sent < len) {
        ssize_t n = sent ? ::send(f.fd, gp<void>(buf + sent), len - sent, MSG_DONTWAIT | MSG_NOSIGNAL) : begin_write(f, gp<void>(buf), len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return false;
        if (n < 0) return s = errno == EFAULT ? st::ACCESS_VIOLATION : errno == EMSGSIZE ? 0xC0000206u : PIPE_CLOSING, true;
        sent += static_cast<u64>(n);
        if (f.messages) break;
    }
    return true;
}

void wait_ready(int fd, short events) {
    pollfd p{fd, events, 0};
    ::poll(&p, 1, -1);
}

NTSTATUS finish_now(Call& c, const std::shared_ptr<File>& f, NTSTATUS s, u64 info) {
    if (s >= 0xC0000000) return s;
    return submit_io(c, f, 0, [s, info](NTSTATUS& rs, u64& ri, NTSTATUS) { return rs = s, ri = info, true; });
}

}  // namespace

std::vector<std::pair<std::u16string, u32>> pipe_list() {
    PipeNames& all = win32k::shared_state<PipeNames>(win32k::SLOT_PIPES);
    std::vector<std::pair<std::u16string, u32>> found;
    all.lock.lock();
    for (u32 i = 0; i < all.count; ++i) found.push_back({all.names[i].str(), all.names[i].top});
    all.lock.unlock();
    for (auto& [name, n] : found) n = instances(name, n);
    std::erase_if(found, [](const auto& p) { return !p.second; });
    return found;
}

NTSTATUS pipe_open(const std::u16string& name, u32 access, u32 options, std::shared_ptr<File>& out) {
    // The file system root, which CreatePipe creates its pipe relative to, or a folder, which is made for the pipes of an AppContainer.
    if (name.empty() || options & FILE_DIRECTORY_FILE) {
        out = make_fd_file(-1, false, Device::Pipe);
        out->pipe_dir = true;
        out->nt_path = std::u16string(kRoot) + name;
        out->options = options;
        return st::SUCCESS;
    }
    {
        std::lock_guard lk(g_anonymous_mu);
        if (auto it = g_anonymous.find(name); it != g_anonymous.end()) {
            auto inst = it->second.lock();
            g_anonymous.erase(it);
            if (!inst || inst->client_fd < 0) return PIPE_NOT_AVAILABLE;
            out = pipe_file(std::exchange(inst->client_fd, -1), name, options, inst->messages);
            out->access = access;
            return st::SUCCESS;
        }
    }
    std::string base = address_base(name);
    bool any = false;
    for (u32 i = 0, top = numbers(name); i < top; ++i) {
        std::string address = base + std::to_string(i);
        for (int type : {SOCK_STREAM, SOCK_SEQPACKET}) {
            int s = ::socket(AF_UNIX, type | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
            if (s < 0) return st::INSUFFICIENT_RESOURCES;
            sockaddr_un a;
            socklen_t n = fill_address(a, address + "+");
            if (::connect(s, reinterpret_cast<sockaddr*>(&a), n) == 0) {
                fcntl(s, F_SETFL, 0);
                size_buffers(s, type == SOCK_SEQPACKET);
                out = pipe_file(s, name, options, type == SOCK_SEQPACKET);
                out->access = access;
                return st::SUCCESS;
            }
            ::close(s);
        }
        any = any || address_taken(address);
    }
    if (!any && upcase(name) == u"WKSSVC" && win32k::want_services()) {  // it starts when it is asked for
        static std::atomic<bool> gave_up{false};
        win32k::want_workstation();
        for (int k = 0; k < 600 && !gave_up; ++k) {
            ::usleep(15000);
            if (address_taken(base + "1") || address_taken(base + "2")) return pipe_open(name, access, options, out);
        }
        gave_up = true;
    }
    return any ? PIPE_NOT_AVAILABLE : st::OBJECT_NAME_NOT_FOUND;  // all busy: WaitNamedPipe, then again
}

// NtCreateNamedPipeFile(FileHandle, DesiredAccess, ObjectAttributes, IoStatusBlock, ShareAccess,
//   CreateDisposition, CreateOptions, NamedPipeType, ReadMode, CompletionMode, MaximumInstances,
//   InboundQuota, OutboundQuota, DefaultTimeout)
NTSYS(NtCreateNamedPipeFile) {
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    std::u16string up = upcase(path);
    std::u16string root = upcase(std::u16string(kRoot));
    std::u16string name;
    if (up.compare(0, root.size(), root) == 0) name = path.substr(root.size());
    else if (up.compare(0, 9, u"\\??\\PIPE\\") == 0) name = path.substr(9);
    else return st::OBJECT_NAME_INVALID;

    bool messages = c.arg32(7) & 1;
    auto inst = std::make_shared<PipeInstance>();
    inst->messages = messages;
    inst->max_instances = c.arg32(10);
    inst->in_quota = c.arg32(11);
    inst->out_quota = c.arg32(12);
    int fd = -1;
    if (name.empty()) {  // only who has this handle can open the other end
        char buf[48];
        std::snprintf(buf, sizeof buf, "Anonymous.%d.%u", static_cast<int>(getpid()), ++g_serial);
        name = widen(buf);
        int sv[2];
        if (socketpair(AF_UNIX, (messages ? SOCK_SEQPACKET : SOCK_STREAM) | SOCK_CLOEXEC, 0, sv) != 0) return st::INSUFFICIENT_RESOURCES;
        // An address that Linux chooses, by which both ends know the pipe (direction_of).
        const sockaddr_un any{.sun_family = AF_UNIX};
        ::bind(sv[0], reinterpret_cast<const sockaddr*>(&any), sizeof any.sun_family);
        pipe_writes();
        fd = sv[0];
        inst->client_fd = sv[1];
        inst->state = PipeState::Connected;
        std::lock_guard lk(g_anonymous_mu);
        std::erase_if(g_anonymous, [](auto& e) { return e.second.expired(); });
        g_anonymous[name] = inst;
    } else {
        std::string base = address_base(name);
        bool only = c.arg32(5) == 2;  // FILE_CREATE: the first instance or none
        u32 limit = only ? 1 : std::min(inst->max_instances, kMaxInstances);
        u32 number = 0;
        for (u32 i = 0; i < limit && inst->marker < 0; ++i) {
            number = i;
            inst->address = base + std::to_string(i);
            inst->marker = bound_socket(SOCK_DGRAM, inst->address);
            if (inst->marker < 0 && errno != EADDRINUSE) return st::INSUFFICIENT_RESOURCES;
            // Its maker may have handed that instance on and closed it. It listens all the same.
            if (inst->marker >= 0 && listens(inst->address)) ::close(std::exchange(inst->marker, -1));
        }
        if (inst->marker < 0) return only ? st::ACCESS_DENIED : INSTANCE_NOT_AVAILABLE;
        // RPC keeps an instance that can neither be read nor written, so that the name stays its own. No client is to get it.
        if (c.arg32(1) & (0xC0000000 | 0x10000000 | 0x02000000 | 0x3)) {
            fd = listener(inst->address, messages);
        } else {
            fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
            inst->state = PipeState::Disconnected;
        }
        if (fd < 0) return st::INSUFFICIENT_RESOURCES;
        const u64 given = c.arg(2) ? gp<ObjectAttributes>(c.arg(2))->SecurityDescriptor : 0;
        remember_name(name, number, given ? new_security(given) : std::string());
        pipe_writes();  // made here, before anybody needs it under a lock
    }
    auto f = pipe_file(fd, name, c.arg32(6), messages);
    f->read_messages = c.arg32(8) & 1;
    f->no_wait = c.arg32(9) & 1;
    f->pipe = inst;
    f->access = c.arg32(1);
    u64 attrs = c.arg(2);
    put_word(c.arg(0), handles().insert(f, c.arg32(1), attrs ? gp<ObjectAttributes>(attrs)->Attributes : 0));
    put_iosb(c.arg(3), st::SUCCESS, 2 /* FILE_CREATED */);
    PN_TRACE("    pipe %s", narrow(name).c_str());
    return st::SUCCESS;
}

NTSTATUS pipe_read(Call& c, const std::shared_ptr<File>& f, u64 buf, u32 len) {
    if (f->pipe)
        if (NTSTATUS s = not_connected(*f)) return s;
    NTSTATUS s = st::SUCCESS;
    u64 info = 0;
    if (f->no_wait) return read_once(*f, buf, len, s, info, true) ? finish_now(c, f, s, info) : PIPE_EMPTY;
    if (f->synchronous()) {
        WaitingRead waiting(*f);
        while (!read_once(*f, buf, len, s, info, true, &waiting)) wait_ready(f->fd, POLLIN);
        return finish_now(c, f, s, info);
    }
    return submit_io(c, f, POLLIN, [w = std::weak_ptr<File>(f), buf, len, waiting = std::make_shared<WaitingRead>(*f)](NTSTATUS& rs, u64& ri, NTSTATUS end) {
        auto file = w.lock();
        if (end || !file) return rs = end ? end : 0xC0000120, true;
        return read_once(*file, buf, len, rs, ri, false, waiting.get());
    });
}

NTSTATUS pipe_write(Call& c, const std::shared_ptr<File>& f, u64 buf, u32 len) {
    if (f->pipe)
        if (NTSTATUS s = not_connected(*f)) return s;
    if (f->synchronous() || f->no_wait) {
        NTSTATUS s = st::SUCCESS;
        u64 sent = 0;
        const LongWrite here(*f, len);
        if (f->no_wait) {  // what fits, which may be nothing: that is no error
            if (!write_once(*f, buf, len, sent, s)) s = st::SUCCESS;
            return finish_now(c, f, s, sent);
        }
        while (!write_once(*f, buf, len, sent, s)) wait_ready(f->fd, POLLOUT);
        return finish_now(c, f, s, sent);
    }
    return submit_io(c, f, POLLOUT, [w = std::weak_ptr<File>(f), buf, len, sent = u64{0}, here = std::make_shared<LongWrite>(*f, len)](NTSTATUS& rs, u64& ri, NTSTATUS end) mutable {
        auto file = w.lock();
        bool ok = end || !file ? (rs = end ? end : 0xC0000120, true) : write_once(*file, buf, len, sent, rs);
        ri = sent;
        if (ok) here.reset();
        return ok;
    });
}

static PipeNames::Name* named(PipeNames& all, const File& f) {
    const std::u16string name = pipe_name(f);
    if (f.dev != Device::Pipe || name.size() < 2) return nullptr;
    const u32 at = all.find(name.substr(1));
    return at < all.count ? &all.names[at] : nullptr;
}

std::string pipe_security(const File& f) {
    if (f.dev != Device::Pipe) return {};
    PipeNames& all = win32k::shared_state<PipeNames>(win32k::SLOT_PIPES);
    all.lock.lock();
    const PipeNames::Name* n = named(all, f);
    std::string sd = n ? std::string(reinterpret_cast<const char*>(n->security), n->secured) : std::string();
    all.lock.unlock();
    return sd;
}

bool set_pipe_security(const File& f, const std::string& descriptor) {
    if (f.dev != Device::Pipe) return false;
    PipeNames& all = win32k::shared_state<PipeNames>(win32k::SLOT_PIPES);
    all.lock.lock();
    PipeNames::Name* n = named(all, f);
    if (n) PipeNames::put_security(*n, descriptor);
    all.lock.unlock();
    return n;
}

std::u16string pipe_name(const File& f) {
    const std::u16string_view root = kRoot, all = f.nt_path;
    if (!all.starts_with(root) || all.substr(root.size()).starts_with(u"Anonymous.")) return u"\\";
    return std::u16string(all.substr(root.size() - 1));
}

std::string pipe_encode(const File& f, int& channel) {
    channel = -1;
    if (!f.sock) return "";
    char head[3] = {'p', static_cast<char>('0' + f.messages), static_cast<char>('0' + (f.read_messages | f.no_wait << 1))};
    // A server's end: which instance it is, and whether a client is there.
    std::string server = "-";
    if (f.pipe) {
        std::lock_guard lk(f.pipe->mu);
        server = std::string(1, static_cast<char>('0' + static_cast<int>(f.pipe->state))) + f.pipe->address;
        int sv[2];
        if (f.pipe->state == PipeState::Listening && ::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0, sv) == 0) {
            send_fd(sv[0], f.fd);
            f.pipe->peers.push_back(sv[0]);
            channel = sv[1];
        }
    }
    return std::string(head, 3) + server + '\n' + narrow(f.nt_path) + '\n' + f.rest;
}

void pipe_decode(File& f, const std::string& s) {
    if (s.size() < 3 || s[0] != 'p') return;  // a descriptor of the host's
    size_t end = s.find('\n', 3);
    const bool server = end != std::string::npos && s[3] != '-';
    if (server) {
        f.pipe = std::make_shared<PipeInstance>();
        f.pipe->state = static_cast<PipeState>(s[3] - '0');
        f.pipe->address = s.substr(4, end - 4);
        f.pipe->messages = s[1] == '1';
        // Whoever made it keeps the name taken for as long as they have it. After that, "+" does while it listens.
        if (f.pipe->state == PipeState::Listening) {
            if (int l = receive_fd(f.fd); l >= 0) {
                f.pipe->peers.push_back(fcntl(f.fd, F_DUPFD_CLOEXEC, 3));
                ::dup3(l, f.fd, O_CLOEXEC);
                ::close(l);
            }
        }
    }
    attach_endpoint(f, f.fd);
    f.messages = s[1] == '1';
    f.read_messages = (s[2] - '0') & 1;
    f.no_wait = (s[2] - '0') & 2;
    if (end == std::string::npos) return;
    const size_t name = end + 1;
    end = s.find('\n', name);
    if (end == std::string::npos) return;
    f.nt_path = widen(s.substr(name, end - name));  // some ask for the name of a pipe that they were given
    f.rest = s.substr(end + 1);
}

bool pipe_file_info(File* f, u32 cls, u64 buf, u32 len, u32& written, NTSTATUS& s) {
    switch (cls) {
        case 23: {  // FilePipeInformation {ReadMode, CompletionMode}
            written = 8;
            if (len < 8) return s = st::INFO_LENGTH_MISMATCH, true;
            gp<u32>(buf)[0] = f->read_messages;
            gp<u32>(buf)[1] = f->no_wait;
            return s = st::SUCCESS, true;
        }
        case 24: {  // FilePipeLocalInformation
            written = 40;
            if (len < 40) return s = st::INFO_LENGTH_MISMATCH, true;
            int avail = 0;
            PipeState state = PipeState::Connected;
            if (f->pipe) {
                accept_client(*f);
                std::lock_guard lk(f->pipe->mu);
                state = f->pipe->state;
            }
            if (f->fd >= 0 && state == PipeState::Connected) ioctl(f->fd, FIONREAD, &avail);
            auto* p = gp<u32>(buf);
            p[0] = f->messages;                              // NamedPipeType
            p[1] = 2;                                        // NamedPipeConfiguration: full duplex
            p[2] = f->pipe ? f->pipe->max_instances : 1;
            p[3] = 1;                                        // CurrentInstances
            p[4] = f->pipe ? f->pipe->in_quota : 4096;
            p[5] = static_cast<u32>(avail) + static_cast<u32>(f->rest.size());  // ReadDataAvailable
            p[6] = f->pipe ? f->pipe->out_quota : 4096;
            p[7] = 4096;                                     // WriteQuotaAvailable
            p[8] = static_cast<u32>(state);                  // NamedPipeState
            p[9] = f->pipe ? 1 : 0;                          // NamedPipeEnd: 0 client, 1 server
            return s = st::SUCCESS, true;
        }
    }
    return false;
}

namespace {

NTSTATUS peek(File& f, u64 out, u32 out_len, u64& info) {
    // -> {NamedPipeState, ReadDataAvailable, NumberOfMessages, MessageLength, Data[]}
    if (out_len < 16) return st::BUFFER_TOO_SMALL;
    std::lock_guard lk(f.mu);
    std::string data = f.rest;
    u32 room = out_len - 16;
    int avail = 0;
    long message = f.rest.empty() ? 0 : static_cast<long>(f.rest.size());
    if (f.fd >= 0) {
        if (ioctl(f.fd, FIONREAD, &avail) != 0) avail = 0;
        if (f.rest.empty() || (!f.messages && data.size() < room)) {
            long n = f.sock ? next_message(f.fd) : avail;
            if (n == -2 && data.empty()) return PIPE_IS_BROKEN;
            if (f.messages && n > 0) message = n;
            if (n > 0 && room > data.size() && f.sock) {
                size_t had = data.size();
                data.resize(room);
                ssize_t got = ::recv(f.fd, data.data() + had, room - had, MSG_PEEK | MSG_DONTWAIT);
                data.resize(had + (got > 0 ? static_cast<size_t>(got) : 0));
            }
        }
    }
    u32 total = static_cast<u32>(avail) + static_cast<u32>(f.rest.size());
    if (f.messages && message > static_cast<long>(total)) total = static_cast<u32>(message);
    u32 copy = std::min<u32>(room, static_cast<u32>(data.size()));
    auto* p = gp<u32>(out);
    p[0] = 3;
    p[1] = total;
    p[2] = f.messages && message ? 1 : 0;
    p[3] = f.messages ? static_cast<u32>(message) : 0;
    std::memcpy(gp<void>(out + 16), data.data(), copy);
    info = 16 + copy;
    u32 whole = f.messages ? static_cast<u32>(message) : total;
    return room && copy < whole ? st::BUFFER_OVERFLOW : st::SUCCESS;
}

// {Timeout, NameLength, TimeoutSpecified, Padding, Name[]}
NTSTATUS wait_for_instance(u64 in, u32 in_len) {
    if (in_len < 14) return st::INVALID_PARAMETER;
    std::u16string name(gp<char16_t>(in + 14), std::min<u32>(*gp<u32>(in + 8), in_len - 14) / 2);
    int64_t timeout = *gp<u8>(in + 12) ? *gp<int64_t>(in) : -500000;  // else the pipe's own: 50 ms
    auto start = std::chrono::steady_clock::now();
    std::string base = address_base(name);
    for (;;) {
        bool any = false;
        for (u32 i = 0, top = numbers(name); i < top; ++i) {
            std::string address = base + std::to_string(i);
            if (!address_taken(address)) continue;
            any = true;
            // Not one with somebody at the door already; there is no asking, so the client tries.
            for (int type : {SOCK_STREAM, SOCK_SEQPACKET}) {  // a pipe of messages listens under a name of its own
                int s = bound_socket(type, address + "+");
                if (s < 0 && errno == EADDRINUSE) return st::SUCCESS;
                if (s >= 0) ::close(s);
            }
        }
        if (!any) return st::OBJECT_NAME_NOT_FOUND;
        auto passed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count() / 100;
        if (timeout > -0x7FFFFFFFFFFFFFFF && passed >= -timeout) return WAIT_TIMED_OUT;
        ::usleep(5000);
    }
}

}  // namespace

constexpr u32 FSCTL_PIPE_DISCONNECT = 0x110004, FSCTL_PIPE_LISTEN = 0x110008,
              FSCTL_PIPE_PEEK = 0x11400C, FSCTL_PIPE_TRANSCEIVE = 0x11C017, FSCTL_PIPE_WAIT = 0x110018,
              FSCTL_PIPE_IMPERSONATE = 0x11001C, FSCTL_PIPE_GET_PIPE_ATTRIBUTE = 0x110028,
              FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE = 0x110030;

NTSTATUS pipe_fsctl(Call& c, const std::shared_ptr<File>& file, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info,
                    bool& completed) {
    File& f = *file;
    switch (code) {
        case FSCTL_PIPE_PEEK:
            if (f.pipe)
                if (NTSTATUS s = not_connected(f)) return s;
            return peek(f, out, out_len, info);
        case FSCTL_PIPE_LISTEN: {  // ConnectNamedPipe: wait for a client
            if (!f.pipe) return st::INVALID_DEVICE_REQUEST;
            {
                std::lock_guard lk(f.pipe->mu);
                if (f.pipe->state == PipeState::Disconnected) {
                    int s = own_address(*f.pipe, f.nt_path.substr(std::u16string_view(kRoot).size())) ? listener(f.pipe->address, f.messages) : -1;
                    if (s < 0) {
                        PN_INFO("[pipe] %s: cannot listen again, errno %d", narrow(f.nt_path).c_str(), errno);
                        return st::INSUFFICIENT_RESOURCES;
                    }
                    ::dup3(s, f.fd, O_CLOEXEC);
                    ::close(s);
                    f.pipe->state = PipeState::Listening;
                    if (f.no_wait) return st::SUCCESS;  // it can be connected to again; from the next call on it says that nobody has
                } else if (f.pipe->state == PipeState::Connected) {
                    return next_message(f.fd) == -2 ? PIPE_CLOSING : PIPE_CONNECTED;
                }
            }
            if (accept_client(f)) return PIPE_CONNECTED;
            if (f.no_wait) return PIPE_LISTENING;
            completed = true;
            if (f.synchronous()) {
                while (!accept_client(f)) wait_ready(f.fd, POLLIN);
                return finish_now(c, file, st::SUCCESS, 0);
            }
            return submit_io(c, file, POLLIN, [w = std::weak_ptr<File>(file), tid = gettid()](NTSTATUS& rs, u64&, NTSTATUS end) {
                auto p = w.lock();
                if (end || !p) return rs = end ? end : 0xC0000120, true;
                if (!accept_client(*p)) return false;
                // A client that comes just now, while this thread still asks, was there before: ConnectNamedPipe never succeeds
                // at once, and UI Automation takes that for a failure without an error.
                if (gettid() == tid) rs = PIPE_CONNECTED;
                return true;
            });
        }
        case FSCTL_PIPE_DISCONNECT: {
            if (!f.pipe || f.pipe->address.empty()) return st::INVALID_DEVICE_REQUEST;
            std::lock_guard lk(f.pipe->mu);
            if (f.pipe->state == PipeState::Disconnected) return PIPE_DISCONNECTED;
            int s = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);  // something for the descriptor to be
            if (f.pipe->state == PipeState::Connected) shutdown(f.fd, SHUT_RDWR);
            ::dup3(s, f.fd, O_CLOEXEC);
            ::close(s);
            f.pipe->state = PipeState::Disconnected;
            f.rest.clear();
            return st::SUCCESS;
        }
        case FSCTL_PIPE_TRANSCEIVE: {  // a message there, one back
            if (f.pipe)
                if (NTSTATUS s = not_connected(f)) return s;
            u64 sent = 0;
            NTSTATUS s;
            while (!write_once(f, in, in_len, sent, s)) wait_ready(f.fd, POLLOUT);
            if (!nt_success(s)) return s;
            completed = true;
            if (f.synchronous()) {
                while (!read_once(f, out, out_len, s, info, true)) wait_ready(f.fd, POLLIN);
                return finish_now(c, file, s, info);
            }
            return submit_io(c, file, POLLIN, [w = std::weak_ptr<File>(file), out, out_len](NTSTATUS& rs, u64& ri, NTSTATUS end) {
                auto p = w.lock();
                if (end || !p) return rs = end ? end : 0xC0000120, true;
                return read_once(*p, out, out_len, rs, ri, false);
            });
        }
        case FSCTL_PIPE_WAIT: return wait_for_instance(in, in_len);
        case FSCTL_PIPE_IMPERSONATE: {  // everybody here is the same user
            if (!f.pipe) return st::INVALID_DEVICE_REQUEST;
            auto t = make_token(0);
            t->impersonation = true;
            t->level = 2;
            impersonate_as(*c.th, t);
            return st::SUCCESS;
        }
        case FSCTL_PIPE_GET_PIPE_ATTRIBUTE:          // "ServerProcessId", "ServerSessionId"
        case FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE: {  // "ClientProcessId", "ClientSessionId"
            const std::string what(gp<char>(in), strnlen(gp<char>(in), in_len)), whose = code == FSCTL_PIPE_GET_PIPE_ATTRIBUTE ? "Server" : "Client";
            const bool session = what == whose + "SessionId";
            // "ClientComputerName" is there only for a client from another computer. This answer means "the pipe is local"
            // (ERROR_PIPE_LOCAL), and services that serve only this computer look for it: the workstation service does.
            if (!session && what != whose + "ProcessId") return st::NOT_FOUND;
            if (out_len < 4) return st::BUFFER_TOO_SMALL;
            u64 pid = process().pid;
            if ((whose == "Server") != !!f.pipe) {  // the other end's
                ucred who{};
                socklen_t n = sizeof who;
                getsockopt(f.fd, SOL_SOCKET, SO_PEERCRED, &who, &n);
                pid = static_cast<u64>(who.pid) * 8;
            }
            if (session) pid = 1;  // there is one session
            info = std::min<u32>(out_len, 8);
            std::memcpy(gp<void>(out), &pid, info);
            return st::SUCCESS;
        }
    }
    return st::INVALID_DEVICE_REQUEST;
}

}  // namespace pn
