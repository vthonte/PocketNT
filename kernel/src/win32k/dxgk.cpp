// The graphics kernel's calls (D3DKMT* in gdi32, as the Windows driver kit's d3dkmthk.h has them).
// There is always the software adapter Windows calls the Microsoft Basic Render Driver: its
// user-mode half, d3d10warp.dll, draws with the CPU, so what is left for the kernel is
// bookkeeping of memory and synchronization. The phone's GPU is a second one (gpu.cpp).
#include <algorithm>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../nt/devices.hpp"
#include "../boot.hpp"
#include "../fs.hpp"
#include "../hostgpu.hpp"
#include "../hostinfo.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../spawn.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "blend.hpp"
#include "dcomp.hpp"
#include "dxgk.hpp"
#include "gpu.hpp"
#include "vulkan.hpp"
#include "draw.hpp"
#include "internal.hpp"
#include "win32k.hpp"
#include "window.hpp"

#ifndef __ANDROID__
#define pthread_cond_timedwait_monotonic_np(clock, mutex, abstime) pthread_cond_clockwait(clock, mutex, CLOCK_MONOTONIC, abstime)
#endif

namespace pn::win32k {

namespace {

// What a context gets to write its commands to: bytes, allocations (8 bytes each), patches (24).
constexpr u32 kCommands = 0x10000, kAllocations = 0x1000, kPatches = 0x1000;
constexpr u32 kBuffers = kCommands + kAllocations * 8 + kPatches * 24;

// The software adapter, and the phone's GPU, whose user-mode half is driver/umd (pntd3d.dll).
constexpr u32 kAdapter = 0x40000040, kGpu = ::gpu::kGpuAdapter;
constexpr u32 kLuidLow = 0x9A5E, kGpuLuidLow = 0x9A5F, kLuidHigh = 0;

// D3DKMT_ADAPTERINFO {hAdapter, LUID, NumOfSources, bPrecisePresentRegionsPreferred}
// The one that shows has the display: the software adapter where it is alone.
constexpr u32 kAdapterInfo[2][5] = {{kGpu, kGpuLuidLow, kLuidHigh, 1, 0}, {kAdapter, kLuidLow, kLuidHigh, 0, 0}}, kAlone[5] = {kAdapter, kLuidLow, kLuidHigh, 1, 0};

bool have_gpu() {
    static const bool yes = [] {
        const char* v = std::getenv("POCKETNT_GPU");  // 0: do without it
        if ((v && *v == '0') || !gpu_usable()) return false;
        ResolvedPath rp;
        return nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\System32\\pntd3d.dll", rp)) && rp.exists;  // and the driver
    }();
    return yes;
}
// The adapter the display is on.
u32 display_luid() { return have_gpu() ? kGpuLuidLow : kLuidLow; }
bool is_adapter(u32 h) { return h == kAdapter || (h == kGpu && have_gpu()); }
bool is_luid(const u32* luid) { return luid[1] == kLuidHigh && (luid[0] == kLuidLow || (luid[0] == kGpuLuidLow && have_gpu())); }
const std::u16string& adapter_name(bool gpu) {
    static const std::u16string gpu_name = [] {
        std::u16string n = host_gpu_name();
        return n.empty() ? std::u16string(u"PocketNT Graphics (Vulkan)") : n;
    }();
    static const std::u16string soft_name = u"Microsoft Basic Render Driver";  // programs know it by that
    return gpu ? gpu_name : soft_name;
}
void adapter_ids(bool gpu, u32& vendor, u32& device) {
    if (gpu) {
        const HostGpuInfo& hw = host_gpu_info();
        vendor = hw.valid ? hw.vendor_id : 0x1010;
        device = hw.valid ? hw.device_id : 0x4E54;
    } else {
        vendor = 0x1414;
        device = 0x8C;
    }
}
constexpr u32 kTarget = 0x100;  // the display's number
u32 blank_lines(u32 height) { return height / 24 + 1; }

// The GPU uses the phone's memory. Half of that is what a program may have of it: Android ends us for much more.
u64 memory_for_pictures() { return host_memory().total / 2; }

// A phone's GPU has no memory of its own. Games ask for some all the same, as a PC's sets some aside: with none, DirectDraw tells of 32 MB.
// A graphics card of a computer has, and says how much.
u64 memory_aside() {
    if (auto& g = host_gpu_info(); g.valid && g.device_type == 2) {  // VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
        u64 most = 0;
        for (auto& h : g.heaps)
            if (h.flags & 1) most = std::max(most, h.size);  // VK_MEMORY_HEAP_DEVICE_LOCAL_BIT
        if (most) return most & ~u64{0xFFFFF};
    }
    return std::min<u64>(host_memory().total / 8, 1ull << 30) & ~u64{0xFFFFF};
}

void put(u64 at, std::u16string_view v) {
    std::memcpy(gp<void>(at), v.data(), v.size() * 2);
    *gp<u16>(at + v.size() * 2) = 0;
}

NTSTATUS list_adapters(u64 count_at, u64 list) {
    u32& n = *gp<u32>(count_at);
    u32 all = have_gpu() ? 2 : 1;
    if (list) {
        if (n < all) return st::BUFFER_TOO_SMALL;
        std::memcpy(gp<void>(list), all == 1 ? kAlone : kAdapterInfo[0], all * sizeof kAlone);
    }
    n = all;
    return st::SUCCESS;
}

}  // namespace

namespace dxgk {
Object::~Object() {
    u64 whole = 0;
    if (owned) AddressSpace::get().free(memory, whole, MEM_RELEASE);
}
// As EnumDisplayDevices names it: programs look for the device with it, and find the version of the driver there.
static std::u16string pci_id() {
    u32 vendor = 0, device = 0;
    adapter_ids(true, vendor, device);
    char b[96];
    std::snprintf(b, sizeof b, "PCI\\VEN_%04X&DEV_%04X&SUBSYS_00000000&REV_00", vendor, device);
    return widen(b);
}
std::pair<std::u16string, std::u16string> shown_adapter() {
    const bool gpu = have_gpu();
    return {adapter_name(gpu), gpu ? pci_id() : std::u16string(u"BASICRENDER")};
}
std::mutex g_mu;
std::condition_variable g_work_done;
static std::unordered_map<u32, std::shared_ptr<Object>> g_objects;
static u32 g_next = 0x80000000;

u32 add(std::shared_ptr<Object> o) {
    std::lock_guard lk(g_mu);
    g_next += 0x40;
    g_objects[g_next] = std::move(o);
    return g_next;
}
std::shared_ptr<Object> find(u32 h, Object::Type type) {
    std::lock_guard lk(g_mu);
    auto it = g_objects.find(h);
    return it != g_objects.end() && it->second->type == type ? it->second : nullptr;
}
bool drop(u32 h) {
    std::lock_guard lk(g_mu);
    return g_objects.erase(h) != 0;
}
static std::unordered_map<u32, std::weak_ptr<Object>> g_global, g_shared;
bool shared_known(u32 h) {
    std::lock_guard lk(g_mu);
    auto it = g_shared.find(h);
    return it != g_shared.end() && !it->second.expired();
}
u32 add_global(const std::shared_ptr<Object>& o) {
    std::lock_guard lk(g_mu);
    std::erase_if(g_global, [](auto& g) { return g.second.expired(); });
    static u32 next = 0x40000002;
    g_global[next += 0x40] = o;
    return next;
}
std::shared_ptr<Object> find_global(u32 h, Object::Type type) {
    std::lock_guard lk(g_mu);
    auto it = g_global.find(h);
    auto o = it != g_global.end() ? it->second.lock() : nullptr;
    return o && o->type == type ? o : nullptr;
}

}  // namespace dxgk
using namespace dxgk;

// D3DKMT_ENUMADAPTERS3 {Filter:64, NumAdapters:32, pAdapters}
NTSYS(NtDxgkEnumAdapters3) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    return list_adapters(c.arg(0) + 8, *gp<u64>(c.arg(0) + 0x10));
}
// D3DKMT_ENUMADAPTERS2 {NumAdapters:32, pAdapters}
NTSYS(NtGdiDdDDIEnumAdapters2) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    return list_adapters(c.arg(0), *gp<u64>(c.arg(0) + 8));
}
// D3DKMT_ENUMADAPTERS {NumAdapters:32, Adapters[16]}
NTSYS(NtGdiDdDDIEnumAdapters) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    *gp<u32>(c.arg(0)) = 16;
    return list_adapters(c.arg(0), c.arg(0) + 4);
}
// D3DKMT_OPENADAPTERFROMLUID {LUID, hAdapter out}
NTSYS(NtGdiDdDDIOpenAdapterFromLuid) {
    u64 p = c.arg(0);
    if (!p || !is_luid(gp<u32>(p))) return st::INVALID_PARAMETER;
    *gp<u32>(p + 8) = *gp<u32>(p) == kGpuLuidLow ? kGpu : kAdapter;
    return st::SUCCESS;
}
// D3DKMT_OPENADAPTERFROMHDC {hDc, hAdapter@8 out, LUID@0xC out, source@0x14 out}. Direct3D 9 and DirectDraw find their adapter
// this way: the GPU if there is one, as with 10 and 11. POCKETNT_D3D9=warp has the processor draw.
NTSYS(NtGdiDdDDIOpenAdapterFromHdc) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    static const bool gpu = [] {
        const char* v = std::getenv("POCKETNT_D3D9");
        return !(v && *v == 'w') && have_gpu();
    }();
    *gp<u32>(p + 8) = gpu ? kGpu : kAdapter;
    gp<u32>(p + 0xC)[0] = gpu ? kGpuLuidLow : kLuidLow;
    gp<u32>(p + 0xC)[1] = kLuidHigh;
    *gp<u32>(p + 0x14) = 0;
    return st::SUCCESS;
}
// D3DKMT_OPENADAPTERFROMDEVICENAME {pDeviceName, hAdapter out, AdapterLuid out}
NTSYS(NtGdiDdDDIOpenAdapterFromDeviceName) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    const u64 name_ptr = *gp<u64>(p);  // a 32-bit program's, too: wow64win.dll made it one of 64 bits
    if (!name_ptr) return st::INVALID_PARAMETER;
    std::u16string name;
    for (u32 i = 0; i < 260; ++i) {
        const char16_t ch = gp<char16_t>(name_ptr)[i];
        if (!ch) break;
        name.push_back(ch);
    }
    const bool gpu = have_gpu() && upcase(name).find(u"BASICRENDER") == std::u16string::npos;
    *gp<u32>(p + 8) = gpu ? kGpu : kAdapter;
    gp<u32>(p + 12)[0] = gpu ? kGpuLuidLow : kLuidLow;
    gp<u32>(p + 12)[1] = kLuidHigh;
    return st::SUCCESS;
}
// D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME {DeviceName[32], hAdapter@0x40 out, AdapterLuid@0x44 out, VidPnSourceId@0x4C out}
NTSYS(NtGdiDdDDIOpenAdapterFromGdiDisplayName) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    const bool gpu = have_gpu();
    *gp<u32>(p + 0x40) = gpu ? kGpu : kAdapter;
    gp<u32>(p + 0x44)[0] = gpu ? kGpuLuidLow : kLuidLow;
    gp<u32>(p + 0x44)[1] = kLuidHigh;
    *gp<u32>(p + 0x4C) = 0;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDICloseAdapter) { return st::SUCCESS; }

