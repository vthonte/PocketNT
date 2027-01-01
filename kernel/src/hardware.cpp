#include "hardware.hpp"
#include "cpu_x64.hpp"

#ifdef __aarch64__
#include <asm/hwcap.h>
#endif
#include <fcntl.h>
#include <sys/auxv.h>
#include <sys/statvfs.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <string_view>
#include <tuple>

#include "boot.hpp"
#include "hostinfo.hpp"
#include "log.hpp"

namespace pn {

namespace {

std::string read_file(const char* path) {
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    std::string out;
    char buf[1024];
    ssize_t n;
    while ((n = ::read(fd, buf, sizeof buf)) > 0) out.append(buf, static_cast<size_t>(n));
    ::close(fd);
    // Device tree strings end in NUL, sometimes in a newline too.
    if (auto nul = out.find('\0'); nul != std::string::npos) out.resize(nul);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ' || out.back() == '\t')) out.pop_back();
    while (!out.empty() && (out.front() == ' ' || out.front() == '\t')) out.erase(out.begin());
    return out;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
    return s;
}

u64 parse_cpu_list(const std::string& text) {
    u64 mask = 0;
    std::string_view s = text;
    while (!s.empty()) {
        auto comma = s.find(',');
        std::string_view part = s.substr(0, comma);
        s = comma == std::string_view::npos ? std::string_view() : s.substr(comma + 1);
        while (!part.empty() && std::isspace(static_cast<unsigned char>(part.front()))) part.remove_prefix(1);
        while (!part.empty() && std::isspace(static_cast<unsigned char>(part.back()))) part.remove_suffix(1);
        if (part.empty()) continue;
        auto dash = part.find('-');
        char* end = nullptr;
        unsigned long a = std::strtoul(std::string(part.substr(0, dash)).c_str(), &end, 10);
        unsigned long b = dash == std::string_view::npos ? a : std::strtoul(std::string(part.substr(dash + 1)).c_str(), nullptr, 10);
        if (a > 63) continue;
        b = std::min<unsigned long>(b, 63);
        for (unsigned long i = a; i <= b; ++i) mask |= 1ull << i;
    }
    return mask;
}

u64 parse_cpu_map(const std::string& text) {
    // Comma-separated 32-bit hexadecimal words, most significant first.
    u64 mask = 0;
    std::string_view s = text;
    std::vector<std::string> words;
    while (!s.empty()) {
        auto comma = s.find(',');
        words.emplace_back(s.substr(0, comma));
        s = comma == std::string_view::npos ? std::string_view() : s.substr(comma + 1);
    }
    for (auto it = words.rbegin(); it != words.rend(); ++it) {
        unsigned long word = std::strtoul(it->c_str(), nullptr, 16);
        mask = (mask << 32) | word;
    }
    return mask;
}

u32 read_u32(const std::string& path) {
    std::string s = read_file(path.c_str());
    return s.empty() ? 0 : static_cast<u32>(std::strtoul(s.c_str(), nullptr, 0));
}

u32 read_size(const std::string& path) {
    std::string s = read_file(path.c_str());
    if (s.empty()) return 0;
    char* end = nullptr;
    u64 v = std::strtoull(s.c_str(), &end, 10);
    if (end && *end) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(*end)));
        if (c == 'K') v <<= 10;
        else if (c == 'M') v <<= 20;
        else if (c == 'G') v <<= 30;
    }
    return static_cast<u32>(std::min<u64>(v, 0xFFFFFFFFull));
}

struct ParsedCpu {
    u32 implementer = 0, part = 0, variant = 0, revision = 0;
};

struct CpuInfoText {
    ParsedCpu first;
    std::map<u32, ParsedCpu> by_cpu;
    std::string hardware, model, processor, features;
    std::vector<std::string> feature_list;
};

