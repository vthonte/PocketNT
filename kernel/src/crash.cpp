#include "crash.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "cpu.hpp"
#include "hostinfo.hpp"
#include "image.hpp"
#include "ke.hpp"
#include "log.hpp"
#include "object.hpp"
#include "syscall.hpp"
#include "thread.hpp"
#include "vm.hpp"

namespace pn {

namespace {

constexpr long kMostKept = 512 << 10;  // of the file; the app shortens it at the next start
constexpr bool kArm = !kX64;
constexpr size_t kMostSeen = 1400;     // of what other processes can read

const char* name_of(u32 code) {
    switch (code) {
        case 0x80000003: case 0x4000001F: return "breakpoint (a check of the program's own failed, or it gave up)";
        case 0x80000004: case 0x4000001E: return "single step";
        case 0xC0000005: return "access violation";
        case 0xC0000006: return "a file's page could not be read";
        case 0xC0000008: return "invalid handle";
        case 0xC0000017: return "not enough memory";
        case 0xC000001D: return "illegal instruction";
        case 0xC0000025: return "an exception that cannot be continued";
        case 0xC0000094: return "division by zero";
        case 0xC00000FD: return "stack overflow";
        case 0xC000012D: return "no memory could be committed";
        case 0xC0000135: return "a DLL is missing";
        case 0xC0000138: case 0xC0000139: return "a DLL lacks a function that the program needs";
        case 0xC0000142: return "a DLL could not start";
        case 0xC000007B: return "a DLL for another kind of processor";
        case 0xC0000374: return "the heap is damaged";
        case 0xC0000409: return "fast fail";
        case 0xC0000417: return "invalid argument to the C library";
        case 0xC0000420: return "assertion failed";
        case 0xC06D007E: return "a DLL that is loaded late is missing";
        case 0xC06D007F: return "a DLL that is loaded late lacks a function";
        case 0xE0000008: return "Chromium: out of memory";
        case 0xE0434352: case 0xE0434F4D: return ".NET exception";
        case 0xE06D7363: case 0x20474343: return "C++ exception";
        case 0x80131506: return ".NET: an error inside the runtime";
        case 0x80131623: return ".NET: Environment.FailFast";
        default: return nullptr;
    }
}

std::string number(u32 code) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", code);
    const char* n = name_of(code);
    return n ? std::string(n) + " " + b : b;
}

const char* fast_fail(u64 code) {
    static constexpr const char* kNames[] = {"a guard check", "a guard check of a virtual call", "the stack was overrun", "a list is damaged", "a wrong stack", "invalid argument",
                                             "a guard check at the start", "abort()", "a stack that was switched", "", "a call to where none may go (control flow guard)"};
    return code < std::size(kNames) && *kNames[code] ? kNames[code] : "a check";
}

std::u16string file_u16(const std::u16string& path) {
    const size_t at = path.find_last_of(u"\\/");
    return at == path.npos ? path : path.substr(at + 1);
}
std::string file_name(const std::u16string& path) { return narrow(file_u16(path)); }

// An address by the module that it is in; of other places, what they are.
std::string place(u64 at, bool dated = false) {
    auto& as = AddressSpace::get();
    char b[64];
    MemInfo m;
    if (at < 0x10000 || at >= as.limit() || !as.query(at & ~0xFFFull, m) || m.State == MEM_FREE) {
        std::snprintf(b, sizeof b, "%llx (nothing is there)", (unsigned long long)at);
        return b;
    }
    if (const auto sec = as.section_at(at); sec && sec->image && !sec->nt_path.empty()) {
        u32 date = 0;
        if (dated && as.readable(m.AllocationBase, 0x1000)) {
            const u32 pe = *gp<u32>(m.AllocationBase + 0x3C);
            if (pe < 0xFF0) date = *gp<u32>(m.AllocationBase + pe + 8);
        }
        std::snprintf(b, sizeof b, "+%llx", (unsigned long long)(at - m.AllocationBase));
        std::string s = file_name(sec->nt_path) + b;
        if (date) std::snprintf(b, sizeof b, " (of %08x)", date), s += b;
        return s;
    }
    const auto sec = as.section_at(at);
    std::snprintf(b, sizeof b, "%llx (%s)", (unsigned long long)at, sec && sec->translated ? "code kept of an earlier run" : m.Protect & 0xF0 ? "code made while it ran" : "data");
    return b;
}

bool code_at(u64 at) {
    MemInfo m;
    return at >= 0x10000 && at < AddressSpace::get().limit() && AddressSpace::get().query(at & ~0xFFFull, m) && (m.Protect & 0xF0);
}

// Whether a call stands before this address, in the code of an x86 or x64 program.
bool after_call(u64 v) {
    auto& as = AddressSpace::get();
    MemInfo m;
    if (v < 0x10000 || v >= as.limit() || !as.query(v & ~0xFFFull, m) || !(m.Protect & 0xF0) || !as.readable(v - 7, 7)) return false;
    const u8* p = gp<u8>(v);
    return p[-5] == 0xE8 || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) ||
           (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10);
}