struct Mode {  // D3DKMT_DISPLAYMODE, which has grown by a word at the end
    u32 width, height, format, rate, rates[2], order, rotation, output, flags, more;
};
static_assert(sizeof(Mode) == 0x2C);
static Mode mode_of(i32 w, i32 h, u32 format) {
    return {u32(w), u32(h), format, refresh_rate(), {refresh_rate(), 1}, 1 /*progressive*/, 1 /*upright*/, 0, 1 /*the monitor can*/, 0};
}

// D3DKMT_QUERYADAPTERINFO {hAdapter, type, data, size:32}
NTSYS(NtGdiDdDDIQueryAdapterInfo) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p))) return st::INVALID_PARAMETER;
    bool gpu = *gp<u32>(p) == kGpu;
    u32 type = *gp<u32>(p + 4), size = *gp<u32>(p + 0x10);
    u64 data = *gp<u64>(p + 8);
    PN_TRACE("    adapter info %u, %u bytes", type, size);
    if (!data) return st::INVALID_PARAMETER;
    auto number = [&](u32 v) -> NTSTATUS {
        if (size < 4) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data), 0, size);
        *gp<u32>(data) = v;
        return st::SUCCESS;
    };
    switch (type) {
    case 0:  // UMDRIVERPRIVATE: what d3d10warp.dll wants to know of its kernel half {?, driver model,
             // flags}. Flags 8 and 0x10: it does without that half, and does not ask it
             // for its limits, so few private requests come here.
        if (size < 12) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[0] = 0;
        gp<u32>(data)[1] = 0x2000;
        gp<u32>(data)[2] = 0x1C;
        return st::SUCCESS;
    case 1:  // UMDRIVERNAME {version, name[260]}
        if (size < 0x20C) return st::BUFFER_TOO_SMALL;
        if (gpu && *gp<u32>(data) > 2) return 0xC000000F;  // for Direct3D 9, 10 and 11 only. STATUS_NO_SUCH_FILE
        put(data + 4, gpu ? u"C:\\Windows\\System32\\pntd3d.dll" : u"C:\\Windows\\System32\\d3d10warp.dll");
        return st::SUCCESS;
    case 2: {  // UMOPENGLINFO {name[260], version, flags}: what opengl32.dll loads for OpenGL after 1.1
        if (size < 0x210) return st::BUFFER_TOO_SMALL;
        ResolvedPath rp;
        if (!nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\System32\\pntgl.dll", rp)) || !rp.exists) return 0xC000000F;  // STATUS_NO_SUCH_FILE
        put(data, u"C:\\Windows\\System32\\pntgl.dll");
        gp<u32>(data + 0x208)[0] = 1;
        gp<u32>(data + 0x208)[1] = 1;  // it describes and sets pixel formats, and swaps, without GDI
        return st::SUCCESS;
    }
    case 3: {  // GETSEGMENTSIZE {dedicated video, dedicated system, shared}
        if (size < 0x18) return st::BUFFER_TOO_SMALL;
        gp<u64>(data)[0] = memory_aside();
        gp<u64>(data)[1] = 0;
        gp<u64>(data)[2] = memory_for_pictures();
        return st::SUCCESS;
    }
    case 5:  // FLIPQUEUEINFO {frames in the hardware, in software, flags}
        if (size < 12) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[0] = 1;
        gp<u32>(data)[1] = 3;
        gp<u32>(data)[2] = 0;
        return st::SUCCESS;
    case 8: case 54:  // ADAPTERREGISTRYINFO {adapter, bios, dac, chip: [260]}
        if (size < 0x820) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data), 0, 0x820);
        put(data, adapter_name(gpu));
        if (gpu) {
            const HostGpuInfo& hw = host_gpu_info();
            if (hw.valid) {
                const std::string driver = (hw.driver_name.empty() ? std::string("Vulkan") : hw.driver_name) +
                                           (hw.driver_info.empty() ? std::string() : " " + hw.driver_info);
                put(data + 0x208, widen(driver));
                put(data + 0x618, adapter_name(gpu));
            }
        }
        return st::SUCCESS;
    case 9:  // CURRENTDISPLAYMODE {source, mode}. Without it Direct3D 9 gives a whole screen up after the first picture.
        if (size < 4 + sizeof(Mode)) return st::BUFFER_TOO_SMALL;
        *gp<Mode>(data + 4) = mode_of(screen_w(), screen_h(), display().mode_bits == 16 ? 23 /*R5G6B5*/ : 21 /*A8R8G8B8*/);
        return st::SUCCESS;
    case 11: case 55: return number(0);     // CHECKDRIVERUPDATESTATUS: no driver is being replaced
    case 13: return number(gpu ? 3000 : 2000);  // DRIVERVERSION: WDDM 3.0 on GPU, 2.0 on WARP
    case 56: return number(gpu ? 3000 : 2000);  // DRIVERVERSION_RENDER: Task Manager lists a GPU from 2.0 on
    case 15: case 57: return number(gpu ? 0x3 : 0x5);   // ADAPTERTYPE: renders, and shows or is software
    case 17:  // WDDM_1_2_CAPS {preemption of graphics and of compute, flags: 0x20 software bitmaps}
        if (size < 12) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[0] = gp<u32>(data)[1] = 0;
        gp<u32>(data)[2] = 0x20;
        return st::SUCCESS;
    case 18:  // UMD_DRIVER_VERSION: as a file version
    case 49:  // KMD_DRIVER_VERSION: as a file version
        if (size < 8) return st::BUFFER_TOO_SMALL;
        *gp<u64>(data) = 10ull << 48 | u64(g_config.build) << 16 | 1;
        return st::SUCCESS;
    case 48: {  // QUERYREGISTRY: values a display adapter's registry key would have
        if (size < 0x220) return st::BUFFER_TOO_SMALL;
        const u32 query_type = *gp<u32>(data);
        std::u16string want;
        for (u32 i = 0; i < 260; ++i) {
            const char16_t c = gp<char16_t>(data + 8)[i];
            if (!c) break;
            want.push_back(c);
        }
        want = upcase(want);
        PN_TRACE("    query registry type=%u name=%s", query_type, narrow(want).c_str());
        const u64 out = data + 0x220;
        const u32 room = size - 0x220;
        auto answer = [&](const std::u16string& value) -> NTSTATUS {
            const u32 bytes = static_cast<u32>((value.size() + 1) * 2);
            *gp<u32>(data + 0x218) = bytes;  // OutputValueSize
            if (bytes > room) {
                *gp<u32>(data + 0x21C) = 1;  // D3DDDI_QUERYREGISTRY_STATUS_BUFFER_OVERFLOW
                return st::SUCCESS;
            }
            std::memcpy(gp<void>(out), value.c_str(), bytes);
            *gp<u32>(data + 0x21C) = 0;  // success
            return st::SUCCESS;
        };
        if (query_type == 3) return answer(gpu ? u"C:\\Windows\\System32\\pntd3d.dll" : u"C:\\Windows\\System32\\d3d10warp.dll");
        if (query_type == 2) return answer(u"C:\\Windows\\System32");
        if (query_type == 1 || query_type == 0) {
            std::u16string driver_version = u"10." + widen(std::to_string(g_config.build)) + u".1.0";
            if (want == u"DRIVERDESC" || want == u"HARDWAREINFORMATION.ADAPTERSTRING" || want == u"HARDWAREINFORMATION.CHIPTYPE")
                return answer(adapter_name(gpu));
            if (want == u"PROVIDERNAME") return answer(u"PocketNT");
            if (want == u"DRIVERVERSION") return answer(driver_version);
            if (want == u"DRIVERDATE") return answer(u"1-1-2026");
            if (want == u"MATCHINGDEVICEID") {
                return answer(gpu ? dxgk::shown_adapter().second : std::u16string(u"ROOT\\BASICRENDER\\0000"));
            }
            if (want == u"HARDWAREINFORMATION.BIOSSTRING") {
                const HostGpuInfo& hw = host_gpu_info();
                if (gpu && hw.valid)
                    return answer(u"PocketNT Vulkan " + widen(hw.driver_name + (hw.driver_info.empty() ? "" : " " + hw.driver_info)));
                return answer(u"PocketNT");
            }
            if (want == u"HARDWAREINFORMATION.DACTYPE") return answer(gpu ? u"Integrated" : u"Software");
            if (gpu && vulkan_offered()) {
                // VulkanDriverName is queried as REG_MULTI_SZ (double-null-terminated)
                // by the Khronos Vulkan loader; return exact REG_MULTI_SZ framing when requested.
                auto answer_multi = [&](const std::u16string& value) -> NTSTATUS {
                    const u32 bytes = static_cast<u32>((value.size() + 2) * 2);
                    *gp<u32>(data + 0x218) = bytes;
                    if (bytes > room) {
                        *gp<u32>(data + 0x21C) = 1;
                        return st::SUCCESS;
                    }
                    std::memcpy(gp<void>(out), value.c_str(), (value.size() + 1) * 2);
                    *gp<u16>(out + (value.size() + 1) * 2) = 0;
                    *gp<u32>(data + 0x21C) = 0;
                    return st::SUCCESS;
                };
                if (want == u"VULKANDRIVERNAME") {
                    ResolvedPath rp;
                    if (nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\System32\\pntvk.json", rp)) && rp.exists)
                        return answer_multi(u"C:\\Windows\\System32\\pntvk.json");
                }
                if (want == u"VULKANDRIVERNAMEWOW") {
                    ResolvedPath rp;
                    if (nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\SysWOW64\\pntvk.json", rp)) && rp.exists)
                        return answer_multi(u"C:\\Windows\\SysWOW64\\pntvk.json");
                }
            }
        }
        *gp<u32>(data + 0x218) = 0;
        *gp<u32>(data + 0x21C) = 2;  // D3DDDI_QUERYREGISTRY_STATUS_FAIL
        return st::SUCCESS;
    }
    case 60:  // ADAPTER_UNIQUE_GUID, as text
        if (size < 0x50) return st::BUFFER_TOO_SMALL;
        put(data, gpu ? u"{504E5400-0001-4000-8000-000000000002}" : u"{504E5400-0001-4000-8000-000000000001}");
        return st::SUCCESS;
    case 61:  // NODEPERFDATA: clocks and utilization come from PCW
        std::memset(gp<void>(data), 0, size);
        return st::SUCCESS;
    case 62: {  // ADAPTERPERFDATA {PhysicalAdapterIndex@0, ..., Temperature@0x38 (deci-Celsius)}
        if (size < 0x40) return st::BUFFER_TOO_SMALL;
        const u32 temp = gpu ? host_gpu_temp_deci_c() : 0;
        if (!temp) return st::NOT_SUPPORTED;
        std::memset(gp<void>(data + 4), 0, size - 4);
        *gp<u32>(data + 0x38) = temp;
        return st::SUCCESS;
    }
    case 65: case 66:  // DRIVER_DESCRIPTION
        if (size < 0x2000) return st::BUFFER_TOO_SMALL;
        put(data, adapter_name(gpu));
        return st::SUCCESS;
    // What later driver models can do besides, overlays and flips: none of it.
    case 19: case 20: case 22: case 23: case 26: case 27: case 28: case 38: case 39: case 40: case 43: case 44: case 45: case 46:
    case 58: case 59: case 68: case 70: case 71: case 72: case 73: case 74: case 75: case 76: case 77: case 80: case 81:
        std::memset(gp<void>(data), 0, size);
        return st::SUCCESS;
    case 24: return number(4);              // how the GPU addresses memory: each process has its own addresses
    case 25: {                              // NODEMETADATA: {NodeOrdinalAndAdapterIndex, DXGK_NODEMETADATA} (78 bytes)
        if (size < 0x4E) return st::BUFFER_TOO_SMALL;
        const u32 node = *gp<u32>(data) & 0xFFFF;
        if (node >= 3) return st::INVALID_PARAMETER;
        std::memset(gp<void>(data + 4), 0, 0x4A);
        // DXGK_ENGINE_TYPE: 1 = 3D, 6 = Copy, 0 = Other (Compute)
        static constexpr u32 kEngineTypes[3] = {1, 6, 0};
        static constexpr const char16_t* kEngineNames[3] = {u"3D", u"Copy", u"Compute"};
        *gp<u32>(data + 4) = kEngineTypes[node];
        put(data + 8, kEngineNames[node]);
        *gp<u8>(data + 0x4C) = 1;  // GpuMmuSupported
        return st::SUCCESS;
    }
    case 6:                                 // ADAPTERADDRESS: {BusNumber, DeviceNumber, FunctionNumber}
    case 29:                                // PHYSICALADAPTERADDRESS
        if (size < 12) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data), 0, 12);
        return st::SUCCESS;
    case 30: return number(1);              // PHYSICALADAPTERCOUNT
    case 31:                                // PHYSICALADAPTERDEVICEIDS {index, vendor, device, ...}
        if (size < 0x1C) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data + 4), 0, 0x18);
        adapter_ids(gpu, gp<u32>(data)[1], gp<u32>(data)[2]);
        return st::SUCCESS;
    }
    PN_INFO("[dxgk] adapter info %u (%u bytes) is not known", type, size);
    return st::INVALID_PARAMETER;
}

