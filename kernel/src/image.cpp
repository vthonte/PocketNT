#include "image.hpp"
#include "syscall.hpp"

#include "fs.hpp"

#include <atomic>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "counter.hpp"
#include "file.hpp"
#include "log.hpp"
#include "linux.hpp"
#include "oldcpu.hpp"
#include "vm.hpp"
#include "thread.hpp"

namespace pn {

Section::~Section() {
    if (fd >= 0) ::close(fd);
}

int reopen_file(int fd) {
    char path[32];
    std::snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
    int mode = fcntl(fd, F_GETFL);
    int own = mode < 0 ? -1 : ::open(path, (mode & O_ACCMODE) | O_CLOEXEC);
    return own >= 0 ? own : dup(fd);
}

void Section::use_file(int file) {
    fd = file;
    if (fd >= 0) section_open(fd, image);
}

template <typename T>
static T rd(const u8* p) {
    T v;
    std::memcpy(&v, p, sizeof(T));
    return v;
}

static bool full_pread(int fd, void* dst, size_t len, off_t off) {
    auto* p = static_cast<u8*>(dst);
    while (len) {
        ssize_t n = pread(fd, p, len, off);
        if (n <= 0) return false;
        p += n;
        len -= n;
        off += n;
    }
    return true;
}

// ---- x64 programs ---------------------------------------------------------------------------
#ifndef __x86_64__
bool g_ec = false;
#endif
constinit thread_local bool t_arm64_view = false;
u64 g_translator = 0, g_translator_end = 0;
bool x64_allowed() {
    if (kX64) return false;  // no translator is needed
    static const bool yes = [] {
        const char* v = std::getenv("POCKETNT_X64");  // 0: do without
        ResolvedPath rp;
        return !(v && *v == '0') && nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\System32\\xtajit64.dll", rp)) && rp.exists;
    }();
    return yes;
}
bool g_wow = false, g_wow_up = false;
bool x86_allowed() {
    static std::atomic<bool> yes{false};
    if (yes) return true;
    static const bool off = [] {
        const char* v = std::getenv("POCKETNT_X86");  // 0: do without
        return v && *v == '0';
    }();
    if (off) return false;
    // Only a yes is kept: the app can add these files while programs run, ntdll.dll as the last one.
    for (const char16_t* f : {u"\\??\\C:\\Windows\\SysWOW64\\ntdll.dll", kX64 ? u"\\??\\C:\\Windows\\System32\\wow64cpu.dll" : u"\\??\\C:\\Windows\\System32\\xtajit.dll"}) {
        ResolvedPath rp;
        if (!nt_success(resolve_nt_path(f, rp)) || !rp.exists) return false;
    }
    return yes = true;
}
// The names of the DLLs that an image cannot start without, in capitals.
std::vector<std::u16string> image_imports(int fd, const ImageInfo& img) {
    std::vector<std::u16string> names;
    auto read = [&](u32 rva, void* dst, size_t len) {
        for (auto& s : img.sections)
            if (rva >= s.va && u64{rva} + len <= u64{s.va} + s.raw_size) return full_pread(fd, dst, len, s.raw_off + (rva - s.va));
        return false;
    };
    for (u32 at = img.imports_rva; at && names.size() < 1000; at += 20) {
        u32 entry[5];
        if (!read(at, entry, sizeof entry) || !entry[3]) break;
        std::u16string name;
        for (char ch; name.size() < 260 && read(entry[3] + static_cast<u32>(name.size()), &ch, 1) && ch;) name += static_cast<u8>(ch);
        names.push_back(upcase(name));
    }
    return names;
}

bool ImageInfo::runs() const {
    if (g_wow && machine == IMAGE_FILE_MACHINE_I386) return true;
    return il_only || machine == (ec_view() ? IMAGE_FILE_MACHINE_AMD64 : kMachine);
}
void ec_mark(u64 at, u64 size, bool native) {
    if (!ec_view() || !process().peb) return;
    const u64 map = *gp<u64>(process().peb + kPebEcCodeBitMap), end = (at + size + 0xFFF) >> 12;
    if (!map) return;
    for (u64 pg = at >> 12; pg < end;) {
        u8& b = *gp<u8>(map + (pg >> 3));
        const u8 bits = static_cast<u8>(0xFFu << (pg & 7) & (end - (pg & ~7ull) < 8 ? (1u << (end & 7)) - 1 : 0xFFu));
        // Only what changes is written: the map is large, and most of it is never touched.
        if (const u8 now = __atomic_load_n(&b, __ATOMIC_RELAXED); native && (now & bits) != bits) __atomic_fetch_or(&b, bits, __ATOMIC_RELAXED);
        else if (!native && now & bits) __atomic_fetch_and(&b, static_cast<u8>(~bits), __ATOMIC_RELAXED);
        pg = (pg | 7) + 1;
    }
}
bool ec_native(u64 at) {
    const u64 map = g_ec && process().peb ? *gp<u64>(process().peb + kPebEcCodeBitMap) : 0;
    return !map || at >= AddressSpace::get().limit() || (*gp<u8>(map + (at >> 15)) >> (at >> 12 & 7) & 1);
}
// chpe_metadata, as LLVM's COFF.h has it.
static u64 chpe_of(u64 base) {
    const u64 oh = base + *gp<u32>(base + 0x3C) + 24;
    if (*gp<u16>(oh) != 0x20B) return 0;  // .NET's assemblies are often PE32
    const u32 cfg = *gp<u32>(oh + 0x70 + 80), size = *gp<u32>(oh + 56);
    if (!cfg || cfg + 0xD0ull > size || *gp<u32>(base + cfg) < 0xD0) return 0;
    const u64 m = *gp<u64>(base + cfg + 0xC8);
    return m >= base && m + 0x60 <= base + size ? m : 0;
}
void ec_mark_image(u64 base) {
    const u64 m = chpe_of(base);
    if (!m) return;
    const u32 at = *gp<u32>(m + 4), n = *gp<u32>(m + 8);
    int marked = 0;
    for (u32 i = 0; i < n; ++i) {
        const u32 start = *gp<u32>(base + at + 8 * i), len = *gp<u32>(base + at + 8 * i + 4);
        if ((start & 3) == 1) ec_mark(base + (start & ~3u), len, true), ++marked;
    }
    PN_INFO("[ec] %llx: %d native ranges", (unsigned long long)base, marked);
}

static bool read_rva(int fd, const ImageInfo& img, u32 rva, void* dst, u32 len) {
    for (auto& s : img.sections)
        if (rva >= s.va && u64{rva} + len <= u64{s.va} + s.raw_size) return full_pread(fd, dst, len, s.raw_off + (rva - s.va));
    return false;
}

// The ARM64 view of an ARM64X file: the load configuration leads to the dynamic relocation table, where
// the entries with symbol 6 say what differs from the view on disk.
static void read_arm64x(int fd, ImageInfo& img, u32 config_rva) {
    u8 cfg[0xE6];
    if (!config_rva || !read_rva(fd, img, config_rva, cfg, sizeof cfg) || rd<u32>(cfg) < sizeof cfg) return;
    u32 off = rd<u32>(cfg + 0xE0);
    u16 section = rd<u16>(cfg + 0xE4);
    if (!section || section > img.sections.size()) return;
    const u32 table = img.sections[section - 1].va + off;
    u8 head[8];
    if (!read_rva(fd, img, table, head, 8) || rd<u32>(head) != 1) return;
    const u32 size = rd<u32>(head + 4);
    if (size > (16u << 20)) return;
    std::vector<u8> t(size);
    if (!read_rva(fd, img, table + 8, t.data(), size)) return;
    for (size_t at = 0; at + 12 <= t.size();) {
        const u64 symbol = rd<u64>(&t[at]);
        const size_t end = at + 12 + rd<u32>(&t[at + 8]);
        at += 12;
        if (end > t.size()) return;
        if (symbol != 6) {
            at = end;
            continue;
        }
        while (at + 8 <= end) {
            const u32 page = rd<u32>(&t[at]), block = rd<u32>(&t[at + 4]);
            if (block < 8 || at + block > end) return;
            for (size_t e = at + 8; e + 2 <= at + block;) {
                const u16 v = rd<u16>(&t[e]);
                e += 2;
                if (!v) break;  // padding
                ImageInfo::Change c{page + (v & 0xFFFu), 0, false, 0};
                const u32 kind = (v >> 12) & 3, arg = v >> 14;
                if (kind == 2) {  // add or subtract a multiple of 4 or 8
                    if (e + 2 > at + block) return;
                    const i64 d = i64{rd<u16>(&t[e])} * ((arg & 2) ? 8 : 4);
                    e += 2;
                    c.size = 4, c.add = true, c.value = static_cast<u64>((arg & 1) ? -d : d);
                } else {  // zeros, or a value that follows
                    c.size = static_cast<u8>(1u << arg);
                    if (kind == 1) {
                        if (e + c.size > at + block) return;
                        std::memcpy(&c.value, &t[e], c.size);
                        e += c.size;
                    }
                }
                img.changes.push_back(c);
            }
            at += block;
        }
        at = end;
    }
}

static void make_changes(u8* image, u64 size, const std::vector<ImageInfo::Change>& changes) {
    for (auto& c : changes) {
        if (u64{c.rva} + c.size > size) continue;
        u64 v = c.value;
        if (c.add) v += rd<u32>(image + c.rva);
        std::memcpy(image + c.rva, &v, c.size);
    }
}

static NTSTATUS parse_headers(int fd, const u8* hdr, ssize_t n, ImageInfo& out, u32& config_rva) {
    if (n < 0x40 || hdr[0] != 'M' || hdr[1] != 'Z') return 0xC000012F;  // STATUS_INVALID_IMAGE_NOT_MZ: a script, say
    u32 lfanew = rd<u32>(hdr + 0x3C);
    if (lfanew + 0x18 + 0x70 > static_cast<u32>(n) || rd<u32>(hdr + lfanew) != 0x4550) return st::INVALID_IMAGE_FORMAT;
    const u8* fh = hdr + lfanew + 4;
    const u8* oh = fh + 20;
    out.machine = rd<u16>(fh + 0);
    u16 nsec = rd<u16>(fh + 2);
    u16 opt_size = rd<u16>(fh + 16);
    out.characteristics = rd<u16>(fh + 18);
    const u16 magic = rd<u16>(oh);
    if (magic != 0x20B && magic != 0x10B) return st::INVALID_IMAGE_FORMAT;
    const bool wide = magic == 0x20B;  // PE32+
    out.entry_rva = rd<u32>(oh + 0x10);
    out.image_base = wide ? rd<u64>(oh + 0x18) : rd<u32>(oh + 0x1C);
    out.os_major = rd<u16>(oh + 0x28);
    out.os_minor = rd<u16>(oh + 0x2A);
    out.subsystem_major = rd<u16>(oh + 0x30);
    out.subsystem_minor = rd<u16>(oh + 0x32);
    out.size_of_image = rd<u32>(oh + 0x38);
    out.size_of_headers = rd<u32>(oh + 0x3C);
    out.checksum = rd<u32>(oh + 0x40);
    out.subsystem = rd<u16>(oh + 0x44);
    out.dll_characteristics = rd<u16>(oh + 0x46);
    out.stack_reserve = wide ? rd<u64>(oh + 0x48) : rd<u32>(oh + 0x48);
    out.stack_commit = wide ? rd<u64>(oh + 0x50) : rd<u32>(oh + 0x4C);
    out.loader_flags = rd<u32>(oh + (wide ? 0x68 : 0x58));
    const u8* dirs = oh + (wide ? 0x70 : 0x60);
    const u32 ndirs = rd<u32>(dirs - 4);
    auto dir = [&](u32 i) { return i < ndirs && dirs + 8 * i + 8 <= hdr + n ? rd<u32>(dirs + 8 * i) : 0u; };
    out.functions_rva = dir(3);
    out.functions_size = out.functions_rva ? rd<u32>(dirs + 3 * 8 + 4) : 0;
    if (u64{out.functions_rva} + out.functions_size > out.size_of_image) out.functions_size = 0;
    out.reloc_rva = dir(5);
    out.reloc_size = out.reloc_rva ? rd<u32>(dirs + 5 * 8 + 4) : 0;
    config_rva = out.config_rva = dir(10);
    out.exports_rva = dir(0);
    out.imports_rva = dir(1);
    const u8* sh = oh + opt_size;
    if (sh + nsec * 40 > hdr + n) return st::INVALID_IMAGE_FORMAT;
    out.sections.clear();
    out.contains_code = false;
    for (u16 i = 0; i < nsec; ++i, sh += 40) {
        ImageInfo::Sec s{};
        std::memcpy(s.name, sh, 8);
        s.vsize = rd<u32>(sh + 8);
        s.va = rd<u32>(sh + 12);
        s.raw_size = rd<u32>(sh + 16);
        s.raw_off = rd<u32>(sh + 20);
        s.chars = rd<u32>(sh + 36);
        if (s.chars & 0x20) out.contains_code = true;  // IMAGE_SCN_CNT_CODE
        out.sections.push_back(s);
    }
    out.wide = wide;
    if (!wide) {
        // Only .NET code that is not for 32-bit processes alone: COMIMAGE_FLAGS_ILONLY 1, 32BITREQUIRED 2,
        // which together with 32BITPREFERRED 0x20000 holds for programs, not for libraries.
        u32 flags = 0;
        if (!dir(14) || !read_rva(fd, out, dir(14) + 16, &flags, 4) || !(flags & 1) || ((flags & 2) && !(flags & 0x20000)))
            out.il_only = false;
        else
            out.il_only = true;
        out.managed = flags & 1;
        out.prefers_x86 = out.il_only && (flags & 0x20002) == 0x20002;
        if (!out.il_only && out.machine != IMAGE_FILE_MACHINE_I386) return st::INVALID_IMAGE_FORMAT;
    }
    if (!out.size_of_image || out.size_of_headers > out.size_of_image) return st::INVALID_IMAGE_FORMAT;
    return st::SUCCESS;
}

NTSTATUS read_image_info(int fd, ImageInfo& out) {
    u8 hdr[4096];
    ssize_t n = pread(fd, hdr, sizeof(hdr), 0);
    u32 config_rva = 0;
    NTSTATUS s = parse_headers(fd, hdr, n, out, config_rva);
    if (!nt_success(s)) return s;
    if (!kX64 && out.machine == (ec_view() ? IMAGE_FILE_MACHINE_ARM64 : IMAGE_FILE_MACHINE_AMD64)) {
        read_arm64x(fd, out, config_rva);
        if (!out.changes.empty()) {
            make_changes(hdr, static_cast<u64>(n), out.changes);
            s = parse_headers(fd, hdr, n, out, config_rva);
            if (!nt_success(s)) return s;
        }
    }
    struct stat sb;
    out.file_size = fstat(fd, &sb) == 0 ? static_cast<u32>(sb.st_size) : 0;
    return st::SUCCESS;
}

static u32 section_protection(u32 chars) {
    bool x = chars & 0x20000000, r = chars & 0x40000000, w = chars & 0x80000000;
    if (x) return w ? PAGE_EXECUTE_WRITECOPY : PAGE_EXECUTE_READ;
    if (w) return PAGE_WRITECOPY;
    (void)r;
    return PAGE_READONLY;
}

static bool runs_code(const ImageInfo::Sec& s) { return s.chars & 0x20000000; }

// before(page) is called for each page that is going to change.
template <class F>
static void relocate(u8* image, const ImageInfo& img, u64 delta, F&& before) {
    if (!img.reloc_rva || !img.reloc_size || u64{img.reloc_rva} + img.reloc_size > img.size_of_image) return;
    const u8 *p = image + img.reloc_rva, *end = p + img.reloc_size;
    while (p + 8 <= end) {
        const u32 page = rd<u32>(p), block = rd<u32>(p + 4);
        if (block < 8 || p + block > end) break;
        if (page < img.size_of_image) before(page);
        for (const u8* e = p + 8; e + 2 <= p + block; e += 2) {
            const u16 v = rd<u16>(e);
            const u32 rva = page + (v & 0xFFF);
            if (u64{rva} + 8 > img.size_of_image) continue;
            u8* at = image + rva;
            switch (v >> 12) {
                case 0: break;  // IMAGE_REL_BASED_ABSOLUTE
                case 3: { u32 x = rd<u32>(at) + static_cast<u32>(delta); std::memcpy(at, &x, 4); break; }  // HIGHLOW
                case 10: { u64 x = rd<u64>(at) + delta; std::memcpy(at, &x, 8); break; }                   // DIR64
                default: logf("[image] unsupported relocation type %u", v >> 12);
            }
        }
        p += block;
    }
}

// The mapped headers carry the actual base, as the Windows memory manager does.
static void write_base(u8* image, const ImageInfo& img, u64 base) {
    u8* oh = image + rd<u32>(image + 0x3C) + 24;
    if (!img.wide) {
        u32 low = static_cast<u32>(base);
        std::memcpy(oh + 0x1C, &low, 4);
    } else {
        std::memcpy(oh + 0x18, &base, 8);
    }
}

#ifndef __x86_64__
// In what x64 programs load, the metadata that the load configuration leads to tells of the ARM64 code. 0: there is none, as in
// the programs themselves.
static u64 ec_metadata(const u8* image, const ImageInfo& img) {
    auto inside = [&](u64 at, u64 n) { return at && at + n <= img.size_of_image; };
    const u64 config = img.config_rva;
    if (img.machine != IMAGE_FILE_MACHINE_AMD64 || !inside(config, 0xD0) || rd<u32>(image + config) < 0xD0) return 0;
    const u64 metadata = rd<u64>(image + config + 0xC8) - img.image_base;
    return inside(metadata, 0x48) ? metadata : 0;
}

// Where ARM64 code is, start and size. x64 code is left out, and what a packed program has in its place: four bytes of that
// can look like any instruction.
static std::vector<std::pair<u32, u32>> arm64_ranges(const u8* image, const ImageInfo& img) {
    std::vector<std::pair<u32, u32>> out;
    auto add = [&](u32 at, u32 bytes) {
        if (at < img.size_of_image) out.emplace_back(at, std::min(bytes, img.size_of_image - at));
    };
    if (img.machine != IMAGE_FILE_MACHINE_AMD64) {
        for (auto& sc : img.sections)
            if (runs_code(sc)) add(sc.va, std::max(sc.vsize, sc.raw_size));
    } else if (const u64 metadata = ec_metadata(image, img)) {
        const u32 map = rd<u32>(image + metadata + 4), count = rd<u32>(image + metadata + 8);
        if (map && map + u64{count} * 8 <= img.size_of_image)
            for (u32 i = 0; i < count; ++i)
                if (const u32 at = rd<u32>(image + map + 8 * i); (at & 3) <= 1)  // ARM64 and ARM64EC; 2 is x64
                    add(at & ~3u, rd<u32>(image + map + 8 * i + 4));
    }
    return out;
}

// The functions of ARM64 code, start and size, as the image's own tables name them: between them there is data that looks
// like any instruction. In what x64 programs load, the exception directory is for x64 code, and that of ARM64EC is in the
// metadata.
struct Arm64Code {
    std::vector<std::pair<u32, u32>> functions;
    std::vector<u32> starts;  // what is exported and what pointers lead to
};
static Arm64Code arm64_code(const u8* image, const ImageInfo& img) {
    u32 rva = img.functions_rva, bytes = img.functions_size;
    auto inside = [&](u64 at, u64 n) { return at && at + n <= img.size_of_image; };
    if (img.machine == IMAGE_FILE_MACHINE_AMD64) {
        const u64 metadata = ec_metadata(image, img);
        if (!metadata) return {};
        rva = rd<u32>(image + metadata + 0x40), bytes = rd<u32>(image + metadata + 0x44);
    }
    const auto ranges = arm64_ranges(image, img);
    Arm64Code out;
    if (!inside(rva, bytes)) return out;
    for (u32 i = 0; i + 8 <= bytes; i += 8) {
        const u32 begin = rd<u32>(image + rva + i), how = rd<u32>(image + rva + i + 4);
        u32 size = (how >> 2 & 0x7FF) * 4;  // packed unwind data has the length, else the record it leads to
        if (!(how & 3)) {
            if (!inside(how, 4)) continue;
            size = (rd<u32>(image + how) & 0x3FFFF) * 4;
        }
        if (!(begin & 3) && inside(begin, size)) out.functions.emplace_back(begin, size);
    }
    auto start = [&](u64 at) {
        for (auto [from, n] : ranges)
            if (at - from < n) return out.starts.push_back(static_cast<u32>(at));
    };
    if (inside(img.exports_rva, 40)) {
        const u32 count = rd<u32>(image + img.exports_rva + 20), table = rd<u32>(image + img.exports_rva + 28);
        if (inside(table, u64{count} * 4))
            for (u32 i = 0; i < count; ++i) start(rd<u32>(image + table + 4 * i));
    }
    if (!inside(img.reloc_rva, img.reloc_size)) return out;
    for (u32 p = img.reloc_rva, end = p + img.reloc_size; p + 8 <= end;) {
        const u32 page = rd<u32>(image + p), block = rd<u32>(image + p + 4);
        if (block < 8 || block > end - p) break;
        for (u32 e = p + 8; e + 2 <= p + block; e += 2)
            if (const u16 v = rd<u16>(image + e); v >> 12 == 10 && inside(u64{page} + (v & 0xFFF), 8))
                start(rd<u64>(image + page + (v & 0xFFF)) - img.image_base);
        p += block;
    }
    return out;
}

#endif

#ifdef __x86_64__
// Two of Windows' numbers are calls of Linux that no filter keeps from it: uretprobe (335, since 6.11) and uprobe (336, since 6.18). With
// one more bit, which cpu_service does not look at, they are none of Linux'.
static void keep_from_linux(u8* image, const ImageInfo& img) {
    static constexpr u8 kStart[] = {0x4C, 0x8B, 0xD1, 0xB8};  // mov r10, rcx; mov eax, number
    for (auto& s : img.sections) {
        if (!runs_code(s) || s.va >= img.size_of_image) continue;
        u8 *at = image + s.va, *end = at + std::min(s.vsize, img.size_of_image - s.va);
        for (; (at = std::search(at, end, std::begin(kStart), std::end(kStart))) != end; ++at)
            if (end - at >= 8)
                if (const u32 number = rd<u32>(at + 4); number == 335 || number == 336) at[6] = 1;
    }
}
#endif

// The image as it is in memory, into writable zeros, but for the address it is at. `pieces` is what has to follow it
// (oldcpu.hpp), from its last page on.
static bool lay_out(const Section& sec, u8* image, std::vector<u32>& pieces) {
    const ImageInfo& img = sec.img;
    if (!full_pread(sec.fd, image, std::min<u32>(img.size_of_headers, img.file_size), 0)) return false;
    for (auto& sc : img.sections) {
        u32 raw = std::min<u32>(sc.raw_size, sc.vsize ? static_cast<u32>(align_up(sc.vsize, 0x200)) : sc.raw_size);
        raw = std::min<u32>(raw, img.size_of_image - std::min(sc.va, img.size_of_image));
        if (raw && sc.raw_off && !full_pread(sec.fd, image + sc.va, raw, sc.raw_off)) return false;
    }
    make_changes(image, img.size_of_image, img.changes);
#ifdef __x86_64__
    if (img.wide && upcase(sec.nt_path).ends_with(u"\\NTDLL.DLL")) keep_from_linux(image, img);
#else
    if ((on_linux() || counter_silent()) && img.wide)
        for (auto [at, bytes] : arm64_ranges(image, img)) {
            if (on_linux()) linux_replace_counters(image + at, bytes);
            if (counter_silent()) replace_frequency_reads(image + at, bytes);
        }
    if (no_atomics() && img.wide) {
        const auto code = arm64_code(image, img);
        pieces = replace_atomics(image, img.size_of_image, code.functions, code.starts,
                                 static_cast<u32>(align_up(img.size_of_image, kPage)));
    }
#endif
    return true;
}

static void settle(u8* image, const ImageInfo& img, u64 base) {
    if (base == img.image_base) return;
    relocate(image, img, base - img.image_base, [](u32) {});
    write_base(image, img, base);
}

// The pieces are in memory behind the image that is at `at`.
static void pieces_ready(u64 at, const ImageInfo& img, u64 bytes) {
    if (!bytes) return;
    const u64 start = at + align_up(img.size_of_image, kPage);
    mprotect(gp<void>(start), bytes, PROT_READ | PROT_EXEC);
    pieces_mapped(start, bytes);
}

static void protect_section(u64 at, const ImageInfo& img, const ImageInfo::Sec& sc, u32 prot) {
    u64 sb = at + align_down(sc.va, kPage);
    u64 ss = align_up(at + sc.va + std::max(sc.vsize, sc.raw_size), kPage) - sb;
    u32 old;
    if (sb + ss > at + img.size_of_image) ss = at + img.size_of_image - sb;
    if (sb < at + img.size_of_image && ss) AddressSpace::get().protect(sb, ss, prot, old);
}

// ---- images that processes share ----
//
// Sections in Windows' files are not aligned to pages, so a file cannot be mapped as it is. For what is installed,
// a copy that can is kept next to the root: laid out as in memory, and relocated to an address of its own that is the
// same in every process. Then the phone has the pages of a DLL once, however many programs use it, and can drop and
// read them again. The last page of the file tells what it was made from; between it and the image are the pieces of
// oldcpu.hpp, if any.

namespace {

struct Origin {
    char magic[8];
    u64 base;
    u64 device, inode, size;
    i64 changed_s, changed_ns;
    u32 image_size, path_len;
};
constexpr char kOriginMagic[8] = {'P', 'N', 'T', 'I', 'M', 'G', '0', '1'};
constexpr char kOriginMagicPieces[8] = {'P', 'N', 'T', 'I', 'M', 'P', '0', '2'};  // made where atomics are replaced
// Where they go: above what programs usually get, and the session (win32k::g_session_base).
constexpr u64 kSharedLow = 0x2000000000, kSharedHigh = 0x2F00000000;
constexpr u64 kSharedLimit = 1ull << 30;  // Keep the on-disk image cache below 1 GiB.

std::string g_images;  // the directory; empty: none
std::vector<std::string> g_installed;  // the directories whose images are kept

bool origin_of(int fd, const std::string& path, Origin& o) {
    struct stat sb;
    if (fstat(fd, &sb) != 0) return false;
    std::memset(&o, 0, sizeof o);
    std::memcpy(o.magic, no_atomics() ? kOriginMagicPieces : kOriginMagic, 8);
    if (counter_silent()) o.magic[6] = 'G';  // without reads of the counter's frequency
    if (on_linux()) o.magic[7] = '3';  // without reads of the cycle counter
    o.device = sb.st_dev, o.inode = sb.st_ino, o.size = static_cast<u64>(sb.st_size);
    o.changed_s = sb.st_ctim.tv_sec, o.changed_ns = sb.st_ctim.tv_nsec;
    o.path_len = static_cast<u32>(path.size());
    return true;
}

bool same_origin(const Origin& a, const Origin& b) {
    return !std::memcmp(a.magic, b.magic, 8) && a.device == b.device && a.inode == b.inode && a.size == b.size &&
           a.changed_s == b.changed_s && a.changed_ns == b.changed_ns && a.path_len == b.path_len;
}

std::string shared_name(const std::string& path, bool ec = ec_view()) {
    u64 h = 0xCBF29CE484222325;
    for (unsigned char c : path) h = (h ^ c) * 0x100000001B3;
    if (ec) h = ~h;  // the view for x64 programs is a file of its own
    char name[24];
    std::snprintf(name, sizeof name, "/%016llx", static_cast<unsigned long long>(h));
    return g_images + name;
}

// The next address for an image, for good: they do not overlap until all have been given out.
u64 new_base(u64 size) {
    int fd = ::open((g_images + "/next").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    flock(fd, LOCK_EX);
    u64 next = 0;
    if (pread(fd, &next, sizeof next, 0) != sizeof next || next < kSharedLow || next + size > kSharedHigh) {
        u32 r = 0;
        if (getentropy(&r, sizeof r) != 0) r = static_cast<u32>(getpid());
        next = kSharedLow + (u64{r & 0xFFFF} << 16);
    }
    u64 after = align_up(next + size, kAllocationGranularity);
    if (pwrite(fd, &after, sizeof after, 0) != sizeof after) next = 0;
    ::close(fd);
    return next;
}

int make_shared_image(const Section& sec, const std::string& name, Origin& o) {
    const ImageInfo& img = sec.img;
    const u64 size = align_up(img.size_of_image, kPage);
    const bool moves = img.reloc_rva && img.reloc_size;
    o.image_size = img.size_of_image;
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return -1;
    auto* image = static_cast<u8*>(p);
    std::string temp = g_images + "/new.XXXXXX";
    int fd = -1;
    std::vector<u32> pieces;
    bool ok = lay_out(sec, image, pieces);
    pieces.resize(align_up(pieces.size() * 4, kPage) / 4);
    const u64 behind = pieces.size() * 4, end_of_all = size + behind;
    o.base = moves ? new_base(end_of_all) : img.image_base;
    if (ok && o.base) settle(image, img, o.base);
    ok = ok && o.base && (fd = mkostemp(temp.data(), O_CLOEXEC)) >= 0 &&
         ftruncate(fd, static_cast<off_t>(end_of_all + kPage)) == 0 &&
         (!behind || pwrite(fd, pieces.data(), behind, static_cast<off_t>(size)) == static_cast<ssize_t>(behind));
    static const u8 zeros[kPage] = {};
    for (u64 at = 0; ok && at < size;) {
        if (!std::memcmp(image + at, zeros, kPage)) {
            at += kPage;
            continue;
        }
        u64 end = at + kPage;
        while (end < size && std::memcmp(image + end, zeros, kPage)) end += kPage;
        while (ok && at < end) {
            ssize_t n = pwrite(fd, image + at, end - at, static_cast<off_t>(at));
            if (n > 0) at += static_cast<u64>(n);
            else ok = n < 0 && errno == EINTR;
        }
    }
    munmap(p, size);
    // What it was made from is written last, when the rest is safe.
    std::string tail(reinterpret_cast<char*>(&o), sizeof o);
    tail += sec.host_path;
    ok = ok && tail.size() <= kPage && fdatasync(fd) == 0 &&
         pwrite(fd, tail.data(), tail.size(), static_cast<off_t>(end_of_all)) == static_cast<ssize_t>(tail.size()) &&
         rename(temp.c_str(), name.c_str()) == 0;
    if (!ok && fd >= 0) {
        unlink(temp.c_str());
        ::close(fd);
        fd = -1;
    }
    return fd;
}

int shared_image(const Section& sec, Origin& o) {
    if (g_images.empty() || !sec.img.wide || sec.img.size_of_image < kPage) return -1;
    bool installed = false;
    for (auto& d : g_installed) installed |= sec.host_path.compare(0, d.size(), d) == 0;
    if (!installed || !origin_of(sec.fd, sec.host_path, o)) return -1;
    const std::string name = shared_name(sec.host_path);
    int fd = ::open(name.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        Origin there;
        struct stat sb;
        if (fstat(fd, &sb) == 0 && sb.st_size >= static_cast<off_t>(align_up(sec.img.size_of_image, kPage) + kPage) &&
            pread(fd, &there, sizeof there, sb.st_size - static_cast<off_t>(kPage)) == sizeof there &&
            there.path_len <= kPage - sizeof there && same_origin(o, there) && there.image_size == sec.img.size_of_image) {
            std::string from(there.path_len, '\0');
            if (pread(fd, from.data(), from.size(), sb.st_size - static_cast<off_t>(kPage) + sizeof there) ==
                    static_cast<ssize_t>(from.size()) && from == sec.host_path) {
                timespec used[2] = {{0, UTIME_OMIT}, {time(nullptr), 0}};
                futimens(fd, used);
                o = there;
                return fd;
            }
        }
        ::close(fd);
    }
    return make_shared_image(sec, name, o);
}

NTSTATUS map_shared_image(const std::shared_ptr<Section>& sec, int fd, u64 made_for, u64& base, u64 below) {
    const ImageInfo& img = sec->img;
    auto& as = AddressSpace::get();
    u64 at = base ? base : made_for;
    struct stat sb;
    if (fstat(fd, &sb) != 0) return st::INVALID_IMAGE_FORMAT;
    const u64 behind = static_cast<u64>(sb.st_size) - kPage - align_up(img.size_of_image, kPage);
    NTSTATUS s = !base && below && at + img.size_of_image > below
                     ? st::CONFLICTING_ADDRESSES
                     : as.map_view(at, img.size_of_image, MEM_IMAGE, PAGE_READONLY, fd, 0, false, sec, 0, 0, behind);
    if (!nt_success(s)) {
        if (base) return s;
        if (!img.reloc_rva && !(img.dll_characteristics & 0x40)) return st::CONFLICTING_ADDRESSES;
        at = 0;
        s = as.map_view(at, img.size_of_image, MEM_IMAGE, PAGE_READONLY, fd, 0, false, sec, below, 0, behind);
        if (!nt_success(s)) return s;
    }
    pieces_ready(at, img, behind);
    // Code first: it stays as it is in the file.
    for (auto& sc : img.sections)
        if (runs_code(sc)) protect_section(at, img, sc, section_protection(sc.chars));
    if (at != made_for) {
        u64 b = at, n = img.size_of_headers;
        u32 old;
        as.protect(b, n, PAGE_READWRITE, old);
        for (auto& sc : img.sections)
            if (!runs_code(sc)) protect_section(at, img, sc, PAGE_READWRITE);
        relocate(gp<u8>(at), img, at - made_for, [&](u32 page) {
            for (auto& sc : img.sections) {
                if (!runs_code(sc) || page < sc.va || page >= sc.va + sc.vsize) continue;
                u64 p = at + page, two = 2 * kPage;  // a value may reach into the next page
                as.protect(p, two, PAGE_READWRITE, old);
            }
        });
        write_base(gp<u8>(at), img, at);
        for (auto& sc : img.sections)
            if (runs_code(sc)) protect_section(at, img, sc, section_protection(sc.chars));
        b = at, n = img.size_of_headers;
        as.protect(b, n, PAGE_READONLY, old);
    }
    for (auto& sc : img.sections)
        if (!runs_code(sc)) protect_section(at, img, sc, section_protection(sc.chars));
    if (ec_view()) ec_mark_image(at);
    base = at;
    return st::SUCCESS;
}

// Once a day: discard stale images and keep the cache bounded.
void tidy_shared_images() {
    const std::string mark = g_images + "/tidied";
    struct stat sb;
    const time_t now = time(nullptr);
    if (stat(mark.c_str(), &sb) == 0 && now >= sb.st_mtime && now - sb.st_mtime < 86400) return;
    int m = ::open(mark.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (m < 0 || write(m, "1", 1) != 1) return void(m >= 0 && ::close(m));
    ::close(m);
    DIR* d = opendir(g_images.c_str());
    if (!d) return;
    struct Cached { std::string path; u64 size; time_t used; };
    std::vector<Cached> cached;
    u64 total = 0;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name, path = g_images + "/" + name;
        if (name.compare(0, 4, "new.") == 0) {
            if (stat(path.c_str(), &sb) == 0 && now - sb.st_mtime > 3600) unlink(path.c_str());
            continue;
        }
        if (name.size() != 16) continue;
        int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        char tail[kPage + 1] = {};
        bool good = fstat(fd, &sb) == 0 && sb.st_size > static_cast<off_t>(kPage) &&
                    pread(fd, tail, kPage, sb.st_size - static_cast<off_t>(kPage)) == static_cast<ssize_t>(kPage);
        const u64 size = good ? static_cast<u64>(sb.st_size) : 0;
        const time_t used = good ? sb.st_mtime : 0;
        ::close(fd);
        Origin was, is;
        std::memcpy(&was, tail, sizeof was);
        good = good && was.path_len <= kPage - sizeof was;
        const std::string from(tail + sizeof was, good ? was.path_len : 0);
        int src = good ? ::open(from.c_str(), O_RDONLY | O_CLOEXEC) : -1;
        good = src >= 0 && (shared_name(from, false) == path || shared_name(from, true) == path) &&
               origin_of(src, from, is) && same_origin(was, is);
        if (src >= 0) ::close(src);
        if (!good) unlink(path.c_str());
        else {
            cached.push_back({path, size, used});
            total += size;
        }
    }
    closedir(d);
    if (total > kSharedLimit) {
        std::sort(cached.begin(), cached.end(), [](const Cached& a, const Cached& b) { return a.used < b.used; });
        for (const auto& image : cached) {
            if (total <= kSharedLimit) break;
            if (unlink(image.path.c_str()) == 0) total -= image.size;
        }
    }
}

}  // namespace

void images_init(const std::string& root, bool tidy) {
    if (const char* e = std::getenv("POCKETNT_SHARED_IMAGES"); e && *e == '0') return;
    g_images = root + (old_cpu() ? ".images-old-cpu" : ".images");
    if (mkdir(g_images.c_str(), 0700) != 0 && errno != EEXIST) return g_images.clear();
    for (const char* d : {"/Windows/", "/Program Files/", "/Program Files (x86)/", "/Program Files (Arm)/",
                          "/Users/user/AppData/Local/Programs/", "/Users/user/AppData/Local/Apps/2.0/"})
        g_installed.push_back(root + d);
    if (tidy) tidy_shared_images();
}

static NTSTATUS map_image_impl(const std::shared_ptr<Section>& sec, u64& base, u64 zero_bits) {
    const ImageInfo& img = sec->img;
    // A 32-bit program that looks into a 64-bit file has to get it where its pointers reach.
    const u64 below = img.wide ? zero_bits : 0;
    Origin o;
    if (int fd = shared_image(*sec, o); fd >= 0) {
        NTSTATUS s = map_shared_image(sec, fd, o.base, base, below);
        ::close(fd);
        return s;
    }
    auto& as = AddressSpace::get();
    // How much follows the image is known once it is laid out, so that is done apart first where something does.
    std::vector<u32> pieces;
    std::unique_ptr<u8[]> apart;
    if (no_atomics() && img.wide) {
        apart = std::make_unique<u8[]>(img.size_of_image);
        if (!lay_out(*sec, apart.get(), pieces)) return st::INVALID_IMAGE_FORMAT;
    }
    const u64 behind = align_up(pieces.size() * 4, kPage);
    // A 32-bit DLL that can be anywhere goes to the upper end of what programs have, as on Windows. Most say they would like to be at
    // 10000000, and so do old ones that can be nowhere else: these found kernel32.dll there, and their programs did not start.
    const bool aside = !base && img.x86() && img.reloc_rva && img.dll_characteristics & 0x40 && img.characteristics & 0x2000;
    u64 at = base ? base : img.image_base;
    if (aside && nt_success(as.map_view(at = 0, img.size_of_image, MEM_IMAGE | MEM_TOP_DOWN, PAGE_READWRITE, -1, 0, false, sec, 0x7FFFFFFF, 0, behind)))
        base = at;
    else at = base ? base : img.image_base;
    NTSTATUS s = base && aside ? st::SUCCESS
                 : !base && below && at + img.size_of_image > below
                     ? st::CONFLICTING_ADDRESSES
                     : as.map_view(at, img.size_of_image, MEM_IMAGE, PAGE_READWRITE, -1, 0, false, sec, 0, 0, behind);
    if (!nt_success(s)) {
        if (base) return s;  // caller asked for a fixed address
        if (!img.reloc_rva && !(img.dll_characteristics & 0x40)) return st::CONFLICTING_ADDRESSES;
        at = 0;
        s = as.map_view(at, img.size_of_image, MEM_IMAGE, PAGE_READWRITE, -1, 0, false, sec, img.x86() ? 0x7FFFFFFF : img.wide ? below : 0xFFFFFFFF, 0, behind);
        if (!nt_success(s)) return s;
    }
    if (apart) {
        std::memcpy(gp<void>(at), apart.get(), img.size_of_image);
        if (behind) std::memcpy(gp<u8>(at) + align_up(img.size_of_image, kPage), pieces.data(), pieces.size() * 4);
        apart.reset();
    } else if (!lay_out(*sec, gp<u8>(at), pieces)) {
        as.unmap_view(at);
        return st::INVALID_IMAGE_FORMAT;
    }
    settle(gp<u8>(at), img, at);
    __builtin___clear_cache(gp<char>(at), gp<char>(at + align_up(img.size_of_image, kPage) + behind));
    pieces_ready(at, img, behind);
    // Page protections: headers read-only, then each section.
    u64 hb = at, hs = align_up(img.size_of_headers, kPage);
    u32 old;
    as.protect(hb, hs, PAGE_READONLY, old);
    for (auto& sc : img.sections) protect_section(at, img, sc, section_protection(sc.chars));
    base = at;
    if (ec_view()) ec_mark_image(at);
    return st::SUCCESS;
}

// Where the filter does not see every system call, those in Windows' DLLs become an instruction that always faults.
static void replace_calls(const Section& sec, u64 base) {
    const std::string& path = sec.host_path;
    const size_t slash = path.rfind('/');
    const char* name = path.c_str() + (slash == std::string::npos ? 0 : slash + 1);
    auto begins = [&](const char* with) { return strncasecmp(name, with, std::strlen(with)) == 0; };
    // ntdll.dll and win32u.dll, and the translators, which have calls of their own.
    if (!begins("ntdll.dll") && !begins("win32u.dll") && !begins("xtajit") && !begins("wow64")) return;
    int changed = 0;
    for (auto& s : sec.img.sections) {
        if (!(s.chars & 0x20000000)) continue;  // IMAGE_SCN_MEM_EXECUTE
        const u64 from = base + s.va, to = from + (std::min(s.vsize, s.raw_size) & ~3u);
        for (u64 page = align_down(from, kPage); page < to; page += kPage) {
            std::vector<u32> code;  // a copy of the page once there is one to change: Android runs no changed page of a file
            for (u64 at = std::max(page, from); at + 4 <= to && at < page + kPage; at += 4) {
                const u32* p = gp<u32>(at);
                if ((p[0] & 0xFFE0001F) != kSvc || (p[0] >> 5 & 0xFFFF) >= 0x2000) continue;  // the numbers of services end there
                if (code.empty()) code.assign(gp<u32>(page), gp<u32>(page + kPage));
                code[(at - page) / 4] ^= kSvc ^ kHvc;
                ++changed;
            }
            if (code.empty()) continue;
            void* there = gp<void>(page);
            if (mmap(there, kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED)
                fatal("cannot change %s: %s", path.c_str(), strerror(errno));
            std::memcpy(there, code.data(), kPage);
            if (mprotect(there, kPage, PROT_READ | PROT_EXEC) != 0) fatal("cannot change %s: %s", path.c_str(), strerror(errno));
            __builtin___clear_cache(gp<char>(page), gp<char>(page + kPage));
        }
    }
    PN_INFO("[image] %d system calls of %s replaced", changed, path.c_str());
}

#ifdef __x86_64__
// wow64cpu.dll loads GS with a selector before it goes to 32-bit code. On Windows the TEB stays its base; on Linux it would be 0.
// 32-bit code does not use GS: it is left alone.
static void keep_gs(const Section& sec, u64 base) {
    static constexpr u8 kLoads[] = {0x8E, 0xD9, 0x8E, 0xC1, 0x8E, 0xE9};  // mov ds, ecx; mov es, ecx; mov gs, ecx
    for (auto& s : sec.img.sections) {
        if (!(s.chars & 0x20000000)) continue;  // IMAGE_SCN_MEM_EXECUTE
        const u8 *from = gp<u8>(base + s.va), *to = from + std::min(s.vsize, s.raw_size);
        const u8* at = std::search(from, to, std::begin(kLoads), std::end(kLoads));
        if (at == to) continue;
        auto* page = gp<u8>(align_down(reinterpret_cast<u64>(at), kPage));
        if (mprotect(page, 2 * kPage, PROT_READ | PROT_WRITE) != 0) return;  // cpu_lost_segment does it, then, more slowly
        const_cast<u8*>(at)[4] = 0x66, const_cast<u8*>(at)[5] = 0x90;
        mprotect(page, 2 * kPage, PROT_READ | PROT_EXEC);
        return;
    }
}
#endif

static NTSTATUS map_and_prepare(const std::shared_ptr<Section>& sec, u64& base, u64 zero_bits) {
    const NTSTATUS s = map_image_impl(sec, base, zero_bits);
    if (g_untrapped && nt_success(s)) replace_calls(*sec, base);
#ifdef __x86_64__
    if (g_wow && nt_success(s) && upcase(sec->nt_path).ends_with(u"\\WOW64CPU.DLL")) keep_gs(*sec, base);
#endif
    return s;
}

NTSTATUS map_image(const std::shared_ptr<Section>& sec, u64& base, u64 zero_bits) {
    if (g_verbose < 1 || !log_details()) return map_and_prepare(sec, base, zero_bits);
    const auto began = std::chrono::steady_clock::now();
    const NTSTATUS status = map_and_prepare(sec, base, zero_bits);
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count();
    logf("[image] map %s: %lld us (0x%x)", sec->host_path.c_str(), static_cast<long long>(us), status);
    return status;
}

SectionImageInformation image_information(const ImageInfo& img) {
    SectionImageInformation i{};
    i.TransferAddress = img.image_base + img.entry_rva;
    i.MaximumStackSize = img.stack_reserve;
    i.CommittedStackSize = img.stack_commit;
    i.SubSystemType = img.subsystem;
    i.SubSystemMinorVersion = img.subsystem_minor;
    i.SubSystemMajorVersion = img.subsystem_major;
    i.MinorOperatingSystemVersion = img.os_minor;
    i.MajorOperatingSystemVersion = img.os_major;
    i.ImageCharacteristics = img.characteristics;
    i.DllCharacteristics = img.dll_characteristics;
    i.Machine = img.machine;
    i.ImageContainsCode = img.contains_code;
    // ComPlusNativeReady, for any processor; ComPlusILOnly; ComPlusPrefer32bit
    i.ImageFlags = (img.il_only && !img.prefers_x86 ? 1 : 0) | (img.il_only || img.managed ? 2 : 0) | (img.prefers_x86 ? 0x20 : 0);
    i.LoaderFlags = img.loader_flags;
    i.ImageFileSize = img.file_size;
    i.CheckSum = img.checksum;
    return i;
}

namespace {
struct Exports {
    u64 base, dir = 0;  // the export directory, 0: none
    u32 rva, size;

    explicit Exports(u64 b) : base(b) {
        const u64 oh = base + *gp<u32>(base + 0x3C) + 24;
        const u32 dirs = *gp<u16>(oh) == 0x20B ? 0x70 : 0x60;
        rva = *gp<u32>(oh + dirs), size = *gp<u32>(oh + dirs + 4);
        if (rva && size) dir = base + rva;
    }
    // Where one is, by its place in the table; 0 for one of another DLL (a forwarder).
    u64 at(u32 index) const {
        u32 frva = *gp<u32>(base + *gp<u32>(dir + 0x1C) + 4 * index);
        if (!frva || (frva >= rva && frva < rva + size)) return 0;
        if (const u64 m = ec_view() ? chpe_of(base) : 0) {
            const u32 r = *gp<u32>(m + 0x10), rn = *gp<u32>(m + 0x34);
            for (u32 k = 0; k < rn; ++k)
                if (*gp<u32>(base + r + 8 * k) == frva) { frva = *gp<u32>(base + r + 8 * k + 4); break; }
        }
        return base + frva;
    }
};
}  // namespace

void pe_exports(u64 base, const std::function<void(const char*, u64)>& fn) {
    const Exports all(base);
    const u64 ed = all.dir;
    if (!ed) return;
    u32 nnames = *gp<u32>(ed + 0x18);
    u64 names = base + *gp<u32>(ed + 0x20);
    u64 ords = base + *gp<u32>(ed + 0x24);
    for (u32 i = 0; i < nnames; ++i) {
        const char* name = gp<const char>(base + *gp<u32>(names + 4 * i));
        u16 ord = *gp<u16>(ords + 2 * i);
        if (const u64 va = all.at(ord)) fn(name, va);
    }
}

u64 pe_export(u64 base, u32 ordinal) {
    const Exports all(base);
    if (!all.dir) return 0;
    const u32 index = ordinal - *gp<u32>(all.dir + 0x10);
    return index < *gp<u32>(all.dir + 0x14) ? all.at(index) : 0;
}

u64 pe_export(u64 base, const char* want) {
    u64 found = 0;
    pe_exports(base, [&](const char* name, u64 va) {
        if (!found && std::strcmp(name, want) == 0) found = va;
    });
    return found;
}

u64 loaded_dll(const char16_t* want) {
    // PEB.Ldr, its InLoadOrderModuleList, and DllBase and BaseDllName of the LDR_DATA_TABLE_ENTRYs there
    const u32 ldr = g_wow ? 0xC : 0x18, list = g_wow ? 0xC : 0x10, dll = g_wow ? 0x18 : 0x30, name = g_wow ? 0x2C : 0x58, ptr = g_wow ? 4 : 8;
    auto at = [](u64 p) { return g_wow ? *gp<u32>(p) : *gp<u64>(p); };
    auto& as = AddressSpace::get();
    const u64 data = at(process().peb + (g_wow ? kWowPeb : 0) + ldr), head = data + list;
    if (!data) return 0;
    int left = 1024;  // other threads may load something meanwhile
    for (u64 e = at(head); e != head && left-- && as.readable(e, name + 2 * ptr); e = at(e)) {
        const u64 text = at(e + name + ptr);
        const u32 size = *gp<u16>(e + name);
        if (size == 2 * std::char_traits<char16_t>::length(want) && as.readable(text, size) &&
            upcase(std::u16string(gp<char16_t>(text), size / 2)) == want)
            return at(e + dll);
    }
    return 0;
}

std::vector<u8> pe_section_bytes(const std::string& host_path, const char* name) {
    int fd = ::open(host_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    ImageInfo img;
    std::vector<u8> out;
    if (nt_success(read_image_info(fd, img))) {
        for (auto& s : img.sections) {
            if (std::strncmp(s.name, name, 8) == 0) {
                out.resize(std::max(s.vsize, s.raw_size));
                full_pread(fd, out.data(), std::min<u32>(s.raw_size, out.size()), s.raw_off);
                break;
            }
        }
    }
    ::close(fd);
    return out;
}

}  // namespace pn