u64 stack_of_32(ucontext_t* uc) {
    auto& as = AddressSpace::get();
#ifdef __x86_64__
    u64 esp = greg(uc, REG_RSP);
#else
    u64 esp = uc->uc_mcontext.regs[28];  // xtajit.dll has it there
#endif
    if (esp >= 0x10000 && !(esp >> 32) && as.readable(esp, 64)) return esp;
    const u64 teb = t_self ? t_self->teb : 0, cpu = teb ? *gp<u64>(teb + 0x1488) : 0;  // in a system call it is in what wow64.dll keeps
    return cpu && as.readable(cpu, 0xCC) ? *gp<u32>(cpu + 4 + 0xC4) : 0;
}

// What on a stack looks like the way back from a call.
std::string stack_calls(u64 sp, int most = 14) {
    auto& as = AddressSpace::get();
    const u32 step = g_wow ? 4 : 8;
    std::string out;
    int more = 0;
    for (u32 i = 0; sp && i < 0x400 && more < most; ++i) {
        const u64 at = sp + i * u64(step);
        if ((i == 0 || !(at & 0xFFF)) && !as.readable(at, step)) break;
        const u64 v = g_wow ? *gp<u32>(at) : *gp<u64>(at);
        if (!after_call(v)) continue;
        if (more++) out += ", ";
        out += place(v);
    }
    return out;
}

std::string callers(ucontext_t* uc) {
    auto& as = AddressSpace::get();
    std::string out;
    int found = 0;
    std::string last;
    auto add = [&](u64 at) {
        const std::string p = place(at);
        if (p == last || at < 0x10000 || (!code_at(at) && found)) return;
        last = p, out += (found++ ? ", " : "") + p;
    };
#if defined(__aarch64__)
    const u64 mask = as.limit() - 1;
    if (!g_wow) add(uc->uc_mcontext.regs[30] & mask);
    u64 fp = uc->uc_mcontext.regs[29];
    for (int k = 0; !g_wow && k < 24 && found < 14 && fp && !(fp & 7) && as.readable(fp, 16); ++k) {
        const u64 at = *gp<u64>(fp + 8) & mask, next = *gp<u64>(fp);
        if (at) add(at);
        if (next <= fp) break;
        fp = next;
    }
#endif
    const bool x64 = g_ec || !kArm;
    if (g_wow || x64) {  // these keep no list of their calls: what on their stack looks like one
        const std::string on = stack_calls(g_wow ? stack_of_32(uc) : uc_sp(uc) & ~7ull);
        if (!on.empty()) out += (out.empty() ? "" : "; on its stack: ") + on;
    }
    return out;
}

bool text_at(u64 at, std::string& s, size_t most) {
    s.clear();
    for (size_t i = 0; i < most; ++i) {
        if ((i == 0 || !((at + i) & 0xFFF)) && !AddressSpace::get().readable(at + i, 1)) return false;
        const char c = *gp<char>(at + i);
        if (!c) return !s.empty();
        s += static_cast<u8>(c) < 0x20 ? ' ' : c;
    }
    return true;
}