// D3DKMT_QUERYSTATISTICS {Type@0, AdapterLuid@4, hProcess@0x10, QueryResult@0x18}
NTSYS(NtGdiDdDDIQueryStatistics) {
    const u64 p = c.arg(0);
    if (!p || !is_luid(gp<u32>(p + 4))) return st::INVALID_PARAMETER;
    const u32 type = *gp<u32>(p);
    const bool gpu = *gp<u32>(p + 4) == kGpuLuidLow;
    PN_TRACE("    query statistics type=%u gpu=%d", type, gpu);
    const u64 res = p + 0x18;
    switch (type) {
    case 0:   // D3DKMT_QUERYSTATISTICS_ADAPTER
    case 11:  // D3DKMT_QUERYSTATISTICS_ADAPTER2
        std::memset(gp<void>(res), 0, 0x100);
        gp<u32>(res)[0] = 2;             // NbSegments (1 local + 1 shared)
        gp<u32>(res)[1] = gpu ? 3 : 1;   // NodeCount (3D, Copy, Compute)
        gp<u32>(res)[2] = gpu ? 1 : 0;   // VidPnSourceCount
        gp<u32>(res)[3] = 1;             // VSyncEnabled
        return st::SUCCESS;
    case 10: {  // D3DKMT_QUERYSTATISTICS_PHYSICAL_ADAPTER -> starts with D3DKMT_ADAPTER_PERFDATA
        std::memset(gp<void>(res), 0, 0x60);
        if (gpu) {
            if (const u32 temp = host_gpu_temp_deci_c()) *gp<u32>(res + 0x38) = temp;
        }
        return st::SUCCESS;
    }
    case 3:   // D3DKMT_QUERYSTATISTICS_SEGMENT
    case 12:  // D3DKMT_QUERYSTATISTICS_SEGMENT2
    case 16: {  // D3DKMT_QUERYSTATISTICS_SEGMENT_USAGE
        std::memset(gp<void>(res), 0, 0x60);
        u64 committed = 0;
        if (gpu) {
            for (const auto& st : gpu_stats_snapshot()) committed += st.dedicated_bytes + st.shared_bytes;
        }
        gp<u64>(res)[0] = memory_for_pictures();  // CommitLimit
        gp<u64>(res)[1] = committed;              // BytesCommitted
        gp<u64>(res)[2] = committed;              // BytesResident
        return st::SUCCESS;
    }
    case 5:   // D3DKMT_QUERYSTATISTICS_NODE
    case 6:   // D3DKMT_QUERYSTATISTICS_PROCESS_NODE
    case 18:  // D3DKMT_QUERYSTATISTICS_NODE2
    case 19: {  // D3DKMT_QUERYSTATISTICS_PROCESS_NODE2
        std::memset(gp<void>(res), 0, 0x40);
        if (gpu) {
            // Input union starts at +0x320: NodeId (u32) for v1, or {PhysicalAdapterIndex:16, NodeOrdinal:16} for v2.
            const u32 raw = *gp<u32>(p + 0x320);
            const u32 node = (type == 18 || type == 19) ? ((raw >> 16) ? (raw >> 16) : (raw & 0xFFFF)) : raw;
            if (node < 3) {
                u64 total_100ns = 0;
                for (const auto& st : gpu_stats_snapshot()) total_100ns += st.engine_100ns[node];
                *gp<u64>(res) = total_100ns;
            }
        }
        return st::SUCCESS;
    }
    default:
        std::memset(gp<void>(res), 0, 0x60);
        return st::SUCCESS;
    }
}

// D3DKMT_ENUMPROCESSES {AdapterLuid@0, pProcessIdBuffer@8, ProcessCount@0x10}
NTSYS(NtDxgkEnumProcesses) {
    const u64 p = c.arg(0);
    if (!p || !is_luid(gp<u32>(p))) return st::INVALID_PARAMETER;
    const bool gpu = *gp<u32>(p) == kGpuLuidLow;
    const u64 out_buf = *gp<u64>(p + 8);
    u32& count = *gp<u32>(p + 0x10);
    std::vector<u32> pids;
    if (gpu) {
        for (const auto& st : gpu_stats_snapshot()) pids.push_back(st.pid);
    }
    const u32 room = count;
    count = static_cast<u32>(pids.size());
    if (!out_buf || room < count) return count ? st::BUFFER_TOO_SMALL : st::SUCCESS;
    if (count) std::memcpy(gp<void>(out_buf), pids.data(), count * sizeof(u32));
    return st::SUCCESS;
}

// --- the display configuration (wingdi.h, DISPLAYCONFIG_*): one path, from the adapter's source 0
// to its target 0 ---

// NtUserGetDisplayConfigBufferSizes(flags, paths*): user32 makes the number of modes of it
NTSYS(NtUserGetDisplayConfigBufferSizes) {
    if (!c.arg(1)) return st::INVALID_PARAMETER;
    *gp<u32>(c.arg(1)) = 1;
    return st::SUCCESS;
}

// NtUserQueryDisplayConfig(flags, count of paths*, paths, topology*, ..): the kernel's paths are not
// the public DISPLAYCONFIG_PATH_INFO but bigger, and hold the modes too; user32 takes them apart. What is
// in them was seen from outside: in the answers of a Windows with two displays, and by returning different
// values here and calling the public QueryDisplayConfig, to see where each comes out. A wrong answer makes
// user32 write past the caller's arrays, so look again with a new Windows: 24H2 and 26H2 have the same.
NTSYS(NtUserQueryDisplayConfig) {
    if (!c.arg(1) || !c.arg(2)) return st::INVALID_PARAMETER;
    u32& n = *gp<u32>(c.arg(1));
    if (n < 1) return st::BUFFER_TOO_SMALL;
    n = 1;
    const u32 w = u32(screen()->width), h = u32(screen()->height), all_w = w + 160, all_h = h + blank_lines(h), rate = all_w * all_h * refresh_rate();
    struct Path {
        u32 valid[2], unknown0[2], luid[2], source, target;
        u32 pixel_rate[2], lines[2], pictures[2], active[2], total[2], standard, order;  // DISPLAYCONFIG_VIDEO_SIGNAL_INFO
        u32 technology, unknown1, width, height, format, unknown2, rotation, scaling, unknown3, x, y;
        u32 path_w, path_h, unknown4[2], left, top, right, bottom, unknown5[6], unknown6, unknown7[8];
    } q{};
    static_assert(sizeof q == 0xD8);
    q.valid[0] = 0x820B8F, q.valid[1] = 0xE10DF400;  // which of these are there, that it is connected and in use
    q.luid[0] = display_luid(), q.luid[1] = kLuidHigh;
    q.target = kTarget;
    q.pixel_rate[0] = rate;
    q.lines[0] = rate, q.lines[1] = all_w;
    q.pictures[0] = refresh_rate(), q.pictures[1] = 1;
    q.active[0] = w, q.active[1] = h, q.total[0] = all_w, q.total[1] = all_h;
    q.standard = 255, q.order = 1;  // none, progressive
    q.technology = 0x80000000;      // built in
    q.unknown1 = 5;
    q.width = w, q.height = h, q.format = 21;  // A8R8G8B8
    q.unknown2 = 0x300;
    q.rotation = q.scaling = 1;
    q.path_w = q.right = w, q.path_h = q.bottom = h;
    q.unknown6 = 8;
    std::memcpy(gp<void>(c.arg(2)), &q, sizeof q);
    if (c.arg(3)) *gp<u32>(c.arg(3)) = 1;  // DISPLAYCONFIG_TOPOLOGY_INTERNAL
    return st::SUCCESS;
}

// NtGdiDdDDIGetDisplayModeList({adapter, source, modes*, count}): what Direct3D takes for a whole screen
NTSYS(NtGdiDdDDIGetDisplayModeList) {
    const u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    std::vector<Mode> all;
    for (const ScreenMode& m : screen_modes()) {
        auto add = [&](u32 format) { all.push_back(mode_of(m.w, m.h, format)); };
        if (m.bits == 8) continue;  // is DirectDraw's
        if (m.bits == 16) add(23 /*R5G6B5*/);
        else add(21 /*A8R8G8B8*/), add(32 /*A8B8G8R8*/);
    }
    const u64 out = *gp<u64>(p + 8);
    u32& count = *gp<u32>(p + 0x10);
    const u32 room = count;
    count = u32(all.size());
    if (!out) return st::SUCCESS;
    if (room < count) return st::BUFFER_TOO_SMALL;
    std::copy(all.begin(), all.end(), gp<Mode>(out));
    return st::SUCCESS;
}

// Who has the screen for itself: there is one, and it is shown as any window. D3DKMT_SETVIDPNSOURCEOWNER {hDevice, types*@8, sources*, count@0x18}
static std::atomic<bool> g_has_screen{false};
static std::atomic<u32> g_put_there{0};
NTSYS(NtGdiDdDDISetVidPnSourceOwner) {
    const u64 p = c.arg(0), types = p ? *gp<u64>(p + 8) : 0;
    const u32 n = types ? *gp<u32>(p + 0x18) : 0;
    const bool has = n && *gp<u32>(types) >= 2;  // exclusive, for GDI, or emulated, which is Direct3D 9's; not shared
    PN_TRACE("    %u owners, the first %u", n, n ? *gp<u32>(types) : 0);
    if (g_has_screen.exchange(has) != has) g_put_there = 0;  // Direct3D 9 says so before every frame
    return st::SUCCESS;
}

