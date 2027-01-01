#include <algorithm>
#include <atomic>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cstdio>
#include <string>
#include <semaphore.h>
#include <vector>
#include <unordered_map>

#include "crash.hpp"
#include "boot.hpp"
#include "cpu.hpp"
#include "console.hpp"
#include "image.hpp"
#include "spawn.hpp"
#include "nt/power.hpp"
#include "ke.hpp"
#include "log.hpp"
#include "oldlinux.hpp"
#include "syscall.hpp"
#include "vm.hpp"
#include "win32k/session.hpp"

// there are some troubles to include linux/signal.h
// for only one this define
#ifdef __linux__
#ifndef SS_AUTODISARM
#define SS_AUTODISARM (1U << 31)
#endif
#endif

namespace pn {

constinit thread_local Thread* t_self = nullptr;
NtdllEntry g_ntdll;

static std::shared_ptr<Process> g_process = std::make_shared<Process>();
Process& process() { return *g_process; }
std::shared_ptr<Process> process_ref() { return g_process; }

static std::vector<std::pair<u64, u64>> g_host_text;  // executable host ranges

bool host_pc(u64 pc) {
    for (auto& [a, b] : g_host_text)
        if (pc >= a && pc < b) return true;
    return false;
}

std::atomic<u32> g_faults[3];  // for POCKETNT_COUNT: unaligned accesses that had to be done here, and other faults

void about_to_write(u64 addr, u64 len) {
    auto pages = AddressSpace::get().open_clean(addr, len);
    if (t_self) t_self->wrote_code.insert(t_self->wrote_code.end(), pages.begin(), pages.end());
}

StackGrowth grow_stack(u64 addr) {
    if (!t_self || !t_self->teb) return StackGrowth::None;
    auto& as = AddressSpace::get();
    const u64 page = align_down(addr, kPage);
    for (int wow = 0; wow <= int(g_wow); ++wow) {  // a 32-bit thread has two stacks
        const u64 teb = t_self->teb + (wow ? 0x2000 : 0);
        auto get = [&](u32 at, u32 at32) { return wow ? u64(*gp<u32>(teb + at32)) : *gp<u64>(teb + at); };
        const u64 base = get(0x08, 0x04), limit = get(0x10, 0x08);
        const u64 guaranteed = wow ? *gp<u32>(teb + 0xF78) : *gp<u32>(teb + 0x1748);  // SetThreadStackGuarantee
        MemInfo m;
        if (page >= base || limit > base || !as.query(page, m)) continue;
        const u64 lowest = m.AllocationBase;  // the TEB's DeallocationStack is 0 in a fiber
        const u64 guard = std::max<u64>(3 * kPage, align_up(guaranteed, kPage) + kPage), floor = lowest + kPage;
        // Above the limit it is a page that the program protected itself, and the stack grows from there again (_resetstkoflw, Java).
        if (!as.query(limit, m) || m.AllocationBase != lowest || !as.clear_guard(page)) continue;
        auto commit = [&](u64 from, u64 to, u32 prot) {
            u64 size = to - from;
            return from >= to || nt_success(as.allocate(from, size, MEM_COMMIT, prot));
        };
        auto set_limit = [&](u64 v) { wow ? void(*gp<u32>(teb + 0x08) = u32(v)) : void(*gp<u64>(teb + 0x10) = v); };
        if (!commit(page + kPage, limit, PAGE_READWRITE)) return StackGrowth::None;  // guard pages that it jumped over
        if (page < floor + guard) {  // the rest is for the program to handle that
            commit(floor, page, PAGE_READWRITE);
            set_limit(std::min(floor, page));
            return StackGrowth::Overflow;
        }
        if (!commit(page - guard, page, PAGE_READWRITE | PAGE_GUARD)) return StackGrowth::None;
        set_limit(page);
        return StackGrowth::Done;
    }
    return StackGrowth::None;
}

// A program may hand a service an address where it has no memory. Windows answers with STATUS_ACCESS_VIOLATION, and the
// program goes on. The services here read and write such addresses directly, with locks held and objects half made, so
// they cannot be left in the middle: the access is passed over instead, as if there were zeros, the service comes to its
// end, and dispatch_syscall gives the answer.
static bool pass_over(ucontext_t* uc, u64 addr) {
    Thread* th = t_self;
    if (!th || !th->in_call.load() || th->bad_pointer >= 100000) return false;  // a service that does not end by itself
    const u64 pc = uc_pc(uc);
    if (!cpu_pass_over(uc)) return false;
    if (!th->bad_pointer++)
        PN_INFO("[syscall] no memory at %llx, which a service was given (pc=%llx)", (unsigned long long)addr, (unsigned long long)pc);
    return true;
}

extern "C" char __executable_start;

// Where this thread is in the kernel's own code, as offsets for llvm-symbolizer.
// Runs in a signal handler, on a thread that may hold any lock: it takes none and allocates nothing.
static void own_stack(ucontext_t* uc, char (&out)[26 * 18]) {
    int n = 0;
    auto add = [&](u64 a) {
        a = (a & 0xFFFFFFFFFFull) - (reinterpret_cast<u64>(&__executable_start) & 0xFFFFFFFFFFull);
        n += std::snprintf(out + n, sizeof out - n, " %llx", static_cast<unsigned long long>(a));
    };
    add(uc_pc(uc));
#ifdef __aarch64__
    add(uc->uc_mcontext.regs[30]);
#endif
    u64 fp = uc_frame(uc);
    for (int i = 0; i < 24 && fp && !(fp & 7); ++i) {
        u64 frame[2];
        iovec to{frame, sizeof frame}, from{reinterpret_cast<void*>(fp), sizeof frame};
        if (process_vm_readv(getpid(), &to, 1, &from, 1, 0) != static_cast<ssize_t>(sizeof frame)) break;
        add(frame[1]);
        if (frame[0] <= fp) break;
        fp = frame[0];
    }
}

static void dump_and_die(const char* what, siginfo_t* si, ucontext_t* uc) {
    logf("[crash] %s in %s code: addr=%llx pc=%llx", what, host_pc(uc_pc(uc)) ? "kernel" : "Windows", (unsigned long long)si->si_addr,
         (unsigned long long)uc_pc(uc));
    dump_registers(uc);
    char at[26 * 18], b[600];
    own_stack(uc, at);
    std::snprintf(b, sizeof b, "%s, address %llx%s, at%s", what, (unsigned long long)si->si_addr, t_self && t_self->in_call.load() ? ", in a service" : "", at);
    crash_kernel(b);
    _exit(128 + si->si_signo);
}

static void on_sigsys(int, siginfo_t* si, void* ucv);

// For tests: the way back from a signal leaves the signal stack as it is, as on newer Huawei devices (see probe_signal_stack).
static const bool g_forgets_stack = std::getenv("POCKETNT_FORGETS_SIGNAL_STACK") != nullptr;
struct Forgets {
    ucontext_t* uc;
    ~Forgets() {
        if (__builtin_expect(g_forgets_stack, false)) sigaltstack(nullptr, &uc->uc_stack);
    }
};

static void on_fault(int sig, siginfo_t* si, void* ucv) {
    ENTER_HOST();
    auto* uc = static_cast<ucontext_t*>(ucv);
    Forgets forgets{uc};
    if (cpu_service_fault(sig, uc)) return on_sigsys(sig, si, ucv);
    if (cpu_lost_segment(sig, uc)) return;
    const u64 pc = uc_pc(uc);
    Fault f{sig, si->si_code, 0, false, false, StackGrowth::None, false};
    cpu_describe(sig, si, uc, f);
    // Whether there is memory we know ourselves. si_code may be wrong: Android's Linux 5.10 says SEGV_MAPERR for every fault of a process
    // with several threads.
    if (sig != SIGBUS) g_faults[sig == SIGSEGV ? 1 : 2].fetch_add(1, std::memory_order_relaxed);
    if (sig == SIGSEGV) f.grown = grow_stack(f.at);
    if (f.grown == StackGrowth::Done || (f.grown == StackGrowth::Overflow && host_pc(pc))) return;
    if (sig == SIGSEGV && f.write && AddressSpace::get().clean(f.at)) {
        if (host_pc(pc)) return about_to_write(f.at, 1);
        if (cpu_translated_write(uc, f.at)) return;
    }
    // The guard goes first: of several threads that come to such a page at once one gets the exception, and for the others it is open then.
    if (sig == SIGSEGV && f.grown == StackGrowth::None) {
        f.guarded = !cpu_standing() && !host_pc(pc) && AddressSpace::get().clear_guard(f.at);
        if (!f.guarded && AddressSpace::get().allowed_since(f.at, f.write ? PROT_WRITE : f.execute ? PROT_EXEC : PROT_READ)) return;
    }
    cpu_stand_fault(si, sig, f.at);
    if (sig == SIGSEGV && host_pc(pc) && pass_over(uc, f.at)) return;
    if (host_pc(pc) || !g_ntdll.KiUserExceptionDispatcher) dump_and_die(strsignal(sig), si, uc);
    cpu_leave_patches(uc, true);
    cpu_exception(uc, f);
}

// ---- user-mode callbacks ------------------------------------------------------------------

void jump_mask(Jump& j, bool masked) {
    j.masked = masked;
    if (masked) syscall(SYS_rt_sigprocmask, SIG_SETMASK, nullptr, &j.mask, sizeof j.mask);
}
void jump_back(const Jump& j) {
    if (j.masked) syscall(SYS_rt_sigprocmask, SIG_SETMASK, &j.mask, nullptr, sizeof j.mask);
    pn_back(j.regs);
}

struct Thread::Callout {
    Jump back;
    std::vector<u8> out;
    NTSTATUS status = 0;
};

// Aligned, so that a handler finds the top of the one it runs on.
static void* new_signal_stack() {
    auto* p = static_cast<u8*>(mmap(nullptr, 2 * kAltStack, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    if (p == MAP_FAILED) return nullptr;
    auto* at = reinterpret_cast<u8*>(align_up(reinterpret_cast<u64>(p), kAltStack));
    if (at != p) munmap(p, at - p);
    if (const size_t rest = p + kAltStack - at; rest) munmap(at + kAltStack, rest);
    return at;
}

static std::atomic<bool> g_old_signal_stack{pretend_old_linux()};  // without SS_AUTODISARM: it stays in use while a handler runs

static void set_signal_stack(void* p) {
    stack_t ss{};
    ss.ss_sp = p;
    ss.ss_size = kAltStack - kAltStackTop;
    cpu_signal_stack(p);
    ss.ss_flags = SS_AUTODISARM;
    if (!g_old_signal_stack && sigaltstack(&ss, nullptr) == 0) return;
    if (!g_old_signal_stack && errno != EINVAL) fatal("sigaltstack: %s", strerror(errno));
    g_old_signal_stack = true;
    ss.ss_flags = 0;
    if (set_signal_stack_old(ss) != 0) fatal("sigaltstack: %s", strerror(errno));
}

// The Android side of newer Huawei devices does not bring the signal stack back as a handler returns: one that was disarmed
// (SS_AUTODISARM) is gone for good, and from the second signal on the handlers would run on the program's own stack, where
// its callbacks write over them (#471, #673; found by lycoinphanit). Two signals tell. There the stack stays in use while a
// handler runs, as on a Linux without SS_AUTODISARM, and after a callback the one before it is set again.
#ifdef __aarch64__
static u64 g_probed_at;
static void probe_signal_stack() {
    if (g_old_signal_stack) return;
    void* p = new_signal_stack();
    if (!p) return;
    struct sigaction sa {}, before {};
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sa.sa_sigaction = [](int, siginfo_t*, void* ucv) {
        auto* uc = static_cast<ucontext_t*>(ucv);
        Forgets forgets{uc};
        g_probed_at = reinterpret_cast<u64>(__builtin_frame_address(0));
        uc->uc_mcontext.pc += 4;
    };
    stack_t ss{}, off{};
    ss.ss_sp = p;
    ss.ss_size = kAltStack - kAltStackTop;
    ss.ss_flags = SS_AUTODISARM;
    off.ss_flags = SS_DISABLE;
    if (sigaltstack(&ss, nullptr) == 0) {  // else set_signal_stack finds out
        sigaction(SIGILL, &sa, &before);
        for (int i = 0; i < 2; ++i) __asm__ volatile("udf #0" ::: "memory");
        sigaction(SIGILL, &before, nullptr);
        if (g_probed_at - reinterpret_cast<u64>(p) >= kAltStack) {
            g_old_signal_stack = true;
            PN_INFO("[trap] this Linux does not bring a signal stack back: it stays in use while a handler runs");
        }
        sigaltstack(&off, nullptr);
    }
    munmap(p, kAltStack);
}
#else
static void probe_signal_stack() {}
#endif

// After a callback: the stack of who called it, where nobody else brings it back.
static void signal_stack_back(Thread* th, size_t depth) {
    if (g_old_signal_stack) set_signal_stack(depth ? th->callout_stacks[depth - 1] : th->altstack);
}

NTSTATUS user_callback(Call& c, u32 api, const void* in, u32 len, std::vector<u8>* out) {
    Thread* th = c.th;
    if (!th || !g_ntdll.KiUserCallbackDispatcher) return st::NOT_SUPPORTED;
    size_t depth = th->callouts.size();
    if (depth >= 64) return st::STACK_OVERFLOW;
    // Signals land on the stack for the next depth while the callback runs. The handler
    // that is running now was entered with its stack disarmed (SS_AUTODISARM), which is
    // what lets us register another; its sigreturn brings its own back.
    while (th->callout_stacks.size() <= depth) {
        void* p = new_signal_stack();
        if (!p) return st::NO_MEMORY;
        th->callout_stacks.push_back(p);
    }
    const u64 sp = cpu_callback_stack(c, api, in, len);
    if (!sp) return st::STACK_OVERFLOW;

    Thread::Callout co;
    th->callouts.push_back(&co);
    u32 locked = win32k::user_unlock_all();  // user code runs without the user lock
    ucontext_t* call = th->in_call.exchange(nullptr);  // it is in its program for as long
    if (JUMP_HERE(co.back, true) == 0) {
        set_signal_stack(th->callout_stacks[depth]);
        cpu_enter_callback(c, sp);
    }
    ENTER_HOST();
    signal_stack_back(th, depth);
    th->in_call.store(call);
    win32k::user_relock(locked);
    th->callouts.pop_back();
    if (out) *out = std::move(co.out);
    return co.status;
}

u64 guest_call(Call& c, u64 fn, std::initializer_list<u64> args) {
    Thread* th = c.th;
    if (!th || !fn) return 0;
    size_t depth = th->callouts.size();
    if (depth >= 64) return 0;
    while (th->callout_stacks.size() <= depth) {
        void* p = new_signal_stack();
        if (!p) return 0;
        th->callout_stacks.push_back(p);
    }
    Thread::Callout co;
    th->callouts.push_back(&co);
    u32 locked = win32k::user_unlock_all();  // user code runs without the user lock
    if (JUMP_HERE(co.back, true) == 0) {
        set_signal_stack(th->callout_stacks[depth]);
        cpu_enter_function(c, fn, args);
    }
    ENTER_HOST();
    signal_stack_back(th, depth);
    win32k::user_relock(locked);
    th->callouts.pop_back();
    u64 r = 0;
    if (co.out.size() >= 8) std::memcpy(&r, co.out.data(), 8);
    return r;
}

NTSYS(NtCallbackReturn) {
    Thread* th = c.th;
    if (!th || th->callouts.empty()) return st::NO_CALLBACK_ACTIVE;
    Thread::Callout* co = th->callouts.back();
    u64 p = c.arg(0);
    u32 n = c.arg32(1);
    co->status = static_cast<NTSTATUS>(c.arg32(2));
    if (p && n && AddressSpace::get().readable(p, n)) co->out.assign(gp<u8>(p), gp<u8>(p) + n);
    jump_back(co->back);
}


// Sent by a thread that waits too long for a lock this one holds.
void log_own_stack(ucontext_t* uc) {
    char out[26 * 18];
    own_stack(uc, out);
    logf("[session] thread %d is at%s", gettid(), out);
}

// ---- the end of the process ---------------------------------------------------------------

static std::atomic<int> g_stop_seen{0};
static bool stopped() {
    u64 by = process().exiting.load(std::memory_order_relaxed);
    return by && t_self && t_self->tid != by;
}
[[noreturn]] static void park() {
    for (;;) pause();
}

void stop_other_threads() {
    u64 none = 0;
    if (!process().exiting.compare_exchange_strong(none, t_self->tid) && none != t_self->tid) park();
    int asked = 0;
    auto all = live_threads();
    for (auto& th : all)
        if (th.get() != t_self && !th->remote && syscall(SYS_tkill, static_cast<pid_t>(th->tid / 8), SIGUSR1) == 0) ++asked;
    for (int i = 0; i < 200 && g_stop_seen.load() < asked; ++i) usleep(500);
    for (auto& th : all) {
        if (th.get() == t_self || th->remote) continue;
        ke::thread_ended(th->tid);
        std::lock_guard lk(wait_mutex());
        th->exit_status = process().exit_status;
        th->exited = true;
        wake_waiters();
    }
}

// ---- threads that others suspend, look at and terminate --------------------------------------

// wait_mutex() held.
static void update_control(Thread& th) { th.control.store(th.suspend_count > 0 || th.ending || th.set_context ? 1 : 0); }

bool ends_in_call(const Thread& th) { return th.ending && !translating(th, th.in_call.load()); }

// This thread is about to run its program again at uc: what others asked for happens first.
static void obey(Thread* th, ucontext_t* uc) {
    {
        std::unique_lock lk(wait_mutex());
        cpu_going_to_translator(uc);
        if (translating(*th, uc)) {
            const auto now = std::chrono::steady_clock::now();
            if (th->rung == decltype(now){}) th->rung = now;
            if (now - th->rung < std::chrono::milliseconds(500)) {  // who wants it to stop asks again soon
                __atomic_store_n(doorbell(*th), 1, __ATOMIC_SEQ_CST);
                return;
            }
        }
        th->halted = uc;
        wait_cv().notify_all();
        while (th->suspend_count > 0 && !th->ending) wait_cv().wait(lk);
        th->halted = nullptr;
        if (th->set_context) {
            context_to_uc(*th->set_context, uc);
            th->set_context.reset();
        }
        if (u32* bell = doorbell(*th); bell && *bell) __atomic_store_n(bell, 0, __ATOMIC_SEQ_CST);
        th->rung = {};
        update_control(*th);
    }
    if (th->ending) exit_current_thread(th->ending_status);
}

// Until the thread is where it cannot run its program any more. wait_mutex() held; false if it did not get there.
static bool stop_thread(Thread& th, std::unique_lock<std::mutex>& lk, int ms) {
    // By the clock: others that wake the waiters make each wait shorter.
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); std::chrono::steady_clock::now() < end;) {
        // A thread that is suspended from the start has not registered a context yet.
        ucontext_t* call = th.in_call.load();
        if (th.exited || th.halted || (call && !translating(th, call)) || !th.started) return true;
        // Between two system calls: the signal finds it in its program, or misses and is sent again.
        syscall(SYS_tkill, static_cast<pid_t>(th.tid / 8), SIGUSR1);
        wait_cv().wait_for(lk, std::chrono::milliseconds(1));
    }
    return th.exited || th.halted || th.in_call.load();
}

NTSTATUS suspend_thread(Thread& th, u32& previous) {
    std::unique_lock lk(wait_mutex());
    if (th.exited || th.ending) return st::THREAD_IS_TERMINATING;
    previous = static_cast<u32>(th.suspend_count);
    if (th.suspend_count >= 127) return st::SUSPEND_COUNT_EXCEEDED;
    ++th.suspend_count;
    update_control(th);
    // The caller itself stops at the end of this call.
    if (&th != t_self && !stop_thread(th, lk, 1000)) PN_INFO("[thread] %llu does not stop", (unsigned long long)th.tid);
    return st::SUCCESS;
}

// Nobody suspends it any more. wait_mutex() held.
static void let_go(Thread& th) {
    update_control(th);
    if (u32* bell = doorbell(th); bell && !th.halted) {  // it did not get there
        __atomic_store_n(bell, 0, __ATOMIC_SEQ_CST);
        th.rung = {};
    }
    wake_waiters();
}

NTSTATUS resume_thread(Thread& th, u32& previous) {
    std::lock_guard lk(wait_mutex());
    previous = static_cast<u32>(th.suspend_count);
    if (th.suspend_count > 0 && --th.suspend_count == 0) let_go(th);
    return st::SUCCESS;
}

static bool current_context(Thread& th, Context& out) {
    const ucontext_t* uc = th.halted ? th.halted : th.in_call.load();
    if (uc) context_from_uc(uc, out);
    else if (!th.started) out = th.first;
    else return false;
    if (th.set_context) merge_context(*th.set_context, out);
    return true;
}

// The registers of a thread that runs are what they were at some moment, as on Windows.
NTSTATUS thread_context(Thread& th, Context& out) {
    std::unique_lock lk(wait_mutex());
    if (th.exited) return st::THREAD_IS_TERMINATING;
    bool running = th.suspend_count == 0;
    if (running) ++th.suspend_count, update_control(th);
    bool ok = stop_thread(th, lk, 1000) && current_context(th, out);
    if (running && --th.suspend_count == 0) let_go(th);
    return ok ? st::SUCCESS : st::UNSUCCESSFUL;
}

NTSTATUS set_thread_context(Thread& th, const Context& in) {
    Context now;
    if (NTSTATUS s = thread_context(th, now); !nt_success(s)) return s;
    std::lock_guard lk(wait_mutex());
    if (!th.set_context) {
        th.set_context = std::make_unique<Context>();
        std::memset(th.set_context.get(), 0, sizeof(Context));
        th.set_context->ContextFlags = CONTEXT_FULL;
        merge_context(now, *th.set_context);
    }
    merge_context(in, *th.set_context);
    update_control(th);
    return st::SUCCESS;
}

void terminate_thread(const std::shared_ptr<Thread>& th, u32 status) {
    std::unique_lock lk(wait_mutex());
    if (th->exited || th->ending) return;
    th->ending = true;
    th->ending_status = status;
    update_control(*th);
    wake_waiters();
    const auto began = std::chrono::steady_clock::now();
    while (!th->exited) {
        const auto waited = std::chrono::steady_clock::now() - began;
        ucontext_t* call = th->in_call.load();
        if (waited >= std::chrono::seconds(1) || (waited >= std::chrono::milliseconds(100) && call && !translating(*th, call))) break;
        if (!call) syscall(SYS_tkill, static_cast<pid_t>(th->tid / 8), SIGUSR1);
        wait_cv().wait_for(lk, std::chrono::milliseconds(1));
    }
    if (th->exited) return;
    // It is in a system call that nothing ends. It stays there and never returns to its program.
    th->exit_status = status;
    th->exited = true;
    wake_waiters();
    lk.unlock();
    ke::thread_ended(th->tid);
}

static void on_sigsys(int, siginfo_t* si, void* ucv) {
    ENTER_HOST();
    auto* uc = static_cast<ucontext_t*>(ucv);
    Forgets forgets{uc};
    if (g_probe && uc_pc(uc) == g_probe) {
        g_probe = 0;
        return;
    }
    if (t_self) t_self->in_call.store(uc);
    u32 number = 0;
    if (!cpu_service(uc, number)) dump_and_die("unexpected system call", si, uc);
    Call c{uc, t_self};
    dispatch_syscall(number, c);
    if (stopped()) park();
    if (Thread* th = t_self) {
        // Whoever suspends it takes in_call for a sign that it will look here.
        th->in_call.store(nullptr);
        if (th->control.load()) obey(th, uc);
        cpu_before_return(uc);
    }
}

static void on_stop(int, siginfo_t*, void* ucv) {
    ENTER_HOST();
    auto* uc = static_cast<ucontext_t*>(ucv);
    Forgets forgets{uc};
    bool in_program = !host_pc(uc_pc(uc));
    if (process().exiting.load(std::memory_order_relaxed)) g_stop_seen.fetch_add(1);
    if (!in_program) return;
    cpu_leave_patches(uc, false);
    if (stopped()) park();
    if (t_self && t_self->control.load()) obey(t_self, uc), cpu_after_stop(uc);
}

// ---- seccomp ------------------------------------------------------------------------------

#ifdef __x86_64__
constexpr u32 kAuditArch = AUDIT_ARCH_X86_64;
#else
constexpr u32 kAuditArch = AUDIT_ARCH_AARCH64;
#endif

static void install_seccomp() {
    FILE* f = std::fopen("/proc/self/maps", "re");
    if (!f) fatal("cannot read /proc/self/maps");
    char line[512];
    while (std::fgets(line, sizeof(line), f)) {
        unsigned long long a, b;
        char perms[8] = {};
        if (std::sscanf(line, "%llx-%llx %7s", &a, &b, perms) != 3 || perms[2] != 'x') continue;
        if (a >> 63) continue;  // x64's [vsyscall], in the kernel's half: nothing here calls it
        g_host_text.emplace_back(a, b);
    }
    std::fclose(f);

    // Merge adjacent executable mappings and check the range containing pocketnt itself first,
    // since the vast majority of host Linux syscalls originate from our own binary or libc.
    std::sort(g_host_text.begin(), g_host_text.end());
    std::vector<std::pair<u64, u64>> merged;
    for (auto [a, b] : g_host_text) {
        if (!merged.empty() && merged.back().second >= a) merged.back().second = std::max(merged.back().second, b);
        else merged.emplace_back(a, b);
    }
    const u64 self_ip = reinterpret_cast<u64>(&install_seccomp);
    auto self_it = std::find_if(merged.begin(), merged.end(), [&](auto& r) { return self_ip >= r.first && self_ip < r.second; });
    if (self_it != merged.end() && self_it != merged.begin()) std::rotate(merged.begin(), self_it, self_it + 1);

    // Split ranges so each lies within one 4 GiB window; BPF compares 32 bits at a time.
    std::vector<std::pair<u64, u64>> parts;
    for (auto [a, b] : merged) {
        while (a < b) {
            u64 win_end = (a | 0xFFFFFFFFull) + 1;
            u64 e = std::min(b, win_end);
            parts.emplace_back(a, e);
            a = e;
        }
    }
    constexpr u32 kIpLo = offsetof(seccomp_data, instruction_pointer);
    constexpr u32 kIpHi = kIpLo + 4;
    std::vector<sock_filter> prog;
    prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)));
    prog.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kAuditArch, 1, 0));
    prog.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, kIpHi));
    for (auto [a, e] : parts) {
        u32 hi = static_cast<u32>(a >> 32);
        u32 lo = static_cast<u32>(a);
        u32 last = static_cast<u32>(e - 1);
        prog.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, hi, 0, 5));
        prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, kIpLo));
        prog.push_back(BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, lo, 0, 2));
        prog.push_back(BPF_JUMP(BPF_JMP | BPF_JGT | BPF_K, last, 1, 0));
        prog.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
        prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, kIpHi));
    }
    prog.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP));

    sock_fprog fp{static_cast<unsigned short>(prog.size()), prog.data()};
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) fatal("PR_SET_NO_NEW_PRIVS failed");
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &fp) != 0) fatal("seccomp filter rejected: %s", strerror(errno));
    PN_INFO("[trap] seccomp active: %zu host code ranges pass, every other svc traps", g_host_text.size());
    g_untrapped = cpu_misses_calls();
    if (g_untrapped) PN_INFO("[trap] this Linux does not pass every svc to the filter: Windows' DLLs get another instruction");
    if (std::getenv("POCKETNT_UNTRAPPED")) g_untrapped = true;  // for tests
}

