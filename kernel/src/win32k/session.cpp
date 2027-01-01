#include "../syscall.hpp"
#include "session.hpp"

#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../../../driver/common/camera.hpp"
#include "../../../driver/common/sound.hpp"
#include "../counter.hpp"
#include "../log.hpp"
#include "../oldlinux.hpp"
#include "../spawn.hpp"
#include "../vm.hpp"
#include "host.hpp"

namespace pn::win32k {

u64 g_session_base = 0xC0000000;

namespace {

constexpr u64 kMagic = 0x3130534553544E50ull;
constexpr u32 kBlockMagic = 0x4B4C42;
constexpr u32 kBlockPunched = 0x4B4C43;
constexpr int kBins = 176;
constexpr u64 kMadviseMin = 256 << 10;  // giving back and getting again takes some 70 us even for small ones

struct Root {
    u64 magic;
    ShmLock user;
    u32 service;  // what the holder of the user lock is doing, for the log
    ShmLock heap;
    u64 id;
    u64 bump;
    Counter counter;
    u64 bins[kBins];  // free blocks by size class, linked through their first word
    u64 slots[SLOT_COUNT];
};

struct Block {  // in front of every allocation
    u32 magic;
    u32 bin;
    u64 size;
};
static_assert(sizeof(Block) == 16);

// Interior page range [a, e) strictly after the Block header + freelist link and within the block.
void punch_range(u64 b, u64 total, u64& a, u64& e) {
    a = align_up(b + sizeof(Block) + 8, kPage);
    e = align_down(b + total, kPage);
}

Root* root() { return reinterpret_cast<Root*>(g_session_base); }

long futex(std::atomic<u32>* w, int op, u32 val, const timespec* ts = nullptr) {
    return syscall(SYS_futex, reinterpret_cast<u32*>(w), op, val, ts, nullptr, 0);
}

// libc caches it, and corrects it in the child of a fork. A cache of our own did not: the session
// host, forked after the first use of the lock, went by the id of the thread that forked it, and
// the two were in each other's critical sections.
u32 self_tid() { return static_cast<u32>(gettid()); }

// A process that has ended keeps its id until its parent asks for its status: kill() finds it still.
bool thread_dead(u32 tid) {
    if (kill(static_cast<pid_t>(tid), 0) != 0) return errno == ESRCH;
    char path[40], line[256];
    std::snprintf(path, sizeof path, "/proc/%u/stat", tid);
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT;
    ssize_t n = ::read(fd, line, sizeof line - 1);
    ::close(fd);
    if (n <= 0) return n < 0 && errno == ESRCH;
    line[n] = 0;
    const char* state = std::strrchr(line, ')');
    return state && state[1] && (state[2] == 'Z' || state[2] == 'X');
}

// Size classes: 16-byte steps to 1 KB, then four steps per doubling.
int bin_of(u64 size, u64& rounded) {
    if (size <= 1024) {
        rounded = align_up(size ? size : 1, 16);
        return static_cast<int>(rounded / 16 - 1);
    }
    int lg = 63 - __builtin_clzll(size - 1);  // 2^lg < size <= 2^(lg+1)
    u64 step = 1ull << (lg - 2);
    u64 q = (size - 1 - (1ull << lg)) / step;  // 0..3
    rounded = (1ull << lg) + (q + 1) * step;
    return 64 + (lg - 10) * 4 + static_cast<int>(q);
}

}  // namespace

// ---- lock ---------------------------------------------------------------------------------

// The thread that ends this process, once nobody else here may hold a lock of the session: one that is
// held when its thread vanishes leaves what it guards half changed.
static std::atomic<u32> g_last_thread{0};

static bool too_late(u32 me) {
    u32 last = g_last_thread.load();
    return last && last != me;
}

// The thread that takes away what this process has in the session: its windows, its threads' message queues. The others
// may still be in a system call that waits for messages. They must not go on with a queue that is not there any more.
static std::atomic<u32> g_leaving{0};

void leaving() { g_leaving = self_tid(); }

[[noreturn]] static void park() {
    for (;;) ::pause();
}

constexpr u32 kWaiters = 0x80000000;

static const char* name_of(const ShmLock& l) {
    return &l == &root()->user ? "the user lock" : &l == &root()->heap ? "the memory's lock" : "a lock of the kernel's or the registry's";
}

// Waits until the lock is this thread's.
static void take(ShmLock& l, u32 me) {
    u32 w = 0, waited = 0, holder = 0;
    if (l.word.compare_exchange_strong(w, me, std::memory_order_acquire)) return;
    for (;;) {
        w = l.word.load(std::memory_order_relaxed);
        if (!w) {  // others may wait too, so whoever has waited says so
            if (l.word.compare_exchange_strong(w, me | kWaiters, std::memory_order_acquire)) return;
            continue;
        }
        if (!(w & kWaiters)) {
            if (!l.word.compare_exchange_strong(w, w | kWaiters, std::memory_order_relaxed)) continue;
            w |= kWaiters;
        }
        timespec ts{0, 200 * 1000000};
        if (futex(&l.word, FUTEX_WAIT, w, &ts) == 0 || errno != ETIMEDOUT) continue;
        // A holder that was killed never lets go. What it was changing may be half
        // done; that is still better than a desktop that never moves again.
        const u32 o = w & ~kWaiters;
        const bool user = &l == &root()->user;
        if (thread_dead(o)) {
            if (!l.word.compare_exchange_strong(w, me | kWaiters, std::memory_order_acquire)) continue;
            logf("[session] took %s from dead thread %u (depth %u)", name_of(l), o, l.depth);
            return;
        }
        // Only time without any change of hands counts: under load others get the lock first.
        if (o != holder) holder = o, waited = 0;
        if (++waited == 10) {
            logf("[session] thread %u has waited 2 s for %s, which %u holds (depth %u)%s%s", me, name_of(l),
                 o, l.depth, user ? " in " : "", user ? syscall_name(root()->service) : "");
            syscall(SYS_tkill, o, SIGUSR2);  // it logs where it is (trap.cpp)
        }
    }
}

// How many of the session's locks this thread has, and how many threads of this process have one or wait for it. A thread
// that has any goes on until it has given them back, also when the process ends: the whole session waits for them.
static thread_local u32 t_locks = 0;
static std::atomic<u32> g_lockers{0};

bool ShmLock::mine() const { return t_locks != 0 && (word.load(std::memory_order_relaxed) & ~kWaiters) == self_tid(); }

void ShmLock::lock() {
    if (mine()) {
        ++depth;
        return;
    }
    const u32 me = self_tid();
    if (!t_locks++) {
        g_lockers++;
        if (too_late(me)) {
            g_lockers--;
            park();
        }
    }
    take(*this, me);
    depth = 1;
}

void ShmLock::unlock() {
    if (--depth) return;
    if (word.exchange(0, std::memory_order_release) & kWaiters) futex(&word, FUTEX_WAKE, 1);
    if (!--t_locks) g_lockers--;
}

void user_lock() {
    ShmLock& l = root()->user;
    l.lock();
    if (const u32 last = g_leaving.load(); l.depth == 1 && t_locks == 1 && last && last != self_tid()) {
        l.unlock();
        park();
    }
}

void user_lock_for(u32 service) {
    user_lock();
    root()->service = service;
}

void user_unlock() { root()->user.unlock(); }

bool user_lock_held() { return root()->user.mine(); }

u32 user_unlock_all() {
    ShmLock& l = root()->user;
    if (!l.mine()) return 0;
    const u32 d = l.depth;
    l.depth = 1;
    l.unlock();
    return d;
}

void user_relock(u32 depth) {
    if (!depth) return;
    user_lock();
    root()->user.depth = depth;
}

void last_thread() {
    if (!root()) return;
    g_last_thread = self_tid();
    for (int i = 0; i < 5000 && g_lockers > (t_locks ? 1u : 0u); ++i) usleep(1000);
    if (g_lockers > (t_locks ? 1u : 0u)) logf("[session] ends while %u threads have locks", g_lockers.load());
}

u64 session_id() { return root()->id; }

struct HeapGuard {
    HeapGuard() { root()->heap.lock(); }
    ~HeapGuard() { root()->heap.unlock(); }
};

void kill_process(int host_pid) {
    HeapGuard g;
    ::kill(host_pid, SIGKILL);
    usleep(300);  // a thread that runs on another processor stops a moment later
}

void ShmEvent::notify_all() {
    seq.fetch_add(1, std::memory_order_release);
    futex(&seq, FUTEX_WAKE, 0x7FFFFFFF);
}

void ShmEvent::wait(u32 seen, u64 ms) {
    timespec ts{static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000) * 1000000};
    futex(&seq, FUTEX_WAIT, seen, &ts);
}

