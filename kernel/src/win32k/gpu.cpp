// Between the GPU driver in a Windows process (driver/umd) and the process that has Vulkan
// (driver/gpu): starts that one, maps the memory they share, and lets them wait for each other.
#include "gpu.hpp"

#include <fcntl.h>
#include <linux/futex.h>
#include <linux/memfd.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#include <linux/vm_sockets.h>  // needs sys/socket.h

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <vector>

#include "../boot.hpp"
#include "../log.hpp"
#include "../spawn.hpp"
#include "../vm.hpp"
#include "dxgk.hpp"
#include "host.hpp"
#include "window.hpp"

namespace pn::win32k {

using namespace ::gpu;

namespace {

std::mutex g_mu;
int g_sock = -1;
Header* g_header = nullptr;
u64 g_ring_at = 0;

// Where the Vulkan process is outside of the machine that this Linux is in: the folder whose files are memory of both.
const char* remote() {
    static const char* const folder = std::getenv("POCKETNT_GPU_HOST");
    return folder;
}

bool tell(int fd, u32 what, u32 kind, u64 size, const char* file) {
    Remote r{what, kind, size, {}};
    std::snprintf(r.file, sizeof r.file, "%s", file);
    return send(fd, &r, sizeof r, MSG_NOSIGNAL) == sizeof r;  // so few bytes go at once or not at all
}

int remote_socket() {
    sockaddr_vm a{};
    a.svm_family = AF_VSOCK, a.svm_cid = 2, a.svm_port = 7002;  // PNT_GPU_PORT of macos/protocol.h
    const int fd = socket(AF_VSOCK, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd >= 0 && ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0) return fd;
    logf("[gpu] nobody outside: %s", strerror(errno));
    if (fd >= 0) ::close(fd);
    return -1;
}

int remote_file(u64 size, char (&name)[48]) {
    static std::atomic<u32> count;
    std::snprintf(name, sizeof name, "gpu.%d.%u", getpid(), count++);
    char path[256];
    std::snprintf(path, sizeof path, "%s/%s", remote(), name);
    int fd = ::open(path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    // The machine maps such files 2 MB at a time.
    if (fd >= 0 && ftruncate(fd, static_cast<off_t>((size + 0x1FFFFF) & ~u64(0x1FFFFF))) != 0) ::close(fd), fd = -1;
    return fd;
}

// The same as below without a futex, which reaches nobody outside: one of those who wait listens to the stream.
bool remote_wait(volatile u32* word, u32 seen, u32 ms) {
    static std::mutex listening;
    for (int i = 0; i < 1000; ++i) {
        if (*word != seen) return true;
#ifdef __aarch64__
        asm volatile("yield");
#endif
    }
    auto now = [] {
        timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        return t.tv_sec * 1000 + t.tv_nsec / 1000000;
    };
    const i64 until = now() + ms;
    while (*word == seen) {
        const i64 left = until - now();
        if (left <= 0) return false;
        if (listening.try_lock()) {
            pollfd p{g_sock, POLLIN, 0};
            char all[256];
            const bool ended = *word == seen && poll(&p, 1, static_cast<int>(left)) > 0 && recv(g_sock, all, sizeof all, MSG_DONTWAIT) == 0;
            if (ended) g_header->lost = 1;
            listening.unlock();
            syscall(SYS_futex, word, FUTEX_WAKE, INT32_MAX, nullptr, nullptr, 0);
            if (ended) return true;
        } else {
            timespec soon{0, 500000};
            syscall(SYS_futex, word, FUTEX_WAIT, seen, &soon, nullptr, 0);
        }
    }
    return true;
}

// Waits while *word is `seen`, for some milliseconds. False when the time is up.
bool wait_word(volatile u32* word, u32 seen, u32 ms) {
    if (remote()) return remote_wait(word, seen, ms);
    timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += ms / 1000;
    until.tv_nsec += long(ms % 1000) * 1000000;
    if (until.tv_nsec >= 1000000000) until.tv_nsec -= 1000000000, ++until.tv_sec;
    while (*word == seen) {
        long r = syscall(SYS_futex, word, FUTEX_WAIT_BITSET, seen, &until, nullptr, FUTEX_BITSET_MATCH_ANY);
        if (r < 0 && errno == ETIMEDOUT) return *word != seen;
    }
    return true;
}

NTSTATUS connect(Escape& e) {
    std::lock_guard lk(g_mu);
    if (!g_header) {
        char name[48];
        int mem = remote() ? remote_file(kHeader + kRingSize, name) : static_cast<int>(syscall(SYS_memfd_create, "pntgpu", MFD_CLOEXEC));
        if (mem < 0 || (!remote() && ftruncate(mem, kHeader + kRingSize) != 0)) return st::NO_MEMORY;
        u64 base = 0;
        NTSTATUS s = AddressSpace::get().map_view(base, kHeader + kRingSize, MEM_MAPPED, PAGE_READWRITE, mem, 0, true, nullptr);
        if (!nt_success(s)) return s;
        if (remote()) {
            ::close(mem);
            const int fd = remote_socket();
            if (fd < 0) return st::UNSUCCESSFUL;
            if (!tell(fd, Remote::Ring, 0, 0, name)) {
                ::close(fd);
                return st::UNSUCCESSFUL;
            }
            g_sock = fd;
        } else {
            int sv[2];
            if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) return st::INSUFFICIENT_RESOURCES;
            int pid = spawn_gpu({sv[1], mem, log_fd()});
            ::close(sv[1]);
            ::close(mem);
            if (pid < 0) {
                ::close(sv[0]);
                return st::UNSUCCESSFUL;
            }
            PN_INFO("[gpu] started, process %d", pid);
            g_sock = sv[0];
        }
        g_ring_at = base;
        g_header = reinterpret_cast<Header*>(base);
        gpu_stats_add_memory(current_pid(), 0, kHeader + kRingSize, kHeader + kRingSize);
    }
    if (!wait_word(&g_header->ready, 0, 5000) || g_header->lost) {
        logf(g_header->lost ? "[gpu] the Vulkan process has ended: see above" : "[gpu] the Vulkan process does not answer");
        return st::UNSUCCESSFUL;
    }
    e.b = 1;  // Escape::Wait wakes a sleeping GPU process
    e.p = g_ring_at;
    return st::SUCCESS;
}

NTSTATUS add_arena(Escape& e) {
    std::lock_guard lk(g_mu);
    ArenaRequest q{e.a, 0, e.p};
    u32 number = 0;
    std::vector<int> fds;
    if (remote()) {
        char name[48];
        const int fd = remote_file(q.size, name);
        if (fd < 0) return st::NO_MEMORY;
        const u32 seen = g_header->answers;
        if (tell(g_sock, Remote::Arena, q.kind, q.size, name) && remote_wait(&g_header->answers, seen, 5000) && !g_header->lost) number = g_header->answer;
        if (!number) return ::close(fd), st::NO_MEMORY;
        fds.push_back(fd);
    } else {
        if (g_sock < 0 || send(g_sock, &q, sizeof q, MSG_NOSIGNAL) != sizeof q) return st::UNSUCCESSFUL;
        if (recv_fds(g_sock, &number, sizeof number, fds) != sizeof number || !number || fds.size() != 1) return st::NO_MEMORY;
    }
    u64 base = 0;
    NTSTATUS s = AddressSpace::get().map_view(base, q.size, MEM_MAPPED, PAGE_READWRITE, fds[0], 0, true, nullptr);
    ::close(fds[0]);
    if (!nt_success(s)) return s;
    PN_INFO("[gpu] arena %u: %llu MB at %llx", number, static_cast<unsigned long long>(q.size >> 20), static_cast<unsigned long long>(base));
    const bool upload = q.kind == Upload;
    gpu_stats_add_memory(current_pid(), upload ? q.size : 0, upload ? 0 : q.size, q.size);
    e.b = number;
    e.p = base;
    return st::SUCCESS;
}

}  // namespace

bool gpu_remote_info(DeviceInfo& info) {
    const int fd = remote() ? remote_socket() : -1;
    if (fd < 0) return false;
    size_t got = 0;
    if (tell(fd, Remote::Info, 0, 0, ""))
        for (pollfd p{fd, POLLIN, 0}; got < sizeof info && poll(&p, 1, 5000) > 0;) {
            const ssize_t n = recv(fd, reinterpret_cast<char*>(&info) + got, sizeof info - got, 0);
            if (n <= 0) break;
            got += static_cast<size_t>(n);
        }
    ::close(fd);
    return got == sizeof info;
}

u32 gpu_submitted() { return g_header ? __atomic_load_n(&g_header->submitted, __ATOMIC_ACQUIRE) : 0; }
bool gpu_done(u32 serial) { return !g_header || g_header->lost || static_cast<i32>(g_header->completed - serial) >= 0; }
bool gpu_lost() { return g_header && g_header->lost; }
void gpu_wait(u32 serial) {
    while (!gpu_done(serial)) {
        Escape e{Escape::kMagic, Escape::Wait, serial, 1000, 0};
        gpu_escape(e);
    }
}

namespace {
u64 g_direct_hwnd = 0, g_direct_failed = 0;  // the window that the images are for; a size that there were none for
u64 g_direct_used = 0;                       // when that window last had a frame for them
u32 g_direct_last = 0;                       // the images themselves, also while they are not to be presented to

struct RawPacket {
    std::vector<u8> data;
    std::vector<int> fds;
    ~RawPacket() {
        for (int fd : fds) ::close(fd);
    }
};

bool recv_raw_packet(int sock, RawPacket& out) {
    out.data.resize(4096);
    alignas(cmsghdr) char ctl[CMSG_SPACE(16 * sizeof(int))] = {};
    iovec io{out.data.data(), out.data.size()};
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    m.msg_control = ctl;
    m.msg_controllen = sizeof ctl;
    ssize_t n;
    do n = ::recvmsg(sock, &m, MSG_CMSG_CLOEXEC);
    while (n < 0 && errno == EINTR);
    if (n <= 0) return false;
    out.data.resize(static_cast<size_t>(n));
    for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        const size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < count; ++i) {
            int fd = -1;
            std::memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(int));
            if (fd >= 0) out.fds.push_back(fd);
        }
    }
    return true;
}