// Without the handler the question where a thread is would end its process.
void trap_report_init() {
    handle_signal(SIGUSR2, [](int, siginfo_t*, void* uc) {
        int e = errno;
        log_own_stack(static_cast<ucontext_t*>(uc));
        errno = e;
    }, SA_RESTART);
}

void trap_init() {
    handle_signal(SIGSYS, on_sigsys, 0);
    trap_report_init();
    handle_signal(SIGUSR1, on_stop, SA_RESTART);
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE}) handle_signal(s, on_fault, 0);
    probe_signal_stack();
    install_seccomp();
}

void trap_thread_init(Thread* th) {
    t_self = th;
    void* p = new_signal_stack();
    if (!p) fatal("no memory for a signal stack");
    set_signal_stack(p);
    th->altstack = p;
    sigset_t all;
    sigemptyset(&all);
    pthread_sigmask(SIG_SETMASK, &all, nullptr);
}

// ---- threads -----------------------------------------------------------------------------

static std::mutex g_threads_mu;
static std::unordered_map<u64, std::weak_ptr<Thread>> g_threads;

void register_thread(const std::shared_ptr<Thread>& th) {
    std::lock_guard lk(g_threads_mu);
    g_threads[th->tid] = th;
}

void unregister_thread(Thread* th) {
    std::lock_guard lk(g_threads_mu);
    g_threads.erase(th->tid);
}