// ---- memory -------------------------------------------------------------------------------

u64 shm_alloc(u64 size) {
    HeapGuard g;
    Root* r = root();
    u64 total;
    int bin = bin_of(std::max<u64>(size, 8) + sizeof(Block), total);  // room for the link of a free block, whatever is asked
    if (bin >= kBins) fatal("session: a block of %llu bytes", (unsigned long long)size);
    u64 b = r->bins[bin];
    const bool reused = b != 0;
    if (reused) {
        r->bins[bin] = *reinterpret_cast<u64*>(b + sizeof(Block));
    } else {
        if (r->bump + total > g_session_base + kSessionSize) fatal("session: out of shared memory");
        b = r->bump;
        r->bump += total;
    }
    auto* h = reinterpret_cast<Block*>(b);
    const bool punched = reused && h->magic == kBlockPunched;
    h->magic = kBlockMagic;
    h->bin = static_cast<u32>(bin);
    h->size = total;
    u64 p = b + sizeof(Block);
    if (reused) {
        if (punched) {
            // Interior pages were punched with MADV_REMOVE on free and read back as zero;
            // only clear the unpunched head and tail so untouched pages stay unallocated.
            u64 a, e;
            punch_range(b, total, a, e);
            if (e > a) {
                u64 end = p + size;
                u64 head_end = end < a ? end : a;
                if (head_end > p) std::memset(reinterpret_cast<void*>(p), 0, head_end - p);
                if (end > e) {
                    u64 tail_start = p > e ? p : e;
                    std::memset(reinterpret_cast<void*>(tail_start), 0, end - tail_start);
                }
            } else {
                std::memset(reinterpret_cast<void*>(p), 0, size);
            }
        } else {
            std::memset(reinterpret_cast<void*>(p), 0, size);
        }
    }
    // Fresh bump-allocated blocks come from untouched memfd pages, which Linux already zeroes.
    return p;
}

