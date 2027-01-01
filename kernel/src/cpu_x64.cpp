#ifdef __x86_64__
#include "cpu_x64.hpp"

#include <cpuid.h>
#include <sys/auxv.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "cpu.hpp"
#include "log.hpp"
#include "vm.hpp"

// The C library asks whether these are there. To a program this far up, x64's calls do not reach the address 0 that stands for "no".
extern "C" {
void __loader_add_thread_local_dtor(void*) {}
void __loader_remove_thread_local_dtor(void*) {}
const char* __scudo_default_options() { return ""; }
}

namespace pn {

static u64 xgetbv() {
    u32 a, d;
    __asm__ volatile("xgetbv" : "=a"(a), "=d"(d) : "c"(0));
    return u64{d} << 32 | a;
}

const ProcessorX64& cpu_x64() {
    static const ProcessorX64 cpu = [] {
        ProcessorX64 p;
        u32 a = 0, b = 0, c = 0, d = 0, most = 0;
        __cpuid(0, most, b, c, d);
        std::memcpy(p.vendor, &b, 4), std::memcpy(p.vendor + 4, &d, 4), std::memcpy(p.vendor + 8, &c, 4);
        __cpuid(1, a, b, p.ecx1, p.edx1);
        p.signature = a;
        p.stepping = a & 15;
        p.family = a >> 8 & 15, p.model = a >> 4 & 15;
        if (p.family == 6 || p.family == 15) p.model |= a >> 12 & 0xF0;
        if (p.family == 15) p.family += a >> 20 & 0xFF;
        if (most >= 7) __cpuid_count(7, 0, a, p.ebx7, p.ecx7, p.edx7);
        __cpuid(0x80000000, a, b, c, d);
        const u32 last = a;
        if (last >= 0x80000001) __cpuid(0x80000001, a, b, p.ecx81, p.edx81);
        if (last >= 0x80000004) {
            u32 text[12];
            for (u32 i = 0; i < 3; ++i) __cpuid(0x80000002 + i, text[4 * i], text[4 * i + 1], text[4 * i + 2], text[4 * i + 3]);
            char name[49] = {};
            std::memcpy(name, text, 48);
            p.name = name;
            p.name.erase(0, p.name.find_first_not_of(' '));
            while (!p.name.empty() && p.name.back() == ' ') p.name.pop_back();
        }
        if ((p.ecx1 & bit_OSXSAVE) && most >= 13) {
            // AVX, the three parts of AVX-512 and protection keys. AMX's tiles are only there for who asks Linux.
            const u64 has = xgetbv() & 0xE4;
            for (u32 i = 2; i < 63; ++i) {
                if (!(has >> i & 1)) continue;
                __cpuid_count(13, i, a, b, c, d);
                if (!a) continue;
                p.bytes[i] = a, p.at[i] = b;
                p.xstate |= 1ull << i;
                p.xstate_size = std::max(p.xstate_size, a + b - 512);
            }
        }
        return p;
    }();
    return cpu;
}

// HWCAP2_FSGSBASE. POCKETNT_OLD_CPU=1 makes a newer processor behave as one without.
bool can_write_fs() { return (getauxval(AT_HWCAP2) & 2) && !std::getenv("POCKETNT_OLD_CPU"); }

void setup_processor(u8* k) {
    constexpr u32 kFeatures = 0x274, kXState = 0x3D8;
    const ProcessorX64& p = cpu_x64();
    auto feature = [&](int f, bool on) { k[kFeatures + f] = on ? 1 : 0; };
    feature(2, p.edx1 & bit_CMPXCHG8B);
    feature(3, p.edx1 & bit_MMX);
    feature(6, p.edx1 & bit_SSE);
    feature(8, p.edx1 & bit_TSC);
    feature(9, p.edx1 & bit_PAE);
    feature(10, p.edx1 & bit_SSE2);
    feature(12, p.edx81 >> 20 & 1);  // pages without the right to execute
    feature(13, p.ecx1 & bit_SSE3);
    feature(14, p.ecx1 & bit_CMPXCHG16B);
    feature(17, p.xstate != 0);
    feature(20, true);
    feature(22, can_write_fs());
    feature(23, true);  // __fastfail
    feature(28, p.ecx1 & bit_RDRND);
    feature(32, p.edx81 >> 27 & 1);  // RDTSCP
    feature(33, p.ecx7 >> 22 & 1);   // RDPID
    feature(35, p.ecx81 >> 29 & 1);  // MONITORX, which only AMD's have: ntdll waits for locks with it
    feature(36, p.ecx1 & bit_SSSE3);
    feature(37, p.ecx1 & bit_SSE41);
    feature(38, p.ecx1 & bit_SSE42);
    feature(39, (p.xstate & 4) && (p.ecx1 & bit_AVX));
    feature(40, (p.xstate & 4) && (p.ebx7 & bit_AVX2));
    feature(41, (p.xstate & 0xE0) == 0xE0 && (p.ebx7 & bit_AVX512F));
    feature(42, p.ebx7 >> 9 & 1);    // ERMS
    if (!p.xstate) return;
    // XSTATE_CONFIGURATION: which registers a context can have, and where they are in it.
    auto put = [&](u32 at, auto v) { std::memcpy(k + kXState + at, &v, sizeof v); };
    const u32 all = 512 + p.xstate_size;
    put(0x00, p.xstate | 3), put(0x08, p.xstate | 3), put(0x10, all);
    put(0x14, u32{0});  // not compacted
    put(0x18, u32{0}), put(0x1C, u32{160});      // x87
    put(0x20, u32{160}), put(0x24, u32{256});    // SSE
    put(0x228, all), put(0x340, all);
    put(0x22C, u32{160}), put(0x230, u32{256});
    for (u32 i = 2; i < 63; ++i)
        if (p.xstate >> i & 1) put(0x18 + 8 * i, p.at[i]), put(0x1C + 8 * i, p.bytes[i]), put(0x22C + 4 * i, p.bytes[i]);
}

// ---- instructions -------------------------------------------------------------------------

namespace {

struct Decoded {
    const u8* start;
    const u8* p;
    bool wide = false, half = false, lock = false, vex = false, evex = false;  // REX.W, 66
    int rep = 0;                                                              // F2 or F3
    u8 rex = 0;
    int map = 0;  // 0: one byte, 1: 0F, 2: 0F 38, 3: 0F 3A
    u8 op = 0;
    int vvvv = 0;
    bool has_modrm = false, memory = false;
    u8 modrm = 0;
    int reg = 0, rm = 0;
    int base = -1, index = -1, scale = 1;  // base 16: rip
    i64 disp = 0;
    u32 immediate = 0;  // its length
    i64 value = 0;
    bool fs = false, gs = false;
    bool x86 = false;  // 32-bit code
};

bool one_byte_modrm(u8 op) {
    if (op < 0x40) return (op & 7) < 4;
    return op == 0x63 || op == 0x69 || op == 0x6B || (op >= 0x80 && op <= 0x8F) || op == 0xC0 || op == 0xC1 || op == 0xC6 || op == 0xC7 ||
           (op >= 0xD0 && op <= 0xD3) || (op >= 0xD8 && op <= 0xDF) || op == 0xF6 || op == 0xF7 || op == 0xFE || op == 0xFF;
}
bool two_byte_modrm(u8 op) {
    if (op >= 0x05 && op <= 0x0C) return false;
    if (op == 0x0E || (op >= 0x30 && op <= 0x37) || op == 0x77 || (op >= 0x80 && op <= 0x8F)) return false;
    if ((op >= 0xA0 && op <= 0xA2) || (op >= 0xA8 && op <= 0xAA) || (op >= 0xC8 && op <= 0xCF)) return false;
    return true;
}
u32 one_byte_immediate(const Decoded& d) {
    const u8 op = d.op;
    const u32 z = d.half ? 2 : 4;
    if (op < 0x40) return (op & 7) == 4 ? 1 : (op & 7) == 5 ? z : 0;
    if (op == 0x6A || op == 0x6B || (op >= 0x70 && op <= 0x7F) || op == 0x80 || op == 0x82 || op == 0x83 || op == 0xA8 || (op >= 0xB0 && op <= 0xB7) ||
        op == 0xC0 || op == 0xC1 || op == 0xC6 || op == 0xCD || (op >= 0xE0 && op <= 0xE7) || op == 0xEB)
        return 1;
    if (op == 0x68 || op == 0x69 || op == 0x81 || op == 0xA9 || op == 0xC7) return z;
    if (op == 0xE8 || op == 0xE9) return 4;
    if (op >= 0xB8 && op <= 0xBF) return d.wide ? 8 : z;
    if (op >= 0xA0 && op <= 0xA3) return d.x86 ? 4 : 8;
    if (op == 0xC2 || op == 0xCA) return 2;
    if (op == 0xC8) return 3;
    if (op == 0xF6 && (d.modrm >> 3 & 7) < 2) return 1;
    if (op == 0xF7 && (d.modrm >> 3 & 7) < 2) return z;
    return 0;
}
u32 two_byte_immediate(u8 op) {
    if ((op >= 0x70 && op <= 0x73) || op == 0xA4 || op == 0xAC || op == 0xBA || op == 0xC2 || (op >= 0xC4 && op <= 0xC6)) return 1;
    return op >= 0x80 && op <= 0x8F ? 4 : 0;
}

bool parse(const u8* code, Decoded& d) {
    d.start = d.p = code;
    const u8* const end = code + 15;
    for (bool more = true; more && d.p < end;) {
        switch (*d.p) {
            case 0x66: d.half = true, ++d.p; break;
            case 0xF2: case 0xF3: d.rep = *d.p++; break;
            case 0xF0: d.lock = true, ++d.p; break;
            case 0x64: d.fs = true, ++d.p; break;
            case 0x65: d.gs = true, ++d.p; break;
            case 0x26: case 0x2E: case 0x36: case 0x3E: ++d.p; break;
            case 0x67: return false;
            default: more = false;
        }
    }
    if (!d.x86 && (*d.p & 0xF0) == 0x40) d.rex = *d.p++;
    const bool vector = !d.x86 || d.p[1] >= 0xC0;  // the same bytes are LES, LDS and BOUND in 32-bit code
    auto prefix = [&](int pp) { d.half = pp == 1, d.rep = pp == 2 ? 0xF3 : pp == 3 ? 0xF2 : 0; };
    if (vector && *d.p == 0xC5) {
        const u8 b = d.p[1];
        d.vex = true, d.map = 1, d.rex = b & 0x80 ? 0 : 4, d.vvvv = ~b >> 3 & 15, prefix(b & 3), d.p += 2;
        d.op = *d.p++;
    } else if (vector && *d.p == 0xC4) {
        const u8 b = d.p[1], e = d.p[2];
        d.vex = true, d.map = b & 31, d.rex = static_cast<u8>((~b >> 5 & 7) | (e >> 7 << 3)), d.vvvv = ~e >> 3 & 15, prefix(e & 3), d.p += 3;
        d.op = *d.p++;
    } else if (vector && *d.p == 0x62) {
        const u8 b = d.p[1], e = d.p[2];
        d.vex = d.evex = true, d.map = b & 7, d.rex = static_cast<u8>((~b >> 5 & 7) | (e >> 7 << 3)), d.vvvv = ~e >> 3 & 15, prefix(e & 3), d.p += 4;
        d.op = *d.p++;
    } else {
        d.op = *d.p++;
        if (d.op == 0x0F) {
            d.map = 1, d.op = *d.p++;
            if (d.op == 0x38) d.map = 2, d.op = *d.p++;
            else if (d.op == 0x3A) d.map = 3, d.op = *d.p++;
        }
    }
    if (d.map > 3) return false;
    d.wide = d.rex & 8;
    d.has_modrm = d.map == 0 ? one_byte_modrm(d.op) : d.map == 1 ? two_byte_modrm(d.op) : true;
    if (d.has_modrm) {
        d.modrm = *d.p++;
        const int mod = d.modrm >> 6;
        d.reg = (d.modrm >> 3 & 7) | (d.rex & 4 ? 8 : 0);
        d.rm = (d.modrm & 7) | (d.rex & 1 ? 8 : 0);
        if (mod != 3) {
            d.memory = true;
            int bytes = mod == 1 ? 1 : mod == 2 ? 4 : 0;
            if ((d.modrm & 7) == 4) {
                const u8 sib = *d.p++;
                d.base = (sib & 7) | (d.rex & 1 ? 8 : 0);
                d.index = (sib >> 3 & 7) | (d.rex & 2 ? 8 : 0);
                d.scale = 1 << (sib >> 6);
                if (d.index == 4) d.index = -1;
                if ((sib & 7) == 5 && mod == 0) d.base = -1, bytes = 4;
            } else if ((d.modrm & 7) == 5 && mod == 0) {
                d.base = d.x86 ? -1 : 16, bytes = 4;
            } else {
                d.base = d.rm;
            }
            if (bytes == 1) d.disp = static_cast<int8_t>(*d.p);
            if (bytes == 4) {
                i32 v;
                std::memcpy(&v, d.p, 4);
                d.disp = v;
            }
            d.p += bytes;
        }
    }
    d.immediate = d.map == 0 ? one_byte_immediate(d) : d.map == 1 ? two_byte_immediate(d.op) : d.map == 3 ? 1 : 0;
    std::memcpy(&d.value, d.p, std::min(d.immediate, 8u));
    if (d.immediate == 1) d.value = static_cast<int8_t>(d.value);
    if (d.immediate == 4) d.value = static_cast<i32>(d.value);
    d.p += d.immediate;
    return d.p <= end;
}

constexpr int kRegs[] = {REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI,
                         REG_R8, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15};

}  // namespace

bool decode_x64(const u8* code, Instruction& o, bool x86) {
    Decoded d;
    d.x86 = x86;
    if (!parse(code, d) || d.lock) return false;
    o.length = static_cast<u32>(d.p - d.start);
    o.vex = d.vex;
    o.size = d.wide ? 8 : d.half ? 2 : 4;
    if (d.map == 0 && ((d.op >= 0xA4 && d.op <= 0xA7) || (d.op >= 0xAA && d.op <= 0xAF))) {
        o.memory = true, o.repeated = d.rep != 0;
        if (!(d.op & 1)) o.size = 1;
        const u8 kind = d.op & ~1;
        o.string = kind == 0xA4 || kind == 0xA6 ? 3 : kind == 0xAA ? 1 : kind == 0xAC ? 2 : 4;
        if (kind == 0xAC) o.to_register = 0;
        return true;
    }
    o.memory = d.memory;
    if (!d.memory) return false;
    if (d.map == 0) {
        const u8 op = d.op;
        if (op == 0x86 || op == 0x87 || op == 0x8F) return false;
        if (op == 0xFF && (d.modrm >> 3 & 7) >= 2) return false;
        if ((op == 0xF6 || op == 0xF7) && (d.modrm >> 3 & 7) >= 4) return false;
        const bool byte = op < 0x40 ? !(op & 1) : (op == 0x80 || op == 0x84 || op == 0x88 || op == 0x8A || op == 0xC0 || op == 0xC6 || op == 0xD0 || op == 0xD2 || op == 0xF6 || op == 0xFE);
        if (op == 0x8A || op == 0x8B || op == 0x63 || op == 0x69 || op == 0x6B || op == 0x22 || op == 0x23) o.to_register = d.reg;
        if (byte) {
            o.size = 1;
            if (o.to_register >= 4 && !d.rex) o.high_byte = true;
        }
        return true;
    }
    if (d.map == 1) {
        const u8 op = d.op;
        if (op == 0xB0 || op == 0xB1 || op == 0xC0 || op == 0xC1 || op == 0xC7 || op == 0xAE) return false;
        if (op == 0xB6 || op == 0xB7 || op == 0xBE || op == 0xBF || op == 0xAF || op == 0x2C || op == 0x2D || op == 0xBC || op == 0xBD || op == 0xB8) {
            o.to_register = d.reg;
            return true;
        }
        const bool stores = op == 0x11 || op == 0x13 || op == 0x17 || op == 0x29 || op == 0x2B || op == 0x7F || op == 0xC3 || op == 0xD6 || op == 0xE7 ||
                            (op == 0x7E && d.rep != 0xF3) || op == 0xA3 || op == 0xAB || op == 0xB3 || op == 0xBB || op == 0xBA || op == 0xA4 || op == 0xA5 ||
                            op == 0xAC || op == 0xAD || (op >= 0x90 && op <= 0x9F);
        const bool compares = op == 0x2E || op == 0x2F, moves = op >= 0x40 && op <= 0x4F;
        const bool hints = op == 0x18 || op == 0x1F || op == 0x0D;
        if (!stores && !compares && !moves && !hints) o.to_vector = d.reg;
        return true;
    }
    if (d.map == 2) {
        if (d.op >= 0xF0) {  // MOVBE, CRC32 and the ones with three operands
            if (!(d.op == 0xF1 && !d.rep)) o.to_register = d.reg;
        } else if (d.op != 0x2E && d.op != 0x2F && d.op != 0x8E && d.op != 0x17) {
            o.to_vector = d.reg;
        }
        return true;
    }
    if (d.op == 0xF0) o.to_register = d.reg;
    else if (!(d.op >= 0x14 && d.op <= 0x17) && d.op != 0x19 && d.op != 0x39 && d.op != 0x1D) o.to_vector = d.reg;
    return true;
}

bool privileged_x64(const u8* code) {
    Decoded d;
    d.p = code;
    while (*d.p == 0x66 || *d.p == 0xF2 || *d.p == 0xF3 || (*d.p & 0xF0) == 0x40) ++d.p;
    const u8 a = d.p[0], b = d.p[1];
    if (a == 0xF4 || a == 0xFA || a == 0xFB) return true;                                      // HLT, CLI, STI
    if ((a >= 0xE4 && a <= 0xE7) || (a >= 0xEC && a <= 0xEF) || (a >= 0x6C && a <= 0x6F)) return true;  // IN, OUT
    if (a != 0x0F) return false;
    return b == 0x06 || b == 0x08 || b == 0x09 || (b >= 0x20 && b <= 0x23) || b == 0x30 || b == 0x32 || b == 0x33 || b == 0x35 ||
           (b == 0x01 && ((d.p[2] >> 3 & 7) == 2 || (d.p[2] >> 3 & 7) == 3) && d.p[2] < 0xC0) || (b == 0x00 && (d.p[2] >> 3 & 7) >= 2 && (d.p[2] >> 3 & 7) <= 3);
}

bool divides_by_zero(ucontext_t* uc) {
    const u64 pc = uc_pc(uc);
    Decoded d;
    d.x86 = static_cast<u16>(greg(uc, REG_CSGSFS)) == 0x23;
    if (!AddressSpace::get().readable(pc, 1) || !parse(gp<u8>(pc), d) || d.map || (d.op != 0xF6 && d.op != 0xF7)) return true;
    const u32 size = d.op == 0xF6 ? 1 : d.wide ? 8 : d.half ? 2 : 4;
    u64 v = 0;
    if (d.memory) {
        u64 at = static_cast<u64>(d.disp);
        if (d.base == 16) at += pc + static_cast<u64>(d.p - d.start);
        else if (d.base >= 0) at += greg(uc, kRegs[d.base]);
        if (d.index >= 0) at += greg(uc, kRegs[d.index]) * static_cast<u64>(d.scale);
        if (d.fs || d.gs || !AddressSpace::get().readable(at, size)) return true;
        std::memcpy(&v, gp<void>(at), size);
    } else if (size == 1 && !d.rex && d.rm >= 4) {
        v = greg(uc, kRegs[d.rm - 4]) >> 8 & 0xFF;
    } else {
        v = greg(uc, kRegs[d.rm]);
        if (size < 8) v &= (1ull << 8 * size) - 1;
    }
    return v == 0;
}

}  // namespace pn
#endif
