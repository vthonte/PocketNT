#include "spawn.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>
#include <thread>

#include "console.hpp"
#include "log.hpp"
#include "oldlinux.hpp"
#include "vm.hpp"
#include "win32k/session.hpp"

namespace pn {

// ---- BootSpec encoding: little-endian fields, length-prefixed strings ----

namespace {

struct Writer {
    std::string out;
    void raw(const void* p, size_t n) { out.append(static_cast<const char*>(p), n); }
    template <typename T>
    void num(T v) {
        raw(&v, sizeof(v));
    }
    void bytes(const std::string& s) {
        num<u32>(static_cast<u32>(s.size()));
        out += s;
    }
    void str(const std::u16string& s) {
        num<u32>(static_cast<u32>(s.size()));
        raw(s.data(), s.size() * 2);
    }
};

struct Reader {
    const std::string& in;
    size_t at = 0;
    bool ok = true;
    void raw(void* p, size_t n) {
        if (at + n > in.size()) {
            ok = false;
            std::memset(p, 0, n);
            return;
        }
        std::memcpy(p, in.data() + at, n);
        at += n;
    }
    template <typename T>
    T num() {
        T v;
        raw(&v, sizeof(v));
        return v;
    }
    std::string bytes() {
        u32 n = num<u32>();
        if (!ok || at + n > in.size()) {
            ok = false;
            return {};
        }
        std::string s = in.substr(at, n);
        at += n;
        return s;
    }
    std::u16string str() {
        u32 n = num<u32>();
        if (!ok || at + 2ull * n > in.size()) {
            ok = false;
            return {};
        }
        std::u16string s(n, u'\0');
        raw(s.data(), 2ull * n);
        return s;
    }
};

constexpr u32 kSpecMagic = 0x43455053;  // "SPEC"

}  // namespace

std::string encode_handle(const SpecHandle& h) {
    Writer w;
    w.num(h.value);
    w.num(h.access);
    w.num(h.attributes);
    w.num(h.kind);
    w.num(h.con);
    w.num(h.dev);
    w.num<u8>(h.directory);
    w.num<int32_t>(h.fd);
    w.num(h.options);
    w.num(h.cell);
    w.num(h.size);
    w.num(h.prot);
    w.num(h.sec);
    w.num(h.grantable);
    w.str(h.nt_path);
    w.bytes(h.host_path);
    return w.out;
}

bool decode_handle(const std::string& data, size_t& at, SpecHandle& h) {
    Reader r{data};
    r.at = at;
    h.value = r.num<u64>();
    h.access = r.num<u32>();
    h.attributes = r.num<u32>();
    h.kind = r.num<u8>();
    h.con = r.num<u8>();
    h.dev = r.num<u8>();
    h.directory = r.num<u8>();
    h.fd = r.num<int32_t>();
    h.options = r.num<u32>();
    h.cell = r.num<u64>();
    h.size = r.num<u64>();
    h.prot = r.num<u32>();
    h.sec = r.num<u32>();
    h.grantable = r.num<u32>();
    h.nt_path = r.str();
    h.host_path = r.bytes();
    at = r.at;
    return r.ok;
}

std::string encode_spec(const BootSpec& s) {
    Writer w;
    w.num(kSpecMagic);
    for (auto* v : {&s.image, &s.cmdline, &s.cwd, &s.dll_path, &s.title, &s.desktop, &s.shell_info, &s.environment,
                    &s.con_title})
        w.str(*v);
    w.bytes(s.runtime_data);
    w.bytes(s.window);
    w.num(s.process_flags);
    w.num(s.error_mode);
    w.num(s.machine);
    for (u64 v : {s.std_in, s.std_out, s.std_err, s.console, s.parent_pid, s.token, s.protection}) w.num(v);
    w.num<u32>(s.handles.size());
    for (auto& h : s.handles) w.out += encode_handle(h);
    w.num<u8>(s.child);
    w.num<int32_t>(s.cursor_x);
    w.num<int32_t>(s.cursor_y);
    w.num(s.attr);
    for (u32 v : {s.in_cp, s.out_cp, s.in_mode, s.out_mode}) w.num(v);
    w.num<u8>(s.console_windows);
    w.num<u32>(s.console_flags);
    return w.out;
}

bool decode_spec(const std::string& data, BootSpec& s) {
    Reader r{data};
    if (r.num<u32>() != kSpecMagic) return false;
    for (auto* v : {&s.image, &s.cmdline, &s.cwd, &s.dll_path, &s.title, &s.desktop, &s.shell_info, &s.environment,
                    &s.con_title})
        *v = r.str();
    s.runtime_data = r.bytes();
    s.window = r.bytes();
    s.process_flags = r.num<u32>();
    s.error_mode = r.num<u32>();
    s.machine = r.num<u16>();
    for (u64* v : {&s.std_in, &s.std_out, &s.std_err, &s.console, &s.parent_pid, &s.token, &s.protection}) *v = r.num<u64>();
    u32 n = r.num<u32>();
    if (n > 4096) return false;
    for (u32 i = 0; i < n && r.ok; ++i) {
        SpecHandle h;
        if (!decode_handle(data, r.at, h)) return false;
        s.handles.push_back(std::move(h));
    }
    s.child = r.num<u8>();
    s.cursor_x = r.num<int32_t>();
    s.cursor_y = r.num<int32_t>();
    s.attr = r.num<u16>();
    for (u32* v : {&s.in_cp, &s.out_cp, &s.in_mode, &s.out_mode}) *v = r.num<u32>();
    s.console_windows = r.num<u8>();
    s.console_flags = r.num<u32>();
    return r.ok;
}

constexpr int kMaxFds = 160;  // fewer than win32k::kSessionFd

bool send_fds(int sock, const void* data, size_t len, const std::vector<int>& fds) {
    msghdr m{};
    iovec io{const_cast<void*>(data), len};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    std::vector<char> ctl(CMSG_SPACE(sizeof(int) * fds.size()));
    if (!fds.empty()) {
        m.msg_control = ctl.data();
        m.msg_controllen = ctl.size();
        cmsghdr* c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int) * fds.size());
        std::memcpy(CMSG_DATA(c), fds.data(), sizeof(int) * fds.size());
    }
    ssize_t n;
    do n = sendmsg(sock, &m, MSG_NOSIGNAL);
    while (n < 0 && errno == EINTR);
    return n == static_cast<ssize_t>(len);
}