bool send_raw_packet(int sock, const RawPacket& in) {
    iovec io{const_cast<u8*>(in.data.data()), in.data.size()};
    std::vector<char> ctl(in.fds.empty() ? 0 : CMSG_SPACE(in.fds.size() * sizeof(int)), 0);
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    if (!in.fds.empty()) {
        m.msg_control = ctl.data();
        m.msg_controllen = ctl.size();
        cmsghdr* c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(in.fds.size() * sizeof(int));
        std::memcpy(CMSG_DATA(c), in.fds.data(), in.fds.size() * sizeof(int));
    }
    ssize_t n;
    do n = ::sendmsg(sock, &m, MSG_NOSIGNAL);
    while (n < 0 && errno == EINTR);
    return n == static_cast<ssize_t>(in.data.size());
}
}  // namespace

bool gpu_direct_supported() {
    return !remote() && g_header && !g_header->lost && g_header->direct_present != 0 &&
           session_has(SLOT_DISPLAY) && display().direct_clients.load(std::memory_order_acquire) > 0 &&
           display().session_socket[0] != 0;
}

bool gpu_direct_take_frame(u64 memory, u32 bytes, u32 mips, DirectFrame& f) {
    if (!g_header || g_header->lost || !(mips & kDirectTail)) return false;
    auto* t = reinterpret_cast<DirectFrame*>(memory + direct_tail(bytes));
    if (!t->serial) return false;
    f = *t;
    t->serial = 0;
    return f.slot < kDirectSlots;
}