std::shared_ptr<Thread> find_thread(u64 tid) {
    std::lock_guard lk(g_threads_mu);
    auto it = g_threads.find(tid);
    return it == g_threads.end() ? nullptr : it->second.lock();
}

std::vector<std::shared_ptr<Thread>> live_threads() {
    std::vector<std::shared_ptr<Thread>> out;
    {
        std::lock_guard lk(g_threads_mu);
        for (auto& [tid, w] : g_threads)
            if (auto t = w.lock()) out.push_back(std::move(t));
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a->tid < b->tid; });
    return out;
}

size_t live_thread_count() {
    std::lock_guard lk(g_threads_mu);
    return g_threads.size();
}

u64 next_client_id() {
    static std::atomic<u64> next{0x100};
    return next.fetch_add(4);
}

void run_initial_thread(Thread* th, const Context& ctx) {
    if (JUMP_HERE(th->exit_jmp, true) == 0) {
        if (th->ending) exit_current_thread(th->ending_status);  // it never began: none of its code runs, which could take locks
        cpu_thread_init(*th);
        cpu_enter_thread(*th, ctx);
    }
    // NtTerminateThread jumped back here.
    {
        std::unique_lock lk(wait_mutex());
        wait_cv().wait(lk, [&] { return th->suspend_count == 0 || th->ending; });  // who suspended it may be looking at its stack
        th->ending = true;
    }
    if (th->win32) win32k::thread_gone(static_cast<u32>(th->tid));
    power_thread_gone(*th);
    unregister_thread(th);
    ke::thread_ended(th->tid);
    HostThread used;
    host_thread(getpid(), th->tid, used);
    free_thread_memory(th);  // before anybody hears of the end: who waited for it may need the room for the next one
    {
        std::lock_guard lk(wait_mutex());
        th->used = used;
        th->ended = std::max(shown_time_100ns(), used.created);  // a short one may begin after the time that is shown
        th->exited = true;
        wake_waiters();
    }
    // Linux shows a process whose main thread has ended as dead, though the rest of it lives on:
    // that thread stays, asleep.
    bool main_thread = gettid() == getpid();
    if (main_thread) {
        sigset_t all;
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, nullptr);
    }
    stack_t ss{};
    ss.ss_flags = SS_DISABLE;
    sigaltstack(&ss, nullptr);
    munmap(th->altstack, kAltStack);
    for (void* s : th->callout_stacks) munmap(s, kAltStack);
    while (main_thread) pause();
    t_self = nullptr;  // the object may go now, and with it what x18 points to
    ENTER_HOST();
}

