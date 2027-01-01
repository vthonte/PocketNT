// Processes, threads and the trap engine.
//
// Windows code runs natively on host threads. A seccomp filter lets system calls from the
// kernel's own code through and turns every other one into SIGSYS. The SIGSYS handler
// reads the number of the Windows service from the `svc` instruction (ARM64) or from rax (x64)
// and dispatches it.
#pragma once
#include <ucontext.h>

#include <atomic>
#include <deque>
#include <initializer_list>
#include <memory>
#include <vector>
#include <string>

#include "cpu.hpp"
#include "hostinfo.hpp"
#include "image.hpp"
#include "object.hpp"

namespace pn {

// A place to go back to, over all that was called since: `if (JUMP_HERE(j, true) == 0) ...`, and jump_back(j) makes that 1. As sigsetjmp
// and siglongjmp do, but those of some phones check more than the registers and end the process: Huawei's says "setjmp checksum mismatch".
struct Jump {
    u64 regs[23];
    u64 mask;
    bool masked;
};
extern "C" int pn_save(u64* regs) __attribute__((returns_twice));
extern "C" [[noreturn]] void pn_back(const u64* regs);
void jump_mask(Jump& j, bool masked);  // with the signals that are held back, if they are to be the same again
[[noreturn]] void jump_back(const Jump& j);
#define JUMP_HERE(j, masked) (jump_mask(j, masked), pn_save((j).regs))


struct Process : Object {
    Process() : Object(ObjType::Process) {}
    u64 pid = 0;
    u64 peb = 0;
    u8 protection = 0;  // PS_PROTECTION
    std::atomic<u32> error_mode{1};  // ProcessDefaultHardErrorMode; bit 0: NtRaiseHardError tells the user
    u64 image_base = 0;
    std::u16string image_path;  // NT path of the main image
    u64 image_dev = 0, image_ino = 0;  // which file of the host's that is, whatever it is called by now
    std::atomic<u64> exiting{0};  // the thread that ends the process; the others are stopped
    u32 exit_status = st::PENDING;
    // A child process: another host process running its own kernel (see spawn.hpp).
    bool remote = false;
    bool remote_started = false;
    bool stand_in = false;  // see ke::stand_ins()
    u32 session = 1;
    int host_pid = 0;
    int ctl = -1;  // control socket
    u64 params = 0;
    u64 main_tid = 0;
    SectionImageInformation image{};
    std::u16string command_line;
    bool waitable() const override { return true; }
    u32 status() const;  // PENDING while it runs
    bool signaled(Thread*) const override { return status() != st::PENDING; }
};

struct Apc {
    u64 routine, arg1, arg2, arg3;
};

struct Thread : Object {
    Thread() : Object(ObjType::Thread) {}
    u64 tid = 0;
    u64 teb = 0;          // 0 once it has ended: others read it, and what it points to, with wait_mutex() held
    u64 first_teb = 0;    // the same, and stays
    u64 stack_base = 0;   // high end
    u64 stack_alloc = 0;  // allocation base
    u64 start = 0, param = 0;
    u32 exit_status = st::PENDING;
    bool exited = false;
    u64 ended = 0;    // when, and
    HostThread used;  // what it had used by then
    std::atomic<bool> hidden{false};  // ThreadHideFromDebugger: once set, it stays
    bool alerted = false;        // NtAlertThread
    u32 execution_state = 0;     // SetThreadExecutionState's flags that last
    bool id_alert = false;       // NtAlertThreadByThreadId
    std::u16string name;         // ThreadNameInformation (Set/GetThreadDescription), guarded by wait_mutex()
    std::deque<Apc> apcs;  // user APCs, guarded by wait_mutex()
    // Control by other threads (trap.cpp). `control` is not zero while there is something to look at
    // before the thread goes back to its program; the rest is under wait_mutex().
    std::atomic<u32> control{0};
    int suspend_count = 0;
    bool ending = false;                        // another thread terminated it
    u32 ending_status = 0;
    bool terminates = false, doomed = false;    // it is about to terminate another one, or to be terminated (NtTerminateThread, 32-bit programs)
    std::atomic<ucontext_t*> in_call{nullptr};  // of the system call it is in
    ucontext_t* halted = nullptr;               // of where it is suspended
    std::unique_ptr<Context> set_context;       // to go on with instead
    std::chrono::steady_clock::time_point rung{};  // since when it is asked to come out of x64 code (trap.cpp)
    bool started = true;                        // false until a thread created here first runs
    Context first{};                            // what it starts with
    Jump exit_jmp;
    void* altstack = nullptr;
    u64 host_scs[kX64 ? 1 : 512] = {};  // x18 target for host code (shadow call stack, if used)
    bool waitable() const override { return true; }
    bool signaled(Thread*) const override { return exited || (remote && remote->signaled(nullptr)); }
    bool shared() const override { return remote != nullptr; }
    // User-mode callbacks in progress (KeUserModeCallback), innermost last, and a signal
    // stack for each depth: the handler of a system call made by the callback must not
    // land on the stack of the handler that is waiting for it.
    struct Callout;
    std::vector<Callout*> callouts;
    std::vector<void*> callout_stacks;
    void* win32 = nullptr;  // win32k's per-thread state
    // For Windows' translator: this thread may write to translated code, and what the kernel wrote to for it (trap.cpp).
    bool writes_code = false;
    std::vector<u64> wrote_code;
    // How often the system call it is in read or wrote where the program has no memory (see pass_over in trap.cpp).
    u32 bad_pointer = 0;
    std::shared_ptr<Object> token;  // set while it impersonates
    std::shared_ptr<Process> remote;  // the initial thread of a child process
    std::shared_ptr<Semaphore> frame_slot;  // DXGI's, that this thread took last: its next present gives it back
    std::weak_ptr<Semaphore> chain_slot;    // DXGI's for a swap chain that this thread is making (NtCreateCompositionSurfaceHandle)
    std::weak_ptr<Object> message_ports[2];  // CoreMessaging's (nt/iocp.cpp)
};

Process& process();
// Before the kernel writes into the program's memory in a way that must not fault.
void about_to_write(u64 addr, u64 len);
std::shared_ptr<Process> process_ref();
extern constinit thread_local Thread* t_self;

// A Windows system call in progress.
struct Call {
    ucontext_t* uc;
    Thread* th;
    bool replaced = false;  // handler loaded a new context; x0 must not be overwritten