bool gpu_direct_read(const DirectFrame& f) {
    static std::mutex one;
    std::lock_guard lk(one);
    if (!g_header || g_header->lost) return false;
    std::memcpy(const_cast<DirectFrame*>(&g_header->direct_read), &f, sizeof f);
    const u32 want = g_header->direct_want + 1;
    __atomic_store_n(&g_header->direct_want, want, __ATOMIC_SEQ_CST);
    if (g_header->sleeping) {
        g_header->sleeping = 0;
        syscall(SYS_futex, &g_header->sleeping, FUTEX_WAKE, 1, nullptr, nullptr, 0);
    }
    for (int i = 0; i < 10; ++i) {
        const u32 have = __atomic_load_n(&g_header->direct_have, __ATOMIC_ACQUIRE);
        if (have == want) return true;
        if (g_header->lost) return false;
        wait_word(&g_header->direct_have, have, 100);
    }
    return false;
}

bool gpu_direct_turn(u64 hwnd) {
    const auto& f = display().direct_flip;
    return !f.hwnd || f.hwnd == hwnd || now_ms() - f.at > 1000;
}

// Not for the frames of another window of the program, which only has to draw with a copy: one window keeps the images. But the
// driver knows them by their size alone, so that another window of the same size turns them off.
void gpu_direct_disable(u32 width, u32 height, u64 hwnd) {
    if (!g_header) return;
    std::lock_guard lk(g_mu);
    if (hwnd != g_direct_hwnd && (g_header->direct_width != width || g_header->direct_height != height)) return;
    __atomic_store_n(&g_header->direct_swap_id, 0, __ATOMIC_RELEASE);
}