// On Windows the frames of who has the screen for itself fill it, wherever the window is: PES 2011 puts its own where the middle of the
// desktop was, before it changes the resolution. Here the window goes where they are to be seen. Not again and again, if the program objects.
static void put_on_screen(Call& c, Window* w) {
    const Rect& r = w->rect();
    if (!g_has_screen || !w->top_level() || !w->visible() || (w->style() & WS_MINIMIZE) || (!r.left && !r.top)) return;
    if (r.width() < screen_w() || r.height() < screen_h() || (w->style() & WS_CAPTION) == WS_CAPTION || ++g_put_there > 10) return;
    set_window_pos(c, w, 0, 0, 0, 0, 0, 0x15 | SWP_ASYNCWINDOWPOS);  // no size, order, activation
}

// NtUserDisplayConfigGetDeviceInfo(header {type, size, LUID, id})
NTSYS(NtUserDisplayConfigGetDeviceInfo) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    i32 type = *gp<i32>(p);
    u32 size = *gp<u32>(p + 4);
    PN_TRACE("    display info %d, %u bytes, of %x:%x, %x", type, size, gp<u32>(p + 8)[1], gp<u32>(p + 8)[0], gp<u32>(p + 8)[2]);
    if (size < 0x14) return st::INVALID_PARAMETER;
    if (type != 1 && !is_luid(gp<u32>(p + 8))) return st::INVALID_PARAMETER;
    bool gpu = *gp<u32>(p + 8) == kGpuLuidLow;
    switch (type) {
    case 1:  // GET_SOURCE_NAME
        if (size < 0x54) return st::INVALID_PARAMETER;
        put(p + 0x14, u"\\\\.\\DISPLAY1");
        return st::SUCCESS;
    case 2:  // GET_TARGET_NAME {flags, technology, ids, connector, name[64], path[128]}
        if (size < 0x1A4) return st::INVALID_PARAMETER;
        std::memset(gp<void>(p + 0x14), 0, 0x1A4 - 0x14);
        *gp<u32>(p + 0x14) = 5;  // the name and the numbers are the EDID's
        *gp<u32>(p + 0x18) = 0x80000000;
        gp<u16>(p + 0x1C)[0] = kMonitorMaker, gp<u16>(p + 0x1C)[1] = kMonitorProduct;
        put(p + 0x24, u"PocketNT");
        put(p + 0xA4, monitor_path());
        return st::SUCCESS;
    case 4:  // GET_ADAPTER_NAME
        if (size < 0x114) return st::INVALID_PARAMETER;
        {
            std::u16string id = dxgk::shown_adapter().second;
            std::replace(id.begin(), id.end(), u'\\', u'#');
            put(p + 0x14, gpu ? (u"\\\\?\\" + id + u"#0000").c_str() : u"\\\\?\\ROOT#BasicRender#0000");
        }
        return st::SUCCESS;
    case 9:  // GET_ADVANCED_COLOR_INFO {flags, encoding: RGB, bits a channel}
        if (size < 0x20) return st::INVALID_PARAMETER;
        gp<u32>(p + 0x14)[0] = gp<u32>(p + 0x14)[1] = 0;
        gp<u32>(p + 0x14)[2] = 8;
        return st::SUCCESS;
    case -2:   // to Direct3D 9, which gives the card's name and numbers to programs from it
    case -21:  // to DXGI: the adapter, first as the one that shows, then as the one that draws
        if (size < 0x808) return st::INVALID_PARAMETER;
        std::memset(gp<void>(p + 0x14), 0, size - 0x14);
        for (u64 at : {p + 0x14, p + 0x340}) {  // {bus, vendor, device, subsystem x 2, revision, driver model, name}
            adapter_ids(gpu, gp<u32>(at)[1], gp<u32>(at)[2]);
            gp<u32>(at)[6] = 2000;
            put(at + 0x1C, adapter_name(gpu));
        }
        if (gp<u32>(p + 8)[0] == display_luid() && gp<u32>(p + 8)[2] == 0) {  // and its display, or there is no IDXGIOutput
            const u32 w = u32(screen()->width), h = u32(screen()->height);
            gp<Rect>(p + 0x66C)[0] = {0, 0, i32(w), i32(h)};
            put(p + 0x67C, u"\\\\.\\DISPLAY1");
            // {target, in use, width, height, format, pictures a second x 2, rotation, scaling, rectangle, .., bits a channel}
            const u32 shown[] = {kTarget, 1, w, h, 4, refresh_rate(), 1, 1, 1, 0, 0, w, h, 0, 0, 8};
            std::memcpy(gp<void>(p + 0x77C), shown, sizeof shown);
            // Red, green, blue and white of sRGB in 1/1024; the darkest, the brightest and the brightest whole picture in 1/10000 nit.
            const u32 colours[] = {655, 338, 307, 614, 154, 61, 320, 337, 5000, 2700000, 2700000};
            std::memcpy(gp<void>(p + 0x7C0), colours, sizeof colours);
        }
        return st::SUCCESS;
    }
    PN_INFO("[dxgk] display info %d (%u bytes) is not known", type, size);
    return st::INVALID_PARAMETER;
}

// D3DKMT_CREATEDEVICE {hAdapter, .., flags@8, hDevice@0xC out, ...}
NTSYS(NtGdiDdDDICreateDevice) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p))) return st::INVALID_PARAMETER;
    auto o = std::make_shared<Object>();
    o->type = Object::Device;
    *gp<u32>(p + 0xC) = add(o);
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIDestroyDevice) { return c.arg(0) && drop(*gp<u32>(c.arg(0))) ? st::SUCCESS : st::INVALID_PARAMETER; }

// D3DKMT_CREATECONTEXT {hDevice, node, engine, flags, data*, size, hint, hContext@0x20 out, ...}
NTSYS(NtGdiDdDDICreateContext) {
    u64 p = c.arg(0);
    if (!p || !find(*gp<u32>(p), Object::Device)) return st::INVALID_PARAMETER;
    auto o = std::make_shared<Object>();
    o->type = Object::Context;
    o->size = kBuffers;
    o->owned = nt_success(AddressSpace::get().allocate(o->memory, o->size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!o->owned) return st::NO_MEMORY;
    *gp<u32>(p + 0x20) = add(o);
    *gp<u64>(p + 0x28) = o->memory;  // commands, allocations, patch locations
    *gp<u32>(p + 0x30) = kCommands;
    *gp<u64>(p + 0x38) = o->memory + kCommands;
    *gp<u32>(p + 0x40) = kAllocations;
    *gp<u64>(p + 0x48) = o->memory + kCommands + kAllocations * 8;
    *gp<u32>(p + 0x50) = kPatches;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIDestroyContext) { return c.arg(0) && drop(*gp<u32>(c.arg(0))) ? st::SUCCESS : st::INVALID_PARAMETER; }

static std::vector<u8> bytes_at(u64 at, u32 n) { return at && n ? std::vector<u8>(gp<u8>(at), gp<u8>(at) + n) : std::vector<u8>(); }

// D3DKMT_CREATEALLOCATION {hDevice, hResource, hGlobalShare, runtime data*@0x10, size, driver data*@0x20,
// size@0x28, count@0x2C, infos*@0x30, flags@0x38}; info {hAllocation, memory*@8, data*@0x10, size@0x18, ...}
NTSYS(NtGdiDdDDICreateAllocation) {
    u64 p = c.arg(0);
    if (!p || !find(*gp<u32>(p), Object::Device)) return st::INVALID_PARAMETER;
    u32 n = *gp<u32>(p + 0x2C), flags = *gp<u32>(p + 0x38);
    u64 infos = *gp<u64>(p + 0x30);
    if (flags & ~1u) PN_INFO("[dxgk] allocation flags %x", flags);
    std::shared_ptr<Object> resource;
    if (flags & 1) {  // CreateResource
        resource = std::make_shared<Object>();
        resource->type = Object::Resource;
        resource->runtime = bytes_at(*gp<u64>(p + 0x10), *gp<u32>(p + 0x18));
        resource->driver = bytes_at(*gp<u64>(p + 0x20), *gp<u32>(p + 0x28));
    } else if (u32 r = gp<u32>(p)[1]) {
        resource = find(r, Object::Resource);
        if (!resource) return st::INVALID_PARAMETER;
    }
    std::vector<u32> made;
    for (u32 i = 0; i < n; ++i) {
        u64 a = infos + u64(i) * 0x28, data = *gp<u64>(a + 0x10);
        auto o = std::make_shared<Object>();
        o->type = Object::Allocation;
        if (data && *gp<u32>(a + 0x18) >= sizeof o->what) std::memcpy(&o->what, gp<void>(data), sizeof o->what);
        o->driver = bytes_at(data, *gp<u32>(a + 0x18));
        o->size = o->what.size;
        o->memory = *gp<u64>(a + 8);
        PN_TRACE("    allocation kind %u %ux%u format %u pitch %u: %u bytes", o->what.kind, o->what.width, o->what.height, o->what.format,
                 o->what.pitch, o->what.size);
        if (!o->memory) {
            u64 size = o->size ? o->size : 4096;
            o->owned = nt_success(AddressSpace::get().allocate(o->memory, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            if (!o->owned) {
                for (u32 h : made) drop(h);
                return st::NO_MEMORY;
            }
        }
        made.push_back(*gp<u32>(a) = add(o));
        if (resource) resource->whole.push_back(o);
        if (flags & 2) {
            std::lock_guard lk(g_mu);
            std::erase_if(g_shared, [](auto& s) { return s.second.expired(); });
            g_shared[made.back()] = o;
        }
    }
    if (resource) resource->parts.insert(resource->parts.end(), made.begin(), made.end());
    if (flags & 1) gp<u32>(p)[1] = add(resource);
    if ((flags & 3) == 3) gp<u32>(p)[2] = flags & 0x40 ? 0 : add_global(resource);  // CreateShared; with NtSecuritySharing by handles
    return st::SUCCESS;
}

namespace {
// {hDevice, hResource, handles*, count}: the whole resource, or some allocations
NTSTATUS destroy_allocations(u64 p) {
    if (!p) return st::INVALID_PARAMETER;
    u32 r = gp<u32>(p)[1], n = *gp<u32>(p + 0x10);
    if (auto o = r ? find(r, Object::Resource) : nullptr) {
        for (u32 h : o->parts) drop(h);
        drop(r);
        return st::SUCCESS;
    }
    for (u32 i = 0; i < n; ++i) {
        u32 h = gp<u32>(*gp<u64>(p + 8))[i];
        drop(h);
        std::lock_guard lk(g_mu);  // a resource goes with the last of its allocations
        auto of = std::find_if(g_objects.begin(), g_objects.end(), [&](auto& o) {
            return o.second->type == Object::Resource && std::erase(o.second->parts, h) && o.second->parts.empty();
        });
        if (of != g_objects.end()) g_objects.erase(of);
    }
    return st::SUCCESS;
}
}  // namespace
NTSYS(NtGdiDdDDIDestroyAllocation) { return destroy_allocations(c.arg(0)); }
NTSYS(NtGdiDdDDIDestroyAllocation2) { return destroy_allocations(c.arg(0)); }

// D3DKMT_LOCK {hDevice, hAllocation, .., pages*@0x10, memory@0x18 out, flags}
NTSYS(NtGdiDdDDILock) {
    u64 p = c.arg(0);
    auto o = p ? find(gp<u32>(p)[1], Object::Allocation) : nullptr;
    if (!o) return st::INVALID_PARAMETER;
    *gp<u64>(p + 0x18) = o->memory;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIUnlock) { return st::SUCCESS; }
// D3DKMT_LOCK2 {hDevice, hAllocation, flags, memory@0x10 out}
NTSYS(NtGdiDdDDILock2) {
    u64 p = c.arg(0);
    auto o = p ? find(gp<u32>(p)[1], Object::Allocation) : nullptr;
    if (!o) return st::INVALID_PARAMETER;
    *gp<u64>(p + 0x10) = o->memory;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIUnlock2) { return st::SUCCESS; }

// D3DKMT_QUERYVIDEOMEMORYINFO {hProcess, hAdapter, group, budget@0x10, usage, reserved, can be reserved}
NTSYS(NtGdiDdDDIQueryVideoMemoryInfo) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p + 8))) return st::INVALID_PARAMETER;
    const u64 total = memory_for_pictures();
    u64 used = 0;
    {
        std::lock_guard lk(g_mu);
        for (auto& [h, o] : g_objects)
            if (o->type == Object::Allocation) used += o->size;
    }
    // Local, 0, and the rest, 1. Where processor and GPU have the same memory, all of it is local.
    const bool local = *gp<u32>(p + 0xC) == 0;
    gp<u64>(p + 0x10)[0] = local ? total : 0;
    gp<u64>(p + 0x10)[1] = local ? used : 0;
    gp<u64>(p + 0x10)[2] = 0;
    gp<u64>(p + 0x10)[3] = local ? total / 2 : 0;
    return st::SUCCESS;
}