void exit_current_thread(u32 status) {
    Thread* th = t_self;
    if (!th) exit_process(status);
    th->exit_status = status;
    if (g_old_signal_stack) {
        // A signal from now on would be put over the registers that in_call leads to, and others may be looking at them.
        stack_t ss{};
        ss.ss_flags = SS_DISABLE;
        set_signal_stack_old(ss);
    }
    jump_back(th->exit_jmp);
}

void exit_process(u32 status) {
    if (t_self) stop_other_threads();
    {
        std::lock_guard lk(wait_mutex());
        process().exit_status = status;
        wake_waiters();
    }
    PN_INFO("[process] exit status 0x%x", status);
    win32k::leaving();
    win32k::process_gone(static_cast<u32>(getpid()) * 8);
    release_files();
    ke::detach(status);
    console_shutdown();
    child_report_exit(status);
    win32k::last_thread();
    _exit(static_cast<int>(status & 0xFF ? status & 0xFF : (status ? 1 : 0)));
}

namespace {
struct StartInfo {
    std::shared_ptr<Thread> th;
    Context ctx;
    sem_t started;
    bool suspended;
};
}  // namespace

static void* host_thread_main(void* p) {
    auto* si = static_cast<StartInfo*>(p);
    std::shared_ptr<Thread> th = si->th;
    Context ctx = si->ctx;
    bool suspended = si->suspended;
    // Thread ids come from the host thread id, so they are unique across processes.
    th->tid = static_cast<u64>(gettid()) * 8 + 4;
    *gp<u64>(th->teb + 0x48) = th->tid;   // ClientId.UniqueThread
    *gp<u64>(th->teb + 0x7E0) = th->tid;  // RealClientId.UniqueThread
    if (g_wow) for (u32 at : {0x24, 0x6B8}) *gp<u32>(th->teb + kWowTeb + at) = static_cast<u32>(th->tid);  // the same two
    // Before anybody can find it: who stops it sends signal after signal, and Android's own stack for them has room for six.
    trap_thread_init(th.get());
    register_thread(th);
    sem_post(&si->started);
    if (suspended) {
        std::unique_lock lk(wait_mutex());
        wait_cv().wait(lk, [&] { return th->suspend_count == 0 || th->exited || th->ending; });
    }
    {
        std::lock_guard lk(wait_mutex());
        if (th->set_context) merge_context(*th->set_context, ctx), th->set_context.reset();
        th->started = true;
        update_control(*th);
    }
    run_initial_thread(th.get(), ctx);
    return nullptr;
}

NTSTATUS create_thread(u64 start, u64 param, bool suspended, u64 reserve, u64 commit, std::shared_ptr<Thread>& out) {
    auto th = std::make_shared<Thread>();
    th->start = start;
    th->param = param;
    th->suspend_count = suspended ? 1 : 0;
    if (NTSTATUS s = setup_thread_memory(th.get(), reserve, commit); !nt_success(s)) {
        free_thread_memory(th.get());
        return s;
    }
    StartInfo si;
    si.th = th;
    update_control(*th);
    cpu_first_context(si.ctx, *th);
    si.suspended = suspended;
    th->first = si.ctx;
    th->started = false;
    sem_init(&si.started, 0, 0);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    pthread_t t;
    int rc = pthread_create(&t, &attr, host_thread_main, &si);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        free_thread_memory(th.get());
        return st::INSUFFICIENT_RESOURCES;
    }
    sem_wait(&si.started);
    sem_destroy(&si.started);
    out = th;
    return st::SUCCESS;
}

}  // namespace pn