ssize_t recv_fds(int sock, void* data, size_t len, std::vector<int>& fds) {
    msghdr m{};
    iovec io{data, len};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    char ctl[CMSG_SPACE(sizeof(int) * kMaxFds)];
    m.msg_control = ctl;
    m.msg_controllen = sizeof(ctl);
    ssize_t n;
    do n = recvmsg(sock, &m, MSG_CMSG_CLOEXEC);
    while (n < 0 && errno == EINTR);
    // An error leaves msg_controllen as it was, and ctl with what the stack had before: with a length of 0 there, the loop
    // would never end. It happens when the other process ends before it has answered.
    if (n < 0) return n;
    for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        size_t k = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < k; ++i) {
            int fd;
            std::memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(int));
            fds.push_back(fd);
        }
    }
    return n;
}

// ---- the zygote ----

namespace {

std::vector<std::string> g_child_args;  // argv for a child kernel
std::string g_self;                    // this kernel's executable
int g_ctl = -1;                        // in a child: the control socket to the parent

[[noreturn]] void exec_child(std::vector<int>& fds, const std::vector<std::string>& args) {
    // Move the descriptors to 0..n-1, above everything first so none is overwritten early.
    int n = static_cast<int>(fds.size());
    for (int& fd : fds) fd = fcntl(fd, F_DUPFD_CLOEXEC, 300);
    for (int k = 0; k < n; ++k) dup2(fds[k], k);  // dup2 clears close-on-exec
    close_from(n, win32k::kSessionFd, win32k::kSessionFdEnd);
    for (int sig : {SIGINT, SIGQUIT, SIGCHLD, SIGPIPE, SIGTTOU, SIGTTIN}) signal(sig, SIG_DFL);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    execv(g_self.c_str(), argv.data());
    _exit(127);
}

// The program that has the phone's Vulkan driver (driver/gpu). It is next to the kernel: under its
// own name, or the one files need to be unpacked from an app.
std::string gpu_program() {
    std::string dir = g_self.substr(0, g_self.rfind('/') + 1);
    for (const char* name : {"pntgpu", "libpntgpu.so"})
        if (access((dir + name).c_str(), X_OK) == 0) return dir + name;
    return {};
}

std::string vulkan_program() {
    std::string dir = g_self.substr(0, g_self.rfind('/') + 1);
    for (const char* name : {"pntvk", "libpntvk.so"})
        if (access((dir + name).c_str(), X_OK) == 0) return dir + name;
    return {};
}

// The socket, the ring and the log become descriptors 3, 4 and 2 (kSocketFd and kRingFd of the protocols). The usual three
// stay what they are for everybody: some phones' Vulkan drivers print to standard output, which must not be the ring.
[[noreturn]] void exec_daemon(std::vector<int>& fds, const std::string& path, const char* argv0) {
    if (fds.size() != 3) _exit(127);
    for (int& fd : fds) fd = fcntl(fd, F_DUPFD_CLOEXEC, 200);
    int null = fcntl(::open("/dev/null", O_RDWR | O_CLOEXEC), F_DUPFD_CLOEXEC, 200);
    const int as[] = {null, fds[2], fds[2], fds[0], fds[1]};
    for (int k = 0; k < 5; ++k) dup2(as[k], k);
    close_from(5);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    execl(path.c_str(), argv0, nullptr);
    _exit(127);
}

[[noreturn]] void exec_gpu(std::vector<int>& fds) {
    exec_daemon(fds, gpu_program(), "pntgpu");
}

[[noreturn]] void exec_gpu_info(std::vector<int>& fds) {
    const std::string path = gpu_program();
    int n = static_cast<int>(fds.size());
    for (int& fd : fds) fd = fcntl(fd, F_DUPFD_CLOEXEC, 200);
    for (int k = 0; k < n; ++k) dup2(fds[k], k);
    close_from(n);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    execl(path.c_str(), "pntgpu", "--info", static_cast<char*>(nullptr));
    _exit(127);
}

[[noreturn]] void exec_vulkan(std::vector<int>& fds) {
    exec_daemon(fds, vulkan_program(), "pntvk");
}

// What comes with a request, before the child's own descriptors.
struct Request {
    enum : u32 { Child, Gpu, Vulkan, GpuInfo } what = Child;
    u32 alive = 0;   // the session's liveness descriptor comes too
    int32_t sid = 0;  // the session (of the host) the one who asks is in
};

// One for the whole session: phones let an app have few processes. It ends when nobody is left who could ask.
[[noreturn]] void zygote_main(int sock) {
    const int32_t sid = getsid(0);
    prctl(PR_SET_NAME, "zygote");
    for (int sig : {SIGINT, SIGQUIT, SIGHUP, SIGTSTP}) signal(sig, SIG_IGN);  // for the Windows processes
    signal(SIGCHLD, SIG_IGN);  // children are reaped automatically
    for (;;) {
        std::string buf(64 << 10, '\0');
        std::vector<int> fds;
        ssize_t n = recv_fds(sock, buf.data(), buf.size(), fds);
        if (n <= 0) _exit(0);
        Request r;
        if (static_cast<size_t>(n) < sizeof r || fds.size() < 2u) {
            for (int fd : fds) ::close(fd);
            continue;
        }
        std::memcpy(&r, buf.data(), sizeof r);
        pid_t pid = fork();
        if (pid == 0) {
            ::close(sock);
            signal(SIGHUP, SIG_DFL);
            signal(SIGTSTP, SIG_DFL);
            if (r.sid != sid) setsid();  // a service's: not the terminal's
            std::vector<int> own(fds.begin() + 2 + (r.alive ? 1 : 0), fds.end());
            if (r.what == Request::Gpu) exec_gpu(own);
            if (r.what == Request::GpuInfo) exec_gpu_info(own);
            if (r.what == Request::Vulkan) exec_vulkan(own);
            // Above what is moved around next.
            int ask = fcntl(fds[1], F_DUPFD, 300), alive = r.alive ? fcntl(fds[2], F_DUPFD, 300) : -1;
            for (int& fd : own) fd = fcntl(fd, F_DUPFD_CLOEXEC, 300);
            dup2(ask, win32k::kZygoteFd);
            if (r.alive) dup2(alive, win32k::kLivenessFd);
            std::vector<std::string> args;
            for (size_t at = sizeof r; at < static_cast<size_t>(n);) {
                args.emplace_back(buf.c_str() + at);
                at += args.back().size() + 1;
            }
            exec_child(own, args);
        }
        int32_t reply = pid;
        send(fds[0], &reply, sizeof reply, MSG_NOSIGNAL);
        for (int fd : fds) ::close(fd);
    }
}

bool read_full(int fd, void* p, size_t n) {
    auto* b = static_cast<char*>(p);
    while (n) {
        ssize_t k = ::read(fd, b, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        b += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

bool write_full(int fd, const void* p, size_t n) {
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

}  // namespace

static void find_self() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) g_self.assign(buf, static_cast<size_t>(n));
}

void zygote_start() {
    find_self();
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) return;
    int size = 256 << 10;
    setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
    pid_t pid = fork();
    if (pid == 0) {
        // The request socket; and what the session's processes share, but for what tells that one is alive.
        dup2(sv[1], 3);
        ::close(win32k::kLivenessFd);
        close_from(4, win32k::kSessionFd, win32k::kSessionFdEnd);
        int null = ::open("/dev/null", O_RDWR | O_CLOEXEC);  // the terminal, or a pipe, may end before the session does
        for (int k = 0; k < 3; ++k) dup2(null, k);
        ::close(null);
        zygote_main(3);
    }
    ::close(sv[1]);
    if (pid > 0) dup2(sv[0], win32k::kZygoteFd);
    ::close(sv[0]);
}

void spawn_init(const std::vector<std::string>& kernel_args) {
    find_self();
    g_child_args = {"pocketnt"};
    g_child_args.insert(g_child_args.end(), kernel_args.begin(), kernel_args.end());
    g_child_args.push_back("--child");
}

bool gpu_available() {
    static const bool yes = !gpu_program().empty() || std::getenv("POCKETNT_GPU_HOST");  // on the Mac around this Linux
    return yes;
}

bool gpu_tried() { return std::getenv("POCKETNT_GPU_HOST") || gpu_program().ends_with("/libpntgpu.so"); }

static int request(decltype(Request::what) what, const std::vector<int>& fds) {
    if (fds.size() + 3 > kMaxFds) return -1;
    Request r;
    r.what = what;
    r.alive = fcntl(win32k::kLivenessFd, F_GETFD) >= 0;
    r.sid = getsid(0);
    std::string data(reinterpret_cast<char*>(&r), sizeof r);
    for (auto& a : g_child_args) data.append(a.c_str(), a.size() + 1);
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) return -1;
    std::vector<int> all{sv[1], win32k::kZygoteFd};
    if (r.alive) all.push_back(win32k::kLivenessFd);
    all.insert(all.end(), fds.begin(), fds.end());
    const bool sent = send_fds(win32k::kZygoteFd, data.data(), data.size(), all);
    ::close(sv[1]);
    int32_t pid = -1;
    ssize_t n = 0;
    if (sent) {
        do n = recv(sv[0], &pid, sizeof(pid), 0);
        while (n < 0 && errno == EINTR);
    }
    ::close(sv[0]);
    return n == sizeof(pid) ? pid : -1;
}
int spawn_child(const std::vector<int>& fds) { return request(Request::Child, fds); }
int spawn_gpu(const std::vector<int>& fds) { return request(Request::Gpu, fds); }
int spawn_gpu_info(const std::vector<int>& fds) { return request(Request::GpuInfo, fds); }
bool vulkan_available() { return !vulkan_program().empty(); }
bool vulkan_offered() {
    const char* v = std::getenv("POCKETNT_VULKAN");
    return !(v && *v == '0') && vulkan_available();
}
int spawn_vulkan(const std::vector<int>& fds) { return request(Request::Vulkan, fds); }