// D3DKMT_CONFIGURESHAREDRESOURCE {hDevice, hResource, IsDxgi, hProcess, AllowAccess}
NTSYS(NtGdiDdDDIConfigureSharedResource) { return st::SUCCESS; }

namespace {
using Entry = std::shared_ptr<Object>;
struct Shared : pn::Object {
    Shared() : pn::Object(pn::ObjType::Graphics) {}
    std::vector<Entry> objects;
};
}  // namespace
// NtGdiDdDDIShareObjects(count, D3DKMT_HANDLE*, OBJECT_ATTRIBUTES*, access, handle* out)
NTSYS(NtGdiDdDDIShareObjects) {
    auto o = std::make_shared<Shared>();
    for (u32 i = 0; i < c.arg32(0); ++i) {
        std::lock_guard lk(g_mu);
        auto it = g_objects.find(gp<u32>(c.arg(1))[i]);
        if (it == g_objects.end()) return st::INVALID_PARAMETER;
        o->objects.push_back(it->second);
    }
    put_word(c.arg(4), handles().insert(o, c.arg32(3)));
    return st::SUCCESS;
}

namespace dxgk {
std::vector<Entry> shared_objects(u64 handle, NTSTATUS& s) {
    auto o = ref_as<Shared>(handle, pn::ObjType::Graphics, s);
    return o ? o->objects : std::vector<Entry>();
}
}  // namespace dxgk

// NtUserHwndQueryRedirectionInfo(hwnd, type, out, size): DXGI, about to show a frame, asks what DWM
// keeps of the window, and then whether there is a DWM at all. Direct3D 8 with the screen for itself goes on only if there is
// one: that this window has no surface there, and that its frames are shown without one, is what ERROR_INVALID_FUNCTION says.
NTSYS(NtUserHwndQueryRedirectionInfo) {
    if (g_has_screen) set_last_error(c, 1);
    else show_composition(false);
    return 0;
}

static timespec timespec_of(u64 clock) { return {time_t(clock / 1'000'000'000), long(clock % 1'000'000'000)}; }

// Lets a program draw that many more frames. A frame that is to be seen for some pictures of the display keeps its place that
// long, and the program waits for one when it has none left. Its frame is on the screen already, and one that comes late
// takes nothing from the next: programs that are a little slower than the display are not held back to half its pace.
// Returns until when the frame is to be seen. An event is set then, for a program that waits for it if it wants to.
static u64 give_back(std::vector<std::shared_ptr<pn::Object>> places, u64 chain, u32 pictures) {
    auto let_go = [](const std::vector<std::shared_ptr<pn::Object>>& all) {
        std::lock_guard lk(wait_mutex());
        for (auto& o : all) o->type == pn::ObjType::Event ? static_cast<Event*>(o.get())->set(true) : void(static_cast<Semaphore*>(o.get())->add(1, nullptr));
    };
    if (!pictures) return let_go(places), 0;
    static auto& mu = *new std::mutex;  // never destroyed: the thread goes on
    static auto& cv = *new std::condition_variable;
    static auto& kept = *new std::multimap<u64, std::vector<std::shared_ptr<pn::Object>>>;  // until when
    static auto& last = *new std::map<u64, u64>;  // when each swap chain's newest frame has been seen
    static bool there = false;
    std::lock_guard lk(mu);
    const u64 now = display_clock();
    if (last.size() > 32) std::erase_if(last, [&](auto& l) { return l.second < now; });
    u64& until = last[chain];
    if (!places.empty() && places[0]->type == pn::ObjType::Event && until > now) return until;  // it will be set, and nobody waits for it now
    until = std::max(now, until + pictures * picture_time());
    const u64 seen = until;
    if (places.empty()) return seen;
    kept.emplace(seen, std::move(places));
    cv.notify_one();
    if (std::exchange(there, true)) return seen;
    std::thread([let_go] {
        std::unique_lock lk(mu);
        for (;;) {
            if (kept.empty()) {
                cv.wait(lk);
            } else if (const u64 at = kept.begin()->first; at > display_clock()) {
                // Not cv.wait_for: for Android 10 that is until a time of the clock on the wall, which can be set back.
                const timespec t = timespec_of(at);
                pthread_cond_timedwait_monotonic_np(cv.native_handle(), mu.native_handle(), &t);
            } else {
                auto places = std::move(kept.begin()->second);
                kept.erase(kept.begin());
                lk.unlock();
                let_go(places);
                lk.lock();
            }
        }
    }).detach();
    return seen;
}

static void sleep_until(u64 clock) {
    const timespec t = timespec_of(clock);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, nullptr) == EINTR) {}
}

// The frame of a flip model swap chain is used up: another one may come, and the program may draw on this
// one's texture again. Direct3D 12 waits for that by a shared fence {value@0x1E0, handle@0x1F8}.
// How many frames a device may have under way is counted by a semaphore: PresentLimitSemaphore@0x160. Often nothing is
// there, for a window's swap chain too, although Direct3D has waited for the semaphore just before, on the same thread.
// Without it every frame after the third would wait for two seconds.
// With a driver of a GPU, DXGI leaves it to the present to wait for a place: until when, for the caller, who has locks.
constexpr u32 kFrames = 3, kMostFrames = 16;  // under way: as a device has it from the start, and at the most
static u64 frame_done(u64 p) {
    NTSTATUS s;
    std::vector<std::shared_ptr<pn::Object>> places;
    if (u64 h = *gp<u64>(p + 0x1F8))
        if (auto o = ref_as<Shared>(h, pn::ObjType::Graphics, s))
            for (auto& f : o->objects)
                if (f->type == Object::Fence) signal(f, *gp<u64>(p + 0x1E0));
    const u64 h = *gp<u64>(p + 0x160);
    const auto named = h ? ref_as<Semaphore>(h, pn::ObjType::Semaphore, s) : nullptr;
    const auto slot = std::move(t_self->frame_slot);
    if (named) places.push_back(named);
    else if (slot && !h) places.push_back(slot);
    // The program has waited for a place already, before it drew. If the present names one, another semaphore is the program's own.
    bool waited = slot && (!h || slot == named);
    const bool chain = *gp<u32>(p + 0x168) == 2;
    if (chain)
        if (auto place = frame_slot_of(*gp<u64>(p + 0x180))) places.push_back(place), waited = true;
    // How many pictures of the display the frame is to be seen: in the token, or beside the flags for the whole screen.
    u32 interval = chain ? *gp<u32>(p + 0x1A0) : *gp<u32>(p + 0x58) & 4 ? *gp<u32>(p + 0x54) : 0;
    if (interval > 4) interval = 0;
    // One without a window is known by its surface, for which it can have a handle with each buffer.
    u64 whose = *gp<u64>(p + 8);
    if (auto f = !whose && chain ? shown_frame(*gp<u64>(p + 0x180)) : nullptr) whose = 1ull << 63 | f->surface;
    const u64 seen = give_back(std::move(places), whose, interval);
    // The object of a chain may be there and the program not wait for it: then it has more under way than there are places.
    return interval ? seen - std::min(seen, (waited ? kMostFrames : kFrames - 1) * interval * picture_time()) : 0;
}

// Memory for a frame, of an earlier one of the same size if there is one: new memory for each has to be cleared by
// Linux first, a page at a time. Best one of the same surface: `has` is which picture is still in it.
static std::shared_ptr<Frame> new_frame(size_t pixels, u64 surface, Stamp& has) {
    struct Spare {
        std::vector<u32> pixels;
        Stamp stamp;
    };
    static auto& mu = *new std::mutex;  // never destroyed: frames may outlive everything
    static auto& spare = *new std::vector<Spare>;
    auto f = std::shared_ptr<Frame>(new Frame, [](Frame* old) {
        if (!old->pixels.empty()) {
            std::lock_guard lk(mu);
            if (spare.size() >= 4) spare.erase(spare.begin());
            spare.push_back({std::move(old->pixels), old->stamp()});
        }
        delete old;
    });
    {
        std::lock_guard lk(mu);
        auto best = spare.end();
        for (auto s = spare.begin(); s != spare.end(); ++s)
            if (s->pixels.size() == pixels && (best == spare.end() || (s->stamp.surface == surface && (best->stamp.surface != surface || s->stamp.serial > best->stamp.serial)))) best = s;
        if (best != spare.end()) {
            f->pixels = std::move(best->pixels);
            has = best->stamp;
            spare.erase(best);
        }
    }
    f->pixels.resize(pixels);
    return f;
}