CpuInfoText parse_cpuinfo() {
    CpuInfoText out;
    std::string text = read_file("/proc/cpuinfo");
    u32 cpu = 0;
    bool have_cpu = false;
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string key = trim(line.substr(0, colon));
        std::string value = trim(line.substr(colon + 1));
        if (key == "processor") {
            cpu = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 10));
            have_cpu = true;
        } else if (key == "CPU implementer") {
            if (have_cpu) out.by_cpu[cpu].implementer = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "CPU part") {
            if (have_cpu) out.by_cpu[cpu].part = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "CPU variant") {
            if (have_cpu) out.by_cpu[cpu].variant = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "CPU revision") {
            if (have_cpu) out.by_cpu[cpu].revision = static_cast<u32>(std::strtoul(value.c_str(), nullptr, 0));
        } else if (key == "Hardware") {
            if (out.hardware.empty()) out.hardware = value;
        } else if (key == "Model") {
            if (out.model.empty()) out.model = value;
        } else if (key == "Processor") {
            if (out.processor.empty()) out.processor = value;
        } else if (key == "Features") {
            if (out.features.empty()) out.features = value;
        }
    }
    std::string_view f = out.features;
    while (!f.empty()) {
        auto sp = f.find(' ');
        std::string_view token = f.substr(0, sp);
        f = sp == std::string_view::npos ? std::string_view() : f.substr(sp + 1);
        if (!token.empty()) out.feature_list.emplace_back(token);
    }
    if (!out.by_cpu.empty()) out.first = out.by_cpu.begin()->second;
    std::sort(out.feature_list.begin(), out.feature_list.end());
    out.feature_list.erase(std::unique(out.feature_list.begin(), out.feature_list.end()), out.feature_list.end());
    return out;
}

const char* implementer_name(u32 implementer) {
    switch (implementer) {
        case 0x41: return "ARM Limited";
        case 0x42: return "Broadcom";
        case 0x43: return "Cavium";
        case 0x44: return "DEC";
        case 0x4E: return "NVIDIA";
        case 0x50: return "APM";
        case 0x51: return "Qualcomm";
        case 0x53: return "Samsung";
        case 0x56: return "Marvell";
        case 0x61: return "Apple";
        case 0x66: return "Faraday";
        case 0x69: return "Intel";
        default: return "";
    }
}

#ifdef __ANDROID__
std::string property(const char* name) {
    char value[PROP_VALUE_MAX] = {};
    __system_property_get(name, value);
    return value;
}

std::string first_property(std::initializer_list<const char*> names) {
    for (const char* n : names) {
        std::string v = property(n);
        if (!v.empty()) return v;
    }
    return {};
}

