// What the Android host tells about its processor and system, translated into the shapes
// Windows programs and the registry expect. Everything here is read from the device at run
// time; a value Android does not expose is left unknown, but for the caches, which programs cannot do without.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "cpu.hpp"
#include "nt.hpp"

namespace pn {

struct HostCpuCore {
    u64 mask = 0;        // logical processors of this physical core
    u8 efficiency = 0;   // Windows EfficiencyClass: higher is faster and less efficient
    u32 id = 0;
};

struct HostCpuCache {
    u64 mask = 0;
    u8 level = 0, ways = 0, type = 0;  // type: 0 unified, 1 instruction, 2 data
    u16 line = 0;
    u32 size = 0;
};

struct HostCpuInfo {
    std::string name;          // ProcessorNameString, e.g. "Samsung Exynos 1280"
    std::string vendor;        // VendorIdentifier
    std::string identifier;    // "ARMv8 (64-bit) Family 8 Model ... Revision ..."
    std::string architecture = kX64 ? "x64" : "ARM64";
    u32 implementer = 0, part = 0, variant = 0, revision = 0;
    std::vector<HostCpuCore> cores;
    std::vector<HostCpuCache> caches;
    std::vector<std::string> features;
    std::vector<u32> max_mhz;  // by logical processor, 0 when unknown
};

// Cached per process: the phone's hardware does not change while Windows runs.
const HostCpuInfo& host_cpu();
u32 cpu_core_index(u32 cpu);
u8 cpu_efficiency_class(u32 cpu);
u32 cpu_last_level_cache_index(u32 cpu);

struct HostSystemInfo {
    std::string manufacturer = "PocketNT";
    std::string model = kX64 ? "x64 system" : "ARM64 system";
    std::string version, family, sku;
    std::string board_manufacturer, board_product, board_version;
    std::string bios_vendor, bios_version, bios_date;
    u64 storage_total = 0, storage_available = 0;  // host storage behind Android's data partition
};
const HostSystemInfo& host_system();

}  // namespace pn