// Frames of more or less than 8 bits a colour become 8-bit ones: R10G10B10A2, R16G16B16A16_FLOAT, which has linear light, and
// B5G6R5, which older games draw. P8, of still older ones, has its colours in the palette that DirectDraw has realized.
static void to_8_bits(const decltype(Object::what)& a, u64 memory, std::vector<u32>& out) {
    out.resize(size_t(a.width) * a.height);
    static const auto& curve = *[] {  // of sRGB, for 0..1 in 4096 steps
        auto* t = new std::array<u8, 4097>;
        for (int i = 0; i <= 4096; ++i) {
            const float v = static_cast<float>(i) / 4096;
            (*t)[static_cast<size_t>(i)] = static_cast<u8>(255 * (v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f) + 0.5f);
        }
        return t;
    }();
    std::array<u32, 256> colors;
    if (a.format == 113) colors = screen_palette();
    for (u32 y = 0; y < a.height; ++y) {
        u32* to = out.data() + size_t(y) * a.width;
        if (a.format == 113) {
            const u8* in = gp<u8>(memory + u64(y) * a.pitch);
            for (u32 x = 0; x < a.width; ++x) to[x] = colors[in[x]];
        } else if (a.format == 85) {
            const u16* in = gp<u16>(memory + u64(y) * a.pitch);
            for (u32 x = 0; x < a.width; ++x) {
                const u32 v = in[x], r = v >> 11, g = v >> 5 & 0x3F, b = v & 0x1F;
                to[x] = 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
            }
        } else if (a.format >= 23) {
            const u32* in = gp<u32>(memory + u64(y) * a.pitch);
            for (u32 x = 0; x < a.width; ++x) {
                const u32 v = in[x];
                to[x] = (v >> 30) * 0x55000000u | (v >> 2 & 0xFF) << 16 | (v >> 12 & 0xFF) << 8 | (v >> 22 & 0xFF);
            }
        } else {
            const __fp16* in = gp<__fp16>(memory + u64(y) * a.pitch);
            auto level = [&](float v) { return u32{curve[static_cast<size_t>(v > 0 ? std::min(v, 1.0f) * 4096 : 0)]}; };
            for (u32 x = 0; x < a.width; ++x, in += 4) {
                const float alpha = in[3];
                to[x] = static_cast<u32>((alpha > 0 ? std::min(alpha, 1.0f) : 0) * 255 + 0.5f) << 24 | level(in[0]) << 16 | level(in[1]) << 8 | level(in[2]);
            }
        }
    }
}

// A present to DirectComposition. The token at 0x168 {model, ...} says how: 2 is a frame of a swap
// chain {fence value@0x178, surface handle@0x180}, 7 the end of drawing on textures that surfaces are in: a commit follows.
static NTSTATUS present_composed(u64 p, u32 flags, const std::shared_ptr<Object>& src, bool rgba, const std::vector<u32>& made) {
    u32 model = *gp<u32>(p + 0x168);
    if (model == 7) return st::SUCCESS;
    if (model != 2) {
        PN_INFO("[dxgk] present flags %x with token model %u is not supported", flags, model);
        return st::NOT_SUPPORTED;
    }
    auto& a = src->what;
    const auto last = shown_frame(*gp<u64>(p + 0x180));
    Stamp has;
    auto f = new_frame(size_t(a.width) * a.height, last ? last->surface : 0, has);
    f->width = static_cast<i32>(a.width);
    f->height = static_cast<i32>(a.height);
    // The program may have drawn only some rectangles {count@0x494, up to 16 of them}; the rest stays as it was.
    std::vector<Rect> parts{{0, 0, f->width, f->height}};
    if (u32 n = *gp<u32>(p + 0x494); n && n <= 16) {
        if (last && last->width == f->width && last->height == f->height && !last->pixels.empty()) {
            parts.assign(gp<Rect>(p + 0x498), gp<Rect>(p + 0x498) + n);
            // What the memory has of the last one is not to be copied, nor what is drawn now, as all of a page that scrolls.
            Rect old = last->changed_since(has);
            for (auto& r : parts)
                if (r.left <= old.left && r.top <= old.top && r.right >= old.right && r.bottom >= old.bottom) old = Rect{};
            for (i32 y = old.top; y < old.bottom; ++y)
                std::copy_n(last->pixels.data() + size_t(y) * a.width + old.left, old.width(), f->pixels.data() + size_t(y) * a.width + old.left);
        }
    }
    Rect changed;
    for (Rect r : parts) {
        r = intersect(r, {0, 0, f->width, f->height});
        changed = unite(changed, r);
        for (i32 y = r.top; y < r.bottom; ++y) {
            const u32* in = made.empty() ? gp<u32>(src->memory + u64(y) * a.pitch) : made.data() + size_t(y) * a.width;
            u32* out = f->pixels.data() + size_t(y) * a.width;
            if (!rgba) std::copy(in + r.left, in + std::max(r.left, r.right), out + r.left);
            else swap_rb_row(out + r.left, in + r.left, std::max(0, r.right - r.left), 0);
        }
    }
    f->opaque = a.format == 88;
    if (!show_frame(*gp<u64>(p + 0x180), f, changed)) return st::INVALID_HANDLE;
    sleep_until(frame_done(p));
    return st::SUCCESS;
}

// Frames that the GPU still draws when they are presented. A thread puts each into its window once it is drawn, and the program
// records its next frame meanwhile instead of waiting. In the order they came; the driver has one copy of a frame for the
// kernel to read, and waits for frames_shown before the next is written there.
namespace {
struct Coming {
    u32 serial;  // the GPU's submission that ends it
    u64 hwnd;    // the window it goes to
    std::function<void()> show;
};
std::mutex g_coming_mu;
std::condition_variable g_coming_cv;
std::deque<Coming> g_coming;
std::atomic<bool> g_any_coming{false};  // for frames_shown, which most often has nothing to wait for
std::atomic<u64> g_last_shown{0};       // when the last one got into its window, by display_clock
// The last frame that went to the display directly (DirectPresentCmd), while the window's own pixels do not have it. They get it when
// something is to be seen over the window, when somebody reads it, or when no other frame follows for a while.
struct Uncopied {
    ::gpu::DirectFrame frame{};
    u64 hwnd = 0, since = 0;
    u32 seq = 0;
    std::function<void()> put;  // from the memory into the window
};
Uncopied g_uncopied;  // with g_coming_mu
bool wanted(u64 hwnd) {
    auto& d = display();
    return d.direct_blocked.load(std::memory_order_acquire) == hwnd || now_ms() - d.direct_watched.load(std::memory_order_acquire) < 2000;
}
void copy_direct() {
    Uncopied u;
    {
        std::lock_guard lk(g_coming_mu);
        std::swap(u, g_uncopied);
    }
    if (!u.hwnd) return;
    const bool read = gpu_direct_read(u.frame);
    UserGuard lock;
    auto& f = display().direct_flip;
    if (read && !(f.hwnd == u.hwnd && f.ended == u.seq)) u.put();  // unless a later frame is there
    if (f.hwnd == u.hwnd) f.copied = u.seq;
    display().ev.notify_all();
}

void show_later(u32 serial, u64 hwnd, std::function<void()> show) {
    std::lock_guard lk(g_coming_mu);
    g_coming.push_back({serial, hwnd, std::move(show)});
    g_any_coming = true;
    g_coming_cv.notify_all();
    static bool thread = false;
    if (std::exchange(thread, true)) return;
    std::thread([] {
        std::unique_lock lk(g_coming_mu);
        for (;;) {
            while (g_coming.empty()) {
                if (!g_uncopied.hwnd) {
                    g_coming_cv.wait(lk);
                    continue;
                }
                const timespec soon = timespec_of(display_clock() + 8000000);
                pthread_cond_timedwait_monotonic_np(g_coming_cv.native_handle(), g_coming_mu.native_handle(), &soon);
                if (!g_coming.empty() || (!wanted(g_uncopied.hwnd) && now_ms() - g_uncopied.since < 100)) continue;
                lk.unlock();
                copy_direct();
                lk.lock();
            }
            auto& f = g_coming.front();  // stays there until it is shown: that is what frames_shown waits for
            lk.unlock();
            gpu_wait(f.serial);
            if (!gpu_lost()) f.show();  // as before, when the driver saw it and did not present
            lk.lock();
            g_coming.pop_front();
            g_last_shown = display_clock();
            g_any_coming = !g_coming.empty();
            g_coming_cv.notify_all();
        }
    }).detach();
}
}  // namespace
u32 frames_shown(u32 limit) {
    if (!g_any_coming) return u32(std::clamp<u64>((display_clock() - g_last_shown) / 1000, 1, ~0u));
    std::unique_lock lk(g_coming_mu);
    const timespec until = timespec_of(display_clock() + u64(limit) * 1000);
    while (!g_coming.empty()) {
        if (limit == ~0u) g_coming_cv.wait(lk);
        else if (pthread_cond_timedwait_monotonic_np(g_coming_cv.native_handle(), g_coming_mu.native_handle(), &until)) break;  // not wait_for, see give_back
    }
    return 0;
}
// With the user lock held, as a service begins: whether it draws on, or reads from, a window that a frame is still to come to. It
// then waits for the frame first (syscall.cpp), whatever its thread: what it draws is not to end up under a frame that was presented
// before it. Such a service has a DC among its arguments, those of user32 that draw may have a window instead: the frame's window,
// one inside it, or one around it that draws over its children. Other windows are drawn on without a wait.
bool frame_coming(Call& c, const char* service) {
    if (service && display().direct_flip.hwnd && (!std::strcmp(service, "NtGdiBitBlt") || !std::strcmp(service, "NtGdiStretchBlt"))) {
        // From the screen, or from a window of another program: its frame may be with the display only.
        const auto from = gdi_get_as<Dc>(c.arg(5), GDI_DC);
        bool reads = from && from->surface && from->surface->external;
        if (Window* const w = reads && from->hwnd ? window(from->hwnd) : nullptr; w && w != desktop()) {
            Window* shown = window(display().direct_flip.hwnd);
            while (shown && shown != w) shown = shown->parent();
            reads = shown;
        }
        if (reads) {
            auto& f = display().direct_flip;
            display().direct_watched = now_ms();
            for (int i = 0; i < 50 && f.copied != f.seq && process_alive(f.pid); ++i) {
                user_unlock();
                ::usleep(4000);
                user_lock();
            }
        }
    }
    if (!g_any_coming || !service) return false;
    static const char* const draw[] = {"NtUserBeginPaint", "NtUserDrawIconEx", "NtUserFillWindow", "NtUserScrollDC", "NtUserScrollWindowEx"};
    const bool gdi = !std::strncmp(service, "NtGdi", 5);
    if (!gdi && std::none_of(std::begin(draw), std::end(draw), [&](const char* n) { return !std::strcmp(n, service); })) return false;
    for (int i = 0; i < 8; ++i) {
        const u64 v = c.arg(i);
        const auto d = (v >> 16 & 0x7F) == GDI_DC ? gdi_get_as<Dc>(v, GDI_DC) : nullptr;
        Window* const on = d ? window(d->hwnd) : gdi ? nullptr : window(v);
        if (!on || on == desktop()) continue;
        const bool over = d ? !d->clip_children : !(on->style() & WS_CLIPCHILDREN);
        std::lock_guard lk(g_coming_mu);
        for (auto& f : g_coming) {
            Window* const to = window(f.hwnd);
            for (Window* w = on; w && to; w = w->parent())
                if (w == to) return true;
            for (Window* w = to; w && over; w = w->parent())
                if (w == on) return true;
        }
    }
    return false;
}

// The window of this process that has the whole screen: the one in front of its others that covers it.
static Window* whole_screen_window() {
    const Rect all{0, 0, screen_w(), screen_h()};
    for (Window* w = desktop() ? desktop()->first_child() : nullptr; w; w = w->next()) {
        const Queue* q = w->tid && w->visible() ? find_queue(w->tid) : nullptr;
        const Rect& r = w->rect();
        if (q && q->pid == current_pid() && r.left <= 0 && r.top <= 0 && r.right >= all.right && r.bottom >= all.bottom) return w;
    }
    return nullptr;
}