void shm_free(u64 p) {
    if (!in_session(p) || (p & 15)) return;
    HeapGuard g;
    u64 b = p - sizeof(Block);
    auto* h = reinterpret_cast<Block*>(b);
    if (h->magic != kBlockMagic) return;
    bool punched = false;
    // Give interior pages back for large blocks; the header page and freelist link stay.
    if (h->size >= kMadviseMin) {
        u64 a, e;
        punch_range(b, h->size, a, e);
        if (e > a && madvise(reinterpret_cast<void*>(a), e - a, MADV_REMOVE) == 0) punched = true;
    }
    h->magic = punched ? kBlockPunched : 0;
    Root* r = root();
    *reinterpret_cast<u64*>(p) = r->bins[h->bin];
    r->bins[h->bin] = b;
}

bool shm_untouched(const void* at, u64 size) {
    if (!in_session(reinterpret_cast<u64>(at))) return false;
    const u64 p = reinterpret_cast<u64>(at) - g_session_base, end = p + size;
    // The whole pages. (mincore would miss those that are swapped out.)
    const u64 a = std::min(end, align_up(p, kPage)), e = std::max(a, align_down(end, kPage));
    const i64 data = lseek(kSessionFd, static_cast<off_t>(a), SEEK_DATA);
    if (data < 0 ? errno != ENXIO : static_cast<u64>(data) < e) return false;  // ENXIO: none from there to the end of the file
    // The pages at both ends are shared, with the block's head for one: there it counts what they hold.
    const auto zeros = [](u64 from, u64 to) {
        u32 px[kPage / 4];
        const auto n = static_cast<ssize_t>(to - from);
        return pread(kSessionFd, px, to - from, static_cast<off_t>(from)) == n && std::all_of(px, px + n / 4, [](u32 c) { return !c; });
    };
    return zeros(p, a) && zeros(e, end);
}