std::string first_file(std::initializer_list<const char*> paths) {
    for (const char* p : paths) {
        std::string v = read_file(p);
        if (!v.empty()) return v;
    }
    return {};
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Android's ro.soc.model is sometimes the SoC's internal part number rather than its
// marketing name (Samsung Exynos in particular). These are SoC IDs, not phone models.
std::string soc_marketing_model(const std::string& part) {
    static const std::pair<const char*, const char*> kExynos[] = {
        {"s5e8825", "Exynos 1280"}, {"s5e8835", "Exynos 1330"}, {"s5e8845", "Exynos 1380"},
        {"s5e9925", "Exynos 2200"}, {"s5e9935", "Exynos 2400"}, {"s5e8535", "Exynos 850"},
        {"s5e9610", "Exynos 9611"}, {"s5e9630", "Exynos 9610"}, {"s5e9830", "Exynos 980"},
        {"s5e9840", "Exynos 880"},  {"s5e9845", "Exynos 990"}, {"s5e9955", "Exynos 2500"},
    };
    const std::string lower_part = lower(part);
    for (const auto& [code, name] : kExynos)
        if (lower_part == code) return name;
    return part;
}

std::string soc_marketing_manufacturer(const std::string& mfr) {
    const std::string lo = lower(mfr);
    if (lo == "qti" || lo == "qcom") return "Qualcomm";
    if (!mfr.empty() && mfr[0] >= 'a' && mfr[0] <= 'z') {
        std::string out = mfr;
        out[0] = static_cast<char>(out[0] - 'a' + 'A');
        return out;
    }
    return mfr;
}

bool useful_soc_family(const std::string& family) {
    if (family.empty() || lower(family) == "unknown") return false;
    bool has_alpha = false;
    for (unsigned char c : family)
        if (std::isalpha(c)) has_alpha = true;
    return has_alpha;
}
#endif

bool rank_values(const std::vector<u32>& values, std::vector<u8>& ranks) {
    if (values.empty()) return false;
    for (u32 v : values)
        if (!v) return false;
    std::vector<u32> uniq = values;
    std::sort(uniq.begin(), uniq.end());
    uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
    ranks.resize(values.size());
    for (size_t i = 0; i < values.size(); ++i)
        ranks[i] = static_cast<u8>(std::lower_bound(uniq.begin(), uniq.end(), values[i]) - uniq.begin());
    return uniq.size() > 1;
}

HostCpuInfo build_cpu() {
    HostCpuInfo out;
    const u32 n = g_config.cpus ? g_config.cpus : 1;
    CpuInfoText info = parse_cpuinfo();
    out.implementer = info.first.implementer;
    out.part = info.first.part;
    out.variant = info.first.variant;
    out.revision = info.first.revision;
    out.features = info.feature_list;
    if (const char* vendor = implementer_name(out.implementer); vendor && *vendor) out.vendor = vendor;
    if (out.vendor.empty()) out.vendor = "ARM Limited";

#ifdef __ANDROID__
    std::string soc_manufacturer = property("ro.soc.manufacturer");
    std::string soc_model = first_property({"ro.hardware.chipname", "ro.product.chipname", "ro.soc.model"});
    if (soc_model.empty()) soc_model = first_property({"ro.board.platform", "ro.hardware", "ro.product.board"});
    soc_model = soc_marketing_model(soc_model);
    std::string soc;
    if (!soc_model.empty()) {
        std::string model = soc_model;
        // Linux soc_device sysfs often exposes the SoC family (e.g. "Snapdragon") without needing per-SoC tables.
        const std::string family = read_file("/sys/devices/soc0/family");
        if (useful_soc_family(family) && lower(model).find(lower(family)) == std::string::npos)
            model = family + " " + model;
        const std::string mfr = soc_marketing_manufacturer(soc_manufacturer);
        if (!mfr.empty() && lower(model).find(lower(mfr)) == std::string::npos) {
            soc = mfr + " " + model;
        } else {
            soc = model;
        }
    }
    if (soc.empty()) soc = first_file({"/proc/device-tree/model", "/sys/firmware/devicetree/base/model", "/sys/devices/soc0/machine"});
    if (soc.empty()) soc = !info.hardware.empty() ? info.hardware : !info.model.empty() ? info.model : info.processor;
    if (soc.empty()) soc = "ARMv8 Processor";
    out.name = soc;
#else
    if (out.name.empty()) out.name = !info.hardware.empty() ? info.hardware : !info.model.empty() ? info.model : info.processor;
    if (out.name.empty()) out.name = "Generic Processor";
#endif

    char ident[128];
#ifdef __x86_64__
    const ProcessorX64& cpu = cpu_x64();
    out.vendor = cpu.vendor;
    if (!cpu.name.empty()) out.name = cpu.name;
    std::snprintf(ident, sizeof ident, "%s Family %u Model %u Stepping %u", out.vendor == "AuthenticAMD" ? "AMD64" : "Intel64", cpu.family, cpu.model, cpu.stepping);
#elif defined(__i386__)
    std::snprintf(ident, sizeof ident, "Intel86 Family %u Model %u Stepping %u", cpu.family, cpu.model, cpu.stepping);
#else
    // assuming it's ARM
    std::snprintf(ident, sizeof ident, "ARMv8 (64-bit) Family 8 Model %03X Revision %u", out.part & 0xFFF, out.revision & 0xF);
#endif
    out.identifier = ident;

    // Max clocks, and the capacities the scheduler uses to tell big from little cores.
    out.max_mhz.resize(n);
    std::vector<u32> capacities(n), clocks(n);
    for (u32 i = 0; i < n; ++i) {
        out.max_mhz[i] = host_cpu_max_mhz(i);
        clocks[i] = out.max_mhz[i];
        std::string cap = "/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpu_capacity";
        capacities[i] = read_u32(cap);
    }
    std::vector<u8> classes(n, 0);
    if (!rank_values(capacities, classes)) rank_values(clocks, classes);

    // Physical cores: Linux's thread_siblings_list names SMT siblings (one core on most phones).
    std::vector<u64> siblings(n, 0);
    for (u32 i = 0; i < n; ++i) {
        const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(i) + "/topology/";
        u64 m = parse_cpu_list(read_file((base + "thread_siblings_list").c_str()));
        if (!m) m = parse_cpu_list(read_file((base + "core_cpus_list").c_str()));
        if (!m) {
            u32 core_id = read_u32(base + "core_id");
            u32 package = read_u32(base + "physical_package_id");
            if (read_file((base + "core_id").c_str()).empty()) m = 0;
            else {
                // Without a sibling list, group by (package, core) as best we can.
                m = 0;
                for (u32 j = 0; j < n; ++j) {
                    const std::string other = "/sys/devices/system/cpu/cpu" + std::to_string(j) + "/topology/";
                    if (read_u32(other + "core_id") == core_id && read_u32(other + "physical_package_id") == package)
                        m |= 1ull << j;
                }
            }
        }
        if (!m) m = 1ull << i;
        siblings[i] = m;
    }
    const u64 all_mask = n >= 64 ? ~0ull : ((1ull << n) - 1);
    std::map<u64, u32> core_of_mask;
    std::vector<u32> cpu_core(n, 0);
    for (u32 i = 0; i < n; ++i) {
        u64 m = siblings[i] & all_mask;
        if (!m || !(m >> i & 1)) m = 1ull << i;
        auto it = core_of_mask.find(m);
        if (it == core_of_mask.end()) {
            u32 id = static_cast<u32>(out.cores.size());
            core_of_mask[m] = id;
            out.cores.push_back({m, classes[i], id});
            it = core_of_mask.find(m);
        }
        cpu_core[i] = it->second;
        if (!(out.cores[it->second].mask >> i & 1)) out.cores[it->second].mask |= 1ull << i;
    }

    // Caches from sysfs, shared by their shared_cpu_list.
#ifdef __x86_64__
    const u32 default_line_i = 64, default_line_d = 64;
#else
    u64 ctr = 0;
    __asm__("mrs %0, ctr_el0" : "=r"(ctr));
    const u32 default_line_i = 4u << (ctr & 15), default_line_d = 4u << ((ctr >> 16) & 15);
#endif
    std::set<std::tuple<u64, u8, u32>> seen;
    for (u32 i = 0; i < n; ++i) {
        for (u32 k = 0; k < 8; ++k) {
            const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cache/index" + std::to_string(k) + "/";
            const std::string level_s = read_file((base + "level").c_str());
            if (level_s.empty()) break;
            HostCpuCache c;
            c.level = static_cast<u8>(std::strtoul(level_s.c_str(), nullptr, 10));
            u64 m = parse_cpu_list(read_file((base + "shared_cpu_list").c_str()));
            if (!m) m = parse_cpu_map(read_file((base + "shared_cpu_map").c_str()));
            c.mask = (m ? m : (1ull << i)) & all_mask;
            if (!c.mask) c.mask = 1ull << i;
            const std::string type = read_file((base + "type").c_str());
            if (type == "Data") c.type = 2;
            else if (type == "Instruction") c.type = 1;
            else c.type = 0;
            c.size = read_size(base + "size");
            c.line = static_cast<u16>(read_u32(base + "coherency_line_size"));
            c.ways = static_cast<u8>(std::min<u32>(255, read_u32(base + "ways_of_associativity")));
            if (!c.line) c.line = static_cast<u16>(c.type == 1 ? default_line_i : default_line_d);
            if (!c.size || !c.level) continue;
            auto key = std::make_tuple(c.mask, c.level, c.type);
            if (!seen.insert(key).second) continue;
            out.caches.push_back(c);
        }
    }
    // Android often keeps them from apps. Without any, Java does not start: then they are what most phones have.
    if (out.caches.empty()) {
        for (u32 i = 0; i < n; ++i) {
            out.caches.push_back({1ull << i, 1, 4, 2, static_cast<u16>(default_line_d), 64 << 10});
            out.caches.push_back({1ull << i, 1, 4, 1, static_cast<u16>(default_line_i), 64 << 10});
            out.caches.push_back({1ull << i, 2, 8, 0, static_cast<u16>(default_line_d), 512 << 10});
        }
        out.caches.push_back({all_mask, 3, 16, 0, static_cast<u16>(default_line_d), 4 << 20});
    }
    return out;
}

HostSystemInfo build_system() {
    HostSystemInfo out;
    auto prop_or = [](std::initializer_list<const char*> props, std::initializer_list<const char*> files, const char* fallback) {
#ifdef __ANDROID__
        for (const char* p : props)
            if (std::string v = property(p); !v.empty()) return v;
#endif
        for (const char* f : files)
            if (std::string v = read_file(f); !v.empty()) return v;
        return std::string(fallback);
    };
    out.manufacturer = prop_or({"ro.product.manufacturer"}, {"/sys/class/dmi/id/sys_vendor"}, "PocketNT");
    out.model = prop_or({"ro.product.model"}, {"/sys/class/dmi/id/product_name", "/proc/device-tree/model",
                                               "/sys/firmware/devicetree/base/model"}, kX64 ? "x64 system" : "ARM64 system");
    out.board_manufacturer = out.manufacturer;
    out.board_product = prop_or({"ro.product.board", "ro.board.platform"}, {"/sys/class/dmi/id/board_name"}, out.model.c_str());
    out.board_version = prop_or({"ro.product.device"}, {"/sys/class/dmi/id/board_version"}, "");
    out.family = prop_or({"ro.product.brand"}, {"/sys/class/dmi/id/product_family"}, "");
    out.sku = prop_or({"ro.product.device", "ro.product.name"}, {"/sys/class/dmi/id/product_sku"}, "");

#ifdef __ANDROID__
    std::string release = property("ro.build.version.release");
    std::string build = first_property({"ro.build.display.id", "ro.build.id"});
    if (!release.empty() || !build.empty()) {
        out.bios_version = "Android";
        if (!release.empty()) out.bios_version += " " + release;
        if (!build.empty()) out.bios_version += " (" + build + ")";
    } else
#endif
        out.bios_version = prop_or({}, {"/sys/class/dmi/id/bios_version"}, "PocketNT");

    out.version = out.bios_version;
    out.bios_vendor = out.manufacturer;
#ifdef __ANDROID__
    std::string utc = property("ro.build.date.utc");
    if (!utc.empty()) {
        time_t t = static_cast<time_t>(std::strtoull(utc.c_str(), nullptr, 10));
        tm g{};
        if (gmtime_r(&t, &g)) {
            char date[32];
            std::snprintf(date, sizeof date, "%02d/%02d/%04d", g.tm_mon + 1, g.tm_mday, g.tm_year + 1900);
            out.bios_date = date;
        }
    }
    if (out.bios_date.empty())
#endif
        out.bios_date = read_file("/sys/class/dmi/id/bios_date");

    struct statvfs st{};
    const char* data = statvfs("/data", &st) == 0 ? "/data" : "/";
    if (statvfs(data, &st) == 0) {
        out.storage_total = u64(st.f_blocks) * st.f_frsize;
        out.storage_available = u64(st.f_bavail) * st.f_frsize;
    }
    return out;
}

}  // namespace