// D3DKMT_PRESENT {hContext, hWindow@8, source@0x10, hSource@0x14, hDestination, colour@0x1C, destination rect@0x20,
// source rect@0x30, sub rects@0x40, rects*@0x48, present count@0x50, interval@0x54, flags@0x58, ...}
NTSYS(NtGdiDdDDIPresent) {
    u64 p = c.arg(0);
    auto ctx = p ? find(*gp<u32>(p), Object::Context) : nullptr;
    auto src = p ? find(*gp<u32>(p + 0x14), Object::Allocation) : nullptr;
    u32 flags = p ? *gp<u32>(p + 0x58) : 0;
    PN_TRACE("    present to %llx, flags %x, interval %u, %u rects", p ? *gp<u64>(p + 8) : 0, flags, p ? *gp<u32>(p + 0x54) : 0, p ? *gp<u32>(p + 0x40) : 0);
    if (!ctx || !src || !src->memory) return st::INVALID_PARAMETER;
    auto& a = src->what;
    // DXGI formats: B8G8R8A8, B8G8R8X8 and R8G8B8A8, each with their sRGB and typeless kin.
    bool bgra = (a.format >= 87 && a.format <= 88) || (a.format >= 90 && a.format <= 93), rgba = a.format >= 27 && a.format <= 29;
    const bool other_bits = a.format == 10 || (a.format >= 23 && a.format <= 24) || a.format == 85 || a.format == 113;
    if (!bgra && !rgba && !other_bits) {
        PN_INFO("[dxgk] a frame of format %u is not supported", a.format);
        return st::NOT_SUPPORTED;
    }
    Rect to = *gp<Rect>(p + 0x20), from = *gp<Rect>(p + 0x30);
    PN_TRACE("    from %d,%d,%d,%d to %d,%d,%d,%d", from.left, from.top, from.right, from.bottom, to.left, to.top, to.right, to.bottom);
    {
        std::unique_lock lk(g_mu);  // the frame has to be drawn
        if (!g_work_done.wait_for(lk, std::chrono::milliseconds(500), [&] { return ctx->pending == 0 && ctx->work.empty(); }))
            PN_INFO("[dxgk] a frame is not ready after 500 ms");
    }
    // A flip without a window and without a token is of a program that has the whole screen for itself.
    const bool whole = (flags & 4) && !*gp<u64>(p + 8) && !*gp<u32>(p + 0x168);
    // The driver has not waited for the GPU. A flip into a window whose frame is still drawn goes there later (show_later).
    // All else waits here as the driver did: a Blt, over which the program may draw with GDI next, what DirectComposition
    // reads when it commits, formats that are converted, and any frame while an earlier one is under way. Only a frame in
    // memory that the driver gave is the GPU's: one in the kernel's own is WARP's and is ready, whatever the GPU still draws.
    const bool gpu = !src->owned;
    const bool has_win = whole || *gp<u64>(p + 8) != 0;
    const u32 serial = gpu_submitted();
    ::gpu::DirectFrame direct{};
    const bool was_direct = gpu && gpu_direct_take_frame(src->memory, a.size, a.mips, direct);
    const bool later = gpu && has_win && !other_bits && (was_direct || (!(flags & 1) && !gpu_done(serial)));
    if (was_direct && !later) gpu_direct_read(direct);  // for another way to present than the one before
    if (gpu && !later) frames_shown(), gpu_wait(serial);
    std::vector<u32> made;
    if (other_bits) to_8_bits(a, src->memory, made);
    if (!(flags & 1) && !*gp<u64>(p + 8) && !whole) return present_composed(p, flags, src, rgba, made);  // not Blt
    std::optional<UserGuard> lock(std::in_place);
    Window* w = whole ? whole_screen_window() : window(*gp<u64>(p + 8));
    if (!w && !whole) return st::INVALID_PARAMETER;
    auto done = [&] {
        u64 until = flags & 1 ? 0 : frame_done(p);
        if (g_has_screen && *gp<u64>(p + 8) && (flags & 0x10001) == 0x10001) {
            const u64 hwnd = *gp<u64>(p + 8);
            // Two that leave the pace to DWM when they have the screen for themselves. Direct3D 9, which numbers its frames, waits up to
            // 30 ms for this event, unless the program wants no pace. Direct3D 8 has none, whatever the program asks for: old games
            // would run many times too fast.
            if (!(flags & 0x1000)) {
                until = give_back({}, hwnd, 1) - picture_time();
            } else {
                char16_t name[80] = u"\\Sessions\\1\\BaseNamedObjects\\DwmDxBltEvent_";
                size_t n = std::char_traits<char16_t>::length(name);
                char digits[20];
                for (int i = 0, k = snprintf(digits, sizeof digits, "%x", u32(hwnd)); i < k; ++i) name[n++] = char16_t(digits[i]);
                std::shared_ptr<pn::Object> event;
                {
                    ke::Guard g;
                    if (ke::Cell* cell = ke::find_name(std::u16string(name, n))) event = ke::proxy(cell);
                }
                if (event && event->type == pn::ObjType::Event) give_back({event}, hwnd, 1);
            }
        }
        lock.reset();
        sleep_until(until);
        return st::SUCCESS;
    };
    if (!w) return done();  // minimized: nobody sees it
    if (!whole) {
        const u64 hwnd = w->hwnd;
        put_on_screen(c, w);
        if (!(w = window(hwnd))) return done();
    }
    if (!(flags & 0x40)) to = Rect{0, 0, w->client().width(), w->client().height()};  // DstRectValid
    if (!(flags & 0x80)) from = Rect{0, 0, static_cast<i32>(a.width), static_cast<i32>(a.height)};  // SrcRectValid
    // The token of a swap chain that flips: the colour beside the frame {r, g, b, a}@0x1E4, which is there only where the frame
    // is not stretched to the window, the part of the texture that is the frame@0x444, and how large to show it@0x454.
    Rect beside{};
    if (!(flags & 0xC1) && !whole && *gp<u32>(p + 0x168) == 2) {
        const Rect part = intersect(*gp<Rect>(p + 0x444), from);
        const i32 cx = *gp<i32>(p + 0x454), cy = *gp<i32>(p + 0x458);
        if (!part.empty()) from = part;
        if (*gp<float>(p + 0x1F0) > 0 && cx > 0 && cy > 0) beside = to, to = Rect{0, 0, cx, cy};
    }
    const bool direct_ok = gpu && has_win && !other_bits && beside.empty() &&
                           gpu_direct_supported() && !w->layered && !w->overlays && w->visible() &&
                           !wanted(w->hwnd) && gpu_direct_turn(w->hwnd) &&
                           to.left == 0 && to.top == 0 &&
                           to.width() == w->client().width() && to.height() == w->client().height() &&
                           from.left == 0 && from.top == 0 &&
                           from.width() == static_cast<i32>(a.width) && from.height() == static_cast<i32>(a.height);
    if (direct_ok) gpu_direct_ensure(a.width, a.height, w->hwnd);
    else if (gpu) gpu_direct_disable(a.width, a.height, w->hwnd);

    auto b = std::make_shared<Bitmap>();
    b->width = static_cast<i32>(a.width);
    b->height = static_cast<i32>(a.height);
    b->dib_bits = other_bits ? reinterpret_cast<u64>(made.data()) : src->memory;
    b->dib_stride = other_bits ? static_cast<i32>(a.width * 4) : a.pitch;
    u32 color = 0xFF;
    if (beside.right > to.right || beside.bottom > to.bottom)
        for (u32 i = 0; i < 3; ++i) color = color << 8 | static_cast<u32>(std::clamp(gp<float>(p + 0x1E4)[i], 0.0f, 1.0f) * 255 + 0.5f);
    // By value: a frame that comes later is shown after this call has returned. src keeps its memory until then.
    auto show = [src, b, hwnd = w->hwnd, to, from, beside, color, rgba = rgba || was_direct] {
        UserGuard lock;
        Window* w = window(hwnd);
        if (!w) return;  // closed meanwhile
        u64 h = window_dc(w, false);
        if (auto d = dc_get(h)) {
            put_frame(*d, to, *b, from, rgba);
            if (beside.right > to.right || beside.bottom > to.bottom) {
                fill(*d, {to.right, 0, beside.right, beside.bottom}, color);
                fill(*d, {0, to.bottom, std::min(to.right, beside.right), beside.bottom}, color);
            }
        }
        release_dc(h);
    };
    if (was_direct) {
        show_later(direct.serial, w->hwnd, [direct, direct_ok, hwnd = w->hwnd, show = std::move(show)] {
            u32 seq;
            {
                UserGuard lock;
                Window* w = window(hwnd);
                if (!w) return;
                auto& f = display().direct_flip;
                f.swap_id = direct.swap_id, f.slot = direct.slot, f.pid = current_pid(), f.hwnd = hwnd, f.at = now_ms();
                f.rect = w->view_w ? Rect{0, 0, w->view_w, w->view_h} : w->client();
                seq = f.seq.fetch_add(1, std::memory_order_release) + 1;
            }
            {
                std::lock_guard lk(g_coming_mu);
                g_uncopied = {direct, hwnd, now_ms(), seq, show};
            }
            if (!direct_ok || wanted(hwnd)) copy_direct();
            else display().ev.notify_all();
        });
        return done();
    }
    auto usual = [hwnd = w->hwnd, show = std::move(show)] {
        show();
        UserGuard lock;
        if (auto& f = display().direct_flip; f.hwnd == hwnd) f.copied = f.ended = f.seq.load();
        std::lock_guard lk(g_coming_mu);
        if (g_uncopied.hwnd == hwnd) g_uncopied = {};
    };
    if (later) show_later(serial, w->hwnd, std::move(usual));
    else if (!gpu || !gpu_lost()) usual();  // or the GPU's frame is not whole
    return done();
}

// D3DKMT_GETSCANLINE {hAdapter, source, in the vertical blank:8 @8 out, line@0xC out}: Direct3D 9 asks until
// the picture is where it wants to present. There is no such beam: a clock tells, at refresh_rate().
NTSYS(NtGdiDdDDIGetScanLine) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p))) return st::INVALID_PARAMETER;
    u64 height = static_cast<u64>(screen()->height), blank = blank_lines(u32(height));
    u64 line = display_clock() % picture_time() * (height + blank) / picture_time();
    *gp<u8>(p + 8) = line >= height;
    *gp<u32>(p + 0xC) = static_cast<u32>(line >= height ? 0 : line);
    return st::SUCCESS;
}

// D3DKMT_WAITFORVERTICALBLANKEVENT {hAdapter, hDevice, source}: browsers begin a picture when this returns. Where it
// fails they sleep instead, after the work is done, and miss every other picture.
NTSYS(NtGdiDdDDIWaitForVerticalBlankEvent) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p)) || *gp<u32>(p + 8)) return st::INVALID_PARAMETER;
    const u64 now = display_clock(), height = static_cast<u64>(screen()->height), all = height + blank_lines(u32(height));
    const u64 blank = now / picture_time() * picture_time() + picture_time() * height / all, until = blank > now ? blank : blank + picture_time();
    sleep_until(until);
    return st::SUCCESS;
}