u64& session_slot(int i) { return root()->slots[i]; }

bool session_has(Slot i) { return root()->slots[i] != 0; }

bool process_alive(u32 pid) {
    pid_t p = static_cast<pid_t>(pid / 8);
    if (kill(p, 0) != 0) return errno != ESRCH;
    char path[48], buf[256];
    snprintf(path, sizeof path, "/proc/%d/stat", p);
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return true;
    ssize_t n = ::read(fd, buf, sizeof buf - 1);
    ::close(fd);
    if (n <= 0) return true;
    buf[n] = 0;
    const char* e = strrchr(buf, ')');
    return !e || (e[2] != 'Z' && e[2] != 'X');  // a zombie is gone
}

u64 now_ms() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<u64>(ts.tv_sec) * 1000 + static_cast<u64>(ts.tv_nsec) / 1000000;
}

// ---- start --------------------------------------------------------------------------------

// Splits off the first program. This process only waits, so that it ends with the session: a program
// may end before others that it had started for it, and whoever started us takes our end for theirs.
static void launch(pid_t host, int liveness_write) {
    pid_t me = getpid(), program = fork();
    if (program < 0) fatal("fork: %s", strerror(errno));
    if (program == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != me) _exit(1);
        return;
    }
    ::close(liveness_write);
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    int status = 0;
    while (waitpid(program, &status, 0) < 0 && errno == EINTR) {}
    while (waitpid(host, nullptr, 0) < 0 && errno == EINTR) {}
    _exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
}

// The last one is for a phone that has no room below 4 GB. What was tried of 32-bit programs runs with it, too.
constexpr u64 kPlaces[] = {0xC0000000, 0xD0000000, 0xB0000000, 0xA0000000, 0x90000000, 0x80000000, 0x1E00000000};

static bool try_map_session() {
    return map_at(g_session_base, kSessionSize, PROT_READ | PROT_WRITE, MAP_SHARED, kSessionFd) != MAP_FAILED;
}

// What is in the way, or nobody can tell from a log.
static void say_whats_there() {
    FILE* f = fopen("/proc/self/maps", "re");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        unsigned long long from = 0, to = 0;
        if (sscanf(line, "%llx-%llx", &from, &to) != 2 || from >= g_session_base + kSessionSize || to <= g_session_base) continue;
        line[strcspn(line, "\n")] = 0;
        fprintf(stderr, "in the session's place: %s\n", line);
    }
    fclose(f);
}

// The first process of a session: takes a place that is free.
static void place_session() {
    const char* wanted = getenv("POCKETNT_SESSION_AT");  // for tests
    const u64 first = wanted ? strtoull(wanted, nullptr, 16) : 0;
    int why = 0;
    for (u64 at : kPlaces) {
        if (first && at != first) continue;
        g_session_base = at;
        if (try_map_session()) return;
        why = errno;
        fprintf(stderr, "no session at %llx: %s\n", static_cast<unsigned long long>(at), strerror(why));
        say_whats_there();
    }
    fatal("cannot map the session: %s", strerror(why));
}

static void join_session(const char* at) {
    g_session_base = strtoull(at, nullptr, 16);
    if (try_map_session()) return;
    const int why = errno;
    say_whats_there();
    fatal("cannot map the session at %s: %s", at, strerror(why));
}