// ---- in a child ----

bool child_read_spec(BootSpec& s) {
    g_ctl = kChildCtlFd;
    u32 len = 0;
    if (!read_full(g_ctl, &len, sizeof(len)) || len > (64u << 20)) return false;
    std::string data(len, '\0');
    if (!read_full(g_ctl, data.data(), len)) return false;
    fcntl(g_ctl, F_SETFD, FD_CLOEXEC);
    return decode_spec(data, s);
}

bool is_child() { return g_ctl >= 0; }

void child_report_ready(u64 peb, u64 params, u64 tid) {
    if (g_ctl < 0) return;
    ReadyMsg m;
    m.peb = peb;
    m.params = params;
    m.tid = tid;
    write_full(g_ctl, &m, sizeof(m));
}

void child_wait_resume() {
    if (g_ctl < 0) return;
    char b;
    if (!read_full(g_ctl, &b, 1)) _exit(0xFF);  // the parent went away before starting us
}

void child_report_exit(u32 status) {
    if (g_ctl < 0) return;
    ExitMsg m;
    m.status = status;
    if (console_enabled()) {
        ConsoleState cs = console_state();
        m.cursor_x = cs.cx;
        m.cursor_y = cs.cy;
    }
    write_full(g_ctl, &m, sizeof(m));
}

}  // namespace pn