// What was thrown, and what it says of itself if it is one of the C++ library's.
std::string thrown(const u64* p, u32 n, bool narrow32) {
    auto& as = AddressSpace::get();
    const u64 object = p[1], info = p[2], base = !narrow32 && n >= 4 ? p[3] : 0;
    if (!info || !as.readable(info, 16)) return {};
    const u64 list = base + gp<u32>(info)[3];
    if (!as.readable(list, 8)) return {};
    const u32 count = *gp<u32>(list);
    std::string out;
    bool standard = false;
    for (u32 i = 0; i < count && i < 8; ++i) {
        if (!as.readable(list + 4 + 4 * i, 4)) break;
        const u64 type = base + gp<u32>(list + 4)[i];
        if (!as.readable(type, 8)) break;
        std::string name;
        if (!text_at(base + gp<u32>(type)[1] + (narrow32 ? 8 : 16), name, 120)) break;
        if (i == 0) out = name;
        standard |= name == ".?AVexception@std@@";
    }
    const u32 word = narrow32 ? 4 : 8;
    std::string says;
    if (standard && as.readable(object, 2 * word) && text_at(narrow32 ? *gp<u32>(object + word) : *gp<u64>(object + word), says, 200)) out += ": \"" + says + "\"";
    return out;
}

std::string exception_of(u32 code, u64 at, const u64* p, u32 n, bool narrow32) {
    std::string s = number(code);
    char b[96];
    if ((code == st::ACCESS_VIOLATION || code == 0xC0000006) && n >= 2) {
        std::snprintf(b, sizeof b, ", %s at %llx", p[0] == 1 ? "write" : p[0] == 8 ? "execution" : "read", (unsigned long long)p[1]);
        s += b;
    } else if ((code == 0xE0434352 || code == 0xE0434F4D) && n >= 1) {
        std::snprintf(b, sizeof b, " of the kind %08x", static_cast<u32>(p[0]));
        s += b;
    } else if (code == 0xE06D7363 && n >= 3) {
        if (const std::string t = thrown(p, n, narrow32); !t.empty()) s += " " + t;
    } else if (code == 0xE0000008 && n >= 1) {
        std::snprintf(b, sizeof b, ", %llu bytes were wanted", (unsigned long long)p[0]);
        s += b;
    } else if ((code == 0xC06D007E || code == 0xC06D007F) && n >= 1 && AddressSpace::get().readable(p[0], 0x40)) {
        std::string dll;  // DelayLoadInfo {cb, pidd, ppfn, szDll, ...}
        if (text_at(narrow32 ? gp<u32>(p[0])[3] : gp<u64>(p[0])[3], dll, 80)) s += " " + dll;
    }
    return s + " in " + place(at, true);
}

std::string exception_of(const ExceptionRecord& r) {
    return exception_of(r.ExceptionCode, static_cast<u64>(r.ExceptionAddress), reinterpret_cast<const u64*>(r.ExceptionInformation),
                        std::min<u32>(r.NumberParameters, 15), g_wow && r.NumberParameters < 4);
}

