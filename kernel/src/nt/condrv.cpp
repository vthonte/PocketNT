// The console driver between programs and Windows' own console host.
//
// A program that starts from a terminal has its console there: console.cpp plays both the driver and the
// host. One that starts from the desktop has no terminal. kernelbase then makes a console as it does in
// Windows: it opens \Device\ConDrv\Server and asks the driver to start conhost.exe with it. conhost shows
// the window and takes requests from the driver with READ_IO, one at a time, and answers each by its
// identifier, in any order.
//
// Programs and conhost are different host processes. The server object is a listening socket. A program's
// kernel sends each request, with all its input, over a connection of its own and waits for the answer
// with all the output; what conhost reads and writes of a request's buffers is a copy on its side.
// References, connections and console handles each keep the socket they were made over: when the last
// process that has the object is gone, however it ended, conhost's end sees the socket close, which is how
// it hears of a disconnected process or a closed handle.
#include "condrv.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <mutex>
#include <thread>

#include "../console.hpp"
#include "../image.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../thread.hpp"
#include "../win32k/session.hpp"

namespace pn {

namespace {

constexpr u32 IOCTL_READ_IO = 0x500006, IOCTL_COMPLETE_IO = 0x50000B, IOCTL_READ_INPUT = 0x50000F, IOCTL_WRITE_OUTPUT = 0x500013,
              IOCTL_ISSUE_USER_IO = 0x500016, IOCTL_SET_SERVER_INFORMATION = 0x50001F, IOCTL_GET_SERVER_PID = 0x500023,
              IOCTL_ALLOW_VIA_UIACCESS = 0x500033, IOCTL_LAUNCH_SERVER = 0x500037;

// What conhost is asked to do.
constexpr u32 kConnect = 1, kDisconnect = 2, kCreateObject = 3, kCloseObject = 4, kRawWrite = 5, kRawRead = 6, kUserDefined = 7;
constexpr u32 kReference = 0x100;  // ours: a reference, of which conhost does not hear

constexpr u32 kCurrentInput = 1, kCurrentOutput = 2, kNewOutput = 3, kGeneric = 4;
constexpr NTSTATUS kDisconnected = 0xC00000B0;  // STATUS_PIPE_DISCONNECTED: the console is gone
constexpr u32 kMaxTransfer = 64u << 20;

struct IoDescriptor {  // CD_IO_DESCRIPTOR
    u64 id = 0, process = 0, object = 0;
    u32 function = 0, input_size = 0, output_size = 0, reserved = 0;
};
struct IoBuffer {  // CD_IO_BUFFER_DESCRIPTOR
    u64 data;
    u32 size, offset;
};
struct IoComplete {  // CD_IO_COMPLETE
    u64 id;
    u32 status, pad;
    u64 info;
    IoBuffer write;
};
struct IoOperation {  // CD_IO_OPERATION
    u64 id;
    IoBuffer buffer;
};
static_assert(sizeof(IoDescriptor) == 40 && sizeof(IoComplete) == 40 && sizeof(IoOperation) == 24);

// Between the kernels: these, then the input or the output.
struct Request {
    u32 function = 0, input_size = 0, output_size = 0, pad = 0;
    u64 process = 0, object = 0;
};
struct Reply {
    u32 status = 0, output_size = 0;
    u64 info = 0;
    u64 server_pid = 0;
    u64 event = 0;  // the cell of the event that is set while there is input; for new objects
};

bool send_all(int fd, const void* p, size_t n) {
    auto* b = static_cast<const char*>(p);
    while (n) {
        ssize_t k = ::send(fd, b, n, MSG_NOSIGNAL);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        b += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

bool receive_all(int fd, void* p, size_t n) {
    auto* b = static_cast<char*>(p);
    while (n) {
        ssize_t k = ::recv(fd, b, n, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        b += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

socklen_t address_of(const std::string& name, sockaddr_un& a) {
    a = {};
    a.sun_family = AF_UNIX;
    size_t n = std::min(name.size(), sizeof a.sun_path - 1);
    std::memcpy(a.sun_path + 1, name.data(), n);
    return static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + n);
}

int connect_to(const std::string& name) {
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    sockaddr_un a;
    socklen_t n = address_of(name, a);
    int r;
    do r = ::connect(fd, reinterpret_cast<sockaddr*>(&a), n);
    while (r != 0 && errno == EINTR);
    if (r == 0) return fd;
    ::close(fd);
    return -1;
}

// ---- conhost's side ----------------------------------------------------------------------------

struct Client {
    int fd = -1;
    u32 on_close = 0;     // kDisconnect, kCloseObject, or kReference
    u64 process = 0, object = 0;
    u64 pending = 0;      // the request it waits for
};

struct Pending {
    IoDescriptor d;
    std::string input, output;
    size_t written = 0;
    Client* client = nullptr;  // null if it went away
};

struct Server {
    std::string name;
    std::mutex mu;
    std::list<Client> clients;
    std::map<u64, Pending> pending;
    std::deque<IoDescriptor> news;  // of clients that are gone
    std::shared_ptr<Object> input_event;
    u64 next_id = 1;
    bool used = false;
};

// ---- a program's side --------------------------------------------------------------------------

struct Link {
    std::string name;  // of the server's socket
    u64 process = 0, object = 0, server_pid = 0;
};

Link* link_of(const File& f) {
    return static_cast<ConKind>(f.con) == ConKind::Server ? nullptr : static_cast<Link*>(f.state.get());
}
Server* server_of(const File& f) {
    return static_cast<ConKind>(f.con) == ConKind::Server ? static_cast<Server*>(f.state.get()) : nullptr;
}

std::mutex g_mu;
std::weak_ptr<File> g_reference, g_connection;           // of the console this process is attached to
std::map<std::string, std::vector<int>> g_idle;          // connections for requests, by server

// Sends a request over fd and waits for the answer.
bool exchange(int fd, const Request& q, const std::string& in, Reply& r, std::string& out) {
    std::string m(reinterpret_cast<const char*>(&q), sizeof q);
    m += in;
    if (!send_all(fd, m.data(), m.size()) || !receive_all(fd, &r, sizeof r) || r.output_size > kMaxTransfer) return false;
    out.resize(r.output_size);
    return receive_all(fd, out.data(), out.size());
}

NTSTATUS request(const Link& l, Request q, const std::string& in, u64& info, std::string& out) {
    q.input_size = static_cast<u32>(in.size());
    int fd = -1;
    {
        std::lock_guard lk(g_mu);
        auto& idle = g_idle[l.name];
        if (!idle.empty()) fd = idle.back(), idle.pop_back();
    }
    if (fd < 0) fd = connect_to(l.name);
    if (fd < 0) return kDisconnected;
    Reply r;
    if (!exchange(fd, q, in, r, out)) {
        ::close(fd);
        return kDisconnected;
    }
    info = r.info;
    std::lock_guard lk(g_mu);
    g_idle[l.name].push_back(fd);
    return r.status;
}

std::shared_ptr<File> new_file(ConKind kind, int fd, std::shared_ptr<void> state) {
    static const char16_t* names[] = {u"", u"\\Reference", u"\\Connect", u"\\Input", u"\\Output", u"\\Server",
                                      u"\\CurrentIn", u"\\CurrentOut"};
    auto f = make_fd_file(fd, true, Device::ConDrv);
    f->con = static_cast<u8>(kind);
    f->nt_path = std::u16string(u"\\Device\\ConDrv") + names[static_cast<int>(kind)];
    f->state = std::move(state);
    return f;
}

u64 process_here(const Link& l) {
    std::lock_guard lk(g_mu);
    if (auto c = g_connection.lock())
        if (Link* own = link_of(*c); own->name == l.name) return own->process;
    return l.process;
}

NTSTATUS open_server(std::shared_ptr<File>& out) {
    static std::atomic<u32> count{0};
    auto s = std::make_shared<Server>();
    char name[80];
    std::snprintf(name, sizeof name, "pnt-%llx-con-%d-%u", (unsigned long long)win32k::session_id(), getpid(), ++count);
    s->name = name;
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un a;
    socklen_t n = address_of(s->name, a);
    if (fd < 0 || ::bind(fd, reinterpret_cast<sockaddr*>(&a), n) != 0 || ::listen(fd, 64) != 0) {
        if (fd >= 0) ::close(fd);
        return st::INSUFFICIENT_RESOURCES;
    }
    out = new_file(ConKind::Server, fd, s);
    return st::SUCCESS;
}

// The same for all that conhost keeps an object for: asks over a new socket, which the file then holds.
NTSTATUS open_over(const Link& to, ConKind kind, Request q, const std::string& in, std::shared_ptr<File>& out) {
    int fd = connect_to(to.name);
    if (fd < 0) return kDisconnected;
    Reply r;
    std::string data;
    q.input_size = static_cast<u32>(in.size());
    // kernelbase opens the first reference before it has conhost started, so nothing answers that.
    if (!(q.function == kReference ? send_all(fd, &q, sizeof q) : exchange(fd, q, in, r, data))) {
        ::close(fd);
        return kDisconnected;
    }
    std::shared_ptr<Object> event;
    if (r.event) event = ke::receive_cell(r.event);
    if (!nt_success(r.status)) {
        ::close(fd);
        return r.status;
    }
    auto l = std::make_shared<Link>(to);
    if (r.server_pid) l->server_pid = r.server_pid;
    if (kind == ConKind::Connect) {  // CD_CONNECTION_INFORMATION {Process, Input, Output}
        if (data.size() >= 8) std::memcpy(&l->process, data.data(), 8);
    } else {
        l->object = r.info;
    }
    out = new_file(kind, fd, l);
    if (kind == ConKind::Input || kind == ConKind::CurrentIn) out->wait_on = event;
    return st::SUCCESS;
}

// The first extended attribute: FILE_FULL_EA_INFORMATION {Next, Flags, NameLength, ValueLength, Name, Value}.
std::string attribute(u64 ea, u32 len, std::string& name) {
    if (!ea || len < 8) return {};
    u32 n = gp<u8>(ea)[5], v = *gp<u16>(ea + 6);
    if (8 + n + 1 + v > len) return {};
    name.assign(gp<char>(ea + 8), n);
    return std::string(gp<char>(ea + 8 + n + 1), v);
}

std::shared_ptr<File> reference_of(u64 pid) {
    auto p = ke::open_process(pid);
    if (!p || p->stand_in) return nullptr;
    ke::Message q, a;
    q.op = RpcOp::ConsoleReference;
    if (!p->remote || !ke::call(p->host_pid, q, a) || !nt_success(a.status) || a.objects.empty()) return nullptr;
    auto o = ke::decode_object(a.objects[0], a.fds);
    return std::static_pointer_cast<File>(o);
}

}  // namespace

bool condrv_attached() {
    std::lock_guard lk(g_mu);
    return !g_connection.expired();
}

std::shared_ptr<File> condrv_reference() {
    std::lock_guard lk(g_mu);
    auto r = g_reference.lock();
    return r ? r : g_connection.lock();
}

NTSTATUS condrv_open(const std::u16string& path, u64 attrs, u32 access, u32 options, u64 ea, u32 ea_len, std::shared_ptr<File>& out) {
    std::u16string last = upcase(path.substr(path.find_last_of(u'\\') + 1));
    std::string ea_name, ea_value = attribute(ea, ea_len, ea_name);
    PN_INFO("[console] open %s access %x, attribute '%s' of %zu bytes", narrow(path).c_str(), access, ea_name.c_str(), ea_value.size());
    NTSTATUS s;
    if (last == u"SERVER") {
        s = open_server(out);
    } else {
        // Which console: that of the object it is opened under, else the one this process has.
        std::shared_ptr<File> root;
        if (attrs && gp<ObjectAttributes>(attrs)->RootDirectory) {
            auto o = handles().get(gp<ObjectAttributes>(attrs)->RootDirectory);
            if (o && o->type == ObjType::File) root = std::static_pointer_cast<File>(o);
        }
        if (!root || root->dev != Device::ConDrv) {
            std::lock_guard lk(g_mu);
            root = g_connection.lock();
            if (!root) root = g_reference.lock();
        }
        if (last == u"REFERENCE" && ea_name == "attach" && ea_value.size() >= 4) {  // CD_ATTACH_INFORMATION {ProcessId}
            u64 pid = 0;
            std::memcpy(&pid, ea_value.data(), std::min<size_t>(ea_value.size(), 8));
            root = reference_of(pid);
            if (!root) return st::INVALID_HANDLE;
        }
        if (!root) return st::INVALID_HANDLE;
        Link to;
        if (Server* sv = server_of(*root)) to.name = sv->name;
        else to = *link_of(*root);
        Request q;
        q.process = process_here(to);
        if (last == u"REFERENCE") {
            q.function = kReference;
            s = open_over(to, ConKind::Reference, q, {}, out);
            if (nt_success(s)) {
                std::lock_guard lk(g_mu);
                g_reference = out;
            }
        } else if (last == u"CONNECT") {
            q.function = kConnect;
            q.process = process().pid;
            q.object = static_cast<u64>(gettid()) * 8;
            q.output_size = 24;
            s = open_over(to, ConKind::Connect, q, ea_value, out);
            if (nt_success(s)) {
                std::lock_guard lk(g_mu);
                g_connection = out;
                // What an inherited reference is for shows only here.
                if (static_cast<ConKind>(root->con) == ConKind::Reference) g_reference = root;
            }
        } else {
            u32 type = last == u"INPUT" || last == u"CURRENTIN" ? kCurrentInput : last == u"SCREENBUFFER" ? kNewOutput
                       : last == u"OUTPUT" || last == u"CURRENTOUT" ? kCurrentOutput : kGeneric;
            // A generic name, CON, is input or output by what it is opened for, which conhost decides.
            ConKind kind = type == kCurrentInput || (type == kGeneric && !(access & 0x40000002)) ? ConKind::CurrentIn : ConKind::CurrentOut;
            u32 rights = access & 0xC0000000;
            if (access & 0x12000000) rights = 0xC0000000;  // GENERIC_ALL, MAXIMUM_ALLOWED
            if (access & 0x1) rights |= 0x80000000;
            if (access & 0x2) rights |= 0x40000000;
            u32 create[3] = {type, 3, rights};  // CD_CREATE_OBJECT_INFORMATION {ObjectType, ShareMode, DesiredAccess}
            q.function = kCreateObject;
            s = open_over(to, kind, q, std::string(reinterpret_cast<char*>(create), sizeof create) + ea_value, out);
        }
    }
    if (!nt_success(s)) {
        PN_INFO("[console] %s: 0x%x", narrow(path).c_str(), s);
        return s;
    }
    out->access = access;
    out->options = options;
    return st::SUCCESS;
}

std::string condrv_encode(const File& f) {
    if (Server* s = server_of(f)) return std::string(24, '\0') + std::string(8, '\0') + s->name;
    Link* l = link_of(f);
    u64 v[4] = {l->process, l->object, l->server_pid, 0};
    if (f.wait_on) v[3] = ke::send_cell(*f.wait_on);
    return std::string(reinterpret_cast<char*>(v), sizeof v) + l->name;
}

void condrv_decode(File& f, const std::string& s) {
    u64 v[4] = {};
    if (s.size() < sizeof v) return;
    std::memcpy(v, s.data(), sizeof v);
    if (static_cast<ConKind>(f.con) == ConKind::Server) {
        auto sv = std::make_shared<Server>();
        sv->name = s.substr(sizeof v);
        f.state = sv;
        return;
    }
    auto l = std::make_shared<Link>();
    l->process = v[0], l->object = v[1], l->server_pid = v[2];
    l->name = s.substr(sizeof v);
    f.state = l;
    if (v[3]) f.wait_on = ke::receive_cell(v[3]);
}

NTSTATUS condrv_transfer(File& f, u64 buf, u32 len, bool write, u64& done) {
    Link* l = link_of(f);
    if (!l || !l->object) return st::INVALID_HANDLE;
    Request q;
    q.function = write ? kRawWrite : kRawRead;
    q.process = process_here(*l);
    q.object = l->object;
    q.output_size = write ? 0 : len;
    std::string out;
    NTSTATUS s = request(*l, q, write ? std::string(gp<char>(buf), len) : std::string(), done, out);
    if (!write) std::memcpy(gp<void>(buf), out.data(), std::min<size_t>(out.size(), len));
    return s;
}

// ---- requests of programs ----------------------------------------------------------------------

static NTSTATUS issue(const File& f, u64 in, u32 in_len, u64& info) {
    // CD_USER_DEFINED_IO {Client (a handle, 0: this one), InputCount, OutputCount, CD_IO_BUFFER {Size, Buffer}[]}
    if (in_len < 16) return st::INVALID_PARAMETER;
    u64 client = *gp<u64>(in);
    u32 nin = *gp<u32>(in + 8), nout = *gp<u32>(in + 12);
    if (!nin || 16 + 16ull * (u64{nin} + nout) > in_len) return st::INVALID_PARAMETER;
    std::shared_ptr<Object> keep;
    const File* target = &f;
    if (client) {
        keep = handles().get(client);
        if (!keep || keep->type != ObjType::File) return st::INVALID_HANDLE;
        target = static_cast<const File*>(keep.get());
        if (target->dev != Device::ConDrv) return st::INVALID_HANDLE;
    }
    Link *l = link_of(f), *t = link_of(*target);
    if (!l || !t) return st::INVALID_HANDLE;
    std::string data;
    for (u32 i = 0; i < nin; ++i) {
        u32 n = *gp<u32>(in + 16 + 16ull * i);
        if (data.size() + n > kMaxTransfer) return st::INVALID_PARAMETER;
        if (n) data.append(gp<char>(*gp<u64>(in + 24 + 16ull * i)), n);
    }
    u64 room = 0;
    for (u32 i = 0; i < nout; ++i) room += *gp<u32>(in + 16 + 16ull * (nin + i));
    if (room > kMaxTransfer) return st::INVALID_PARAMETER;
    Request q;
    q.function = kUserDefined;
    q.process = process_here(*l);
    q.object = t->object;
    q.output_size = static_cast<u32>(room);
    std::string out;
    if (data.size() >= 4) PN_TRACE("    console api %08x on object %llx", *reinterpret_cast<const u32*>(data.data()), (unsigned long long)q.object);
    NTSTATUS s = request(*l, q, data, info, out);
    size_t at = 0;
    for (u32 i = 0; i < nout && at < out.size(); ++i) {
        size_t n = std::min<size_t>(*gp<u32>(in + 16 + 16ull * (nin + i)), out.size() - at);
        if (n) std::memcpy(gp<void>(*gp<u64>(in + 24 + 16ull * (nin + i))), out.data() + at, n);
        at += n;
    }
    return s;
}

// ---- requests of conhost -----------------------------------------------------------------------

static NTSTATUS complete(Server& s, const IoComplete& d) {
    std::lock_guard lk(s.mu);
    auto it = s.pending.find(d.id);
    if (it == s.pending.end()) return st::SUCCESS;  // news of ours, which nobody waits for
    Pending& p = it->second;
    if (d.write.size && u64{d.write.offset} + d.write.size <= p.output.size()) {
        std::memcpy(p.output.data() + d.write.offset, gp<void>(d.write.data), d.write.size);
        p.written = std::max<size_t>(p.written, d.write.offset + d.write.size);
    }
    if (Client* c = p.client) {
        c->pending = 0;
        Reply r;
        r.status = d.status;
        r.info = d.info;
        r.server_pid = process().pid;
        if (nt_success(d.status)) {
            if (p.d.function == kConnect) {
                c->on_close = kDisconnect;
                if (p.written >= 8) std::memcpy(&c->process, p.output.data(), 8);
            } else if (p.d.function == kCreateObject) {
                c->on_close = kCloseObject;
                c->process = p.d.process;
                c->object = d.info;
                if (s.input_event) r.event = ke::send_cell(*s.input_event);
            }
        }
        r.output_size = static_cast<u32>(p.written);
        std::string m(reinterpret_cast<char*>(&r), sizeof r);
        m.append(p.output, 0, p.written);
        send_all(c->fd, m.data(), m.size());  // if it is gone, the next poll says so
    }
    s.pending.erase(it);
    return st::SUCCESS;
}

// The next thing to do. The lock is not held while waiting: other threads complete requests meanwhile.
static NTSTATUS next_request(Server& s, int listener, u64 out, u32 out_len, u64& info) {
    if (out_len < sizeof(IoDescriptor)) return st::INVALID_PARAMETER;
    auto give = [&](const IoDescriptor& d, const std::string* data) {
        std::memcpy(gp<void>(out), &d, sizeof d);
        size_t n = data ? std::min<size_t>(data->size(), out_len - sizeof d) : 0;
        if (n) std::memcpy(gp<void>(out + sizeof d), data->data(), n);
        info = sizeof d + n;
        return st::SUCCESS;
    };
    for (;;) {
        std::vector<pollfd> polls{{listener, POLLIN, 0}};
        std::vector<Client*> who{nullptr};
        {
            std::lock_guard lk(s.mu);
            if (!s.news.empty()) {
                IoDescriptor d = s.news.front();
                s.news.pop_front();
                return give(d, nullptr);
            }
            bool wanted = !s.used;
            for (Client& c : s.clients) {
                wanted |= c.on_close != 0 || c.pending != 0;
                polls.push_back({c.fd, POLLIN, 0});
                who.push_back(&c);
            }
            if (!wanted) return kDisconnected;  // nobody has this console any more: conhost ends
        }
        if (::poll(polls.data(), polls.size(), -1) < 0) {
            if (errno == EINTR) continue;
            return st::UNSUCCESSFUL;
        }
        std::lock_guard lk(s.mu);
        if (polls[0].revents) {
            int fd = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
            ucred peer{};
            socklen_t n = sizeof peer;
            if (fd >= 0 && (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &n) != 0 || peer.uid != getuid())) ::close(fd), fd = -1;
            if (fd >= 0) {
                Client c;
                c.fd = fd;
                s.clients.push_back(c);
            }
        }
        for (size_t i = 1; i < polls.size(); ++i) {
            if (!polls[i].revents) continue;
            Client* c = who[i];
            Request q;
            std::string data;
            bool ok = receive_all(c->fd, &q, sizeof q) && q.input_size <= kMaxTransfer && q.output_size <= kMaxTransfer;
            if (ok) {
                data.resize(q.input_size);
                ok = receive_all(c->fd, data.data(), data.size());
            }
            if (!ok) {
                if (c->pending)
                    if (auto it = s.pending.find(c->pending); it != s.pending.end()) it->second.client = nullptr;
                if (c->on_close == kDisconnect || c->on_close == kCloseObject) {
                    IoDescriptor d;
                    d.id = s.next_id++;
                    d.function = c->on_close;
                    d.process = c->process;
                    d.object = c->object;
                    s.news.push_back(d);
                }
                ::close(c->fd);
                s.clients.remove_if([&](const Client& x) { return &x == c; });
                continue;
            }
            if (q.function == kReference) {
                c->on_close = kReference;
                s.used = true;
                continue;
            }
            Pending p;
            p.d.id = s.next_id++;
            p.d.process = q.process;
            p.d.object = q.object;
            p.d.function = q.function;
            p.d.input_size = q.input_size;
            p.d.output_size = q.output_size;
            p.client = c;
            p.input = std::move(data);
            p.output.resize(q.output_size);
            c->pending = p.d.id;
            s.used = true;
            u64 id = p.d.id;
            auto& kept = s.pending[id] = std::move(p);
            // The start of a message comes with it, except where conhost reads all of it itself.
            bool inline_data = q.function == kUserDefined || q.function == kCreateObject;
            return give(kept.d, inline_data ? &kept.input : nullptr);
        }
    }
}

NTSTATUS condrv_ioctl(Call& c, const std::shared_ptr<File>& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info) {
    info = 0;
    Server* s = server_of(*f);
    if (code == IOCTL_ISSUE_USER_IO) return issue(*f, in, in_len, info);
    if (code == IOCTL_GET_SERVER_PID) {
        if (!out || out_len < 4) return st::INVALID_PARAMETER;
        u64 pid = s ? process().pid : link_of(*f)->server_pid;
        std::memcpy(gp<void>(out), &pid, std::min<u32>(out_len, 8));
        info = std::min<u32>(out_len, 8);
        return st::SUCCESS;
    }
    if (!s) {
        PN_INFO("[console] request %x not handled", code);
        return st::INVALID_DEVICE_REQUEST;
    }
    switch (code) {
        case IOCTL_LAUNCH_SERVER: return start_console_host(f);
        case IOCTL_READ_IO:
            if (in && in_len >= sizeof(IoComplete)) complete(*s, *gp<IoComplete>(in));
            return next_request(*s, f->fd, out, out_len, info);
        case IOCTL_COMPLETE_IO:
            if (in_len < sizeof(IoComplete)) return st::INVALID_PARAMETER;
            return complete(*s, *gp<IoComplete>(in));
        case IOCTL_READ_INPUT:
        case IOCTL_WRITE_OUTPUT: {
            if (in_len < sizeof(IoOperation)) return st::INVALID_PARAMETER;
            IoOperation op = *gp<IoOperation>(in);
            std::lock_guard lk(s->mu);
            auto it = s->pending.find(op.id);
            if (it == s->pending.end()) return st::INVALID_PARAMETER;
            std::string& b = code == IOCTL_READ_INPUT ? it->second.input : it->second.output;
            u64 end = u64{op.buffer.offset} + op.buffer.size;
            if (end > b.size()) return st::INVALID_PARAMETER;
            if (code == IOCTL_READ_INPUT) {
                std::memcpy(gp<void>(op.buffer.data), b.data() + op.buffer.offset, op.buffer.size);
            } else {
                std::memcpy(b.data() + op.buffer.offset, gp<void>(op.buffer.data), op.buffer.size);
                it->second.written = std::max<size_t>(it->second.written, end);
            }
            info = op.buffer.size;
            return st::SUCCESS;
        }
        case IOCTL_SET_SERVER_INFORMATION: {  // {InputAvailableEvent}
            if (in_len < 8) return st::INVALID_PARAMETER;
            NTSTATUS r;
            auto ev = ref_as<Event>(*gp<u64>(in), ObjType::Event, r);
            if (!ev) return r;
            std::lock_guard wl(wait_mutex());
            if (!ke::share(ev)) return st::NOT_SUPPORTED;
            std::lock_guard lk(s->mu);
            s->input_event = ev;
            return st::SUCCESS;
        }
        case IOCTL_ALLOW_VIA_UIACCESS: return st::SUCCESS;
        default:
            PN_INFO("[console] request %x of the host not handled", code);
            return st::INVALID_DEVICE_REQUEST;
    }
}

// ---- control events ----------------------------------------------------------------------------

NTSTATUS run_control_handlers(u32 event) {
    // kernelbase!CtrlRoutine(event), on a new thread: it calls the handlers, of which the last ends the process.
    u64 ldr = *gp<u64>(process().peb + 0x18), base = 0;
    if (!ldr) return st::UNSUCCESSFUL;
    u64 head = ldr + 0x10;
    int left = 512;
    for (u64 e = *gp<u64>(head); e && e != head && left--; e = *gp<u64>(e)) {
        auto* name = gp<UnicodeString>(e + 0x58);  // LDR_DATA_TABLE_ENTRY: BaseDllName, DllBase at 0x30
        if (upcase(std::u16string(gp<char16_t>(name->Buffer), name->Length / 2)) == u"KERNELBASE.DLL") base = *gp<u64>(e + 0x30);
    }
    u64 routine = base ? pe_export(base, "CtrlRoutine") : 0;
    if (!routine) return st::UNSUCCESSFUL;
    std::shared_ptr<Thread> th;
    return create_thread(routine, event, false, 0, 0, th);
}

bool console_control(u64 pid, u32 event) {
    auto p = ke::open_process(pid);
    if (!p || p->stand_in) return false;
    if (!p->remote) return nt_success(run_control_handlers(event));
    ke::Message q, a;
    q.op = RpcOp::ConsoleControl;
    q.a[0] = event;
    bool ok = ke::call(p->host_pid, q, a) && nt_success(a.status);
    // Who does not leave when the window closes, or cannot be told to, is ended.
    if (event >= 2) std::thread([p, ok] {
        for (int i = 0; ok && i < 50; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (::kill(p->host_pid, 0) != 0) return;
        }
        ::kill(p->host_pid, SIGKILL);
    }).detach();
    PN_INFO("[console] event %u to process %llu: %s", event, (unsigned long long)pid, ok ? "ok" : "not taken");
    return ok;
}

}  // namespace pn