u32 gpu_direct_ensure(u32 width, u32 height, u64 hwnd) {
    if (!gpu_direct_supported() || !width || !height) return 0;
    std::lock_guard lk(g_mu);
    if (g_sock < 0 || !g_header || g_header->lost || g_direct_failed == (u64(width) << 32 | height)) return 0;
    const u32 cur = __atomic_load_n(&g_header->direct_swap_id, __ATOMIC_ACQUIRE);
    const u64 now = now_ms();
    // Two windows that present by turns would have new images made for each frame, 8 MB and more apiece.
    if (g_direct_last && g_direct_hwnd != hwnd && now - g_direct_used < 1000) {
        if (g_header->direct_width == width && g_header->direct_height == height)  // the driver cannot tell them apart
            __atomic_store_n(&g_header->direct_swap_id, 0, __ATOMIC_RELEASE);
        return 0;
    }
    if (g_direct_last && g_direct_hwnd == hwnd && g_header->direct_width == width && g_header->direct_height == height) {
        g_direct_used = now;
        if (cur) return cur;
        // The ones from before, if no others were shown since and no display came that does not have them.
        if (display().direct_next_id.load(std::memory_order_relaxed) == g_direct_last + 1) {
            __atomic_store_n(&g_header->direct_swap_id, g_direct_last, __ATOMIC_RELEASE);
            return g_direct_last;
        }
    }

    u32 want_id = display().direct_next_id.fetch_add(1, std::memory_order_relaxed);
    if (!want_id) want_id = display().direct_next_id.fetch_add(1, std::memory_order_relaxed);
    ArenaRequest q{DirectSwap, want_id, (u64(width) << 32) | height};
    if (::send(g_sock, &q, sizeof q, MSG_NOSIGNAL) != sizeof q) return 0;
    u32 ack_id = 0;
    ssize_t rn;
    do rn = ::recv(g_sock, &ack_id, sizeof ack_id, 0);
    while (rn < 0 && errno == EINTR);
    if (rn != sizeof ack_id || !ack_id) return g_direct_failed = u64(width) << 32 | height, 0;  // not again for each frame

    RawPacket pkts[kDirectSlots];
    for (u32 i = 0; i < kDirectSlots; ++i)
        if (!recv_raw_packet(g_sock, pkts[i])) return 0;

    std::string sock_name = std::string(display().session_socket) + ".in";
    int hs = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (hs < 0) return 0;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::strncpy(a.sun_path + 1, sock_name.c_str(), sizeof a.sun_path - 2);
    const socklen_t alen = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + std::min(sock_name.size(), sizeof a.sun_path - 2));
    if (::connect(hs, reinterpret_cast<sockaddr*>(&a), alen) != 0) {
        ::close(hs);
        return 0;
    }
    DirectSwapWire wire{ack_id, width, height, kDirectSlots, hwnd};
    bool ok = ::send(hs, &wire, sizeof wire, MSG_NOSIGNAL) == sizeof wire;
    for (u32 i = 0; ok && i < kDirectSlots; ++i) ok = send_raw_packet(hs, pkts[i]);
    ::close(hs);
    if (!ok) return 0;

    g_header->direct_width = width;
    g_header->direct_height = height;
    g_direct_hwnd = hwnd, g_direct_used = now, g_direct_last = ack_id;
    __atomic_store_n(&g_header->direct_swap_id, ack_id, __ATOMIC_RELEASE);
    PN_INFO("[gpu] direct AHardwareBuffer swapchain %u: %ux%u for hwnd %llx", ack_id, width, height, (unsigned long long)hwnd);
    return ack_id;
}