    u64& result() { return uc_result(uc); }
    u64 sp() const { return uc_sp(uc); }
#ifdef __x86_64__
    // As a function's, with the first one moved to where the instruction leaves it. The others are behind the return address into
    // the program and the room that it keeps for the first four.
    u64 arg(int i) {
        static constexpr int kFirst[] = {REG_R10, REG_RDX, REG_R8, REG_R9};
        return i < 4 ? greg(uc, kFirst[i]) : *reinterpret_cast<u64*>(sp() + 8 + static_cast<u64>(i) * 8);
    }
#else
    u64& x(int i) { return reinterpret_cast<u64*>(uc->uc_mcontext.regs)[i]; }
    u64 arg(int i) {
        return i < 8 ? x(i) : *reinterpret_cast<u64*>(uc->uc_mcontext.sp + static_cast<u64>(i - 8) * 8 + (g_ec ? 16 : 0));
    }
#endif
    u32 arg32(int i) { return static_cast<u32>(arg(i)); }
    // A BOOLEAN: only its low byte is defined, the rest of the register or stack slot is garbage.
    bool flag(int i) { return static_cast<u8>(arg(i)) != 0; }
};

void context_from_uc(const ucontext_t* uc, Context& c);
void context_to_uc(const Context& c, ucontext_t* uc);

// Installs signal handlers and the seccomp filter. Call before mapping any Windows code.
void trap_init();
void trap_report_init();  // SIGUSR2 makes a thread log where it is
// Per-thread setup: alternate signal stack and host x18 area.
void trap_thread_init(Thread* th);

// Runs a Windows thread from ntdll!LdrInitializeThunk to its end. Does not return for the first one of the process.
void run_initial_thread(Thread* th, const Context& ctx);
// Creates a host thread for a Windows thread.
NTSTATUS create_thread(u64 start, u64 param, bool suspended, u64 stack_reserve, u64 stack_commit,
                       std::shared_ptr<Thread>& out);
// Ends the calling Windows thread. Called from a system call.
[[noreturn]] void exit_current_thread(u32 status);
// Threads of this process, by another one of its threads. A suspended thread stops in its program, or
// on the way back there from a system call; thread_context() gives its registers as the program sees them.
NTSTATUS suspend_thread(Thread& th, u32& previous);
NTSTATUS resume_thread(Thread& th, u32& previous);
NTSTATUS thread_context(Thread& th, Context& out);
NTSTATUS set_thread_context(Thread& th, const Context& in);
void terminate_thread(const std::shared_ptr<Thread>& th, u32 status);
// Another thread terminated it: its wait ends, unless it is the translator's, which must not keep its locks. wait_mutex() held.
bool ends_in_call(const Thread& th);
[[noreturn]] void exit_process(u32 status);
// Child processes (nt/spawn.cpp): a handle's remote process, or null; starts a child's thread.
std::shared_ptr<Process> remote_process(u64 handle);
std::shared_ptr<Thread> remote_thread(const std::shared_ptr<Process>& p, u64 tid);
std::shared_ptr<Thread> open_thread(u64 pid, u64 tid);  // of any process; pid may be 0. Null if there is none
bool resume_remote(Process& p);
void resume_remote(Thread& th);
void impersonate_as(Thread& th, std::shared_ptr<Object> token);  // null: as itself again
// Logs a backtrace and the general registers of a trapped context (addr: a fault address to describe, or 0).
void dump_state(ucontext_t* uc, u64 addr);

// Raises a Windows exception in the current thread by redirecting the context to
// KiUserExceptionDispatcher.
void raise_exception(ucontext_t* uc, const ExceptionRecord& rec);
// Calls user mode from a system call: ntdll!KiUserCallbackDispatcher runs the entry `api`
// of PEB->KernelCallbackTable with a copy of `in`, and this returns when that calls
// NtCallbackReturn, with its output copied to `out`. Callbacks nest.
NTSTATUS user_callback(Call& c, u32 api, const void* in, u32 len, std::vector<u8>* out = nullptr);

// Runs a guest function from a system call, on the caller's stack below its frame, and
// returns its x0. Up to 8 arguments.
u64 guest_call(Call& c, u64 fn, std::initializer_list<u64> args);

// Delivers one pending user APC if any; the thread goes on with x0 after it. Returns true when the context was redirected.
bool deliver_apc(ucontext_t* uc, u64 x0);

struct NtdllEntry {
    u64 base = 0;
    u64 LdrInitializeThunk = 0, RtlUserThreadStart = 0, KiUserExceptionDispatcher = 0,
        KiUserApcDispatcher = 0, KiUserCallbackDispatcher = 0, KiUserEmulationDispatcher = 0, LdrSystemDllInitBlock = 0;
};
extern NtdllEntry g_ntdll;

// Allocates a TEB and stack for a new thread.
NTSTATUS setup_thread_memory(Thread* th, u64 stack_reserve, u64 stack_commit);
void free_thread_memory(Thread* th);  // when it runs no more, or never did
u64 next_client_id();

// Live threads of this process, by thread id.
void register_thread(const std::shared_ptr<Thread>& th);
void unregister_thread(Thread* th);
std::shared_ptr<Thread> find_thread(u64 tid);
size_t live_thread_count();
// The process is about to end: every other thread runs no more of the program's code, and counts
// as ended. Does not return when another thread is already at it.
void stop_other_threads();
std::vector<std::shared_ptr<Thread>> live_threads();  // ordered by thread id

}  // namespace pn