// A program that gives up, by abort() or a fast fail, often does so because of an exception. Its record is still on the stack.
// In a 32-bit program the last handler has gone back over it by then, and it is below the stack's end.
std::string on_the_stack(ucontext_t* uc, u32 status) {
    auto& as = AddressSpace::get();
    const u64 top = (g_wow ? stack_of_32(uc) : uc_sp(uc)) & ~7ull, from = g_wow && top > 0x8000 ? top - 0x4000 : top;
    bool there = false;
    for (u64 at = from; from && at < top + 0x10000; at += g_wow ? 4 : 8) {
        if (at == from || !(at & 0xFFF)) there = as.readable(at, 8);
        if (!there) {
            if (at >= top) break;
            continue;
        }
        const u32 code = *gp<u32>(at);
        if (at < top && code != status) continue;  // may be from long ago
        if (code != status && code != 0xE06D7363 && code != 0xE0434352 && code != 0xC0000005 && code != 0xE0000008 && code != 0xC06D007E && code != 0xC06D007F && code != 0xC00000FD) continue;
        if (!as.readable(at, 0x98) || *gp<u32>(at + 4) > 0xFF) continue;
        u64 p[15] = {}, where;
        u32 n;
        if (g_wow) {
            where = gp<u32>(at)[3], n = gp<u32>(at)[4];
            for (u32 i = 0; i < n && n <= 15; ++i) p[i] = gp<u32>(at)[5 + i];
        } else {
            where = gp<u64>(at)[2], n = gp<u32>(at)[6];
            if (n <= 15) std::memcpy(p, gp<u64>(at) + 4, n * 8);
        }
        MemInfo m;
        if (n > 15 || (code == 0xC0000005 && n != 2)) continue;
        if (code != 0xC0000005 && (where < 0x10000 || where >= as.limit() || !as.query(where & ~0xFFFull, m) || !(m.Protect & 0xF0))) continue;
        if (code == 0xE06D7363 && (n < 3 || (p[0] & 0xFFFFFFF0) != 0x19930520)) continue;
        return exception_of(code, where, p, n, g_wow) + (at < top ? "\n  called from " + stack_calls(at, 32) : "");
    }
    return {};
}

long resident(int pid) {
    char path[32], b[64] = {};
    std::snprintf(path, sizeof path, "/proc/%d/statm", pid);
    const int f = ::open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0) return 0;
    const ssize_t n = ::read(f, b, sizeof b - 1);
    ::close(f);
    long all = 0, here = 0;
    return n > 0 && std::sscanf(b, "%ld %ld", &all, &here) == 2 ? here * (sysconf(_SC_PAGESIZE) >> 10) >> 10 : 0;
}

// What it has for itself, and its part of what it shares.
long own_memory(int pid) {
    char path[40], line[128];
    std::snprintf(path, sizeof path, "/proc/%d/smaps_rollup", pid);
    long kb = 0;
    if (FILE* f = std::fopen(path, "re")) {
        while (std::fgets(line, sizeof line, f))
            if (std::sscanf(line, "Pss: %ld", &kb) == 1) break;
        std::fclose(f);
    }
    return kb ? kb >> 10 : resident(pid);
}

// The program, and of a browser's many which one it is. Not the rest of its command line, which can hold what is the user's own.
std::string program(const std::u16string& path, const std::u16string& line) {
    std::string s = file_name(path);
    if (const size_t at = line.find(u"--type="); at != line.npos) s += " " + narrow(line.substr(at, std::min<size_t>(line.find_first_of(u" \"", at), at + 40) - at));
    if (const size_t at = line.find(u"--utility-sub-type="); at != line.npos) s += " " + narrow(line.substr(at + 19, std::min<size_t>(line.find_first_of(u" \"", at), at + 70) - at - 19));
    return s;
}

const char* kind() { return g_wow ? "x86" : g_ec || !kArm ? "x64" : "ARM64"; }

u64 now_ms() {
    timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec * 1000ull + t.tv_nsec / 1000000;
}
const u64 g_began = now_ms();

const char* const g_file = std::getenv("POCKETNT_CRASHES");
const char* const g_version = std::getenv("POCKETNT_VERSION");

