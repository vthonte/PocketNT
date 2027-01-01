// The ARM64 part of trap.cpp: registers, exceptions, and what Windows' translators for x64 and x86 need.
#ifdef __aarch64__
#include <asm/sigcontext.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <string>

#include "crash.hpp"
#include "boot.hpp"
#include "cpu.hpp"
#include "debug.hpp"
#include "image.hpp"
#include "linux.hpp"
#include "log.hpp"
#include "oldcpu.hpp"
#include "syscall.hpp"
#include "thread.hpp"
#include "unaligned.hpp"
#include "vm.hpp"

extern "C" [[noreturn]] void pn_enter(const uint64_t* regs);

namespace pn {

// ---- register state -------------------------------------------------------------------

static fpsimd_context* fpsimd_of(ucontext_t* uc) {
    auto* p = reinterpret_cast<u8*>(uc->uc_mcontext.__reserved);
    auto* end = p + sizeof(uc->uc_mcontext.__reserved);
    while (p + sizeof(_aarch64_ctx) <= end) {
        auto* h = reinterpret_cast<_aarch64_ctx*>(p);
        if (!h->magic || !h->size) return nullptr;
        if (h->magic == FPSIMD_MAGIC) return reinterpret_cast<fpsimd_context*>(h);
        p += h->size;
    }
    return nullptr;
}

static u64 fault_esr(ucontext_t* uc) {
    auto* p = reinterpret_cast<u8*>(uc->uc_mcontext.__reserved);
    auto* end = p + sizeof(uc->uc_mcontext.__reserved);
    while (p + sizeof(_aarch64_ctx) <= end) {
        auto* h = reinterpret_cast<_aarch64_ctx*>(p);
        if (!h->magic || !h->size) return 0;
        if (h->magic == ESR_MAGIC) return reinterpret_cast<esr_context*>(h)->esr;
        p += h->size;
    }
    return 0;
}

void context_from_uc(const ucontext_t* ucc, Context& c) {
    auto* uc = const_cast<ucontext_t*>(ucc);
    std::memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_FULL;
    c.Cpsr = static_cast<u32>(uc->uc_mcontext.pstate);
    for (int i = 0; i < 31; ++i) c.X[i] = uc->uc_mcontext.regs[i];
    c.Sp = uc->uc_mcontext.sp;
    c.Pc = uc->uc_mcontext.pc;
    if (auto* f = fpsimd_of(uc)) {
        std::memcpy(c.V, f->vregs, sizeof(c.V));
        c.Fpcr = f->fpcr;
        c.Fpsr = f->fpsr;
    }
}

void context_to_uc(const Context& c, ucontext_t* uc) {
    u32 fl = c.ContextFlags;
    if ((fl & CONTEXT_INTEGER) == CONTEXT_INTEGER)
        for (int i = 0; i < 29; ++i)
            if (i != 18) uc->uc_mcontext.regs[i] = c.X[i];  // x18 is the TEB and belongs to the kernel
    if ((fl & CONTEXT_CONTROL) == CONTEXT_CONTROL) {
        uc->uc_mcontext.regs[29] = c.X[29];
        uc->uc_mcontext.regs[30] = c.X[30];
        uc->uc_mcontext.sp = c.Sp;
        uc->uc_mcontext.pc = c.Pc;
        // Only the condition flags come from user mode.
        uc->uc_mcontext.pstate = (uc->uc_mcontext.pstate & ~0xF0000000ull) | (c.Cpsr & 0xF0000000u);
    }
    const bool all = (fl & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT;
    if (all || (fl & CONTEXT_FLOATING_POINT_X64) == CONTEXT_FLOATING_POINT_X64) {
        if (auto* f = fpsimd_of(uc)) {
            std::memcpy(f->vregs, c.V, all ? sizeof(c.V) : sizeof(c.V) / 2);
            f->fpcr = c.Fpcr;
            f->fpsr = c.Fpsr;
        }
    }
}

static thread_local u64 t_fallback_scs[256];
u64* host_x18() { return t_self ? t_self->host_scs : t_fallback_scs; }

// ---- exceptions ---------------------------------------------------------------------------

void raise_exception(ucontext_t* uc, const ExceptionRecord& rec) {
    Context ctx;
    context_from_uc(uc, ctx);
    u64 sp = align_down(ctx.Sp - 0x450, 16);
    if (!AddressSpace::get().writable(sp, 0x450)) {
        logf("[exception] %08x at %llx: no room on the stack, terminating", rec.ExceptionCode,
             (unsigned long long)rec.ExceptionAddress);
        dump_state(uc, 0);
        crash_ends(uc, "ended by an exception, with no room left on its stack:", rec.ExceptionCode, &rec);
        exit_process(rec.ExceptionCode);
    }
    std::memcpy(gp<void>(sp), &ctx, sizeof(ctx));
    *gp<u64>(sp + 0x390) = ctx.Sp;  // machine frame
    *gp<u64>(sp + 0x398) = ctx.Pc;
    std::memcpy(gp<void>(sp + 0x3B0), &rec, sizeof(rec));
    uc->uc_mcontext.sp = sp;
    uc->uc_mcontext.pc = g_ntdll.KiUserExceptionDispatcher;
}

extern std::atomic<u32> g_faults[3];

// The translator keeps x64's memory order with ARM64's ordered loads and stores, and does x64's exchanges with ARM64's atomic
// instructions. Both need aligned addresses where x64 does not. Done here, such an access costs one signal, and not a round
// through the program's exception handling.
static bool run_unaligned(ucontext_t* uc) {
    g_faults[0].fetch_add(1, std::memory_order_relaxed);
    auto& m = uc->uc_mcontext;
    const u32 w = *gp<u32>(m.pc), size = w >> 30, n = w >> 5 & 31, t = w & 31;
    i64 off = 0;
    bool load, is_signed = false, wide = true;
    if ((w & 0x3FBFFC00) == 0x089FFC00) {  // STLR, LDAR
        load = w >> 22 & 1;
    } else if ((w & 0x3FFFFC00) == 0x38BFC000) {  // LDAPR
        load = true;
    } else if ((w & 0x3F200C00) == 0x19000000) {  // STLUR, LDAPUR and the ones that extend the sign
        const u32 opc = w >> 22 & 3;
        if (opc == 3 && size > 1) return false;
        if (opc == 2 && size == 3) return false;
        load = opc != 0, is_signed = opc > 1, wide = opc != 3;
        off = static_cast<i64>(static_cast<u64>(w >> 12 & 0x1FF) << 55) >> 55;
    } else {
        return has_detour(m.pc) || run_stopped_store(uc) || run_unaligned_exclusive(uc) || run_unaligned_atomic(uc);
    }
    const u64 at = (n == 31 ? m.sp : m.regs[n]) + static_cast<u64>(off), bytes = 1ull << size;
    auto& as = AddressSpace::get();
    if (load ? !as.readable(at, bytes) : !as.writable(at, bytes)) return false;
    u64 v = 0;
    if (load) {
        std::memcpy(&v, gp<void>(at), bytes);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (is_signed) v = static_cast<u64>(static_cast<i64>(v << (64 - 8 * bytes)) >> (64 - 8 * bytes));
        if (!wide) v = static_cast<u32>(v);
        if (t != 31) m.regs[t] = v;
    } else {
        if (t != 31) v = m.regs[t];
        std::atomic_thread_fence(std::memory_order_release);
        std::memcpy(gp<void>(at), &v, bytes);
    }
    if (g_ec || g_wow) unaligned_again(m.pc);
    m.pc += 4;
    return true;
}

// x64's locked instructions work at any address, ARM64's atomic ones only within 16 bytes. Where one would reach beyond, the
// translator asks the kernel, with brk #0xF800 + log2 of the size: x0 is the address, and the new value is
// ((old & ~x4) ^ x3) + x2, or with x1 = 1, x2 if the old one is x3. The old value goes back in x0, or the new one with
// x1 = 2. (Seen by running each of them.)
static bool run_split_lock(ucontext_t* uc, u32 size) {
    auto& r = uc->uc_mcontext.regs;
    const u64 at = r[0], bytes = 1ull << size;
    if (!AddressSpace::get().writable(at, bytes)) return false;
    u64 old = 0;
    SplitLock lock;
    std::memcpy(&old, gp<void>(at), bytes);
    const u64 mask = ~0ull >> (64 - 8 * bytes);
    const bool differs = r[1] == 1 && old != (r[3] & mask);
    const u64 now = r[1] == 1 ? r[2] : ((old & ~r[4]) ^ r[3]) + r[2];
    if (!differs) std::memcpy(gp<void>(at), &now, bytes);
    r[0] = r[1] == 2 ? now & mask : old;
    uc->uc_mcontext.pc += 4;
    return true;
}

// In an x64 program: when the thread is to go on in x64 code, the translator takes it there.
static void to_emulator(ucontext_t* uc) {
    if (!g_ec || ec_native(uc->uc_mcontext.pc) || !g_ntdll.KiUserEmulationDispatcher) return;
    Context ctx;
    context_from_uc(uc, ctx);
    const u64 sp = align_down(ctx.Sp - sizeof(Context), 16);
    std::memcpy(gp<void>(sp), &ctx, sizeof ctx);
    uc->uc_mcontext.sp = sp;
    uc->uc_mcontext.pc = g_ntdll.KiUserEmulationDispatcher;
}

bool deliver_apc(ucontext_t* uc, u64 x0) {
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
    ctx.X[0] = x0;
    u64 sp = align_down(ctx.Sp - (0x30 + sizeof(Context)), 16);
    std::memset(gp<void>(sp), 0, 0x30);
    *gp<u64>(sp + 0x00) = apc.routine;
    *gp<u64>(sp + 0x08) = apc.arg1;
    *gp<u64>(sp + 0x10) = apc.arg2;
    *gp<u64>(sp + 0x18) = apc.arg3;
    *gp<u32>(sp + 0x20) = 1;  // the context resumes with alerts tested again
    std::memcpy(gp<void>(sp + 0x30), &ctx, sizeof(ctx));
    uc->uc_mcontext.sp = sp;
    uc->uc_mcontext.pc = g_ntdll.KiUserApcDispatcher;
    return true;
}

void dump_registers(ucontext_t* uc) {
    auto& m = uc->uc_mcontext;
    logf("  lr=%llx sp=%llx", (unsigned long long)m.regs[30], (unsigned long long)m.sp);
    for (int r = 0; r < 31; r += 4)
        logf("  x%-2d %016llx %016llx %016llx %016llx", r, (unsigned long long)m.regs[r],
             (unsigned long long)m.regs[r + 1], (unsigned long long)(r + 2 < 31 ? m.regs[r + 2] : 0),
             (unsigned long long)(r + 3 < 31 ? m.regs[r + 3] : 0));
}

void dump_state(ucontext_t* uc, u64 addr) {
    MemInfo mi;
    if (addr && AddressSpace::get().query(addr, mi))
        logf("  memory at %llx: base %llx alloc %llx size %llx state %x protect %x type %x",
             (unsigned long long)addr, (unsigned long long)mi.BaseAddress,
             (unsigned long long)mi.AllocationBase, (unsigned long long)mi.RegionSize, mi.State,
             mi.Protect, mi.Type);
    auto& m = uc->uc_mcontext;
    u64 mask = AddressSpace::get().limit() - 1;
    u64 fp = m.regs[29];
    std::string bt;
    for (int k = 0; k < 32 && fp && AddressSpace::get().readable(fp, 16); ++k) {
        char b[24];
        std::snprintf(b, sizeof(b), " %llx", (unsigned long long)(*gp<u64>(fp + 8) & mask));
        bt += b;
        fp = *gp<u64>(fp);
    }
    logf("  backtrace: lr=%llx%s", (unsigned long long)(m.regs[30] & mask), bt.c_str());
    for (int r = 0; r < 31; r += 4)
        logf("  x%-2d %016llx %016llx %016llx %016llx", r, (unsigned long long)m.regs[r],
             (unsigned long long)m.regs[r + 1], (unsigned long long)(r + 2 < 31 ? m.regs[r + 2] : 0),
             (unsigned long long)(r + 3 < 31 ? m.regs[r + 3] : 0));
    if (g_wow) {
        u64 esp = m.regs[28];  // xtajit.dll has ESP there; in a system call it is in what wow64.dll keeps
        if (const u64 cpu = t_self && t_self->teb ? *gp<u64>(t_self->teb + 0x1488) : 0; (esp < 0x10000 || esp >> 32 || !AddressSpace::get().readable(esp, 0x800)) && cpu)
            esp = *gp<u32>(cpu + 4 + 0xC4);
        std::string calls;  // what may be return addresses
        for (u32 i = 0, n = 0; i < 0x400 && n < 48; ++i) {
            if (!(i & 0x3F) && !AddressSpace::get().readable(esp + i * 4, 0x100)) break;
            const u32 v = gp<u32>(esp)[i];
            MemInfo at;
            if (v < 0x10000 || !AddressSpace::get().query(v, at) || !(at.Protect & 0xF0)) continue;
            char one[16];
            std::snprintf(one, sizeof one, " %x", v);
            calls += one, ++n;
        }
        logf("  32-bit: esp=%llx, calls%s", (unsigned long long)esp, calls.c_str());
    }
    // At -vv, the memory x0, x1, x19 and x20 point at (often the object being worked on).
    if (g_verbose >= 2)
        for (int n : {0, 1, 19, 20}) {
            if (!AddressSpace::get().readable(m.regs[n], 0x100)) continue;
            for (u64 o = 0; o < (n == 19 ? 0x100 : 0x40); o += 0x20) {
                const u32* q = gp<u32>(m.regs[n] + o);
                logf("  [x%d+%02llx] %08x %08x %08x %08x %08x %08x %08x %08x", n, (unsigned long long)o, q[0], q[1], q[2],
                     q[3], q[4], q[5], q[6], q[7]);
            }
        }
}

// ntdll.dll waits a random time between two looks at a lock, and takes the cycle counter's last bits for it: (cycles & (n - 1)) + n. That
// counter is a signal here, and threads that want the same locks come to it 30,000 times a second. The last bits of the timer's
// counter, which can be read, are as good; whoever wants to know the cycles goes on getting them.
static void random_from_timer(u64 pc, u32 mrs) {
    static std::atomic<u32> seen{0};
    if (seen.fetch_add(1, std::memory_order_relaxed) % 16 != 15 || !AddressSpace::get().readable(pc, 12)) return;
    const u32 less = *gp<u32>(pc + 4), both = *gp<u32>(pc + 8), n = less & 31, rt = mrs & 31;
    if ((less & 0xFFFFFC00) != 0x51000400) return;                                      // sub wN, w?, #1
    if (both != (0x0A000000 | rt << 16 | n << 5 | n) && both != (0x0A000000 | n << 16 | rt << 5 | n)) return;  // and wN, wN, wT
    change_code(pc, 0xD53BE040 | rt);                                                     // mrs xT, CNTVCT_EL0
}

// Windows lets user mode read (and a few runtimes write/probe) several ARM64 system registers
// that Linux traps with SIGILL. MRS is 1101 0101 0011 op0(1) op1(3) CRn(4) CRm(4) op2(3) Rt(5)
// and MSR is 1101 0101 0001 op0(1) op1(3) CRn(4) CRm(4) op2(3) Rt(5).
static bool emulate_sysreg(ucontext_t* uc) {
    u64 pc = uc->uc_mcontext.pc;
    if (!AddressSpace::get().readable(pc, 4)) return false;
    u32 insn = *gp<u32>(pc);
    if (on_linux()) {
        const u32 real = linux_counter(insn);
        if (real == insn && (insn & 0xFFDFF000) == 0xD51B9000 && linux_no_counter())
            fatal("[trap] the instruction %08x at %llx was not replaced", insn, (unsigned long long)pc);
        insn = real;
    }
    const u32 op = insn & 0xFFF00000;
    const u32 sysreg = (insn >> 5) & 0x7FFF;  // o0:op1:CRn:CRm:op2
    const u32 rt = insn & 0x1F;
    if (op == 0xD5100000) {  // MSR: ignore writes to EL0 PMU registers instead of faulting
        switch (sysreg) {
            case 0x5CE0:  // PMCR_EL0
            case 0x5CE1:  // PMCNTENSET_EL0
            case 0x5CE2:  // PMCNTENCLR_EL0
            case 0x5CE3:  // PMOVSCLR_EL0
            case 0x5CE4:  // PMSWINC_EL0
            case 0x5CE5:  // PMSELR_EL0
            case 0x5CE8:  // PMCCNTR_EL0
            case 0x5CE9:  // PMXEVTYPER_EL0
            case 0x5CEA:  // PMXEVCNTR_EL0
            case 0x5CF0:  // PMUSERENR_EL0
            case 0x5CF3:  // PMOVSSET_EL0
                uc->uc_mcontext.pc = pc + 4;
                return true;
            default:
                return false;
        }
    }
    if (op != 0xD5300000) return false;  // MRS
    u64 value;
    switch (sysreg) {
        case 0x5CE8:  // PMCCNTR_EL0 (S3_3_C9_C13_0), the cycle counter: 2 GHz, as the cycles of threads and processes are
            value = interrupt_time_100ns() * 200;
            random_from_timer(pc, insn);
            break;
        case 0x5F01:  // CNTPCT_EL0 (S3_3_C14_C0_1): some kernels restrict physical counter access
        case 0x5F02:  // CNTVCT_EL0 (S3_3_C14_C0_2)
            asm volatile("mrs %0, cntvct_el0" : "=r"(value));
            break;
        case 0x5F00:  // CNTFRQ_EL0 (S3_3_C14_C0_0)
        case 0x4708:  // CNTKCTL_EL1 (S3_0_C14_C1_0), which stands in its place where a core does not say it (counter.hpp)
            value = counter_frequency();
            break;
        case 0x5CE0:  // PMCR_EL0 (S3_3_C9_C12_0)
        case 0x5CE1:  // PMCNTENSET_EL0 (S3_3_C9_C12_1)
        case 0x5CE2:  // PMCNTENCLR_EL0 (S3_3_C9_C12_2)
        case 0x5CE3:  // PMOVSCLR_EL0 (S3_3_C9_C12_3)
        case 0x5CE5:  // PMSELR_EL0 (S3_3_C9_C12_5)
        case 0x5CE6:  // PMCEID0_EL0 (S3_3_C9_C12_6)
        case 0x5CE7:  // PMCEID1_EL0 (S3_3_C9_C12_7)
        case 0x5CE9:  // PMXEVTYPER_EL0 (S3_3_C9_C13_1)
        case 0x5CEA:  // PMXEVCNTR_EL0 (S3_3_C9_C13_2)
        case 0x5CF0:  // PMUSERENR_EL0 (S3_3_C9_C14_0)
        case 0x5CF3:  // PMOVSSET_EL0 (S3_3_C9_C14_3)
            value = 0;
            break;
        default:
            return false;
    }
    if (rt != 31) uc->uc_mcontext.regs[rt] = value;
    uc->uc_mcontext.pc = pc + 4;
    return true;
}

// The kernel does the work of an instruction this processor does not have (oldcpu.hpp). A fault meanwhile is the program's.
struct Stand {
    Jump back;
    int sig = 0, code = 0;
    u64 addr = 0;
};
static thread_local Stand* t_stand = nullptr;

bool cpu_stand_fault(const siginfo_t* si, int sig, u64 at) {
    Stand* s = t_stand;
    if (!s || (sig != SIGSEGV && sig != SIGBUS)) return false;
    s->sig = sig, s->code = si->si_code, s->addr = at;
    jump_back(s->back);
}
bool cpu_standing() { return t_stand; }

// A write to a page whose code Windows' translator has translated. It handles this exception, and the write is done again.
static void raise_code_written(ucontext_t* uc, u64 addr) {
    ExceptionRecord rec{};
    rec.ExceptionCode = 0xC0000006;  // STATUS_IN_PAGE_ERROR
    rec.ExceptionAddress = uc->uc_mcontext.pc;
    rec.NumberParameters = 3;
    rec.ExceptionInformation[0] = 1;
    rec.ExceptionInformation[1] = addr;
    rec.ExceptionInformation[2] = 0xFFFFFFFFC0000723ull;  // STATUS_EXECUTABLE_MEMORY_WRITE, a signed number
    if (g_verbose >= 2) logf("[exception] translated code written at %llx, pc=%llx", (unsigned long long)addr, (unsigned long long)rec.ExceptionAddress);
    raise_exception(uc, rec);
}

// Of what the kernel wrote to for the program the translator hears afterwards, one page after the other.
static void tell_translator(ucontext_t* uc) {
    if (!t_self || t_self->wrote_code.empty()) return;
    const u64 page = t_self->wrote_code.back();
    t_self->wrote_code.pop_back();
    raise_code_written(uc, page);
}

// The kernel read or wrote for the program where there is no memory (see pass_over in trap.cpp): as if there were zeros. Exclusive
// and atomic accesses are not passed over.
bool cpu_pass_over(ucontext_t* uc) {
    auto& m = uc->uc_mcontext;
    const u32 w = *gp<u32>(m.pc), size = w >> 30, n = w >> 5 & 31, t = w & 31;
    const bool vector = w >> 26 & 1;
    i64 step = 0;  // what the address register moves by
    bool load = false;
    u32 t2 = 31, registers = 1;
    bool pair = false;
    if ((w & 0xFFFFFFE0) == 0xD50B7420) {  // DC ZVA, of memset
    } else if ((w & 0x3A000000) == 0x28000000) {  // LDP, STP
        load = w >> 22 & 1, pair = true, t2 = w >> 10 & 31;
        const u32 scale = vector ? 2 + size : 2 + (size >> 1);
        if (w >> 23 & 1) step = (static_cast<i64>(static_cast<u64>(w >> 15 & 0x7F) << 57) >> 57) * (i64{1} << scale);
    } else if ((w & 0x3B000000) == 0x39000000 || (w & 0x3B200000) == 0x38000000 || (w & 0x3B200C00) == 0x38200800) {
        const u32 opc = w >> 22 & 3;
        load = vector ? opc & 1 : opc != 0;
        if ((w & 0x3B200400) == 0x38000400) step = static_cast<i64>(static_cast<u64>(w >> 12 & 0x1FF) << 55) >> 55;
    } else if ((w & 0x3FBFFC00) == 0x089FFC00) {  // STLR, LDAR
        load = w >> 22 & 1;
    } else if ((w & 0xBE000000) == 0x0C000000) {  // LD1 to LD4 and ST1 to ST4, of loops over pixels
        load = w >> 22 & 1;
        const u32 op = w >> 12 & 15, wide = w >> 30 & 1, rm = w >> 16 & 31;
        u32 bytes;
        if (w >> 24 & 1) {  // one element of each register, or one for all of it
            const u32 kind = op >> 2, unit = w >> 10 & 3;
            registers = ((op >> 1 & 1) << 1 | (w >> 21 & 1)) + 1;
            bytes = registers << (kind == 3 ? unit : kind == 2 && unit & 1 ? 3 : kind);
        } else {
            registers = op == 7 ? 1 : op == 8 || op == 10 ? 2 : op == 4 || op == 6 ? 3 : 4;
            bytes = registers * (8u << wide);
        }
        if (w >> 23 & 1) step = rm == 31 ? bytes : static_cast<i64>(m.regs[rm]);
    } else {
        return false;
    }
    if (load && vector) {
        auto* f = fpsimd_of(uc);
        if (!f) return false;
        for (u32 i = 0; i < registers; ++i) f->vregs[(t + i) & 31] = 0;
        if (pair) f->vregs[t2] = 0;
    } else if (load) {
        if (t != 31) m.regs[t] = 0;
        if (t2 != 31) m.regs[t2] = 0;
    }
    if (step) (n == 31 ? m.sp : m.regs[n]) += static_cast<u64>(step);
    m.pc += 4;
    return true;
}

// ---- faults ------------------------------------------------------------------------------------

void cpu_describe(int, const siginfo_t* si, ucontext_t* uc, Fault& f) {
    f.at = reinterpret_cast<u64>(si->si_addr);
    f.write = fault_esr(uc) >> 6 & 1;
    f.execute = f.at == uc->uc_mcontext.pc;
}

bool cpu_service_fault(int sig, ucontext_t* uc) {
    if (!g_untrapped || sig != SIGILL || host_pc(uc->uc_mcontext.pc) || !is_service_call(*gp<u32>(uc->uc_mcontext.pc))) return false;
    uc->uc_mcontext.pc += 4;  // as after an svc
    return true;
}

bool cpu_service(ucontext_t* uc, u32& number) {
    const u64 pc = uc->uc_mcontext.pc;
    const u32 insn = *gp<u32>(pc - 4);
    if (!is_service_call(insn)) return false;
    if (g_untrapped && (insn & 0xFFE0001F) == kSvc) {  // it came here by chance
        static std::atomic<int> told;
        if (told++ < 5) logf("[trap] a system call that was not replaced, at %llx", (unsigned long long)(pc - 4));
    }
    number = insn >> 5 & 0xFFFF;
    return true;
}

void cpu_leave_patches(ucontext_t* uc, bool fault) {
    leave_piece(uc);
    leave_detour(uc, fault);
}

bool cpu_translated_write(ucontext_t* uc, u64 at) {
    if (t_self && t_self->writes_code) {
        AddressSpace::get().mark(at, 1, false);
        return true;
    }
    cpu_leave_patches(uc, true);
    raise_code_written(uc, at);
    return true;
}

void cpu_before_return(ucontext_t* uc) {
    tell_translator(uc);
    to_emulator(uc);
}
void cpu_after_stop(ucontext_t* uc) { to_emulator(uc); }

void cpu_exception(ucontext_t* uc, Fault& f) {
    const u64 pc = uc->uc_mcontext.pc;
    int &sig = f.sig, &code = f.code;
    u64& addr = f.at;
    bool stood = false;
    if ((g_ec || g_wow) && sig == SIGBUS && code == BUS_ADRALN && run_unaligned(uc)) return tell_translator(uc);
    if (sig == SIGILL) {
        Stand s;
        if (JUMP_HERE(s.back, false) == 0) {
            t_stand = &s;
            const u32 raw = *gp<u32>(pc);
            const bool done = run_atomic(uc);
            t_stand = nullptr;
            if (done) {
                if (uc->uc_mcontext.pc == pc + 4) patch_atomic_site(pc, raw);
                if (g_verbose >= 3) logf("[trap] an atomic instruction at %llx, from %llx", (unsigned long long)pc, (unsigned long long)uc->uc_mcontext.regs[30]);
                return tell_translator(uc);
            }
            if (emulate_sysreg(uc)) return tell_translator(uc);
        } else {
            t_stand = nullptr;
            sig = s.sig, code = s.code, addr = s.addr, stood = true;
            f.guarded = sig == SIGSEGV && AddressSpace::get().clear_guard(addr);
        }
    }

    ExceptionRecord rec{};
    rec.ExceptionAddress = pc;
    switch (sig) {
        case SIGSEGV:
        case SIGBUS: {
            if (f.grown == StackGrowth::Overflow) {
                rec.ExceptionCode = st::STACK_OVERFLOW;
            } else if (f.guarded) {
                rec.ExceptionCode = st::GUARD_PAGE_VIOLATION;
            } else if (sig == SIGBUS && code == BUS_ADRALN) {
                rec.ExceptionCode = st::DATATYPE_MISALIGNMENT;
            } else {
                rec.ExceptionCode = st::ACCESS_VIOLATION;
            }
            u64 kind = addr == pc ? 8 : f.write;  // execute, write, read
            if (stood) kind = !atomic_only_reads(*gp<u32>(pc));
            rec.NumberParameters = 2;
            rec.ExceptionInformation[0] = kind;
            rec.ExceptionInformation[1] = addr;
            if (g_verbose >= 1)
                logf("[exception] %s (%s %llx) at pc=%llx",
                     rec.ExceptionCode == st::DATATYPE_MISALIGNMENT ? "unaligned" : "access violation",
                     kind == 1 ? "write" : kind == 8 ? "execute" : "read", (unsigned long long)addr, (unsigned long long)pc);
            if (g_verbose >= 1) {
                MemInfo m;
                if (kind != 8 && AddressSpace::get().query(addr & ~0xFFFull, m))
                    logf("[exception]   there: %s from %llx, %llx bytes, protection %x, of %llx", m.State == MEM_COMMIT ? "memory" : m.State == MEM_RESERVE ? "reserved" : "nothing",
                         (unsigned long long)m.BaseAddress, (unsigned long long)m.RegionSize, m.Protect, (unsigned long long)m.AllocationBase);
            }
            if (g_verbose >= 2) dump_state(uc, addr);
            break;
        }
        case SIGILL:
            // mrs xN, CurrentEL: Windows answers 0. Its own libraries ask as they start, and would handle the exception, but
            // a program that hears of every exception first, such as Java, takes it for its end.
            if (AddressSpace::get().readable(pc, 4) && (*gp<u32>(pc) & ~31u) == 0xD5384240) {
                if (const u32 r = *gp<u32>(pc) & 31; r != 31) uc->uc_mcontext.regs[r] = 0;
                uc->uc_mcontext.pc += 4;
                return;
            }
            rec.ExceptionCode = st::ILLEGAL_INSTRUCTION;
            if (g_verbose >= 2 && AddressSpace::get().readable(pc, 4))
                logf("[exception] illegal instruction %08x at pc=%llx", *gp<u32>(pc), (unsigned long long)pc);
            break;
        case SIGFPE:
            rec.ExceptionCode = st::INTEGER_DIVIDE_BY_ZERO;
            break;
        case SIGTRAP: {
            if ((g_ec || g_wow) && run_stopped_store(uc)) return tell_translator(uc);
            if (debug_breakpoint(uc)) return;
            u32 insn = *gp<u32>(pc);
            u32 imm = (insn & 0xFFE0001F) == 0xD4200000 ? (insn >> 5) & 0xFFFF : 0;
            if (imm == 0xF003) {  // __fastfail(code in x0)
                logf("[fastfail] code %llu at pc=%llx on thread %d", (unsigned long long)uc->uc_mcontext.regs[0],
                     (unsigned long long)pc, (int)gettid());
                dump_state(uc, 0);
                crash_ends(uc, crash_fast_fail(uc->uc_mcontext.regs[0]).c_str(), 0xC0000409);
                exit_process(0xC0000409);
            }
            if (imm == 0xF004) {
                rec.ExceptionCode = st::INTEGER_DIVIDE_BY_ZERO;
                uc->uc_mcontext.pc += 4;
                // Windows' own libraries divide by what they learn of the processor (#461).
                PN_INFO("[exception] divided by zero on processor %d, whose counter has %llu Hz", sched_getcpu(), (unsigned long long)said_frequency());
            } else if (imm == 0xF002) {
                rec.ExceptionCode = 0xC0000420;  // STATUS_ASSERTION_FAILURE
            } else if ((g_ec || g_wow) && imm >= 0xF800 && imm <= 0xF803) {
                if (run_split_lock(uc, imm & 3)) return tell_translator(uc);
                rec.ExceptionCode = st::ACCESS_VIOLATION;
                rec.NumberParameters = 2;
                rec.ExceptionInformation[0] = 1;
                rec.ExceptionInformation[1] = uc->uc_mcontext.regs[0];
            } else if ((g_ec || g_wow) && imm != 0xF000) {  // the translator has some of its own, which are no breakpoints
                rec.ExceptionCode = st::ILLEGAL_INSTRUCTION;
            } else {
                rec.ExceptionCode = st::BREAKPOINT;
                rec.NumberParameters = 1;
            }
            if ((g_ec || g_wow) && (imm == 0xF00E || imm == 0xF00F) && g_verbose >= 1 && g_verbose < 2) {
                // Programs that the translator runs have these by the thousand, which pushed all else out of the log.
                static std::atomic<u32> told;
                const u32 k = told.fetch_add(1, std::memory_order_relaxed);
                if (k < 8) logf("[exception] brk #0x%x at pc=%llx%s", imm, (unsigned long long)pc, k == 7 ? ", more of the translator's are not logged" : "");
            } else if (g_verbose >= 1) {
                logf("[exception] brk #0x%x at pc=%llx", imm, (unsigned long long)pc);
            }
            break;
        }
    }
    crash_seen(uc, rec);
    raise_exception(uc, rec);
}

// ---- into the program ----------------------------------------------------------------------------

std::string cpu_callers(ucontext_t* uc, int most) {
    const u64 mask = AddressSpace::get().limit() - 1;  // without the codes of signed pointers
    u64 fp = uc->uc_mcontext.regs[29];
    char b[24];
    std::snprintf(b, sizeof(b), " %llx", (unsigned long long)(uc->uc_mcontext.regs[30] & mask));
    std::string bt = b;
    for (int k = 0; k < most && fp && AddressSpace::get().readable(fp, 16); ++k) {
        std::snprintf(b, sizeof(b), " %llx", (unsigned long long)(*gp<u64>(fp + 8) & mask));
        bt += b;
        fp = *gp<u64>(fp);
    }
    return bt;
}

void cpu_thread_init(Thread&) {}

void cpu_first_context(Context& c, const Thread& th) {
    std::memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_FULL;
    c.Pc = g_ntdll.RtlUserThreadStart;
    c.X[0] = th.start;
    c.X[1] = th.param;
    c.X[18] = th.teb;
    c.Sp = th.stack_base;
}

void read_context(ucontext_t* uc, u64 from) {
    Context ctx;
    std::memcpy(&ctx, gp<void>(from), sizeof ctx);
    context_to_uc(ctx, uc);
}

void write_context(ucontext_t* uc, u64 to, u32 flags, u64 result) {
    Context cur;
    context_from_uc(uc, cur);
    cur.X[0] = result;
    cur.ContextFlags = flags;
    std::memcpy(gp<void>(to), &cur, sizeof cur);
}

u64 cpu_callback_stack(Call& c, u32 api, const void* in, u32 len) {
    u64 sp = align_down(c.sp() - 0x100 - align_up(len, 16), 16);
    if (!AddressSpace::get().writable(sp, 0x100 + len)) return 0;
    u64 buf = sp + 0x20;
    if (len) std::memcpy(gp<void>(buf), in, len);
    *gp<u64>(sp) = buf;      // KiUserCallbackDispatcher reads InputBuffer, InputLength, ApiNumber
    *gp<u32>(sp + 8) = len;
    *gp<u32>(sp + 12) = api;
    return sp;
}

void cpu_enter_callback(Call& c, u64 sp) {
    u64 regs[33] = {};
    regs[18] = c.th->teb;
    regs[29] = c.x(29);
    regs[31] = sp;
    regs[32] = g_ntdll.KiUserCallbackDispatcher;
    pn_enter(regs);
}

// The return address of a guest_call: hands x0 back through NtCallbackReturn.
static u64 guest_return_stub() {
    static u64 stub = [] {
        u64 base = 0, size = kPage;
        auto& as = AddressSpace::get();
        if (!nt_success(as.allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
            fatal("no memory for the guest call stub");
        u32* p = gp<u32>(base);
        p[0] = 0xF81F0FE0;  // str x0, [sp, #-16]!
        p[1] = 0x910003E0;  // mov x0, sp
        p[2] = 0xD2800101;  // mov x1, #8
        p[3] = 0xD2800002;  // mov x2, #0
        p[4] = (g_untrapped ? kHvc : kSvc) | syscall_number("NtCallbackReturn") << 5;  // svc. Not read from ntdll: programs put hooks there
        p[5] = 0xD4200000;  // brk #0
        // An x64 function returns to p[7], with its result in rax. The translator only goes back to what follows a call.
        p[6] = 0xD63F0200;  // blr x16
        p[7] = 0xAA0803E0;  // mov x0, x8
        p[8] = 0x17FFFFF8;  // b to the first
        u32 old = 0;
        as.protect(base, size, PAGE_EXECUTE_READ, old);
        ec_mark(base, size, true);
        __builtin___clear_cache(gp<char>(base), gp<char>(base + 36));
        return base;
    }();
    return stub;
}

void cpu_enter_function(Call& c, u64 fn, std::initializer_list<u64> args) {
    u64 sp = align_down(c.sp() - 0x100, 16);
    const u64 ret = guest_return_stub();
    u64 regs[33] = {};
    int i = 0;
    for (u64 a : args) if (i < 8) regs[i++] = a;
    regs[18] = c.th->teb;
    regs[29] = c.x(29);
    regs[30] = ret;
    regs[31] = sp;
    regs[32] = fn;
    if (!ec_native(fn)) {  // the translator goes there, with the first four arguments in the same registers
        sp -= 0x30;        // room for them on the stack, and the return address
        *gp<u64>(sp + 8) = ret + 7 * 4;
        Context ctx;
        std::memset(&ctx, 0, sizeof ctx);
        ctx.ContextFlags = CONTEXT_FULL;
        std::memcpy(ctx.X, regs, sizeof ctx.X);
        ctx.Sp = sp + 8;
        ctx.Pc = fn;
        sp -= sizeof ctx;
        std::memcpy(gp<void>(sp), &ctx, sizeof ctx);
        regs[31] = sp;
        regs[32] = g_ntdll.KiUserEmulationDispatcher;
    }
    pn_enter(regs);
}

void cpu_enter_thread(Thread& th, const Context& first) {
    // The thread starts in LdrInitializeThunk with a CONTEXT on its stack that NtContinue later resumes at RtlUserThreadStart.
    const u64 sp = align_down(first.Sp - sizeof(Context), 16);
    std::memcpy(gp<void>(sp), &first, sizeof(Context));
    u64 regs[33] = {};
    regs[0] = sp;
    regs[1] = g_ntdll.base;  // LdrInitializeThunk(Context, NtdllBase)
    regs[18] = th.teb;
    regs[31] = sp;
    regs[32] = g_ntdll.LdrInitializeThunk;
    pn_enter(regs);
}

void merge_context(const Context& from, Context& to) {
    u32 fl = from.ContextFlags;
    if ((fl & CONTEXT_INTEGER) == CONTEXT_INTEGER) std::memcpy(to.X, from.X, 29 * sizeof(u64));
    if ((fl & CONTEXT_CONTROL) == CONTEXT_CONTROL) {
        to.X[29] = from.X[29];
        to.X[30] = from.X[30];
        to.Sp = from.Sp;
        to.Pc = from.Pc;
        to.Cpsr = from.Cpsr;
    }
    const bool all = (fl & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT;
    if (all || (fl & CONTEXT_FLOATING_POINT_X64) == CONTEXT_FLOATING_POINT_X64) {
        std::memcpy(to.V, from.V, all ? sizeof to.V : sizeof to.V / 2);
        to.Fpcr = from.Fpcr;
        to.Fpsr = from.Fpsr;
    }
}

// ---- threads in x64 code ------------------------------------------------------------------
// While a thread is in translated code, only the translator knows its x64 registers. Windows' interface for this is in the
// thread's CHPEV2_CPUAREA_INFO (ntdll's public type information): who wants to stop such a thread writes 1 to its doorbell.
// The translator then goes on to an x64 instruction it can stop at, and asks the kernel with NtContinue to go on there.
u32* doorbell(const Thread& th) {
    const u64 area = g_ec && th.teb ? *gp<u64>(th.teb + kTebChpeV2CpuAreaInfo) : 0;
    return area ? *gp<u32*>(area + 0x20) : nullptr;
}

// The thread is in translated code, or in the translator, where it may hold locks: not a place to stop it.
bool translating(const Thread& th, ucontext_t* uc) {
    if (!doorbell(th) || !ec_native(uc->uc_mcontext.pc)) return false;
    auto ours = [](u64 at) { return at >= g_translator && at < g_translator_end; };
    const bool entering = uc->uc_mcontext.pc - g_ntdll.KiUserEmulationDispatcher < 0x40;
    const u64 area = *gp<u64>(th.teb + kTebChpeV2CpuAreaInfo), sp = uc->uc_mcontext.sp;
    const bool its_stack = sp >= *gp<u64>(area + 0x10) && sp < *gp<u64>(area + 8);  // in what it calls, too, such as a wait for a lock
    return *gp<u8>(area) || entering || its_stack || ours(uc->uc_mcontext.pc) || ours(uc->uc_mcontext.regs[30]);
}

bool cpu_going_to_translator(ucontext_t* uc) {
    if (!g_ec || uc->uc_mcontext.pc != g_ntdll.KiUserEmulationDispatcher) return false;
    Context ctx;  // on its way there: still where it was
    std::memcpy(&ctx, gp<void>(uc->uc_mcontext.sp), sizeof ctx);
    context_to_uc(ctx, uc);
    return true;
}

// Linux before 4.7 has no SS_AUTODISARM, and does not let a handler change the stack that it runs on. All it looks at for
// that is the stack pointer, so this has it point elsewhere for the call: to where no stack ever is. Nothing is written
// there, as no signal can come meanwhile.
int set_signal_stack_old(const stack_t& ss) {
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &before);
    register long x0 __asm__("x0") = reinterpret_cast<long>(&ss);
    register long x1 __asm__("x1") = 0;
    register long x8 __asm__("x8") = SYS_sigaltstack;
    register u64 nowhere __asm__("x9") = 16;
    __asm__ volatile("mov x10, sp\n mov sp, x9\n svc #0\n mov sp, x10"
                     : "+r"(x0) : "r"(x1), "r"(x8), "r"(nowhere) : "x10", "memory", "cc");
    const long r = x0;
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    if (r < 0) errno = static_cast<int>(-r);
    return r < 0 ? -1 : 0;
}

// Does the filter see calls with any number? The Android side of newer Huawei tablets answers those that it has none for with ENOSYS,
// before the filter, and Windows' own calls have whatever is in x8 (#471).
volatile u64 g_probe;
bool cpu_misses_calls() {
    void* page = mmap(nullptr, kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) return false;
    const u32 code[] = {0xAA0003E8, kSvc, 0xD65F03C0};  // mov x8, x0; svc #0; ret
    std::memcpy(page, code, sizeof code);
    bool missed = false;
    if (mprotect(page, kPage, PROT_READ | PROT_EXEC) == 0) {
        __builtin___clear_cache(static_cast<char*>(page), static_cast<char*>(page) + sizeof code);
        for (u64 number : {0x5000ull, 0x12345678ull, 0x20FB8DEA00ull}) {
            g_probe = reinterpret_cast<u64>(page) + 8;
            reinterpret_cast<u64 (*)(u64)>(page)(number);
            missed |= g_probe != 0;
        }
        g_probe = 0;
    }
    munmap(page, kPage);
    return missed;
}

void handle_signal(int sig, void (*handler)(int, siginfo_t*, void*), int flags) {
    struct sigaction sa{};
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER | flags;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = handler;
    sigaction(sig, &sa, nullptr);
}
void cpu_runs_x86() {}
void cpu_signal_stack(void*) {}
bool cpu_lost_segment(int, ucontext_t*) { return false; }
bool cpu_x86_context(Thread&, u8*) { return false; }
bool cpu_set_x86_context(Thread&, const u8*) { return false; }

}  // namespace pn
#endif