static void keep_as(int fd, int want) {
    if (fd == want) return;
    if (dup2(fd, want) != want) fatal("session descriptor: %s", strerror(errno));  // not close-on-exec
    ::close(fd);
}

void session_init(int w, int h, const std::string& socket, const std::vector<std::string>& kernel_args) {
    const char* joined = getenv("POCKETNT_SESSION");
    if (joined && fcntl(kSessionFd, F_GETFD) >= 0) {
        join_session(joined);
        if (root()->magic == kMagic) return check_counter(root()->counter, false);
        fatal("the session's memory is not ours");
    }
    int fd = static_cast<int>(syscall(SYS_memfd_create, "pocketnt-session", 0));
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(kSessionSize)) != 0) fatal("memfd: %s", strerror(errno));
    keep_as(fd, kSessionFd);
    fd = frame_memory();
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(kFrameSize)) != 0) fatal("memfd: %s", strerror(errno));
    keep_as(fd, kFrameFd);
    fd = static_cast<int>(syscall(SYS_memfd_create, "pocketnt-sound", 0));
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(sound::kSize)) != 0) fatal("memfd: %s", strerror(errno));
    keep_as(fd, kSoundFd);
    fd = static_cast<int>(syscall(SYS_memfd_create, "pocketnt-camera", 0));
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(camera::kSize)) != 0) fatal("memfd: %s", strerror(errno));
    keep_as(fd, kCameraFd);
    fd = static_cast<int>(syscall(SYS_memfd_create, "pocketnt-time", 0));
    if (fd < 0 || ftruncate(fd, kPage) != 0) fatal("memfd: %s", strerror(errno));
    keep_as(fd, kTimeFd);
    float whole = 1;
    for (int i = 0; i < 2; ++i) pwrite(kSoundFd, &whole, sizeof whole, offsetof(sound::Shared, level) + i * sizeof(sound::Shared::Level) + offsetof(sound::Shared::Level, gain));
    place_session();
    Root* r = root();
    r->bump = align_up(g_session_base + sizeof(Root), kPage);
    getentropy(&r->id, sizeof r->id);
    check_counter(r->counter, true);
    r->magic = kMagic;
    char at[24];
    snprintf(at, sizeof at, "%llx", static_cast<unsigned long long>(g_session_base));
    setenv("POCKETNT_SESSION", at, 1);
    display_init(w, h);
    // The Android UI must stay responsive while the whole Windows process
    // group sleeps. Do this before the zygote or any of its helpers fork.
    if (!socket.empty() && std::getenv("POCKETNT_PRIVATE_GROUP")) setpgid(0, 0);
    zygote_start();

    // The write end stays open in every process of the session; the host reads end of file
    // when the last is gone.
    int pfd[2];
    if (pipe(pfd) != 0) fatal("pipe: %s", strerror(errno));
    pid_t pid = -1;
    if (socket.empty()) {
        pid = fork();
        if (pid < 0) fatal("fork: %s", strerror(errno));
        if (pid > 0) {
            ::close(pfd[0]);
            launch(pid, pfd[1]);
            keep_as(pfd[1], kLivenessFd);
            return;
        }
        setsid();
        if (!std::getenv("POCKETNT_HOST_LOG")) {
            int null = ::open("/dev/null", O_RDWR);
            for (int k = 0; k < 3; ++k) dup2(null, k);
        }
        ::close(pfd[1]);
        host_main(pfd[0], -1, w, h, "", kernel_args);
    }
    // Serving: this process is the host, and programs are started from it.
    host_main(pfd[0], pfd[1], w, h, socket, kernel_args);
}

void session_register() {
    u64 base = g_session_base;
    munmap(reinterpret_cast<void*>(g_session_base), kSessionSize);
    NTSTATUS s = AddressSpace::get().map_view(base, kSessionSize, MEM_MAPPED, PAGE_READWRITE, kSessionFd, 0, true, nullptr);
    if (!nt_success(s)) fatal("cannot map the session into the address space (0x%x)", s);
}

}  // namespace pn::win32k