int open_file() {
    if (!g_file) return -1;
    const int f = ::open(g_file, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    struct stat st;
    if (f >= 0 && (fstat(f, &st) != 0 || st.st_size > kMostKept)) return ::close(f), -1;
    return f;
}

// When, and with which PocketNT. Allocates nothing.
void stamp(int f) {
    char b[80];
    const time_t t = time(nullptr);
    tm at{};
    gmtime_r(&t, &at);
    size_t n = std::strftime(b, 32, "%Y-%m-%d %H:%M:%S ", &at);
    if (g_version) n += std::snprintf(b + n, sizeof b - n, "%.20s: ", g_version);
    [[maybe_unused]] const ssize_t k = ::write(f, b, n);
}

void write_down(const std::string& s) {
    size_t from = 0;
    while (from < s.size()) {
        const size_t end = std::min(s.find('\n', from), s.size());
        logf("[crash] %s", s.substr(from, end - from).c_str());
        from = end + 1;
    }
    if (const int f = open_file(); f >= 0) {
        stamp(f);
        const std::string all = s + "\n";
        [[maybe_unused]] const ssize_t n = ::write(f, all.data(), all.size());
        ::close(f);
    }
}

std::string memory() {
    const HostMemory m = host_memory();
    char b[96];
    std::snprintf(b, sizeof b, "%llu of %llu MB of memory available", (unsigned long long)(m.available >> 20), (unsigned long long)(m.total >> 20));
    return b;
}

// What the translator kept of a program may be damaged, as when Android ended the app while it was written. It is used all the same, and
// the program fails at each start, forever. So what it failed in is not used again, or all that it had when it was the translator that
// failed. It is translated anew, which costs no more than one slower start.
std::atomic<u64> g_last_pc{0};  // of the last exception

std::string forget_translation(ucontext_t* uc, const ExceptionRecord* rec) {
    std::string out;
#ifdef __aarch64__
    auto& as = AddressSpace::get();
    std::vector<std::shared_ptr<Section>> bad;
    for (const u64 at : {rec ? static_cast<u64>(rec->ExceptionAddress) : g_last_pc.load(), g_last_pc.load(), uc_pc(uc), static_cast<u64>(uc->uc_mcontext.regs[30])}) {
        const auto sec = at >= 0x10000 && at < as.limit() ? as.section_at(at) : nullptr;
        if (!sec) continue;
        if (sec->translated) bad.push_back(sec);
        else if (sec->image && upcase(file_u16(sec->nt_path)).starts_with(u"XTAJIT"))
            for (auto& s : as.sections())
                if (s && s->translated) bad.push_back(s);
    }
    size_t n = 0;
    for (auto& s : bad)
        if (::unlink(s->host_path.c_str()) == 0 && ++n <= 3) out += (n > 1 ? ", " : "") + s->host_path.substr(s->host_path.rfind('/') + 1);
    if (n > 3) out += " and " + std::to_string(n - 3) + " more";
    if (n) out = "\n  kept of its translation, and not used again: " + out;
#endif
    return out;
}

}  // namespace

void crash_seen(ucontext_t* uc, const ExceptionRecord& rec) {
    if (!t_self || !t_self->teb || !process().cell) return;
    g_last_pc = static_cast<u64>(rec.ExceptionAddress);
    // Some programs live with exceptions by the thousand, always from the same places. Each place counts once.
    static std::array<std::atomic<u64>, 64> places;
    static std::atomic<u32> written{0};
    const u64 pc = static_cast<u64>(rec.ExceptionAddress), kind = rec.NumberParameters >= 3 ? static_cast<u64>(rec.ExceptionInformation[2]) : 0;
    const u64 key = (pc + kind * 7) * 31 + rec.ExceptionCode;
    auto& slot = places[(key >> 2) % places.size()];
    if (slot.exchange(key, std::memory_order_relaxed) == key || written.fetch_add(1, std::memory_order_relaxed) > 3000) return;
    std::string s = exception_of(rec) + "\n  called from " + callers(uc);
    if (s.size() > kMostSeen) s.resize(kMostSeen);
    ke::Guard g;
    if (process().cell) process().cell->last_exception.assign(s.data(), s.size());
}

