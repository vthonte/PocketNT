// A debugging aid: POCKETNT_HRTRACE=shell32.dll,comdlg32.dll logs every failing result those
// modules test for.
//
// Compiled code tests an HRESULT or NTSTATUS with "tbnz wN, #31" (or tbz). Those instructions are
// replaced by breakpoints when the module is mapped; the handler does what the instruction would
// have done and logs the ones that saw a negative value. Nothing is changed when the variable is
// not set.
//
// POCKETNT_BREAK=shell32.dll+2040a8,... logs the registers and callers at those places. The
// instruction there has to be one the handler can stand in for: BL, MOV Xd, Xm, or PACIBSP (the
// first of most functions), CBZ, CBNZ, TBZ or TBNZ. On x64 there is only this one, at any instruction, and an exported
// name can stand for the address: POCKETNT_BREAK=ntdll.dll+RtlRaiseException.
#ifdef __aarch64__
#include <sys/mman.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "debug.hpp"
#include "log.hpp"
#include "thread.hpp"
#include "vm.hpp"

namespace pn {

namespace {
constexpr u32 kPacibsp = 0xD503237F;
constexpr u32 kBrk = 0xD4200000 | (0x7E57 << 5);
std::mutex g_mu;
struct Site {
    u32 insn;
    u32 rva;
    const std::string* module;
    bool named = false;  // asked for by address
    u64 slot = 0;        // where to run it, or (no module) where to go on
};
std::unordered_map<u64, Site> g_sites;
bool conditional(u32 insn) {  // CBZ, CBNZ, TBZ, TBNZ
    return (insn & 0x7E000000) == 0x34000000 || (insn & 0x7E000000) == 0x36000000;
}
// Instructions that work anywhere are run from a slot, followed by a second trap that comes back.
bool relocatable(u32 insn) {
    if ((insn & 0x1C000000) == 0x14000000) return false;  // branches, exceptions, system
    if ((insn & 0x1F000000) == 0x10000000) return false;  // adr, adrp
    return (insn & 0x3B000000) != 0x18000000;             // literal loads
}
u32* slot_for(u32 insn) {
    static u32* pool = nullptr;
    static size_t used = 0;
    if (!pool) {
        void* p = mmap(nullptr, 65536, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) return nullptr;
        pool = static_cast<u32*>(p);
    }
    if (used + 2 > 65536 / 4) return nullptr;
    u32* at = pool + used;
    used += 2;
    at[0] = insn, at[1] = kBrk;
    __builtin___clear_cache(reinterpret_cast<char*>(at), reinterpret_cast<char*>(at + 2));
    return at;
}
// Makes code writable. Android lets nobody run a page of a file that was changed, so it becomes memory of its own.
bool own_pages(u64 at, size_t len) {
    std::string was(gp<char>(at), len);
    if (mmap(gp<void>(at), len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) return false;
    std::memcpy(gp<void>(at), was.data(), len);
    return true;
}
}  // namespace

void debug_image_mapped(const std::string& path, u64 base) {
    static const char* results = std::getenv("POCKETNT_HRTRACE");
    static const char* breaks = std::getenv("POCKETNT_BREAK");
    if (!results && !breaks) return;
    std::string name = path.substr(path.find_last_of("\\/") + 1);
    for (char& ch : name) ch = static_cast<char>(std::tolower(ch));
    {   // What was here before is gone.
        u64 end = base + *gp<u32>(base + *gp<u32>(base + 0x3C) + 0x50);
        std::lock_guard lk(g_mu);
        std::erase_if(g_sites, [&](auto& s) { return s.first >= base && s.first < end; });
    }
    for (const char* p = breaks; p && *p;) {
        const char* end = std::strchr(p, ',');
        std::string one = end ? std::string(p, end) : std::string(p);
        p = end ? end + 1 : nullptr;
        size_t plus = one.find('+');
        if (plus == std::string::npos || one.substr(0, plus) != name) continue;
        u32 rva = static_cast<u32>(std::strtoul(one.c_str() + plus + 1, nullptr, 16));
        u64 at = base + rva, page = at & ~4095ull;
        u32 insn = *gp<u32>(at);
        bool ok = conditional(insn) || (insn & 0xFC000000) == 0x94000000 || (insn & 0xFFE0FFE0) == 0xAA0003E0 || insn == kPacibsp || relocatable(insn);
        if (!ok || !own_pages(page, 4096)) {
            logf("[trace] cannot break at %s (%08x)", one.c_str(), insn);
            continue;
        }
        std::lock_guard lk(g_mu);
        g_sites[at] = Site{insn, rva, new std::string(name), true};
        if (relocatable(insn)) {
            u32* slot = slot_for(insn);
            if (!slot) continue;
            g_sites[at].slot = reinterpret_cast<u64>(slot);
            g_sites[reinterpret_cast<u64>(slot + 1)] = Site{0, 0, nullptr, false, at + 4};
        }
        *gp<u32>(at) = kBrk;
        mprotect(gp<void>(page), 4096, PROT_READ | PROT_EXEC);
        __builtin___clear_cache(gp<char>(at), gp<char>(at + 4));
    }
    if (!results || ("," + std::string(results) + ",").find("," + name + ",") == std::string::npos) return;
    static const char* range_env = std::getenv("POCKETNT_HRRANGE");
    static const bool has_range = range_env && *range_env;
    static const u32 range_start = has_range ? static_cast<u32>(std::strtoul(range_env, nullptr, 16)) : 0;
    static const u32 range_end = [] {
        if (!has_range) return 0u;
        const char* dash = std::strchr(range_env, '-');
        return dash ? static_cast<u32>(std::strtoul(dash + 1, nullptr, 16)) : 0u;
    }();
    auto* keep = new std::string(name);
    u32 pe = *gp<u32>(base + 0x3C);
    u16 count = *gp<u16>(base + pe + 6), opt = *gp<u16>(base + pe + 20);
    size_t n = 0;
    std::lock_guard lk(g_mu);
    for (u16 i = 0; i < count; ++i) {
        u64 h = base + pe + 24 + opt + 40u * i;
        u32 size = *gp<u32>(h + 8), rva = *gp<u32>(h + 12), flags = *gp<u32>(h + 36);
        if (!(flags & 0x20000000)) continue;
        u64 sec_lo = base + rva, sec_end = sec_lo + size;
        u64 lo = sec_lo, hi = sec_lo + ((size + 4095) & ~4095u);
        if (has_range) {
            u64 rlo = base + (range_start & ~4095u);
            u64 rhi = base + ((static_cast<u64>(range_end) + 4095u) & ~4095ull);
            lo = std::max(lo, rlo);
            hi = std::min(hi, rhi);
            if (lo >= hi) continue;
        }
        if (!own_pages(lo, hi - lo)) continue;
        // Constants among the code can look like such an instruction: leave alone what is loaded.
        std::unordered_set<u64> data;
        for (u64 p = sec_lo; p + 4 <= sec_end; p += 4) {
            u32 insn = *gp<u32>(p);
            if ((insn & 0x3B000000) != 0x18000000) continue;  // ldr (literal)
            u64 t = p + static_cast<i64>(static_cast<i32>(insn << 8) >> 13) * 4;
            for (u64 k = 0; k < 16; k += 4) data.insert(t + k);
        }
        u64 patch_end = std::min(hi, sec_end);
        for (u64 p = lo; p + 4 <= patch_end; p += 4) {
            u32 prva = static_cast<u32>(p - base);
            if (has_range && (prva < range_start || prva >= range_end)) continue;
            if (data.count(p)) continue;
            u32 insn = *gp<u32>(p);
            if ((insn & 0xFEF80000) != 0x36F80000 || g_sites.count(p)) continue;  // tbz/tbnz wN, #31
            g_sites[p] = Site{insn, prva, keep, false};
            *gp<u32>(p) = kBrk;
            ++n;
        }
        mprotect(gp<void>(lo), hi - lo, PROT_READ | PROT_EXEC);
        __builtin___clear_cache(gp<char>(lo), gp<char>(hi));
    }
    logf("[trace] %zu result checks in %s", n, name.c_str());
}

bool debug_breakpoint(ucontext_t* uc) {
    auto& m = uc->uc_mcontext;
    if (*gp<u32>(m.pc) != kBrk) return false;
    Site s;
    {
        std::lock_guard lk(g_mu);
        auto it = g_sites.find(m.pc);
        if (it == g_sites.end()) return false;
        s = it->second;
    }
    if (!s.module) {
        m.pc = s.slot;
        return true;
    }
    if (s.named) {
        logf("[trace] %d %s+%x: x0-x4 %llx %llx %llx %llx %llx x8 %llx x19-x22 %llx %llx %llx %llx x15 %llx lr %llx", gettid(), s.module->c_str(), s.rva,
             m.regs[0], m.regs[1], m.regs[2], m.regs[3], m.regs[4], m.regs[8],
             m.regs[19], m.regs[20], m.regs[21], m.regs[22], m.regs[15], m.regs[30]);
        for (int k : {0, 1})  // what the first two point to
            if (AddressSpace::get().readable(m.regs[k], 32)) {
                const u32* v = gp<u32>(m.regs[k]);
                logf("[trace]   x%d: %x %x %x %x %x %x %x %x", k, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
            }
        // POCKETNT_BREAKMEM=1: and what is around the third, a heap block for one
        static const bool around = std::getenv("POCKETNT_BREAKMEM") != nullptr;
        for (int k = -8; around && k < 24; ++k)
            if (u64 at = (m.regs[2] & ~15ull) + static_cast<i64>(k) * 16; AddressSpace::get().readable(at, 16)) {
                const u64* v = gp<u64>(at);
                char text[17] = {};
                for (int i = 0; i < 16; ++i) text[i] = gp<char>(at)[i] >= 32 && gp<char>(at)[i] < 127 ? gp<char>(at)[i] : '.';
                logf("[trace]   %llx: %016llx %016llx %s", (unsigned long long)at, v[0], v[1], text);
            }
        dump_state(uc, 0);
        if (s.slot) {
            m.pc = s.slot;
        } else if (s.insn == kPacibsp) {
            u64 lr = m.regs[30], sp = m.sp;
            asm("mov x17, %0\n mov x16, %1\n hint #10\n mov %0, x17" : "+r"(lr) : "r"(sp) : "x16", "x17");  // PACIB1716
            m.regs[30] = lr;
            m.pc += 4;
        } else if ((s.insn & 0xFC000000) == 0x94000000) {
            m.regs[30] = m.pc + 4;
            m.pc += static_cast<i64>(static_cast<i32>(s.insn << 6) >> 6) * 4;
        } else if (conditional(s.insn)) {
            u32 rt = s.insn & 31;
            u64 v = rt == 31 ? 0 : m.regs[rt];
            i64 offset;
            if (s.insn & 0x02000000) {
                v = v >> ((s.insn >> 31) << 5 | (s.insn >> 19 & 31)) & 1;
                offset = static_cast<i32>(s.insn << 13) >> 18;
            } else {
                if (!(s.insn >> 31)) v = static_cast<u32>(v);
                offset = static_cast<i32>(s.insn << 8) >> 13;
            }
            bool on_nonzero = s.insn & 0x01000000;
            m.pc += (v != 0) == on_nonzero ? static_cast<u64>(offset * 4) : 4;
        } else {
            u32 rm = s.insn >> 16 & 31, rd = s.insn & 31;
            if (rd != 31) m.regs[rd] = rm == 31 ? 0 : m.regs[rm];
            m.pc += 4;
        }
        return true;
    }
    u32 rt = s.insn & 31;
    u32 v = rt == 31 ? 0 : static_cast<u32>(m.regs[rt]);
    bool negative = v >> 31, on_set = s.insn & 0x01000000;
    if (negative && (v >> 28 == 8 || v >> 28 == 0xC || v >> 28 == 0xD))
        logf("[trace] %d %s+%x: %08x", gettid(), s.module->c_str(), s.rva, v);
    if (negative == on_set) m.pc += static_cast<i64>(static_cast<i32>(s.insn << 13) >> 18) * 4;
    else m.pc += 4;
    return true;
}

}  // namespace pn
#endif
#ifdef __x86_64__
#include <sys/mman.h>

#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

#include "cpu.hpp"
#include "debug.hpp"
#include "image.hpp"
#include "log.hpp"
#include "thread.hpp"
#include "vm.hpp"

namespace pn {

namespace {
struct Site {
    u8 was;
    std::string name;
};
std::mutex g_mu;
std::unordered_map<u64, Site> g_sites;
thread_local u64 t_step = 0;  // the breakpoint that comes back after one instruction

void put(u64 at, u8 byte) {
    void* page = gp<void>(align_down(at, kPage));
    mprotect(page, kPage, PROT_READ | PROT_WRITE | PROT_EXEC);
    *gp<u8>(at) = byte;
}
}  // namespace

void debug_image_mapped(const std::string& path, u64 base) {
    static const char* breaks = std::getenv("POCKETNT_BREAK");
    if (!breaks) return;
    std::string name = path.substr(path.find_last_of("\\/") + 1);
    for (char& ch : name) ch = static_cast<char>(std::tolower(ch));
    std::lock_guard lk(g_mu);
    const u64 end = base + *gp<u32>(base + *gp<u32>(base + 0x3C) + 0x50);
    std::erase_if(g_sites, [&](auto& s) { return s.first >= base && s.first < end; });
    for (const char* p = breaks; p && *p;) {
        const char* to = std::strchr(p, ',');
        const std::string one = to ? std::string(p, to) : std::string(p);
        p = to ? to + 1 : nullptr;
        const size_t plus = one.find('+');
        if (plus == std::string::npos || one.substr(0, plus) != name) continue;
        const std::string where = one.substr(plus + 1);
        u64 at = pe_export(base, where.c_str());
        if (!at) at = base + std::strtoul(where.c_str(), nullptr, 16);
        if (at == base || at >= end) continue;
        g_sites[at] = {*gp<u8>(at), one};
        put(at, 0xCC);
    }
}

bool debug_breakpoint(ucontext_t* uc) {
    if (greg(uc, REG_TRAPNO) == 1) {
        if (!t_step) return false;
        put(std::exchange(t_step, 0), 0xCC);
        greg(uc, REG_EFL) &= ~0x100ull;
        return true;
    }
    const u64 at = uc_pc(uc) - 1;
    Site s;
    {
        std::lock_guard lk(g_mu);
        const auto it = g_sites.find(at);
        if (it == g_sites.end()) return false;
        s = it->second;
    }
    uc_pc(uc) = at;
    logf("[trace] %d %s: rcx %llx rdx %llx r8 %llx r9 %llx", gettid(), s.name.c_str(), (unsigned long long)greg(uc, REG_RCX), (unsigned long long)greg(uc, REG_RDX),
         (unsigned long long)greg(uc, REG_R8), (unsigned long long)greg(uc, REG_R9));
    dump_state(uc, 0);
    for (int r : {REG_RCX, REG_RDX, REG_R8})
        if (const u64 to = greg(uc, r); AddressSpace::get().readable(to, 32)) {
            const u64* v = gp<u64>(to);
            logf("[trace]   %llx: %llx %llx %llx %llx", (unsigned long long)to, (unsigned long long)v[0], (unsigned long long)v[1], (unsigned long long)v[2], (unsigned long long)v[3]);
        }
    put(at, s.was);
    t_step = at;
    greg(uc, REG_EFL) |= 0x100;
    return true;
}

}  // namespace pn
#endif