const HostCpuInfo& host_cpu() {
    static const HostCpuInfo info = build_cpu();
    return info;
}

const HostSystemInfo& host_system() {
    static const HostSystemInfo info = build_system();
    return info;
}

u32 cpu_core_index(u32 cpu) {
    const HostCpuInfo& info = host_cpu();
    for (const HostCpuCore& c : info.cores)
        if (cpu < 64 && (c.mask >> cpu & 1)) return c.id;
    return cpu;
}

u8 cpu_efficiency_class(u32 cpu) {
    const HostCpuInfo& info = host_cpu();
    for (const HostCpuCore& c : info.cores)
        if (cpu < 64 && (c.mask >> cpu & 1)) return c.efficiency;
    return 0;
}

u32 cpu_last_level_cache_index(u32 cpu) {
    const HostCpuInfo& info = host_cpu();
    u8 best_level = 0;
    u64 best_mask = 0;
    for (const HostCpuCache& c : info.caches)
        if (cpu < 64 && (c.mask >> cpu & 1) && c.level >= best_level) {
            if (c.level > best_level || !best_mask) {
                best_level = c.level;
                best_mask = 0;
            }
            best_mask |= c.mask;
        }
    if (!best_mask) return 0;
    // Number the distinct last-level cache groups in order of their lowest processor.
    std::vector<u64> groups;
    for (const HostCpuCache& c : info.caches) {
        if (c.level != best_level) continue;
        if (std::find(groups.begin(), groups.end(), c.mask) == groups.end()) groups.push_back(c.mask);
    }
    std::sort(groups.begin(), groups.end());
    auto it = std::find(groups.begin(), groups.end(), best_mask);
    return it == groups.end() ? 0u : static_cast<u32>(it - groups.begin());
}

}  // namespace pn