// D3DKMT_CREATEDCFROMMEMORY {memory*, format, width, height, pitch, hdc, colours*, hDc@0x28 out, hBitmap out}
NTSYS(NtGdiDdDDICreateDCFromMemory) {
    u64 p = c.arg(0);
    if (!p || !*gp<u64>(p)) return st::INVALID_PARAMETER;
    u32 format = *gp<u32>(p + 8);
    const bool deep = format == 21 || format == 22;  // A8R8G8B8, X8R8G8B8; the others are R5G6B5, X1R5G5B5 and A1R5G5B5
    if (!deep && (format < 23 || format > 25)) {
        PN_INFO("[dxgk] a DC on format %u is not supported", format);
        return st::INVALID_PARAMETER;
    }
    auto b = std::make_shared<Bitmap>();
    b->width = gp<i32>(p + 0xC)[0];
    b->height = gp<i32>(p + 0xC)[1];
    b->dib_bits = *gp<u64>(p);
    b->dib_stride = gp<u32>(p + 0xC)[2];
    if (b->width <= 0 || b->height <= 0 || b->dib_stride / (deep ? 4 : 2) < u32(b->width)) return st::INVALID_PARAMETER;
    if (!deep) {
        b->bpp = 16;
        if (format == 23) b->masks[0] = 0xF800, b->masks[1] = 0x7E0;
        b->keeps = format == 25;
        b->shadow = true;
        b->pixels = Pixels(size_t(b->width) * b->height);
    }
    *gp<u64>(p + 0x30) = gdi_insert(b);
    *gp<u64>(p + 0x28) = new_dc(b, true)->handle;
    return st::SUCCESS;
}
// {hDc, hBitmap}
NTSYS(NtGdiDdDDIDestroyDCFromMemory) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    gdi_delete(gp<u64>(p)[0]);
    gdi_delete(gp<u64>(p)[1]);
    return st::SUCCESS;
}

// D3DKMT_RENDER {hContext, offset, length, allocations, patches, commands*@0x18 out, size, list*@0x28 out,
// size, patches*@0x38 out, size, flags@0x44, ...}
NTSYS(NtGdiDdDDIRender) {
    u64 p = c.arg(0);
    auto o = p ? find(*gp<u32>(p), Object::Context) : nullptr;
    if (!o) return st::INVALID_PARAMETER;
    // d3d10warp.dll draws by itself, on threads of its own. What it sends is SYNC {size, event,
    // event}, the events nought when nobody has to wait, and it looks for SYAK in the same place.
    u32* command = gp<u32>(o->memory + gp<u32>(p)[1]);
    if (gp<u32>(p)[2] >= 0x18 && command[0] == 0x434E5953) {
        if (*reinterpret_cast<u64*>(command + 2) || *reinterpret_cast<u64*>(command + 4)) PN_INFO("[dxgk] SYNC with events is not implemented");
        command = gp<u32>(o->memory);
        command[0] = 0x4B415953;
        command[1] = 8;
        std::lock_guard lk(g_mu);
        ++o->pending;
    } else {
        PN_INFO("[dxgk] command %08x (%u bytes) is not known", command[0], gp<u32>(p)[2]);
    }
    *gp<u64>(p + 0x18) = o->memory;
    *gp<u32>(p + 0x20) = kCommands;
    *gp<u64>(p + 0x28) = o->memory + kCommands;
    *gp<u32>(p + 0x30) = kAllocations;
    *gp<u64>(p + 0x38) = o->memory + kCommands + kAllocations * 8;
    *gp<u32>(p + 0x40) = kPatches;
    return st::SUCCESS;
}

// D3DKMT_GETDEVICESTATE {hDevice, type, state}
NTSYS(NtGdiDdDDIGetDeviceState) {
    u64 p = c.arg(0);
    if (!p || !find(*gp<u32>(p), Object::Device)) return st::INVALID_PARAMETER;
    switch (gp<u32>(p)[1]) {
    case 1: gp<u32>(p)[2] = 1; return st::SUCCESS;  // execution: active
    case 3: gp<u32>(p)[2] = 0; return st::SUCCESS;  // reset: none happened
    }
    PN_INFO("[dxgk] device state %u is not known", gp<u32>(p)[1]);
    return st::INVALID_PARAMETER;
}

// D3DKMT_ESCAPE {hAdapter, hDevice, type, flags, data*, size, hContext}: what d3d10warp.dll tells its
// kernel half. 4 {context} is a context's start, 0xC {fence} the end of the work of one Render.
NTSYS(NtGdiDdDDIEscape) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    u64 data = *gp<u64>(p + 0x10);
    u32 size = *gp<u32>(p + 0x18), code = gp<u32>(p)[2] == 0 && data && size >= 4 ? *gp<u32>(data) : ~0u;
    if (code == 0xC) {
        if (auto o = find(*gp<u32>(p + 0x1C), Object::Context)) {
            commands_done(o);
            std::lock_guard lk(g_mu);
            if (o->pending) --o->pending;
        }
        g_work_done.notify_all();
        return st::SUCCESS;
    }
    // WARP, about to use an allocation {what, hAllocation} that it has opened and not made.
    if ((code == 0 || code == 0xD) && size == 8) return find(gp<u32>(data)[1], Object::Allocation) ? st::SUCCESS : st::INVALID_PARAMETER;
    if (code == 4) return st::SUCCESS;
    if (*gp<u32>(p) == kGpu && have_gpu() && code == ::gpu::Escape::kMagic && size >= sizeof(::gpu::Escape))
        return gpu_escape(*gp<::gpu::Escape>(data));
    if (*gp<u32>(p) == kGpu && have_gpu() && vulkan_available() && code == ::pntvk::Escape::kMagic && size >= sizeof(::pntvk::Escape))
        return vulkan_escape(*gp<::pntvk::Escape>(data));
    PN_INFO("[dxgk] escape type %u code %x, %u bytes, is not known", gp<u32>(p)[2], code, size);
    return st::NOT_SUPPORTED;
}

// D3DKMT_ISFEATUREENABLED {hAdapter, FeatureId, Result {Version:16, flags:16}}
NTSYS(NtDxgkIsFeatureEnabled) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    const u32 fid = *gp<u32>(c.arg(0) + 4);
    // 0x10000000: DXGK_FEATURE_QUERYSTATISTICS_EXTENSIONS (DXCore WDDM 3.x engine & memory stats)
    *gp<u32>(c.arg(0) + 8) = (fid == 0x10000000u) ? 0x00010001u : 0u;
    return st::SUCCESS;
}

// D3DKMT_GETPROPERTIES / SETPROPERTIES: what the video memory manager is told of processes
NTSYS(NtDxgkGetProperties) { return st::NOT_SUPPORTED; }
NTSYS(NtDxgkSetProperties) { return st::NOT_SUPPORTED; }

NTSYS(NtGdiDdDDISetProcessDeviceRemovalSupport) { return st::SUCCESS; }

namespace {
struct GpuSessionStats {
    static constexpr u32 kMaxProcs = 64;
    ShmLock lock;
    GpuProcessStats procs[kMaxProcs];
};

GpuSessionStats& gpu_stats() { return shared_state<GpuSessionStats>(SLOT_GPU_STATS); }

GpuProcessStats* find_or_add_proc_locked(GpuSessionStats& st, u32 pid) {
    if (!pid) return nullptr;
    GpuProcessStats* free_slot = nullptr;
    for (u32 i = 0; i < GpuSessionStats::kMaxProcs; ++i) {
        if (st.procs[i].pid == pid) return &st.procs[i];
        if (!st.procs[i].pid && !free_slot) free_slot = &st.procs[i];
    }
    if (!free_slot) {
        for (u32 i = 0; i < GpuSessionStats::kMaxProcs; ++i) {
            if (!process_alive(st.procs[i].pid)) {
                st.procs[i] = {};
                free_slot = &st.procs[i];
                break;
            }
        }
    }
    if (free_slot) {
        *free_slot = {};
        free_slot->pid = pid;
    }
    return free_slot;
}
}  // namespace

bool gpu_enabled() { return have_gpu(); }
u32 gpu_luid_low() { return kGpuLuidLow; }
u32 gpu_luid_high() { return kLuidHigh; }

void gpu_stats_add_memory(u32 pid, u64 dedicated, u64 shared, u64 committed) {
    if (!pid || (!dedicated && !shared && !committed)) return;
    GpuSessionStats& st = gpu_stats();
    st.lock.lock();
    if (GpuProcessStats* p = find_or_add_proc_locked(st, pid)) {
        p->dedicated_bytes += dedicated;
        p->shared_bytes += shared;
        p->committed_bytes += committed;
    }
    st.lock.unlock();
}

void gpu_stats_sub_memory(u32 pid, u64 dedicated, u64 shared, u64 committed) {
    if (!pid || !session_has(SLOT_GPU_STATS)) return;
    GpuSessionStats& st = gpu_stats();
    st.lock.lock();
    for (u32 i = 0; i < GpuSessionStats::kMaxProcs; ++i) {
        if (st.procs[i].pid != pid) continue;
        st.procs[i].dedicated_bytes = st.procs[i].dedicated_bytes > dedicated ? st.procs[i].dedicated_bytes - dedicated : 0;
        st.procs[i].shared_bytes = st.procs[i].shared_bytes > shared ? st.procs[i].shared_bytes - shared : 0;
        st.procs[i].committed_bytes = st.procs[i].committed_bytes > committed ? st.procs[i].committed_bytes - committed : 0;
        break;
    }
    st.lock.unlock();
}

void gpu_stats_add_time(u32 pid, u32 engine, u64 time_100ns) {
    if (!pid || engine >= 3 || !time_100ns) return;
    GpuSessionStats& st = gpu_stats();
    st.lock.lock();
    if (GpuProcessStats* p = find_or_add_proc_locked(st, pid)) p->engine_100ns[engine] += time_100ns;
    st.lock.unlock();
}

void gpu_stats_process_gone(u32 pid) {
    if (!pid || !session_has(SLOT_GPU_STATS)) return;
    GpuSessionStats& st = gpu_stats();
    st.lock.lock();
    for (u32 i = 0; i < GpuSessionStats::kMaxProcs; ++i)
        if (st.procs[i].pid == pid) st.procs[i] = {};
    st.lock.unlock();
}

std::vector<GpuProcessStats> gpu_stats_snapshot() {
    std::vector<GpuProcessStats> out;
    if (!session_has(SLOT_GPU_STATS)) return out;
    GpuSessionStats& st = gpu_stats();
    st.lock.lock();
    for (u32 i = 0; i < GpuSessionStats::kMaxProcs; ++i) {
        if (!st.procs[i].pid) continue;
        if (!process_alive(st.procs[i].pid)) {
            st.procs[i] = {};
            continue;
        }
        out.push_back(st.procs[i]);
    }
    st.lock.unlock();
    return out;
}

NTSYS(NtGdiDdDDISetContextInProcessSchedulingPriority) { return st::SUCCESS; }
NTSYS(NtGdiDdDDIFlushHeapTransitions) { return st::SUCCESS; }

}  // namespace pn::win32k