void crash_ends(ucontext_t* uc, const char* how, u32 status, const ExceptionRecord* rec) {
    static std::atomic<bool> once{false};
    if (once.exchange(true)) return;
    Process& p = process();
    char b[160];
    const u64 ran = now_ms() - g_began;
    std::snprintf(b, sizeof b, " (%d, %s) after %llu.%llu s: ", static_cast<int>(getpid()), kind(), (unsigned long long)ran / 1000, (unsigned long long)ran % 1000 / 100);
    std::string s = program(p.image_path, p.command_line) + b + how;
    if (rec) s += " " + exception_of(*rec);
    else s += ", status " + number(status);
    s += "\n  called from " + callers(uc);
    if (!rec || rec->ExceptionCode == st::BREAKPOINT)
        if (const std::string e = on_the_stack(uc, status); !e.empty()) s += "\n  because of " + e;
    if (!rec && p.cell) {
        ke::Guard g;
        if (!p.cell->last_exception.empty()) s += "\n  its last exception: " + std::string(p.cell->last_exception.data(), p.cell->last_exception.size());
    }
    s += forget_translation(uc, rec);
    std::snprintf(b, sizeof b, "\n  %zu threads, the program has %ld MB, ", live_thread_count(), resident(getpid()));
    write_down(s + b + memory());
}

std::string crash_fast_fail(u64 code) {
    char b[24];
    std::snprintf(b, sizeof b, " (%llu)", (unsigned long long)code);
    return std::string("gave up because of ") + fast_fail(code) + b;
}

static std::string other(const std::u16string& path, const std::u16string& line, int pid) {
    char b[24];
    std::snprintf(b, sizeof b, " (%d)", pid);
    return program(path, line) + b;
}

void crash_ended(const Process& p, u32 status) {
    std::string last, s = other(p.image_path, p.command_line, p.host_pid) + " was ended by " + file_name(process().image_path) + " with " + number(status);
    {
        ke::Guard g;
        if (p.cell) last.assign(p.cell->last_exception.data(), p.cell->last_exception.size());
    }
    write_down(s + (last.empty() ? "" : "\n  its last exception: " + last));
}

void crash_vanished(const ke::Cell& c) {
    const std::string last(c.last_exception.data(), c.last_exception.size());
    write_down(other({c.nt_path.data(), c.nt_path.size()}, {c.command_line.data(), c.command_line.size()}, c.host_pid) +
               " is gone without a word, as when Android ends it because memory is short or the app has too many processes; now " + memory() +
               (last.empty() ? "" : "\n  its last exception: " + last));
}

static char g_name[128] = "a program";  // for a moment when nothing can be allocated

void crash_ready() {
    std::snprintf(g_name, sizeof g_name, "%s (%d, %s)", program(process().image_path, process().command_line).c_str(), static_cast<int>(getpid()), kind());
}

void crash_kernel(const char* what) {
    char all[800];
    const int n = std::snprintf(all, sizeof all, "%s: a mistake of PocketNT's own: %s\n", g_name, what);
    logf("[crash] %s", all);
    if (const int f = open_file(); f >= 0) {
        stamp(f);
        [[maybe_unused]] const ssize_t k = ::write(f, all, std::min<size_t>(n, sizeof all - 1));
        ::close(f);
    }
    if (process().cell) process().cell->exit_status = st::ACCESS_VIOLATION;  // said already; without the lock, which this may have
}

// What the last minutes were like, for when Android ends the whole app: then nothing else can say it.
void watch_memory() {
    static constexpr u64 kSteps[] = {2048, 1536, 1024, 768, 512, 384, 256, 128};
    size_t at = 0;
    for (;; ::sleep(1)) {
        const u64 now = host_memory().available >> 20;
        size_t next = at;
        while (next < std::size(kSteps) && now < kSteps[next]) ++next;
        if (next <= at) {
            while (at && now > kSteps[at - 1] * 3 / 2) --at;
            continue;
        }
        at = next;
        std::vector<std::pair<long, std::string>> all;
        long sum = 0;
        for (const auto& [pid, name] : ke::running()) {
            const long mb = own_memory(pid);
            sum += mb;
            all.emplace_back(mb, file_name(name));
        }
        std::sort(all.rbegin(), all.rend());
        std::string s;
        for (size_t i = 0; i < all.size() && i < 6; ++i) s += (i ? ", " : "") + all[i].second + " " + std::to_string(all[i].first);
        logf("[memory] %llu MB available; %zu programs have %ld MB: %s", (unsigned long long)now, all.size(), sum, s.c_str());
    }
}

}  // namespace pn
