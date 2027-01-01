// The x64 part of trap.cpp: registers, exceptions and the way into a program.
#ifdef __x86_64__
#include <asm/ldt.h>
#include <asm/prctl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>

#include "crash.hpp"
#include "boot.hpp"
#include "cpu.hpp"
#include "cpu_x64.hpp"
#include "debug.hpp"
#include "image.hpp"
#include "log.hpp"
#include "syscall.hpp"
#include "thread.hpp"
#include "vm.hpp"

extern "C" {
[[noreturn]] void pn_enter(const uint64_t* regs);
void pn_signal_entry(int, siginfo_t*, void*);
void pn_segment();
void (*pn_handlers[65])(int, siginfo_t*, void*);
uint64_t pn_vdso[2];
uint32_t pn_fsgsbase;
uint64_t pn_ldt_base[LDT_ENTRIES];  // the 32-bit TEB of each entry of the LDT
uint32_t pn_ldt_count;
}

namespace pn {

// ---- register state -------------------------------------------------------------------

// Linux keeps all of a program's vector registers in the signal's context, in the format of XSAVE: 512 bytes that are the same as
// Windows' FltSave, 64 that say what follows, then AVX's and later ones, each at the place that CPUID tells.
namespace {
constexpr u32 kLegacy = 512, kHeader = 64;
constexpr u32 kSwReserved = 464;  // struct _fpx_sw_bytes, in the part of the 512 bytes that the processor leaves alone

u8* fp_state(const ucontext_t* uc) { return reinterpret_cast<u8*>(uc->uc_mcontext.fpregs); }

struct Extended {
    u8* header = nullptr;  // of the XSAVE area; null: there is none
    u32 size = 0;          // from there on
    u64 features = 0;
};
Extended extended(const ucontext_t* uc) {
    u8* fp = fp_state(uc);
    if (!fp) return {};
    const u32 magic = *reinterpret_cast<u32*>(fp + kSwReserved), size = *reinterpret_cast<u32*>(fp + kSwReserved + 16);
    if (magic != 0x46505853 || size < kLegacy + kHeader) return {};  // FP_XSTATE_MAGIC1
    return {fp + kLegacy, size - kLegacy, *reinterpret_cast<u64*>(fp + kSwReserved + 8) & cpu_x64().xstate};
}
}  // namespace

void context_from_uc(const ucontext_t* ucc, Context& c) {
    auto* uc = const_cast<ucontext_t*>(ucc);
    std::memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_FULL | CONTEXT_SEGMENTS;
    const u64 segments = greg(uc, REG_CSGSFS);
    c.SegCs = static_cast<u16>(segments);
    c.SegSs = c.SegDs = c.SegEs = c.SegGs = 0x2B;
    c.SegFs = 0x53;
    c.EFlags = static_cast<u32>(greg(uc, REG_EFL));
    c.Rax = greg(uc, REG_RAX), c.Rcx = greg(uc, REG_RCX), c.Rdx = greg(uc, REG_RDX), c.Rbx = greg(uc, REG_RBX);
    c.Rsp = greg(uc, REG_RSP), c.Rbp = greg(uc, REG_RBP), c.Rsi = greg(uc, REG_RSI), c.Rdi = greg(uc, REG_RDI);
    for (int i = 0; i < 8; ++i) (&c.R8)[i] = greg(uc, REG_R8 + i);
    c.Rip = greg(uc, REG_RIP);
    if (const u8* fp = fp_state(uc)) {
        std::memcpy(c.FltSave, fp, 416);  // what is behind the sixteen registers is no state
        std::memcpy(&c.MxCsr, fp + 24, 4);
    }
}

void context_to_uc(const Context& c, ucontext_t* uc) {
    const u32 fl = c.ContextFlags;
    if ((fl & CONTEXT_INTEGER) == CONTEXT_INTEGER) {
        greg(uc, REG_RAX) = c.Rax, greg(uc, REG_RCX) = c.Rcx, greg(uc, REG_RDX) = c.Rdx, greg(uc, REG_RBX) = c.Rbx;
        greg(uc, REG_RBP) = c.Rbp, greg(uc, REG_RSI) = c.Rsi, greg(uc, REG_RDI) = c.Rdi;
        for (int i = 0; i < 8; ++i) greg(uc, REG_R8 + i) = (&c.R8)[i];
    }
    if ((fl & CONTEXT_CONTROL) == CONTEXT_CONTROL) {
        greg(uc, REG_RSP) = c.Rsp;
        greg(uc, REG_RIP) = c.Rip;
        greg(uc, REG_EFL) = (c.EFlags & 0x250DD5) | 0x202;  // what a program may change
        // 32-bit code or 64-bit code: any other selector is as good as none.
        const u64 cs = c.SegCs == 0x23 ? 0x23 : 0x33;
        greg(uc, REG_CSGSFS) = (greg(uc, REG_CSGSFS) & 0x0000FFFFFFFF0000ull) | cs | 0x2Bull << 48;
    }
    if ((fl & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT)
        if (u8* fp = fp_state(uc)) {
            std::memcpy(fp, c.FltSave, 416);
            const u32 mxcsr = c.MxCsr & 0xFFFF;
            std::memcpy(fp + 24, &mxcsr, 4);
            if (const Extended x = extended(uc); x.header) *reinterpret_cast<u64*>(x.header) |= 3;
        }
}

void merge_context(const Context& from, Context& to) {
    const u32 fl = from.ContextFlags;
    if ((fl & CONTEXT_INTEGER) == CONTEXT_INTEGER) {
        const u64 rsp = to.Rsp;
        std::memcpy(&to.Rax, &from.Rax, 16 * sizeof(u64));
        to.Rsp = rsp;
    }
    if ((fl & CONTEXT_CONTROL) == CONTEXT_CONTROL)
        to.Rsp = from.Rsp, to.Rip = from.Rip, to.EFlags = from.EFlags, to.SegCs = from.SegCs, to.SegSs = from.SegSs;
    if ((fl & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT)
        std::memcpy(to.FltSave, from.FltSave, sizeof to.FltSave), to.MxCsr = from.MxCsr;
}

// ---- CONTEXTs with more registers ----
//
// Behind such a CONTEXT is a CONTEXT_EX: three pairs of offset (from itself) and length, for all of it, for the CONTEXT and for what
// XSAVE has beyond the first 512 bytes. KUSER_SHARED_DATA says where each register is in that (setup_processor).
namespace {
struct ContextEx {
    struct { i32 offset; u32 length; } all, legacy, xstate;
    u64 more;
};
constexpr u32 kExtendedRoom = sizeof(ContextEx);

void put_extended(const ucontext_t* uc, u8* to) {
    const Extended x = extended(uc);
    std::memset(to, 0, cpu_x64().xstate_size);
    if (!x.header) return;
    const u64 has = *reinterpret_cast<const u64*>(x.header) & x.features;
    *reinterpret_cast<u64*>(to) = has;
    for (int i = 2; i < 63; ++i)
        if (has >> i & 1) std::memcpy(to + cpu_x64().at[i] - kLegacy, x.header + cpu_x64().at[i] - kLegacy, cpu_x64().bytes[i]);
}

void take_extended(ucontext_t* uc, u64 context) {
    ContextEx ex;
    std::memcpy(&ex, gp<void>(context + sizeof(Context)), sizeof ex);
    const u64 from = context + sizeof(Context) + static_cast<i64>(ex.xstate.offset);
    const Extended x = extended(uc);
    if (!x.header || ex.xstate.length < kHeader || !AddressSpace::get().readable(from, ex.xstate.length)) return;
    const u64 has = *gp<u64>(from);
    u64& now = *reinterpret_cast<u64*>(x.header);
    for (int i = 2; i < 63; ++i) {
        const u32 at = cpu_x64().at[i] - kLegacy, n = cpu_x64().bytes[i];
        if (!(x.features >> i & 1) || at + n > ex.xstate.length) continue;
        if (has >> i & 1) std::memcpy(x.header + at, gp<void>(from + at), n), now |= 1ull << i;
        else now &= ~(1ull << i);  // as it is in a new thread: zeros
    }
}
}  // namespace

void read_context(ucontext_t* uc, u64 from) {
    Context ctx;
    std::memcpy(&ctx, gp<void>(from), sizeof ctx);
    context_to_uc(ctx, uc);
    if ((ctx.ContextFlags & CONTEXT_XSTATE) == CONTEXT_XSTATE) take_extended(uc, from);
}

void write_context(ucontext_t* uc, u64 to, u32 flags, u64 result) {
    Context cur;
    context_from_uc(uc, cur);
    cur.Rax = result;
    auto* out = gp<Context>(to);
    if (flags & (CONTEXT_CONTROL & 0xFF)) out->Rsp = cur.Rsp, out->Rip = cur.Rip, out->EFlags = cur.EFlags, out->SegCs = cur.SegCs, out->SegSs = cur.SegSs;
    if (flags & (CONTEXT_SEGMENTS & 0xFF)) out->SegDs = cur.SegDs, out->SegEs = cur.SegEs, out->SegFs = cur.SegFs, out->SegGs = cur.SegGs;
    if (flags & (CONTEXT_INTEGER & 0xFF)) {
        const u64 rsp = out->Rsp;
        std::memcpy(&out->Rax, &cur.Rax, 16 * sizeof(u64));
        out->Rsp = rsp;
    }
    if (flags & (CONTEXT_FLOATING_POINT & 0xFF)) std::memcpy(out->FltSave, cur.FltSave, sizeof cur.FltSave), out->MxCsr = cur.MxCsr;
    if (flags & (CONTEXT_DEBUG_REGISTERS & 0xFF)) std::memset(out->Dr, 0, sizeof out->Dr);
    if ((flags & CONTEXT_XSTATE) == CONTEXT_XSTATE) {
        ContextEx ex;
        std::memcpy(&ex, gp<void>(to + sizeof(Context)), sizeof ex);
        const u64 at = to + sizeof(Context) + static_cast<i64>(ex.xstate.offset);
        const u32 all = cpu_x64().xstate_size;
        if (ex.xstate.length < kHeader || !AddressSpace::get().writable(at, ex.xstate.length)) return;
        auto whole = std::make_unique<u8[]>(all);
        put_extended(uc, whole.get());
        const u64 wanted = *gp<u64>(at);  // SetXStateFeaturesMask before the call: what the caller asks for
        std::memcpy(gp<void>(at + kHeader), whole.get() + kHeader, std::min(all, ex.xstate.length) - kHeader);
        *gp<u64>(at) = *reinterpret_cast<u64*>(whole.get()) & (wanted ? wanted : ~0ull);
    }
}

// ---- exceptions ---------------------------------------------------------------------------

// What KiUserExceptionDispatcher finds on its stack: CONTEXT and CONTEXT_EX, the EXCEPTION_RECORD at 0x4F0, a machine frame at 0x590 by
// which debuggers and unwinding find the way back, and the registers that a CONTEXT has no room for.
void raise_exception(ucontext_t* uc, const ExceptionRecord& rec) {
    constexpr u32 kRecord = 0x4F0, kFrame = 0x590, kFixed = kFrame + 5 * 8;
    static_assert(sizeof(Context) + kExtendedRoom <= kRecord);
    const u32 more = cpu_x64().xstate ? cpu_x64().xstate_size : 0;
    Context ctx;
    context_from_uc(uc, ctx);
    // In 32-bit code this is the 32-bit stack. wow64.dll takes it from there to the other one.
    const u64 top = ctx.SegCs == 0x23 ? static_cast<u32>(ctx.Rsp) : ctx.Rsp;
    const u64 state = align_down(top - more, 64), sp = align_down(state - kFixed, 16);
    if (!AddressSpace::get().writable(sp, top - sp)) {
        logf("[exception] %08x at %llx: no room on the stack, terminating", rec.ExceptionCode, (unsigned long long)rec.ExceptionAddress);
        dump_state(uc, 0);
        crash_ends(uc, "ended by an exception, with no room left on its stack:", rec.ExceptionCode, &rec);
        exit_process(rec.ExceptionCode);
    }
    std::memset(gp<void>(sp), 0, kFixed);
    ContextEx ex{};
    ex.legacy = {-static_cast<i32>(sizeof(Context)), sizeof(Context)};
    ex.all = {-static_cast<i32>(sizeof(Context)), more ? static_cast<u32>(state + more - sp) : static_cast<u32>(sizeof(Context) + 0x18)};
    if (more) {
        ctx.ContextFlags |= CONTEXT_XSTATE;
        ex.xstate = {static_cast<i32>(state - sp - sizeof(Context)), more};
        put_extended(uc, gp<u8>(state));
    } else {
        ex.xstate = {0x19, 0};  // none
    }
    std::memcpy(gp<void>(sp), &ctx, sizeof ctx);
    std::memcpy(gp<void>(sp + sizeof ctx), &ex, sizeof ex);
    std::memcpy(gp<void>(sp + kRecord), &rec, sizeof rec);
    const u64 frame[5] = {ctx.Rip, ctx.SegCs, ctx.EFlags, ctx.Rsp, ctx.SegSs};
    std::memcpy(gp<void>(sp + kFrame), frame, sizeof frame);
    greg(uc, REG_RSP) = sp;
    greg(uc, REG_RIP) = g_ntdll.KiUserExceptionDispatcher;
    greg(uc, REG_EFL) &= ~0x10500ull;  // not single-stepped, not backwards
    greg(uc, REG_CSGSFS) = (greg(uc, REG_CSGSFS) & ~0xFFFFull) | 0x33;
}

bool deliver_apc(ucontext_t* uc, u64 result) {
    Thread* th = t_self;
    if (!th) return false;
    Apc apc;
    {
        std::lock_guard lk(wait_mutex());
        if (th->apcs.empty()) return false;
        apc = th->apcs.front();
        th->apcs.pop_front();
    }
    Context ctx;
    context_from_uc(uc, ctx);
    ctx.Rax = result;
    // KiUserApcDispatcher has the CONTEXT at its stack pointer, and in the first four fields what is to be called.
    ctx.PHome[0] = apc.arg1, ctx.PHome[1] = apc.arg2, ctx.PHome[2] = apc.arg3, ctx.PHome[3] = apc.routine;
    const u32 more = cpu_x64().xstate ? cpu_x64().xstate_size : 0;
    constexpr u32 kContinue = 0x4F0, kFrame = 0x510, kFixed = kFrame + 5 * 8;
    const u64 state = align_down(ctx.Rsp - more, 64), sp = align_down(state - kFixed, 16);
    std::memset(gp<void>(sp), 0, kFixed);
    ContextEx ex{};
    ex.legacy = {-static_cast<i32>(sizeof(Context)), sizeof(Context)};
    ex.all = {-static_cast<i32>(sizeof(Context)), more ? static_cast<u32>(state + more - sp) : static_cast<u32>(sizeof(Context) + 0x18)};
    ex.xstate = {0x19, 0};
    if (more) {
        ctx.ContextFlags |= CONTEXT_XSTATE;
        ex.xstate = {static_cast<i32>(state - sp - sizeof(Context)), more};
        put_extended(uc, gp<u8>(state));
    }
    std::memcpy(gp<void>(sp), &ctx, sizeof ctx);
    std::memcpy(gp<void>(sp + sizeof ctx), &ex, sizeof ex);
    const u64 frame[5] = {ctx.Rip, ctx.SegCs, ctx.EFlags, ctx.Rsp, ctx.SegSs};
    std::memcpy(gp<void>(sp + kFrame), frame, sizeof frame);
    gp<u32>(sp + kContinue)[0] = 1, gp<u32>(sp + kContinue)[1] = 1;  // KCONTINUE_ARGUMENT: it resumes, with alerts tested again
    greg(uc, REG_RSP) = sp;
    greg(uc, REG_RIP) = g_ntdll.KiUserApcDispatcher;
    greg(uc, REG_CSGSFS) = (greg(uc, REG_CSGSFS) & ~0xFFFFull) | 0x33;
    return true;
}

// ---- what is logged -----------------------------------------------------------------------

void dump_registers(ucontext_t* uc) {
    static constexpr struct { const char* name; int at; } kAll[] = {
        {"rax", REG_RAX}, {"rbx", REG_RBX}, {"rcx", REG_RCX}, {"rdx", REG_RDX}, {"rsi", REG_RSI}, {"rdi", REG_RDI}, {"rbp", REG_RBP}, {"rsp", REG_RSP},
        {"r8 ", REG_R8}, {"r9 ", REG_R9}, {"r10", REG_R10}, {"r11", REG_R11}, {"r12", REG_R12}, {"r13", REG_R13}, {"r14", REG_R14}, {"r15", REG_R15}};
    for (int i = 0; i < 16; i += 4)
        logf("  %s %016llx %s %016llx %s %016llx %s %016llx", kAll[i].name, (unsigned long long)greg(uc, kAll[i].at), kAll[i + 1].name,
             (unsigned long long)greg(uc, kAll[i + 1].at), kAll[i + 2].name, (unsigned long long)greg(uc, kAll[i + 2].at), kAll[i + 3].name,
             (unsigned long long)greg(uc, kAll[i + 3].at));
}

// x64 code has no frame pointers. This finds what may be return addresses: into code, behind an instruction that calls.
std::string cpu_callers(ucontext_t* uc, int most) {
    auto& as = AddressSpace::get();
    std::string out;
    const u64 sp = greg(uc, REG_RSP) & ~7ull;
    int found = 0;
    for (u32 i = 0; i < 0x400 && found < most; ++i) {
        const u64 at = sp + i * 8ull;
        if ((i == 0 || !(at & 0xFFF)) && !as.readable(at, 8)) break;
        const u64 v = *gp<u64>(at);
        MemInfo m;
        if (v < 0x10000 || v >= as.limit() || !as.query(v & ~0xFFFull, m) || !(m.Protect & 0xF0) || !as.readable(v - 7, 7)) continue;
        const u8* p = gp<u8>(v);
        const bool called = p[-5] == 0xE8 || (p[-6] == 0xFF && p[-5] == 0x15) || (p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0) ||
                            (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) || (p[-7] == 0x48 && p[-6] == 0xFF && p[-5] == 0x15) ||
                            (p[-3] == 0x41 && p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0) || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10);
        if (!called) continue;
        char b[24];
        std::snprintf(b, sizeof b, " %llx", (unsigned long long)v);
        out += b, ++found;
    }
    return out;
}

void dump_state(ucontext_t* uc, u64 addr) {
    MemInfo mi;
    if (addr && AddressSpace::get().query(addr, mi))
        logf("  memory at %llx: base %llx alloc %llx size %llx state %x protect %x type %x", (unsigned long long)addr, (unsigned long long)mi.BaseAddress,
             (unsigned long long)mi.AllocationBase, (unsigned long long)mi.RegionSize, mi.State, mi.Protect, mi.Type);
    logf("  pc=%llx, calls%s", (unsigned long long)uc_pc(uc), cpu_callers(uc, 32).c_str());
    dump_registers(uc);
}

// ---- 32-bit programs ------------------------------------------------------------------------
//
// wow64cpu.dll runs their code on the processor itself, whose FS then has the 32-bit TEB for its base, and keeps it in the 64-bit code
// between. The C library here has the thread's own data there. So each signal first gives FS its base for the kernel, and at the end the
// program's (enter_x64.S). At the top of a signal stack are: the kernel's base, the program's, and another one that it is to have.
namespace {
enum { kHostFs, kProgramFs, kNewFs };
u64* stack_top(u64 on = reinterpret_cast<u64>(__builtin_frame_address(0))) {
    return reinterpret_cast<u64*>(align_down(on, kAltStack) + kAltStack - kAltStackTop);
}
bool g_through_entry = false;
int g_signal_flags[65];
bool in_x86(const ucontext_t* uc) { return static_cast<u16>(uc->uc_mcontext.gregs[REG_CSGSFS]) == 0x23; }
// Without WRFSBASE, makes a descriptor for this base, so that set_fs can load it. Async-signal-safe.
void need_descriptor(u64 base) {
    if (pn_fsgsbase) return;
    const u32 n = std::min<u32>(__atomic_load_n(&pn_ldt_count, __ATOMIC_ACQUIRE), LDT_ENTRIES);
    for (u32 i = 0; i < n; ++i)
        if (__atomic_load_n(&pn_ldt_base[i], __ATOMIC_ACQUIRE) == base) return;
    const u32 i = __atomic_fetch_add(&pn_ldt_count, 1, __ATOMIC_ACQ_REL);
    if (i >= LDT_ENTRIES || base >> 32) fatal("no descriptor for a 32-bit TEB at %llx", (unsigned long long)base);
    user_desc d{};
    d.entry_number = i, d.base_addr = static_cast<unsigned>(base), d.limit = 0xFFFFF;
    d.seg_32bit = 1, d.limit_in_pages = 1, d.useable = 1;
    if (syscall(SYS_modify_ldt, 0x11, &d, sizeof d) != 0) fatal("modify_ldt: %s", strerror(errno));
    __atomic_store_n(&pn_ldt_base[i], base, __ATOMIC_RELEASE);
}
}  // namespace

void handle_signal(int sig, void (*handler)(int, siginfo_t*, void*), int flags) {
    pn_handlers[sig] = handler;
    g_signal_flags[sig] = SA_SIGINFO | SA_ONSTACK | SA_NODEFER | flags;
    struct sigaction sa{};
    sa.sa_flags = g_signal_flags[sig];
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = g_through_entry ? pn_signal_entry : handler;
    sigaction(sig, &sa, nullptr);
}

void cpu_runs_x86() {
    if (g_through_entry) return;
    pn_fsgsbase = can_write_fs();
    if (FILE* f = std::fopen("/proc/self/maps", "re")) {
        char line[512];
        unsigned long long a, b;
        while (std::fgets(line, sizeof line, f))
            if (std::strstr(line, "[vdso]") && std::sscanf(line, "%llx-%llx", &a, &b) == 2) pn_vdso[0] = a, pn_vdso[1] = b;
        std::fclose(f);
    }
    g_through_entry = true;
    for (int s = 1; s < 65; ++s)
        if (pn_handlers[s]) handle_signal(s, pn_handlers[s], g_signal_flags[s]);
    pn_segment();  // of this thread; the others get it with their stack for signals
}

void cpu_signal_stack(void* stack) {
    u64* top = stack_top(reinterpret_cast<u64>(stack));
    __asm__("movq %%fs:0, %0" : "=r"(top[kHostFs]));  // the C library's first word is its own address
    top[kProgramFs] = top[kNewFs] = 0;
    if (g_through_entry) pn_segment();
}

bool cpu_lost_segment(int sig, ucontext_t* uc) {
    if (sig != SIGSEGV || !t_self || !t_self->teb || host_pc(uc_pc(uc))) return false;
    u64 gs = 0;
    if (!in_x86(uc) && syscall(SYS_arch_prctl, ARCH_GET_GS, &gs) == 0 && gs != t_self->teb) {
        syscall(SYS_arch_prctl, ARCH_SET_GS, t_self->teb);
        return true;
    }
    if (!g_through_entry) return false;
    u64* top = stack_top();
    const u64 fs = t_self->teb + kWowTeb;
    if (in_x86(uc)) {
        if (top[kProgramFs] == fs) return false;
        need_descriptor(fs);
        top[kNewFs] = fs;
        return true;
    }
    // mov fs, r8d in wow64cpu.dll, with a selector that Linux does not have
    const u8* p = gp<u8>(uc_pc(uc));
    if (greg(uc, REG_TRAPNO) != 13 || !AddressSpace::get().readable(uc_pc(uc), 3) || p[0] != 0x41 || p[1] != 0x8E || p[2] != 0xE0) return false;
    uc_pc(uc) += 3;
    need_descriptor(fs);
    top[kNewFs] = fs;
    return true;
}

// Between a CONTEXT of x86 and the registers of 32-bit code, which are the lower halves of the others.
namespace {
constexpr struct { u32 at; u64 Context::*to; } kX86Regs[] = {
    {0x9C, &Context::Rdi}, {0xA0, &Context::Rsi}, {0xA4, &Context::Rbx}, {0xA8, &Context::Rdx}, {0xAC, &Context::Rcx},
    {0xB0, &Context::Rax}, {0xB4, &Context::Rbp}, {0xB8, &Context::Rip}, {0xC4, &Context::Rsp}};
constexpr u32 kX86Eflags = 0xC0, kX86Save = 0x1C, kX86Extended = 0xCC, kX86Integer = 0xB4;
}  // namespace

bool cpu_x86_context(Thread& th, u8* to) {
    Context c;
    if (!nt_success(thread_context(th, c)) || c.SegCs != 0x23) return false;
    auto put = [&](u32 at, u32 v) { std::memcpy(to + at, &v, 4); };
    for (auto& r : kX86Regs) put(r.at, static_cast<u32>(c.*r.to));
    put(kX86Eflags, c.EFlags);
    put(0x8C, 0x2B), put(0x90, 0x53), put(0x94, 0x2B), put(0x98, 0x2B), put(0xBC, 0x23), put(0xC8, 0x2B);
    std::memcpy(to + kX86Extended, c.FltSave, sizeof c.FltSave);
    std::memcpy(to + kX86Extended + 24, &c.MxCsr, 4);
    // FSAVE's form of the same x87 registers.
    const u8* f = c.FltSave;
    u16 cw, sw;
    std::memcpy(&cw, f, 2), std::memcpy(&sw, f + 2, 2);
    u32 tags = 0;
    for (int i = 0; i < 8; ++i)
        if (!(f[4] >> i & 1)) tags |= 3u << 2 * i;  // empty; the others count as numbers
    put(kX86Save, 0xFFFF0000 | cw), put(kX86Save + 4, 0xFFFF0000 | sw), put(kX86Save + 8, 0xFFFF0000 | tags);
    std::memcpy(to + kX86Save + 12, f + 8, 16);
    for (int i = 0; i < 8; ++i) std::memcpy(to + kX86Save + 28 + 10 * i, f + 32 + 16 * i, 10);
    return true;
}

bool cpu_set_x86_context(Thread& th, const u8* from) {
    Context c;
    if (!nt_success(thread_context(th, c)) || c.SegCs != 0x23) return false;
    u32 flags;
    std::memcpy(&flags, from, 4);
    auto get = [&](u32 at) { u32 v; std::memcpy(&v, from + at, 4); return v; };
    for (auto& r : kX86Regs)
        if (flags & (r.at < kX86Integer ? 2 : 1)) c.*r.to = get(r.at);
    if (flags & 1) c.EFlags = get(kX86Eflags);
    if (flags & 0x20) std::memcpy(c.FltSave, from + kX86Extended, sizeof c.FltSave), c.MxCsr = get(kX86Extended + 24);
    c.ContextFlags = CONTEXT_FULL;
    return nt_success(set_thread_context(th, c));
}

// ---- faults -------------------------------------------------------------------------------

namespace {
constexpr int kDivide = 0, kDebug = 1, kGeneral = 13, kPage_ = 14;  // the processor's numbers for exceptions
int trap_number(ucontext_t* uc) { return static_cast<int>(greg(uc, REG_TRAPNO)); }
u32 trap_error(ucontext_t* uc) { return static_cast<u32>(greg(uc, REG_ERR)); }
// `int n`, which only Windows' kernel lets a program do: the error code has the number.
int interrupt_number(ucontext_t* uc) { return trap_number(uc) == kGeneral && (trap_error(uc) & 7) == 2 ? static_cast<int>(trap_error(uc) >> 3) : -1; }
}  // namespace

void cpu_describe(int sig, const siginfo_t* si, ucontext_t* uc, Fault& f) {
    f.at = reinterpret_cast<u64>(si->si_addr);
    if (sig != SIGSEGV) return;
    if (trap_number(uc) != kPage_) {  // an address that is none: the processor does not say which
        f.at = ~0ull;
        return;
    }
    f.write = trap_error(uc) & 2;
    f.execute = trap_error(uc) & 16;
}

bool cpu_service_fault(int sig, ucontext_t* uc) {
    // 335 is a call of Linux' own since 6.11, uretprobe, which no filter sees and which is a SIGILL for whoever is no probe. ntdll.dll has
    // other numbers in its place (image.cpp); this is for programs that call Windows themselves.
    if (sig == SIGILL && !host_pc(uc_pc(uc)) && trap_number(uc) != 6) {
        const u8* p = gp<u8>(uc_pc(uc) - 2);
        if (p[0] == 0x0F && p[1] == 0x05) return greg(uc, REG_RAX) = 335, true;
    }
    if (sig != SIGSEGV || host_pc(uc_pc(uc)) || interrupt_number(uc) != 0x2E) return false;
    uc_pc(uc) += 2;
    return true;
}

bool cpu_service(ucontext_t* uc, u32& number) {
    const u8* p = gp<u8>(uc_pc(uc) - 2);
    if (!(p[0] == 0x0F && p[1] == 0x05) && !(p[0] == 0xCD && p[1] == 0x2E)) return false;
    number = static_cast<u32>(uc_result(uc)) & 0xFFFF;
    return true;
}

bool cpu_misses_calls() { return false; }
volatile u64 g_probe;
void cpu_leave_patches(ucontext_t*, bool) {}
bool cpu_translated_write(ucontext_t*, u64) { return false; }
void cpu_before_return(ucontext_t*) {}
void cpu_after_stop(ucontext_t*) {}
bool cpu_standing() { return false; }
bool cpu_stand_fault(const siginfo_t*, int, u64) { return false; }
u32* doorbell(const Thread&) { return nullptr; }
bool translating(const Thread&, ucontext_t*) { return false; }
bool cpu_going_to_translator(ucontext_t*) { return false; }
int set_signal_stack_old(const stack_t&) { return errno = EINVAL, -1; }  // Linux for x64 has had SS_AUTODISARM since 4.7

bool cpu_pass_over(ucontext_t* uc) {
    Instruction in;
    const u64 pc = uc_pc(uc);
    if (!decode_x64(gp<u8>(pc), in) || !in.memory) return false;
    if (in.to_register >= 0) {
        static constexpr int kRegs[] = {REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI,
                                        REG_R8, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15};
        u64& r = greg(uc, kRegs[in.to_register]);
        if (in.size >= 4) r = 0;
        else if (in.high_byte) greg(uc, kRegs[in.to_register - 4]) &= ~0xFF00ull;
        else r &= ~((1ull << 8 * in.size) - 1);
    }
    if (in.to_vector >= 0)
        if (u8* fp = fp_state(uc)) {
            if (in.to_vector < 16) std::memset(fp + 160 + 16 * in.to_vector, 0, 16);
            if (const Extended x = extended(uc); x.header && in.vex && in.to_vector < 16 && (x.features & 4))
                std::memset(x.header + cpu_x64().at[2] - kLegacy + 16 * in.to_vector, 0, 16);
        }
    if (in.string) {  // the rest of a copy or fill is passed over as a whole
        const u64 n = in.repeated ? std::exchange(greg(uc, REG_RCX), 0) : 1;
        const i64 step = static_cast<i64>(n * in.size) * (greg(uc, REG_EFL) & 0x400 ? -1 : 1);
        if (in.string & 1) greg(uc, REG_RDI) += static_cast<u64>(step);
        if (in.string & 2) greg(uc, REG_RSI) += static_cast<u64>(step);
        if (in.string == 4) greg(uc, REG_RDI) += static_cast<u64>(step), greg(uc, REG_EFL) |= 0x40;  // scas: found
    }
    uc_pc(uc) += in.length;
    return true;
}

void cpu_exception(ucontext_t* uc, Fault& f) {
    const u64 pc = uc_pc(uc);
    ExceptionRecord rec{};
    rec.ExceptionAddress = pc;
    auto access = [&](u64 kind, u64 at) {
        rec.ExceptionCode = f.guarded ? st::GUARD_PAGE_VIOLATION : st::ACCESS_VIOLATION;
        rec.NumberParameters = 2;
        rec.ExceptionInformation[0] = kind;
        rec.ExceptionInformation[1] = at;
    };
    const u8* code = AddressSpace::get().readable(pc, 1) ? gp<u8>(pc) : nullptr;
    switch (f.sig) {
        case SIGSEGV:
            if (const int n = interrupt_number(uc); n >= 0) {
                if (n == 0x29) {  // __fastfail(code in rcx)
                    logf("[fastfail] code %llu at pc=%llx on thread %d", (unsigned long long)greg(uc, REG_RCX), (unsigned long long)pc, (int)gettid());
                    dump_state(uc, 0);
                    crash_ends(uc, crash_fast_fail(greg(uc, REG_RCX)).c_str(), 0xC0000409);
                    exit_process(0xC0000409);
                }
                if (n == 0x2C) {
                    rec.ExceptionCode = 0xC0000420;  // STATUS_ASSERTION_FAILURE
                    uc_pc(uc) += 2;
                    break;
                }
                if (n == 0x2D) {  // DebugPrint and the like, which nobody listens to: it goes on behind the int 3 that follows
                    uc_pc(uc) += code && AddressSpace::get().readable(pc, 3) && code[2] == 0xCC ? 3 : 2;
                    return;
                }
                access(0, ~0ull);
                break;
            }
            if (trap_number(uc) == kGeneral && code && privileged_x64(code)) {
                rec.ExceptionCode = 0xC0000096;  // STATUS_PRIVILEGED_INSTRUCTION
                break;
            }
            access(f.execute ? 8 : f.write, f.at);
            if (f.grown == StackGrowth::Overflow) rec.ExceptionCode = st::STACK_OVERFLOW;
            break;
        case SIGBUS:
            if (f.code == BUS_ADRALN) rec.ExceptionCode = st::DATATYPE_MISALIGNMENT;
            else access(0, f.at);  // a file that has become shorter
            break;
        case SIGILL:
            rec.ExceptionCode = st::ILLEGAL_INSTRUCTION;
            break;
        case SIGFPE:
            if (trap_number(uc) == kDivide) {
                // The quotient may only be too large.
                rec.ExceptionCode = divides_by_zero(uc) ? st::INTEGER_DIVIDE_BY_ZERO : 0xC0000095;
            } else {
                switch (f.code) {
                    case FPE_FLTDIV: rec.ExceptionCode = 0xC000008E; break;
                    case FPE_FLTOVF: rec.ExceptionCode = 0xC0000091; break;
                    case FPE_FLTUND: rec.ExceptionCode = 0xC0000093; break;
                    case FPE_FLTRES: rec.ExceptionCode = 0xC000008F; break;
                    default: rec.ExceptionCode = 0xC0000090; break;  // STATUS_FLOAT_INVALID_OPERATION
                }
                // What a vector instruction reports has a code of its own.
                if (trap_number(uc) == 19) rec.ExceptionCode = 0xC00002B5, rec.NumberParameters = 2, rec.ExceptionInformation[1] = *reinterpret_cast<u32*>(fp_state(uc) + 24);
            }
            break;
        case SIGTRAP:
            if (debug_breakpoint(uc)) return;
            if (trap_number(uc) == kDebug) {
                rec.ExceptionCode = 0x80000004;  // STATUS_SINGLE_STEP
                break;
            }
            rec.ExceptionCode = st::BREAKPOINT;
            rec.NumberParameters = 1;
            rec.ExceptionAddress = --uc_pc(uc);  // Linux is behind the int 3, Windows at it
            break;
    }
    // Windows' names for the two while a processor's 32-bit mode is on.
    if (static_cast<u16>(greg(uc, REG_CSGSFS)) == 0x23) {
        if (rec.ExceptionCode == st::BREAKPOINT) rec.ExceptionCode = 0x4000001F;  // STATUS_WX86_BREAKPOINT
        if (rec.ExceptionCode == 0x80000004) rec.ExceptionCode = 0x4000001E;      // STATUS_WX86_SINGLE_STEP
    }
    if (g_verbose >= 1) {
        logf("[exception] %08x at pc=%llx (%s %llx), trap %d error %x", rec.ExceptionCode, (unsigned long long)pc, f.execute ? "execute" : f.write ? "write" : "read",
             (unsigned long long)f.at, trap_number(uc), trap_error(uc));
        if (g_verbose >= 2) dump_state(uc, f.sig == SIGSEGV ? f.at : 0);
    }
    crash_seen(uc, rec);
    raise_exception(uc, rec);
}

// ---- into the program ---------------------------------------------------------------------

void cpu_thread_init(Thread& th) {
    if (syscall(SYS_arch_prctl, ARCH_SET_GS, th.teb) != 0) fatal("the TEB cannot be set: %s", strerror(errno));
}

void cpu_first_context(Context& c, const Thread& th) {
    std::memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_FULL | CONTEXT_SEGMENTS;
    c.SegCs = 0x33;
    c.SegSs = c.SegDs = c.SegEs = c.SegGs = 0x2B;
    c.SegFs = 0x53;
    c.EFlags = 0x200;
    c.Rip = g_ntdll.RtlUserThreadStart;
    c.Rcx = th.start;
    c.Rdx = th.param;
    c.Rsp = th.stack_base - 0x28;  // as if it had been called
    c.MxCsr = 0x1F80;
    c.FltSave[0] = 0x7F, c.FltSave[1] = 0x02;
    std::memcpy(c.FltSave + 24, &c.MxCsr, 4);
}

namespace {
enum { kRcx, kRdx, kR8, kR9, kRbp, kRsp, kRip, kFs, kEntryRegs };
}

// The arguments for KiUserCallbackDispatcher are behind the room for its callee's four, and then a machine frame.
u64 cpu_callback_stack(Call& c, u32 api, const void* in, u32 len) {
    const u64 buf = align_down(c.sp() - 0x40 - align_up(len, 16), 16), sp = buf - 0x60;
    if (!AddressSpace::get().writable(sp, c.sp() - sp)) return 0;
    if (len) std::memcpy(gp<void>(buf), in, len);
    std::memset(gp<void>(sp), 0, 0x60);
    *gp<u64>(sp + 0x20) = buf;
    *gp<u32>(sp + 0x28) = len;
    *gp<u32>(sp + 0x2C) = api;
    const u64 frame[5] = {uc_pc(c.uc), 0x33, greg(c.uc, REG_EFL), c.sp(), 0x2B};
    std::memcpy(gp<void>(sp + 0x30), frame, sizeof frame);
    return sp;
}

void cpu_enter_callback(Call& c, u64 sp) {
    u64 regs[kEntryRegs] = {};
    regs[kRbp] = greg(c.uc, REG_RBP);
    regs[kRsp] = sp;
    regs[kRip] = g_ntdll.KiUserCallbackDispatcher;
    if (g_wow) regs[kFs] = stack_top()[kProgramFs];
    pn_enter(regs);
}

// The return address of a guest_call: hands rax back through NtCallbackReturn.
static u64 guest_return_stub() {
    static u64 stub = [] {
        u64 base = 0, size = kPage;
        auto& as = AddressSpace::get();
        if (!nt_success(as.allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))) fatal("no memory for the guest call stub");
        const u32 number = syscall_number("NtCallbackReturn");
        u8 code[] = {0x50,                          // push rax
                     0x49, 0x89, 0xE2,              // mov r10, rsp
                     0xBA, 8, 0, 0, 0,              // mov edx, 8
                     0x45, 0x31, 0xC0,              // xor r8d, r8d
                     0xB8, 0, 0, 0, 0,              // mov eax, number
                     0x0F, 0x05, 0xCC};             // syscall; int 3
        std::memcpy(code + 13, &number, 4);
        std::memcpy(gp<void>(base), code, sizeof code);
        u32 old = 0;
        as.protect(base, size, PAGE_EXECUTE_READ, old);
        return base;
    }();
    return stub;
}

void cpu_enter_function(Call& c, u64 fn, std::initializer_list<u64> args) {
    const u64 more = args.size() > 4 ? args.size() - 4 : 0;
    const u64 sp = align_down(c.sp() - 0x100 - more * 8, 16) - 8;
    *gp<u64>(sp) = guest_return_stub();
    u64 regs[kEntryRegs] = {};
    size_t i = 0;
    for (u64 a : args) {
        if (i < 4) regs[i] = a;
        else *gp<u64>(sp + 8 + i * 8) = a;
        ++i;
    }
    regs[kRbp] = greg(c.uc, REG_RBP);
    regs[kRsp] = sp;
    regs[kRip] = fn;
    if (g_wow) regs[kFs] = stack_top()[kProgramFs];
    pn_enter(regs);
}

void cpu_enter_thread(Thread&, const Context& first) {
    // The thread starts in LdrInitializeThunk with a CONTEXT on its stack that NtContinue later resumes at RtlUserThreadStart.
    const u64 at = align_down(first.Rsp - sizeof(Context), 16);
    std::memcpy(gp<void>(at), &first, sizeof first);
    u64 regs[kEntryRegs] = {};
    regs[kRcx] = at;
    regs[kRdx] = g_ntdll.base;
    regs[kRsp] = at - 0x28;
    *gp<u64>(at - 0x28) = 0;
    regs[kRip] = g_ntdll.LdrInitializeThunk;
    pn_enter(regs);
}

}  // namespace pn
#endif
