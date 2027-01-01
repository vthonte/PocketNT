// Between the Vulkan driver in a Windows process (driver/vulkan/guest.cpp) and the program with the host's Vulkan (host.cpp): starts
// that, gives both the same memory, lets one sleep until the other has written there, maps memory of the GPU for the program, and
// draws its windows. What they say to each other the kernel does not look at.
#include "vulkan.hpp"

#include <linux/futex.h>
#include <linux/memfd.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <ctime>
#include <mutex>
#include <vector>

#include "../boot.hpp"
#include "../log.hpp"
#include "../spawn.hpp"
#include "../vm.hpp"
#include "draw.hpp"
#include "gpu.hpp"
#include "internal.hpp"
#include "window.hpp"

namespace pn::win32k {

using namespace ::pntvk;

namespace {

std::mutex g_lock;
int g_socket = -1;
Header* g_header = nullptr;  // stays once it is there: the program's threads read it

Channel& channel(u32 i) { return reinterpret_cast<Channel*>(reinterpret_cast<u8*>(g_header) + kHeaderBytes)[i]; }

// Until *word is not `seen`. False: it still is, after `ms`.
bool wait_word(volatile u32* word, u32 seen, u64 ms) {
    timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += time_t(ms / 1000);
    until.tv_nsec += long(ms % 1000) * 1000000;
    if (until.tv_nsec >= 1000000000) until.tv_nsec -= 1000000000, ++until.tv_sec;
    while (__atomic_load_n(word, __ATOMIC_ACQUIRE) == seen)
        if (syscall(SYS_futex, word, FUTEX_WAIT_BITSET, seen, &until, nullptr, FUTEX_BITSET_MATCH_ANY) < 0 && errno == ETIMEDOUT)
            return __atomic_load_n(word, __ATOMIC_ACQUIRE) != seen;
    return true;
}

bool ended() {
    pollfd p{g_socket, 0, 0};
    return g_socket < 0 || (poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR | POLLNVAL)));
}

NTSTATUS connect(Escape& e) {
    std::lock_guard lk(g_lock);
    if (!g_header) {
        if (!vulkan_available()) return st::NOT_SUPPORTED;
        const int mem = static_cast<int>(syscall(SYS_memfd_create, "pntvk", MFD_CLOEXEC));
        if (mem < 0 || ftruncate(mem, kSharedBytes) != 0) {
            if (mem >= 0) ::close(mem);
            return st::NO_MEMORY;
        }
        u64 base = 0;
        const NTSTATUS s = AddressSpace::get().map_view(base, kSharedBytes, MEM_MAPPED, PAGE_READWRITE, mem, 0, true, nullptr);
        int sv[2];
        if (!nt_success(s) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
            ::close(mem);
            return nt_success(s) ? st::INSUFFICIENT_RESOURCES : s;
        }
        const int pid = spawn_vulkan({sv[1], mem, log_fd()});
        ::close(sv[1]);
        ::close(mem);
        g_header = reinterpret_cast<Header*>(base);
        g_socket = sv[0];
        if (pid < 0) g_header->lost = 1;
        else PN_INFO("[vulkan] started, process %d", pid);
        if (pid >= 0 && (!wait_word(&g_header->ready, 0, 10000) || g_header->version != kProtocolVersion)) {
            logf("[vulkan] the host's program does not answer");
            g_header->lost = 1;
        }
    }
    if (g_header->lost) return st::UNSUCCESSFUL;
    e.p = reinterpret_cast<u64>(g_header);
    return st::SUCCESS;
}

NTSTATUS map(Escape& e) {
    std::lock_guard lk(g_lock);
    const u64 size = e.p;
    if (ended() || !size || size > kMaxMapBytes || (size & 0xFFF)) return st::INVALID_PARAMETER;
    const MapRequest ask{size, e.a, 0};
    u32 id = 0;
    std::vector<int> fds;
    if (send(g_socket, &ask, sizeof ask, MSG_NOSIGNAL) != sizeof ask || recv_fds(g_socket, &id, sizeof id, fds) != sizeof id || !id || fds.size() != 1) {
        for (int fd : fds) ::close(fd);
        return st::NO_MEMORY;
    }
    u64 base = 0;
    const NTSTATUS s = AddressSpace::get().map_view(base, size, MEM_MAPPED, PAGE_READWRITE, fds[0], 0, true, nullptr);
    ::close(fds[0]);
    if (!nt_success(s)) return s;
    e.p = base;
    gpu_stats_add_memory(current_pid(), size, 0, size);
    return st::SUCCESS;
}

NTSTATUS present(const PresentWindow& pw) {
    if (!pw.hwnd || !pw.pixels || !pw.width || !pw.height || pw.pitch < pw.width * 4u) return st::INVALID_PARAMETER;
    UserGuard lock;
    Window* w = window(pw.hwnd);
    if (!w) return st::INVALID_PARAMETER;
    const Rect to{0, 0, w->client().width(), w->client().height()};
    const Rect from{0, 0, static_cast<i32>(pw.width), static_cast<i32>(pw.height)};
    if (to.empty()) return st::SUCCESS;
    auto b = std::make_shared<Bitmap>();
    b->width = from.right;
    b->height = from.bottom;
    b->dib_bits = pw.pixels;
    b->dib_stride = static_cast<i32>(pw.pitch);
    const u64 h = window_dc(w, false);
    if (auto d = dc_get(h)) put_frame(*d, to, *b, from, pw.rgba != 0);
    release_dc(h);
    return st::SUCCESS;
}

}  // namespace

NTSTATUS vulkan_escape(Escape& e) {
    if (e.op == Escape::Connect) return connect(e);
    if (!g_header) return st::INVALID_PARAMETER;
    switch (e.op) {
    case Escape::Map: return map(e);
    case Escape::Present: return e.p ? present(*gp<PresentWindow>(e.p)) : st::INVALID_PARAMETER;
    case Escape::Wake:
        if (e.a >= kChannels) return st::INVALID_PARAMETER;
        syscall(SYS_futex, &channel(e.a).asked, FUTEX_WAKE, 1, nullptr, nullptr, 0);
        return st::SUCCESS;
    case Escape::Wait:
        if (e.a >= kChannels) return st::INVALID_PARAMETER;
        if (wait_word(&channel(e.a).answered, e.b, std::min<u64>(e.p, 10000))) return st::SUCCESS;
        if (std::lock_guard lk(g_lock); !ended()) return st::TIMEOUT;
        if (!__atomic_exchange_n(&g_header->lost, 1u, __ATOMIC_ACQ_REL)) logf("[vulkan] the host's program has ended");
        return st::UNSUCCESSFUL;
    default: return st::INVALID_PARAMETER;
    }
}

}  // namespace pn::win32k