NTSTATUS gpu_escape(Escape& e) {
    if (e.op == Escape::Connect) return connect(e);
    if (!g_header) return st::INVALID_PARAMETER;
    switch (e.op) {
    case Escape::AddArena: return add_arena(e);
    case Escape::Known: e.b = dxgk::shared_known(e.a); return st::SUCCESS;
    case Escape::Shown: e.b = frames_shown(e.a); return st::SUCCESS;
    case Escape::Wake:
        if (remote()) return tell(g_sock, Remote::Wake, 0, 0, "") ? st::SUCCESS : st::UNSUCCESSFUL;
        syscall(SYS_futex, &g_header->sleeping, FUTEX_WAKE, 1, nullptr, nullptr, 0);
        return st::SUCCESS;
    case Escape::Wait: {  // for submission a, up to b milliseconds
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        if (g_header->sleeping) {
            g_header->sleeping = 0;
            if (remote()) tell(g_sock, Remote::Wake, 0, 0, "");
            else syscall(SYS_futex, &g_header->sleeping, FUTEX_WAKE, 1, nullptr, nullptr, 0);
        }
        const u64 start_100ns = interrupt_time_100ns();
        __atomic_fetch_add(&g_header->waiting, 1, __ATOMIC_SEQ_CST);
        NTSTATUS s = st::SUCCESS;
        for (;;) {
            u32 seen = g_header->completed;
            if (g_header->lost) s = st::UNSUCCESSFUL;
            if (g_header->lost || static_cast<i32>(seen - e.a) >= 0) break;
            if (!wait_word(&g_header->completed, seen, e.b)) {
                pollfd p{g_sock, 0, 0};
                if (poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR))) {
                    logf("[gpu] the Vulkan process has ended");
                    g_header->lost = 1;
                    continue;
                }
                s = st::TIMEOUT;
                break;
            }
        }
        __atomic_fetch_sub(&g_header->waiting, 1, __ATOMIC_SEQ_CST);
        const u64 end_100ns = interrupt_time_100ns();
        if (end_100ns > start_100ns) gpu_stats_add_time(current_pid(), 0, end_100ns - start_100ns);
        return s;
    }
    }
    return st::INVALID_PARAMETER;
}

}  // namespace pn::win32k
