// pntvk: the program that has the host's Vulkan, for a Windows program that draws with Vulkan itself. One runs for each such program,
// and ends with it: so what a program does wrong stays its own, and all that it leaves behind is freed.
//
//   descriptor 3: a socket to the kernel, which asks for the descriptors of memory
//   descriptor 4: memory shared with the Windows program: protocol.hpp
//
// `pntvk --probe` says which GPU there is.
#include <fcntl.h>
#include <linux/futex.h>
#include <linux/memfd.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../common/linux_memory.hpp"
#include "coder.hpp"
#include "gen/calls.hpp"
#include "host_loader.hpp"
#include "protocol.hpp"

#include "../common/spirv.hpp"  // needs the types

using namespace pntvk;

namespace {

HostFunctions vk;
std::mutex g_queue;  // a queue takes work from one thread at a time, and a window's image is made ready behind the program's back

const char* const kNames[] = {
    "nothing",
#define NAME(n, level) "vk" #n,
    PNT_VK_HOST_CALLS(NAME)
#undef NAME
};
thread_local Call t_call = Call::None;  // what this thread does, for when it ends with that

void ends(int sig, siginfo_t*, void*) {
    char line[128];
    const int n = snprintf(line, sizeof line, "[vulkan] the host's driver ended in %s, signal %d\n", kNames[size_t(t_call)], sig);
    (void)!write(2, line, size_t(n));
    signal(sig, SIG_DFL);
    raise(sig);
}

bool g_say = false;  // POCKETNT_VK_DIAG=1: what it found, and calls that fail

void load_device(VkDevice d) {
    // Those of the driver itself are quicker, and it alone knows its newer extensions.
#define LOAD(n, level) \
    if (level == 3) vk.n = reinterpret_cast<decltype(vk.n)>(vk.GetDeviceProcAddr(d, "vk" #n));
    PNT_VK_HOST_CALLS(LOAD)
#undef LOAD
#define OTHER(a, n) \
    if (!vk.n) vk.n = reinterpret_cast<decltype(vk.n)>(vk.GetDeviceProcAddr(d, "vk" #a));
    PNT_VK_ALIASES(OTHER)
#undef OTHER
}
void load_instance() {
#define LOAD(n, level) vk.n = reinterpret_cast<decltype(vk.n)>(host_call("vk" #n));
    PNT_VK_HOST_CALLS(LOAD)
#undef LOAD
#define OTHER(a, n) \
    if (!vk.n) vk.n = reinterpret_cast<decltype(vk.n)>(host_call("vk" #a));
    PNT_VK_ALIASES(OTHER)
#undef OTHER
}

// ---- memory that both sides see ----
//
// Of these ways the first that the driver has is taken: its own memory as a descriptor, which the Windows program maps as well; memory
// of Linux that the driver takes for its own (Mali gives none, and the GPU does not look into the processor's cache); memory of this
// process that it takes; or two copies, made alike whenever work goes to the GPU or has come from it.

#ifdef __ANDROID__
constexpr bool kOurs = false;
#else
constexpr bool kOurs = true;
#endif
enum class Way { Descriptor, Linux, Ours, Copies } g_way = Way::Copies;
VkExternalMemoryHandleTypeFlagBits g_kind{};
VkPhysicalDeviceMemoryProperties g_types{};
uint64_t g_align = 4096;

struct Memory {
    VkDevice device = nullptr;
    uint64_t size = 0;
    bool coherent = true;
    bool exported = false;  // Way::Descriptor
    bool given = false;     // Way::Linux
    int fd = -1;
    uint32_t id = 0;
    uint8_t* host = nullptr;    // mapped by the driver
    uint8_t* shared = nullptr;  // the same as `fd`
    std::vector<uint8_t> last;  // Way::Copies: what both were at the last time
};
std::mutex g_memory_lock;
std::map<VkDeviceMemory, Memory> g_memory;
std::map<uint32_t, std::pair<int, uint64_t>> g_maps;  // by their numbers
uint32_t g_next_map = 1;
int g_copies = 0;

int make_shared(uint64_t size) {
    const int fd = int(syscall(SYS_memfd_create, "pntvk-memory", MFD_CLOEXEC));
    if (fd >= 0 && ftruncate(fd, off_t(size))) {
        close(fd);
        return -1;
    }
    return fd;
}

constexpr size_t kPiece = 4096;
void to_gpu() {
    if (!__atomic_load_n(&g_copies, __ATOMIC_ACQUIRE)) return;
    std::lock_guard g(g_memory_lock);
    for (auto& [h, m] : g_memory) {
        if (m.last.empty()) continue;
        for (size_t at = 0; at < m.size; at += kPiece) {
            const size_t n = std::min<size_t>(kPiece, m.size - at);
            if (!memcmp(m.shared + at, m.last.data() + at, n)) continue;
            memcpy(m.last.data() + at, m.shared + at, n);
            memcpy(m.host + at, m.last.data() + at, n);
        }
        if (!m.coherent) {
            const VkMappedMemoryRange all{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, h, 0, VK_WHOLE_SIZE};
            vk.FlushMappedMemoryRanges(m.device, 1, &all);
        }
    }
}
void from_gpu() {
    if (!__atomic_load_n(&g_copies, __ATOMIC_ACQUIRE)) return;
    std::lock_guard g(g_memory_lock);
    for (auto& [h, m] : g_memory) {
        if (m.last.empty()) continue;
        if (!m.coherent) {
            const VkMappedMemoryRange all{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, h, 0, VK_WHOLE_SIZE};
            vk.InvalidateMappedMemoryRanges(m.device, 1, &all);
        }
        for (size_t at = 0; at < m.size; at += kPiece) {
            const size_t n = std::min<size_t>(kPiece, m.size - at);
            if (!memcmp(m.host + at, m.last.data() + at, n)) continue;
            memcpy(m.last.data() + at, m.host + at, n);
            memcpy(m.shared + at, m.last.data() + at, n);
        }
    }
}

VkResult allocate(VkDevice d, VkMemoryAllocateInfo info, VkDeviceMemory* out) {
    Memory m;
    m.device = d;
    const uint32_t flags = info.memoryTypeIndex < g_types.memoryTypeCount ? g_types.memoryTypes[info.memoryTypeIndex].propertyFlags : 0;
    m.coherent = flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    const auto* own = chained<VkMemoryDedicatedAllocateInfo>(info.pNext, VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO);
    const bool seen = (flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && !(flags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) && !(own && own->image);
    m.size = info.allocationSize;
    VkResult r = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (seen && g_way == Way::Descriptor) {
        VkExportMemoryAllocateInfo ex{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, info.pNext, uint32_t(g_kind)};
        VkMemoryAllocateInfo with = info;
        with.pNext = &ex;
        with.allocationSize = m.size = (info.allocationSize + 4095) & ~4095ull;
        r = vk.AllocateMemory(d, &with, nullptr, out);
        m.exported = r == VK_SUCCESS;
    } else if (seen && g_way == Way::Linux) {
        bool cached = !m.coherent;
        m.size = (info.allocationSize + 4095) & ~4095ull;
        m.fd = linux_memory(m.size, cached);
        VkMemoryFdPropertiesKHR fp{VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR, nullptr, 0};
        uint32_t type = info.memoryTypeIndex;
        if (m.fd >= 0 && cached == !m.coherent && vk.GetMemoryFdPropertiesKHR(d, g_kind, m.fd, &fp) == VK_SUCCESS && fp.memoryTypeBits) {
            // Mali takes it only as its cached kind. What is not cached is the same for the processor and the GPU all the same.
            if (!(fp.memoryTypeBits >> type & 1)) type = uint32_t(__builtin_ctz(fp.memoryTypeBits));
            VkImportMemoryFdInfoKHR im{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, info.pNext, g_kind, dup(m.fd)};
            VkMemoryAllocateInfo with = info;
            with.pNext = &im;
            with.allocationSize = m.size;
            with.memoryTypeIndex = type;
            r = vk.AllocateMemory(d, &with, nullptr, out);
            if (r != VK_SUCCESS) close(im.fd);  // otherwise it is the driver's
        }
        if (r != VK_SUCCESS && g_say)
            fprintf(stderr, "[vulkan] Linux' memory of %llu bytes is not taken as type %u: descriptor %d, cached %d, types %x\n", (unsigned long long)m.size,
                    info.memoryTypeIndex, m.fd, cached, fp.memoryTypeBits);
        if (r != VK_SUCCESS && m.fd >= 0) close(m.fd), m.fd = -1;
        m.given = r == VK_SUCCESS;
    } else if (seen && g_way == Way::Ours) {
        m.size = (info.allocationSize + g_align - 1) & ~(g_align - 1);
        m.fd = make_shared(m.size);
        void* p = m.fd < 0 ? MAP_FAILED : mmap(nullptr, m.size, PROT_READ | PROT_WRITE, MAP_SHARED, m.fd, 0);
        if (p != MAP_FAILED) {
            m.shared = static_cast<uint8_t*>(p);
            VkImportMemoryHostPointerInfoEXT im{VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, info.pNext,
                                                VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, p};
            VkMemoryAllocateInfo with = info;
            with.pNext = &im;
            with.allocationSize = m.size;
            r = vk.AllocateMemory(d, &with, nullptr, out);
        }
        if (r != VK_SUCCESS) {
            if (m.shared) munmap(m.shared, m.size);
            if (m.fd >= 0) close(m.fd);
            m.shared = nullptr, m.fd = -1;
        }
    }
    if (r != VK_SUCCESS) {
        m.size = info.allocationSize;
        r = vk.AllocateMemory(d, &info, nullptr, out);
    }
    if (r != VK_SUCCESS) return r;
    std::lock_guard g(g_memory_lock);
    g_memory[*out] = std::move(m);
    return r;
}

void drop(Memory& m) {
    if (m.id) g_maps.erase(m.id);
    if (!m.last.empty()) __atomic_fetch_sub(&g_copies, 1, __ATOMIC_ACQ_REL);
    if (m.shared) munmap(m.shared, m.size);
    if (m.fd >= 0) close(m.fd);
}

MapReply map(VkDevice d, VkDeviceMemory h) {
    std::lock_guard g(g_memory_lock);
    auto i = g_memory.find(h);
    if (i == g_memory.end()) return {};
    Memory& m = i->second;
    if (!m.id) {
        if (!m.host && !((m.shared || m.given) && m.coherent)) {  // to flush, or to copy
            void* p = nullptr;
            if (vk.MapMemory(d, h, 0, VK_WHOLE_SIZE, 0, &p) != VK_SUCCESS) return {};
            m.host = static_cast<uint8_t*>(p);
        }
        if (m.exported) {
            const VkMemoryGetFdInfoKHR what{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, nullptr, h, g_kind};
            if (vk.GetMemoryFdKHR(d, &what, &m.fd) != VK_SUCCESS) m.fd = -1;
        }
        if (m.fd < 0) {
            const uint64_t whole = (m.size + 4095) & ~4095ull;
            m.fd = make_shared(whole);
            void* p = m.fd < 0 ? MAP_FAILED : mmap(nullptr, whole, PROT_READ | PROT_WRITE, MAP_SHARED, m.fd, 0);
            if (p == MAP_FAILED) return {};
            m.shared = static_cast<uint8_t*>(p);
            m.last.assign(m.host, m.host + m.size);
            memcpy(m.shared, m.host, m.size);
            __atomic_fetch_add(&g_copies, 1, __ATOMIC_ACQ_REL);
        }
        m.id = g_next_map++;
        g_maps[m.id] = {m.fd, (m.size + 4095) & ~4095ull};
    }
    return {(m.size + 4095) & ~4095ull, m.id, !m.coherent || !m.last.empty()};
}

// Whether what one of us writes into memory that the driver gave as a descriptor is what the other reads there.
bool same_memory(VkDevice d) {
    VkExternalMemoryBufferCreateInfo eb{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, nullptr, uint32_t(g_kind)};
    VkBufferCreateInfo bc{};
    bc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bc.pNext = &eb;
    bc.size = 8192;
    bc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer b = 0;
    if (vk.CreateBuffer(d, &bc, nullptr, &b) != VK_SUCCESS) return false;
    VkMemoryRequirements need;
    vk.GetBufferMemoryRequirements(d, b, &need);
    vk.DestroyBuffer(d, b, nullptr);
    bool good = false;
    for (uint32_t t = 0; t < g_types.memoryTypeCount; ++t) {
        const uint32_t want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        if (!(need.memoryTypeBits >> t & 1) || (g_types.memoryTypes[t].propertyFlags & want) != want) continue;
        VkExportMemoryAllocateInfo ex{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, nullptr, uint32_t(g_kind)};
        const VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &ex, std::max<uint64_t>((need.size + 4095) & ~4095ull, 8192), t};
        VkDeviceMemory m = 0;
        if (vk.AllocateMemory(d, &ma, nullptr, &m) != VK_SUCCESS) return false;
        void *p = nullptr, *q = MAP_FAILED;
        int fd = -1;
        const VkMemoryGetFdInfoKHR what{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, nullptr, m, g_kind};
        good = false;
        if (vk.MapMemory(d, m, 0, VK_WHOLE_SIZE, 0, &p) == VK_SUCCESS && vk.GetMemoryFdKHR(d, &what, &fd) == VK_SUCCESS)
            q = mmap(nullptr, 8192, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (q != MAP_FAILED) {
            auto *a = static_cast<volatile uint32_t*>(p), *b2 = static_cast<volatile uint32_t*>(q);
            good = true;
            for (uint32_t i : {0u, 1023u, 1024u, 2047u}) {
                a[i] = 0x504E5400 + i;
                __sync_synchronize();
                good = good && b2[i] == 0x504E5400 + i;
                b2[i] = 0xA5A50000 + i;
                __sync_synchronize();
                good = good && a[i] == 0xA5A50000 + i;
            }
            munmap(q, 8192);
        }
        if (fd >= 0) close(fd);
        vk.FreeMemory(d, m, nullptr);
        break;
    }
    return good;
}

// ---- calls that need more than to be carried ----

std::vector<VkExtensionProperties> host_extensions(VkPhysicalDevice d) {
    uint32_t n = 0;
    vk.EnumerateDeviceExtensionProperties(d, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> all(n);
    if (n) vk.EnumerateDeviceExtensionProperties(d, nullptr, &n, all.data());
    all.resize(n);
    // For development: POCKETNT_VK_LACKS=VK_EXT_a,VK_EXT_b makes this driver one without these.
    if (const char* lacks = getenv("POCKETNT_VK_LACKS"))
        std::erase_if(all, [&](const auto& e) { return ("," + std::string(lacks) + ",").find("," + std::string(e.extensionName) + ",") != std::string::npos; });
    return all;
}
bool has(const std::vector<VkExtensionProperties>& all, const char* name) {
    return std::any_of(all.begin(), all.end(), [&](const auto& e) { return !strcmp(e.extensionName, name); });
}

// A driver that fails without a reason gets the shaders once more in other words (spirv.hpp). These stand between the calls and the driver.
spirv::Modules g_modules;
decltype(vk.CreateShaderModule) g_make_module;
decltype(vk.DestroyShaderModule) g_drop_module;
decltype(vk.CreateComputePipelines) g_make_compute;
decltype(vk.CreateGraphicsPipelines) g_make_graphics;

VkResult VKAPI_PTR make_module(VkDevice d, const VkShaderModuleCreateInfo* i, const VkAllocationCallbacks* a, VkShaderModule* m) {
    const VkResult r = g_make_module(d, i, a, m);
    if (r == VK_SUCCESS) g_modules.add(*m, i->pCode, i->codeSize / 4);
    return r;
}

void VKAPI_PTR drop_module(VkDevice d, VkShaderModule m, const VkAllocationCallbacks* a) {
    g_modules.drop(m);
    g_drop_module(d, m, a);
}

template <class Info, class Make>
VkResult pipelines(VkDevice d, VkPipelineCache cache, uint32_t n, const Info* p, VkPipeline* out, Make make) {
    VkResult all = make(d, cache, n, p, nullptr, out);
    if (all != VK_ERROR_UNKNOWN) return all;
    all = VK_SUCCESS;
    for (uint32_t i = 0; i < n; ++i) {
        if (out[i]) continue;
        // Parts that are compiled already are put together without another look at them all.
        if (Info other = p[i]; other.flags & VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT) {
            other.flags &= ~VkPipelineCreateFlags(VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT);
            const VkResult r = make(d, cache, 1, &other, nullptr, out + i);
            if (g_say) fprintf(stderr, "[vulkan] a pipeline put together as it is: %d\n", int(r));
            if (r >= 0) continue;
        }
        const VkPipelineShaderStageCreateInfo* stages;
        uint32_t count = 1;
        if constexpr (requires { p->pStages; }) stages = p[i].pStages, count = p[i].stageCount;
        else stages = &p[i].stage;
        const VkResult r = g_modules.again(VK_ERROR_UNKNOWN, stages, count, [&](const spirv::Code& code) {
            VkShaderModuleCreateInfo mi{};
            mi.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
            mi.codeSize = code.size() * 4;
            mi.pCode = code.data();
            VkShaderModule m{};
            return g_make_module(d, &mi, nullptr, &m) == VK_SUCCESS ? m : VkShaderModule{};
        }, [&](VkShaderModule m) { g_drop_module(d, m, nullptr); }, [&](const VkPipelineShaderStageCreateInfo* s) {
            Info other = p[i];
            if constexpr (requires { p->pStages; }) other.pStages = s;
            else other.stage = *s;
            return make(d, cache, 1, &other, nullptr, out + i);
        });
        if (g_say) {
            fprintf(stderr, "[vulkan] a pipeline in other words: %d; flags %x,", int(r), unsigned(p[i].flags));
            for (auto* x = static_cast<const VkBaseInStructure*>(p[i].pNext); x; x = x->pNext) fprintf(stderr, " %d", int(x->sType));
            for (uint32_t k = 0; k < count; ++k) {
                fprintf(stderr, "; stage %x, module %llx,", unsigned(stages[k].stage), static_cast<unsigned long long>(stages[k].module));
                for (auto* x = static_cast<const VkBaseInStructure*>(stages[k].pNext); x; x = x->pNext) fprintf(stderr, " %d", int(x->sType));
            }
            fprintf(stderr, "\n");
        }
        if (r < 0) all = r;
    }
    return all;
}

VkResult VKAPI_PTR make_compute(VkDevice d, VkPipelineCache cache, uint32_t n, const VkComputePipelineCreateInfo* p, const VkAllocationCallbacks*,
                                VkPipeline* out) {
    return pipelines(d, cache, n, p, out, g_make_compute);
}

VkResult VKAPI_PTR make_graphics(VkDevice d, VkPipelineCache cache, uint32_t n, const VkGraphicsPipelineCreateInfo* p, const VkAllocationCallbacks*,
                                 VkPipeline* out) {
    return pipelines(d, cache, n, p, out, g_make_graphics);
}

std::mutex g_devices_lock;
std::map<VkDevice, VkQueue> g_first;  // a queue of each device

VkResult make_device(VkPhysicalDevice pd, const VkDeviceCreateInfo& asked, VkDevice* out) {
    const auto there = host_extensions(pd);
    std::vector<const char*> names;
    auto add = [&](const char* n) {
        if (has(there, n) && std::none_of(names.begin(), names.end(), [&](const char* x) { return !strcmp(x, n); })) names.push_back(n);
    };
    for (uint32_t i = 0; i < asked.enabledExtensionCount; ++i) {
        const std::string_view n = asked.ppEnabledExtensionNames[i];
        if (n == "VK_KHR_swapchain" || n == "VK_KHR_swapchain_mutable_format") continue;  // ours
        if (std::none_of(std::begin(kDeviceExtensions), std::end(kDeviceExtensions), [&](const char* e) { return n == e; }) ||
            !has(there, asked.ppEnabledExtensionNames[i]))
            return VK_ERROR_EXTENSION_NOT_PRESENT;
        add(asked.ppEnabledExtensionNames[i]);
    }
    vk.GetPhysicalDeviceMemoryProperties(pd, &g_types);
    bool fds = has(there, "VK_KHR_external_memory_fd"), buffers = has(there, "VK_EXT_external_memory_dma_buf"),
               ours = kOurs && has(there, "VK_EXT_external_memory_host");
    if (fds) add("VK_KHR_external_memory"), add("VK_KHR_external_memory_fd");
    if (fds && buffers) add("VK_EXT_external_memory_dma_buf");
    if (ours) add("VK_KHR_external_memory"), add("VK_EXT_external_memory_host");
    VkDeviceCreateInfo ci = asked;
    ci.enabledExtensionCount = uint32_t(names.size());
    ci.ppEnabledExtensionNames = names.data();
    ci.enabledLayerCount = 0;
    if (VkResult r = vk.CreateDevice(pd, &ci, nullptr, out); r != VK_SUCCESS) {
        fprintf(stderr, "[vulkan] no device: %d\n", int(r));
        return r;
    }
    load_device(*out);
    VkPhysicalDeviceProperties of{};
    vk.GetPhysicalDeviceProperties(pd, &of);
    if (of.vendorID == spirv::kPowerVR && vk.CreateShaderModule != make_module) {
        g_make_module = std::exchange(vk.CreateShaderModule, make_module);
        g_drop_module = std::exchange(vk.DestroyShaderModule, drop_module);
        g_make_compute = std::exchange(vk.CreateComputePipelines, make_compute);
        g_make_graphics = std::exchange(vk.CreateGraphicsPipelines, make_graphics);
    }
    VkQueue q = nullptr;
    const auto& first = asked.pQueueCreateInfos[0];
    if (first.flags) {
        const VkDeviceQueueInfo2 qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2, nullptr, first.flags, first.queueFamilyIndex, 0};
        vk.GetDeviceQueue2(*out, &qi, &q);
    } else {
        vk.GetDeviceQueue(*out, first.queueFamilyIndex, 0, &q);
    }
    {
        std::lock_guard g(g_devices_lock);
        g_first[*out] = q;
    }
    static bool found = false;
    if (found) return VK_SUCCESS;
    found = true;
    if (fds && vk.GetMemoryFdKHR) {
        for (auto kind : {VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT}) {
            if (kind == VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT && !buffers) continue;
            g_kind = kind;
            if (!same_memory(*out)) continue;
            g_way = Way::Descriptor;
            break;
        }
    }
#ifdef __ANDROID__
    if (g_way == Way::Copies && fds && buffers && vk.GetMemoryFdPropertiesKHR) {
        bool cached = false;
        const int fd = linux_memory(4096, cached);
        if (fd >= 0 && !cached) {
            g_way = Way::Linux;
            g_kind = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
        }
        if (fd >= 0) close(fd);
    }
#endif
    if (g_way == Way::Copies && ours) {
        VkPhysicalDeviceExternalMemoryHostPropertiesEXT hp{};
        hp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT;
        VkPhysicalDeviceProperties2 p{};
        p.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        p.pNext = &hp;
        vk.GetPhysicalDeviceProperties2(pd, &p);
        g_align = std::max<uint64_t>(4096, hp.minImportedHostPointerAlignment);
        g_kind = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT;
        g_way = Way::Ours;
    }
    if (g_say)
        fprintf(stderr, "[vulkan] memory for both sides: %s\n",
                g_way == Way::Copies ? "two copies" : g_way == Way::Linux ? "Linux'" : g_way == Way::Ours ? "ours"
                                     : g_kind == VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT ? "the driver's" : "a dma-buf");
    return VK_SUCCESS;
}

template <class T>
T& said(T& r) {
    return r;
}
VkResult& said(VkResult& r) {
    if (r < 0 && g_say) fprintf(stderr, "[vulkan] %s: %d\n", kNames[size_t(t_call)], int(r));
    return r;
}

bool carried(Call call, Get& c, Put<false>& out, VkCommandBuffer cmd) {
    switch (call) {
#include "gen/host.inc"
    default:
        fprintf(stderr, "[vulkan] %s is not known\n", size_t(call) < std::size(kNames) ? kNames[size_t(call)] : "a call");
        return false;
    }
    return !c.failed;
}

bool commands(VkCommandBuffer cmd, const uint8_t* p, size_t n, VkResult& r) {
    thread_local Get c;
    thread_local Bytes none;
    Put<false> nothing(none);
    const uint8_t* end = p + n;
    while (p + 16 <= end) {
        uint64_t call, size;
        memcpy(&call, p, 8);
        memcpy(&size, p + 8, 8);
        p += 16;
        if (size > uint64_t(end - p) || call >= uint64_t(Call::Count)) return false;
        t_call = Call(call);
        c.clear();
        c.start(p, size_t(size));
        p += size;
        if (t_call == Call::BeginCommandBuffer) {
            const VkCommandBufferBeginInfo* info = nullptr;
            c.list(info, 1);
            if (c.failed || !info) return false;
            r = vk.BeginCommandBuffer(cmd, info);
            if (r != VK_SUCCESS) return true;
        } else if (!carried(t_call, c, nothing, cmd)) {
            fprintf(stderr, "[vulkan] %s was not understood\n", kNames[call]);
        }
    }
    t_call = Call::EndCommandBuffer;
    r = vk.EndCommandBuffer(cmd);
    return true;
}

bool own(Call call, Get& c, Put<false>& out, bool& done) {
    done = true;
    VkDevice d = nullptr;
    VkResult r = VK_SUCCESS;
    switch (call) {
    case Call::EnumeratePhysicalDevices: {
        VkPhysicalDevice all[16];
        uint32_t n = 16;
        vk.EnumeratePhysicalDevices(static_cast<VkInstance>(host_instance()), &n, all);
        out.number(n);
        for (uint32_t i = 0; i < n; ++i) out.handle(all[i]);
        return true;
    }
    case Call::EnumerateDeviceExtensionProperties: {
        VkPhysicalDevice pd = nullptr;
        c.handle(pd);
        std::vector<VkExtensionProperties> all;
        for (auto& e : host_extensions(pd))
            if (std::any_of(std::begin(kDeviceExtensions), std::end(kDeviceExtensions), [&](const char* n) { return !strcmp(n, e.extensionName); }))
                all.push_back(e);
        for (const char* n : {"VK_KHR_swapchain", "VK_KHR_swapchain_mutable_format"}) {
            if (has(all, n)) continue;
            VkExtensionProperties e{};
            strcpy(e.extensionName, n);
            e.specVersion = !strcmp(n, "VK_KHR_swapchain") ? 70 : 1;
            all.push_back(e);
        }
        out.number(all.size());
        for (auto& e : all) out.raw(e);
        return true;
    }
    case Call::GetPhysicalDeviceProperties2: {
        VkPhysicalDevice pd = nullptr;
        VkPhysicalDeviceProperties2* p = nullptr;
        c.handle(pd);
        c.room(p, 1);
        if (c.failed || !p) return false;
        vk.GetPhysicalDeviceProperties2(pd, p);
        out.list(p, 1);
        return true;
    }
    case Call::CreateDevice: {
        VkPhysicalDevice pd = nullptr;
        const VkDeviceCreateInfo* info = nullptr;
        c.handle(pd);
        c.list(info, 1);
        if (c.failed || !info) return false;
        r = make_device(pd, *info, &d);
        out.raw(r);
        out.handle(d);
        bool there[size_t(Call::Count)] = {};
#define THERE(n, level) there[size_t(Call::n)] = vk.n != nullptr;
        PNT_VK_HOST_CALLS(THERE)
#undef THERE
        out.bytes(there, sizeof there);
        return true;
    }
    case Call::DestroyDevice: {
        c.handle(d);
        if (c.failed || !d) return false;
        vk.DeviceWaitIdle(d);
        {
            std::lock_guard g(g_memory_lock);
            for (auto i = g_memory.begin(); i != g_memory.end();) {
                if (i->second.device == d) drop(i->second), i = g_memory.erase(i);
                else ++i;
            }
        }
        {
            std::lock_guard g(g_devices_lock);
            g_first.erase(d);
        }
        vk.DestroyDevice(d, nullptr);
        return true;
    }
    case Call::GetDeviceQueue2: {
        const VkDeviceQueueInfo2* info = nullptr;
        c.handle(d);
        c.list(info, 1);
        if (c.failed || !info) return false;
        VkQueue q = nullptr;
        if (info->flags || info->pNext) vk.GetDeviceQueue2(d, info, &q);
        else vk.GetDeviceQueue(d, info->queueFamilyIndex, info->queueIndex, &q);
        out.handle(q);
        return true;
    }
    case Call::CreateBuffer: {
        const VkBufferCreateInfo* info = nullptr;
        VkBuffer b = 0;
        c.handle(d);
        c.list(info, 1);
        if (c.failed || !info) return false;
        VkBufferCreateInfo ci = *info;
        const VkExternalMemoryBufferCreateInfo ex{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, ci.pNext, uint32_t(g_kind)};
        if (g_way != Way::Copies && !(ci.flags & VK_BUFFER_CREATE_SPARSE_BINDING_BIT)) ci.pNext = &ex;
        r = vk.CreateBuffer(d, &ci, nullptr, &b);
        out.raw(r);
        const VkBuffer* made = &b;
        out.list(made, 1);
        return true;
    }
    case Call::AllocateMemory: {
        const VkMemoryAllocateInfo* info = nullptr;
        VkDeviceMemory m = 0;
        c.handle(d);
        c.list(info, 1);
        if (c.failed || !info) return false;
        r = allocate(d, *info, &m);
        out.raw(r);
        out.number(m);
        return true;
    }
    case Call::FreeMemory: {
        VkDeviceMemory m = 0;
        c.handle(d);
        c.raw(m);
        if (c.failed) return false;
        vk.FreeMemory(d, m, nullptr);
        std::lock_guard g(g_memory_lock);
        if (auto i = g_memory.find(m); i != g_memory.end()) {
            drop(i->second);
            g_memory.erase(i);
        }
        return true;
    }
    case Call::MapMemory: {
        VkDeviceMemory m = 0;
        c.handle(d);
        c.raw(m);
        if (c.failed) return false;
        MapReply reply = map(d, m);
        out.raw(reply);
        return true;
    }
    case Call::FlushMappedMemoryRanges:
    case Call::InvalidateMappedMemoryRanges: {
        uint32_t n = 0;
        const VkMappedMemoryRange* all = nullptr;
        c.handle(d);
        c.raw(n);
        c.list(all, n);
        if (c.failed || !all) return false;
        const bool in = call == Call::InvalidateMappedMemoryRanges;
        in ? from_gpu() : to_gpu();
        for (uint32_t i = 0; i < n; ++i) {
            {
                std::lock_guard g(g_memory_lock);
                auto m = g_memory.find(all[i].memory);
                if (m == g_memory.end() || m->second.coherent || !m->second.host || !m->second.last.empty()) continue;
            }
            in ? vk.InvalidateMappedMemoryRanges(d, 1, &all[i]) : vk.FlushMappedMemoryRanges(d, 1, &all[i]);
        }
        return true;
    }
    case Call::AllocateCommandBuffers: {
        const VkCommandBufferAllocateInfo* info = nullptr;
        c.handle(d);
        c.list(info, 1);
        if (c.failed || !info) return false;
        std::vector<VkCommandBuffer> all(info->commandBufferCount);
        r = vk.AllocateCommandBuffers(d, info, all.data());
        out.raw(r);
        for (auto& b : all) out.handle(b);
        return true;
    }
    case Call::FreeCommandBuffers: {
        VkCommandPool pool = 0;
        uint32_t n = 0;
        const VkCommandBuffer* all = nullptr;
        c.handle(d);
        c.raw(pool);
        c.raw(n);
        c.list(all, n);
        if (c.failed) return false;
        vk.FreeCommandBuffers(d, pool, n, all);
        return true;
    }
    case Call::DestroyCommandPool: {
        VkCommandPool pool = 0;
        c.handle(d);
        c.raw(pool);
        if (c.failed) return false;
        vk.DestroyCommandPool(d, pool, nullptr);
        return true;
    }
    case Call::EndCommandBuffer: {
        VkCommandBuffer b = nullptr;
        const uint8_t* p = nullptr;
        c.handle(b);
        const uint64_t n = c.number();
        p = c.take(n);
        if (c.failed || !commands(b, p, size_t(n), r)) return false;
        out.raw(r);
        return true;
    }
    case Call::WaitForFences: {
        uint32_t n = 0;
        const VkFence* all = nullptr;
        VkBool32 every = 0;
        uint64_t time = 0;
        c.handle(d);
        c.raw(n);
        c.list(all, n);
        c.raw(every);
        c.raw(time);
        if (c.failed) return false;
        r = vk.WaitForFences(d, n, all, every, time);
        if (r == VK_SUCCESS) from_gpu();
        out.raw(r);
        return true;
    }
    case Call::WaitSemaphores: {
        const VkSemaphoreWaitInfo* info = nullptr;
        uint64_t time = 0;
        c.handle(d);
        c.list(info, 1);
        c.raw(time);
        if (c.failed || !vk.WaitSemaphores) return false;
        r = vk.WaitSemaphores(d, info, time);
        if (r == VK_SUCCESS) from_gpu();
        out.raw(r);
        return true;
    }
    case Call::AcquireNextImageKHR: {  // see guest.cpp
        VkSemaphore s = 0;
        VkFence f = 0;
        c.handle(d);
        c.raw(s);
        c.raw(f);
        if (c.failed) return false;
        VkQueue q;
        {
            std::lock_guard g(g_devices_lock);
            q = g_first[d];
        }
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.signalSemaphoreCount = s != 0;
        si.pSignalSemaphores = &s;
        std::lock_guard turn(g_queue);
        r = vk.QueueSubmit(q, 1, &si, f);
        out.raw(r);
        return true;
    }
    default:
        done = false;
        return true;
    }
}

bool run(Call call, Get& c, Put<false>& out) {
    t_call = call;
    if (call == Call::QueueSubmit || call == Call::QueueSubmit2) to_gpu();
    bool done = false;
    if (!own(call, c, out, done)) return false;
    if (!done && !carried(call, c, out, nullptr)) return false;
    if (call == Call::QueueWaitIdle || call == Call::DeviceWaitIdle || call == Call::GetFenceStatus || call == Call::GetSemaphoreCounterValue) from_gpu();
    return true;
}

// ---- the channels ----

void sleep_on(volatile uint32_t* word, uint32_t seen) { syscall(SYS_futex, word, FUTEX_WAIT, seen, nullptr, nullptr, 0); }
void wake(volatile uint32_t* word) { syscall(SYS_futex, word, FUTEX_WAKE, INT32_MAX, nullptr, nullptr, 0); }

void serve(Channel& ch) {
    Bytes asked, answer;
    Get c;
    size_t given = 0;
    uint32_t seen = 0;
    for (;;) {
        uint32_t now;
        for (int i = 0; (now = __atomic_load_n(&ch.asked, __ATOMIC_ACQUIRE)) == seen; ++i) {
            if (i < 3000 && seen) {
#if defined(__aarch64__)
                asm volatile("yield");
#endif
                continue;
            }
            __atomic_store_n(&ch.host_sleeps, 1u, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&ch.asked, __ATOMIC_SEQ_CST) == seen) sleep_on(&ch.asked, seen);
            __atomic_store_n(&ch.host_sleeps, 0u, __ATOMIC_RELEASE);
        }
        seen = now;
        const uint32_t size = ch.size;
        bool answers = size == kNext;
        if (!answers) {
            if (size > sizeof ch.data) return;
            memcpy(asked.add(size), ch.data, size);
            if (!ch.more) {
                answer.clear();
                given = 0;
                Put<false> out(answer);
                out.number(1);
                c.clear();
                c.start(asked.data(), asked.size());
                const uint64_t call = c.number();
                if (call >= uint64_t(Call::Count) || !run(Call(call), c, out)) {
                    if (call < uint64_t(Call::Count)) fprintf(stderr, "[vulkan] %s was not understood\n", kNames[call]);
                    answer.clear();
                    out.number(0);
                }
                t_call = Call::None;
                asked.clear();
                answers = true;
            } else {
                ch.size = 0;
            }
        }
        if (answers) {
            const size_t n = std::min(answer.size() - given, sizeof ch.data);
            memcpy(ch.data, answer.data() + given, n);
            given += n;
            ch.size = uint32_t(n);
            ch.more = given < answer.size();
        }
        __atomic_store_n(&ch.answered, seen, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&ch.guest_sleeps, __ATOMIC_SEQ_CST)) wake(&ch.answered);
    }
}

void give_descriptor(const MapRequest& r) {
    uint32_t id = 0;
    int fd = -1;
    {
        std::lock_guard g(g_memory_lock);
        if (auto i = g_maps.find(r.id); i != g_maps.end() && i->second.second == r.size) id = r.id, fd = dup(i->second.first);
    }
    iovec io{&id, sizeof id};
    alignas(cmsghdr) char room[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    if (fd >= 0) {
        m.msg_control = room;
        m.msg_controllen = sizeof room;
        cmsghdr* h = CMSG_FIRSTHDR(&m);
        h->cmsg_level = SOL_SOCKET;
        h->cmsg_type = SCM_RIGHTS;
        h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &fd, sizeof fd);
    } else {
        id = 0;
    }
    sendmsg(kSocketFd, &m, MSG_NOSIGNAL);
    if (fd >= 0) close(fd);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "--probe")) {
        if (!host_start()) return puts("no"), 1;
        host_describe();
        return puts("ok"), 0;
    }
    if (const char* v = getenv("POCKETNT_VK_DIAG")) g_say = *v == '1';
    void* p = mmap(nullptr, kSharedBytes, PROT_READ | PROT_WRITE, MAP_SHARED, kMemoryFd, 0);
    if (p == MAP_FAILED) return 1;
    auto* header = static_cast<Header*>(p);
    auto* channels = reinterpret_cast<Channel*>(static_cast<uint8_t*>(p) + kHeaderBytes);
    header->version = kProtocolVersion;
    const bool good = host_start();
    struct sigaction s {};
    s.sa_sigaction = ends;
    s.sa_flags = SA_SIGINFO | SA_RESETHAND;
    for (int n : {SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE}) sigaction(n, &s, nullptr);
    if (good) load_instance();
    else header->lost = 1;
    std::vector<std::thread> all;
    if (good)
        for (uint32_t i = 0; i < kChannels; ++i) all.emplace_back(serve, std::ref(channels[i]));
    __atomic_store_n(&header->ready, 1u, __ATOMIC_RELEASE);
    wake(&header->ready);
    if (!good) return 1;
    for (;;) {
        MapRequest r;
        const ssize_t n = recv(kSocketFd, &r, sizeof r, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n != sizeof r) break;  // the program has ended
        give_descriptor(r);
    }
    _exit(0);
}
