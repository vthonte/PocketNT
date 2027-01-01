// pntvk.dll: the Vulkan driver that Windows' programs find. It carries their calls to the program with the host's Vulkan (host.cpp).
//
// Most calls are only carried, by code that generate.py has written from Vulkan's own description (gen/guest.inc). Here are those that
// are not: what calls are dispatched by, memory that both sides see, command buffers, which are kept here until they are complete,
// and windows.
//
// Test: tests/guest/src/vk_*.cpp.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../common/protocol.hpp"
#include "coder.hpp"
#include "gen/calls.hpp"
#include "protocol.hpp"

using pntvk::Call;

namespace {

constexpr uint32_t kVersion = 3u << 12 | 1u << 22;  // Vulkan 1.3
constexpr uint32_t kFrames = 8;  // the most images of a window

// ---- the way to the kernel, and the channels ----

struct KmtEscape {  // D3DKMT_ESCAPE
    UINT adapter, device, type, flags;
    void* data;
    UINT size, context;
};

LONG escape(pntvk::Escape& e) {
    static const auto call = reinterpret_cast<LONG(WINAPI*)(const KmtEscape*)>(
        reinterpret_cast<void*>(GetProcAddress(LoadLibraryW(L"gdi32.dll"), "D3DKMTEscape")));
    if (!call) return LONG(0xC0000002);
    KmtEscape k{gpu::kGpuAdapter, 0, 0, 0, &e, sizeof e, 0};
    return call(&k);
}

struct Lane {
    SRWLOCK lock = SRWLOCK_INIT;
    Bytes out, in;
};

pntvk::Header* g_header = nullptr;
pntvk::Channel* g_channels = nullptr;
Lane g_lanes[pntvk::kChannels];

bool lost() { return !g_header || __atomic_load_n(&g_header->lost, __ATOMIC_ACQUIRE); }

bool connect() {
    static std::once_flag once;
    std::call_once(once, [] {
        pntvk::Escape e;
        e.op = pntvk::Escape::Connect;
        if (escape(e) < 0 || !e.p) return;
        auto* base = reinterpret_cast<uint8_t*>(uintptr_t(e.p));
        g_channels = reinterpret_cast<pntvk::Channel*>(base + pntvk::kHeaderBytes);
        g_header = reinterpret_cast<pntvk::Header*>(base);
    });
    return !lost();
}

template <class T>
T lost() {
    if constexpr (std::is_same_v<T, VkResult>) return VK_ERROR_DEVICE_LOST;
    else return T{};
}

// Hands over what is in the channel, and waits for the answer.
bool exchange(uint32_t lane, uint32_t size, uint32_t more) {
    auto& ch = g_channels[lane];
    ch.size = size;
    ch.more = more;
    const uint32_t turn = ch.asked + 1;
    __atomic_store_n(&ch.asked, turn, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&ch.host_sleeps, __ATOMIC_SEQ_CST)) {
        pntvk::Escape e;
        e.op = pntvk::Escape::Wake;
        e.a = lane;
        escape(e);
    }
    for (int i = 0; i < 4000; ++i) {
        if (__atomic_load_n(&ch.answered, __ATOMIC_ACQUIRE) == turn) return true;
        YieldProcessor();
    }
    while (__atomic_load_n(&ch.answered, __ATOMIC_ACQUIRE) != turn) {
        if (lost()) return false;
        __atomic_store_n(&ch.guest_sleeps, 1u, __ATOMIC_SEQ_CST);
        const uint32_t seen = __atomic_load_n(&ch.answered, __ATOMIC_SEQ_CST);
        if (seen != turn) {
            pntvk::Escape e;
            e.op = pntvk::Escape::Wait;
            e.a = lane;
            e.b = seen;
            e.p = 1000;
            escape(e);
        }
        __atomic_store_n(&ch.guest_sleeps, 0u, __ATOMIC_RELEASE);
    }
    return true;
}

// One call to the host: what is put, and then what comes back.
class Request : public Put<true> {
public:
    Back back;

    explicit Request(Call call) : Request(call, take()) {}
    ~Request() { ReleaseSRWLockExclusive(&g_lanes[lane_].lock); }

    bool go() {
        if (!connect()) return false;
        auto& ch = g_channels[lane_];
        const uint8_t* p = to.data();
        size_t left = to.size();
        do {
            const uint32_t n = uint32_t(std::min(left, sizeof ch.data));
            std::memcpy(ch.data, p, n);
            p += n, left -= n;
            if (!exchange(lane_, n, left != 0)) return false;
        } while (left);
        if (!ch.more) {
            back.start(ch.data, ch.size);
            return !back.failed && ok();
        }
        Bytes& in = g_lanes[lane_].in;
        in.clear();
        for (;;) {
            std::memcpy(in.add(ch.size), ch.data, ch.size);
            if (!ch.more) break;
            if (!exchange(lane_, pntvk::kNext, 0)) return false;
        }
        back.start(in.data(), in.size());
        return ok();
    }

private:
    uint32_t lane_;

    Request(Call call, uint32_t lane) : Put<true>(g_lanes[lane].out), lane_(lane) {
        to.clear();
        number(uint64_t(call));
    }
    bool ok() { return back.number() == 1; }  // the host could do it
    static uint32_t take() {
        static std::atomic<uint32_t> next{0};
        static thread_local uint32_t mine = next++ % pntvk::kChannels;
        for (uint32_t i = 0; i < pntvk::kChannels; ++i) {
            const uint32_t at = (mine + i) % pntvk::kChannels;
            if (TryAcquireSRWLockExclusive(&g_lanes[at].lock)) return at;
        }
        AcquireSRWLockExclusive(&g_lanes[mine].lock);
        return mine;
    }
};

// ---- what calls are dispatched by ----

// The loader puts something of its own into the first word. The second is the host's handle: see Put::handle.
struct Object {
    uint64_t magic = 0x01CDC0DE;
    uint64_t host = 0;
    VkDevice device = nullptr;
    VkPhysicalDevice physical = nullptr;  // of a device
    uint32_t family = 0;     // of a queue
    bool secondary = false;  // of a command buffer
    uint64_t pool = 0;
    Bytes commands;
};
template <class T>
Object* object(T h) { return reinterpret_cast<Object*>(h); }

SRWLOCK g_lock = SRWLOCK_INIT;
struct Guard {
    Guard() { AcquireSRWLockExclusive(&g_lock); }
    ~Guard() { ReleaseSRWLockExclusive(&g_lock); }
};

std::unordered_map<uint64_t, Object*> g_known;               // physical devices and queues, which are always the same
std::unordered_map<uint64_t, std::vector<Object*>> g_pools;  // the command buffers of each pool
bool g_host_has[size_t(Call::Count)];                        // what the host's device can be asked

template <class T>
T known(uint64_t host, VkDevice device = nullptr, uint32_t family = 0) {
    if (!host) return nullptr;
    Guard g;
    Object*& o = g_known[host];
    if (!o) {
        o = new Object;
        o->host = host;
    }
    o->device = device;
    o->family = family;
    return reinterpret_cast<T>(o);
}

// A command goes to the end of its buffer: its number and how long it is, and then as in any other call.
class Record : public Put<true> {
public:
    Record(VkCommandBuffer b, Call call) : Put<true>(object(b)->commands), at_(to.size()) {
        number(uint64_t(call));
        number(0);
    }
    ~Record() {
        const uint64_t n = to.size() - at_ - 16;
        std::memcpy(to.data() + at_ + 8, &n, 8);
    }

private:
    size_t at_;
};

#include "gen/guest.inc"

template <class T, class F>
VkResult give(uint32_t* count, T* out, uint32_t have, F&& fill) {
    if (!count) return VK_ERROR_INITIALIZATION_FAILED;
    if (!out) {
        *count = have;
        return VK_SUCCESS;
    }
    const uint32_t n = std::min(*count, have);
    for (uint32_t i = 0; i < n; ++i) fill(out[i], i);
    *count = n;
    return n < have ? VK_INCOMPLETE : VK_SUCCESS;
}

// ---- instances and devices ----

VkResult VKAPI_CALL pnt_vkEnumerateInstanceVersion(uint32_t* version) {
    *version = kVersion;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkEnumerateInstanceExtensionProperties(const char* layer, uint32_t* count, VkExtensionProperties* out) {
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;
    return give(count, out, connect() ? uint32_t(std::size(kInstanceExtensions)) : 0, [](VkExtensionProperties& p, uint32_t i) {
        p = {};
        strcpy(p.extensionName, kInstanceExtensions[i]);
        p.specVersion = !strcmp(kInstanceExtensions[i], "VK_KHR_surface") ? 25 : !strcmp(kInstanceExtensions[i], "VK_KHR_win32_surface") ? 6 : 1;
    });
}
VkResult VKAPI_CALL pnt_vkEnumerateInstanceLayerProperties(uint32_t* count, VkLayerProperties*) {
    *count = 0;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkEnumerateDeviceLayerProperties(VkPhysicalDevice, uint32_t* count, VkLayerProperties*) {
    *count = 0;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkCreateInstance(const VkInstanceCreateInfo* info, const VkAllocationCallbacks*, VkInstance* out) {
    if (!connect()) return VK_ERROR_INCOMPATIBLE_DRIVER;
    for (uint32_t i = 0; info && i < info->enabledExtensionCount; ++i) {
        const char* want = info->ppEnabledExtensionNames[i];
        // Those the loader has done itself can come through.
        if (std::none_of(std::begin(kInstanceExtensions), std::end(kInstanceExtensions), [&](const char* e) { return !strcmp(e, want); }) &&
            strcmp(want, "VK_EXT_debug_report") && strcmp(want, "VK_KHR_portability_enumeration"))
            return VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    *out = reinterpret_cast<VkInstance>(new Object);
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroyInstance(VkInstance i, const VkAllocationCallbacks*) { delete object(i); }

VkResult VKAPI_CALL pnt_vkEnumeratePhysicalDevices(VkInstance, uint32_t* count, VkPhysicalDevice* out) {
    Request c(Call::EnumeratePhysicalDevices);
    if (!c.go()) return VK_ERROR_INITIALIZATION_FAILED;
    std::vector<uint64_t> all(size_t(c.back.number()));
    for (auto& h : all) h = c.back.number();
    return give(count, out, uint32_t(all.size()), [&](VkPhysicalDevice& p, uint32_t i) { p = known<VkPhysicalDevice>(all[i]); });
}
VkResult VKAPI_CALL pnt_vkEnumeratePhysicalDeviceGroups(VkInstance instance, uint32_t* count, VkPhysicalDeviceGroupProperties* out) {
    uint32_t n = 16;
    VkPhysicalDevice all[16];
    if (VkResult r = pnt_vkEnumeratePhysicalDevices(instance, &n, all); r < 0) return r;
    return give(count, out, n, [&](VkPhysicalDeviceGroupProperties& p, uint32_t i) {
        p.physicalDeviceCount = 1;
        p.physicalDevices[0] = all[i];
        p.subsetAllocation = 0;
    });
}
VkResult VKAPI_CALL pnt_vkEnumerateDeviceExtensionProperties(VkPhysicalDevice d, const char* layer, uint32_t* count, VkExtensionProperties* out) {
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;
    Request c(Call::EnumerateDeviceExtensionProperties);
    c.handle(d);
    if (!c.go()) return VK_ERROR_DEVICE_LOST;
    std::vector<VkExtensionProperties> all(size_t(c.back.number()));
    for (auto& e : all) c.back.raw(e);
    return give(count, out, uint32_t(all.size()), [&](VkExtensionProperties& p, uint32_t i) { p = all[i]; });
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceProperties2(VkPhysicalDevice d, VkPhysicalDeviceProperties2* p) {
    Request c(Call::GetPhysicalDeviceProperties2);
    c.handle(d);
    c.room(p, 1);
    if (!c.go()) return;
    c.back.list(p, 1);
    p->properties.apiVersion = std::min(p->properties.apiVersion, kVersion | 0xFFF);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceProperties(VkPhysicalDevice d, VkPhysicalDeviceProperties* p) {
    VkPhysicalDeviceProperties2 all{};
    all.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    pnt_vkGetPhysicalDeviceProperties2(d, &all);
    *p = all.properties;
}

VkResult VKAPI_CALL pnt_vkCreateDevice(VkPhysicalDevice d, const VkDeviceCreateInfo* info, const VkAllocationCallbacks*, VkDevice* out) {
    Request c(Call::CreateDevice);
    c.handle(d);
    c.list(info, 1);
    if (!c.go()) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r{};
    c.back.raw(r);
    if (r != VK_SUCCESS) return r;
    auto* o = new Object;
    o->host = c.back.number();
    o->physical = d;
    c.back.bytes(g_host_has, sizeof g_host_has);
    *out = reinterpret_cast<VkDevice>(o);
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroyDevice(VkDevice d, const VkAllocationCallbacks*) {
    if (!d) return;
    {
        Request c(Call::DestroyDevice);
        c.handle(d);
        c.go();
    }
    Guard g;
    for (auto i = g_known.begin(); i != g_known.end();) {
        if (i->second->device == d) {
            delete i->second;
            i = g_known.erase(i);
        } else {
            ++i;
        }
    }
    delete object(d);
}
void VKAPI_CALL pnt_vkGetDeviceQueue2(VkDevice d, const VkDeviceQueueInfo2* info, VkQueue* out) {
    Request c(Call::GetDeviceQueue2);
    c.handle(d);
    c.list(info, 1);
    *out = c.go() ? known<VkQueue>(c.back.number(), d, info->queueFamilyIndex) : nullptr;
}
void VKAPI_CALL pnt_vkGetDeviceQueue(VkDevice d, uint32_t family, uint32_t index, VkQueue* out) {
    const VkDeviceQueueInfo2 info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2, nullptr, 0, family, index};
    pnt_vkGetDeviceQueue2(d, &info, out);
}

// ---- memory ----

struct Memory {
    uint64_t size = 0;
    uint8_t* base = nullptr;  // where the program sees all of it, from the first time on that it is mapped
    bool flush = false;
};
std::unordered_map<uint64_t, Memory> g_memory;

VkResult VKAPI_CALL pnt_vkAllocateMemory(VkDevice d, const VkMemoryAllocateInfo* info, const VkAllocationCallbacks*, VkDeviceMemory* out) {
    VkResult r{};
    {
        Request c(Call::AllocateMemory);
        c.handle(d);
        c.list(info, 1);
        if (!c.go()) return VK_ERROR_DEVICE_LOST;
        c.back.raw(r);
        *out = c.back.number();
    }
    if (r != VK_SUCCESS) return r;
    Guard g;
    g_memory[*out] = {info->allocationSize, nullptr, false};
    return r;
}
void VKAPI_CALL pnt_vkFreeMemory(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks*) {
    if (!m) return;
    uint8_t* base = nullptr;
    {
        Guard g;
        if (auto i = g_memory.find(m); i != g_memory.end()) {
            base = i->second.base;
            g_memory.erase(i);
        }
    }
    if (base) UnmapViewOfFile(base);
    Request c(Call::FreeMemory);
    c.handle(d);
    c.raw(m);
    c.go();
}
VkResult VKAPI_CALL pnt_vkMapMemory(VkDevice d, VkDeviceMemory m, VkDeviceSize offset, VkDeviceSize, VkMemoryMapFlags, void** out) {
    static std::mutex one;  // a memory object is only mapped by one thread, but two of them may be new at a time
    std::lock_guard turn(one);
    {
        Guard g;
        if (auto i = g_memory.find(m); i != g_memory.end() && i->second.base) {
            *out = i->second.base + offset;
            return VK_SUCCESS;
        }
    }
    pntvk::MapReply reply{};
    {
        Request c(Call::MapMemory);
        c.handle(d);
        c.raw(m);
        if (!c.go()) return VK_ERROR_MEMORY_MAP_FAILED;
        c.back.raw(reply);
    }
    if (!reply.id) return VK_ERROR_MEMORY_MAP_FAILED;
    pntvk::Escape e;
    e.op = pntvk::Escape::Map;
    e.a = reply.id;
    e.p = reply.size;
    if (escape(e) < 0 || !e.p) return VK_ERROR_MEMORY_MAP_FAILED;
    Guard g;
    auto& mem = g_memory[m];
    mem.base = reinterpret_cast<uint8_t*>(uintptr_t(e.p));
    mem.flush = reply.flush;
    *out = mem.base + offset;
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkUnmapMemory(VkDevice, VkDeviceMemory) {}  // it stays where it is until it is freed
VkResult VKAPI_CALL sync(VkDevice d, uint32_t count, const VkMappedMemoryRange* ranges, bool in) {
    bool any = false;
    {
        Guard g;
        for (uint32_t i = 0; i < count; ++i)
            if (auto m = g_memory.find(ranges[i].memory); m != g_memory.end()) any |= m->second.flush;
    }
    if (!any) return VK_SUCCESS;
    Request c(in ? Call::InvalidateMappedMemoryRanges : Call::FlushMappedMemoryRanges);
    c.handle(d);
    c.raw(count);
    c.list(ranges, count);
    return c.go() ? VK_SUCCESS : VK_ERROR_DEVICE_LOST;
}
VkResult VKAPI_CALL pnt_vkFlushMappedMemoryRanges(VkDevice d, uint32_t n, const VkMappedMemoryRange* r) { return sync(d, n, r, false); }
VkResult VKAPI_CALL pnt_vkInvalidateMappedMemoryRanges(VkDevice d, uint32_t n, const VkMappedMemoryRange* r) { return sync(d, n, r, true); }

// ---- command buffers ----

VkResult VKAPI_CALL pnt_vkAllocateCommandBuffers(VkDevice d, const VkCommandBufferAllocateInfo* info, VkCommandBuffer* out) {
    Request c(Call::AllocateCommandBuffers);
    c.handle(d);
    c.list(info, 1);
    if (!c.go()) return VK_ERROR_DEVICE_LOST;
    VkResult r{};
    c.back.raw(r);
    if (r != VK_SUCCESS) return r;
    Guard g;
    for (uint32_t i = 0; i < info->commandBufferCount; ++i) {
        auto* o = new Object;
        o->host = c.back.number();
        o->device = d;
        o->secondary = info->level == VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        o->pool = info->commandPool;
        g_pools[o->pool].push_back(o);
        out[i] = reinterpret_cast<VkCommandBuffer>(o);
    }
    return r;
}
void VKAPI_CALL pnt_vkFreeCommandBuffers(VkDevice d, VkCommandPool pool, uint32_t count, const VkCommandBuffer* all) {
    {
        Request c(Call::FreeCommandBuffers);
        c.handle(d);
        c.raw(pool);
        c.raw(count);
        c.list(all, count);
        c.go();
    }
    Guard g;
    auto& of = g_pools[pool];
    for (uint32_t i = 0; i < count; ++i) {
        if (!all[i]) continue;
        std::erase(of, object(all[i]));
        delete object(all[i]);
    }
}
void VKAPI_CALL pnt_vkDestroyCommandPool(VkDevice d, VkCommandPool pool, const VkAllocationCallbacks*) {
    if (!pool) return;
    {
        Request c(Call::DestroyCommandPool);
        c.handle(d);
        c.raw(pool);
        c.go();
    }
    Guard g;
    for (Object* o : g_pools[pool]) delete o;
    g_pools.erase(pool);
}
VkResult VKAPI_CALL pnt_vkBeginCommandBuffer(VkCommandBuffer b, const VkCommandBufferBeginInfo* info) {
    object(b)->commands.clear();
    Record c(b, Call::BeginCommandBuffer);
    c.secondary = object(b)->secondary;
    c.list(info, 1);
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkEndCommandBuffer(VkCommandBuffer b) {
    Bytes& all = object(b)->commands;
    Request c(Call::EndCommandBuffer);
    c.handle(b);
    c.bytes(all.data(), all.size());
    all.clear();
    if (!c.go()) return VK_ERROR_DEVICE_LOST;
    VkResult r{};
    c.back.raw(r);
    return r;
}

// ---- waiting: never longer than a moment in the host, for a channel is taken for as long ----

template <class F>
VkResult wait(uint64_t timeout, F&& once) {
    const ULONGLONG start = GetTickCount64();
    for (;;) {
        const uint64_t gone = (GetTickCount64() - start) * 1000000;
        const uint64_t left = timeout > gone ? timeout - gone : 0;
        const VkResult r = once(std::min<uint64_t>(left, 50000000));
        if (r != VK_TIMEOUT || !left) return r;
    }
}
VkResult VKAPI_CALL pnt_vkWaitForFences(VkDevice d, uint32_t count, const VkFence* fences, VkBool32 all, uint64_t timeout) {
    return wait(timeout, [&](uint64_t t) {
        Request c(Call::WaitForFences);
        c.handle(d);
        c.raw(count);
        c.list(fences, count);
        c.raw(all);
        c.raw(t);
        VkResult r{};
        if (!c.go()) return VK_ERROR_DEVICE_LOST;
        c.back.raw(r);
        return r;
    });
}
VkResult VKAPI_CALL pnt_vkWaitSemaphores(VkDevice d, const VkSemaphoreWaitInfo* info, uint64_t timeout) {
    return wait(timeout, [&](uint64_t t) {
        Request c(Call::WaitSemaphores);
        c.handle(d);
        c.list(info, 1);
        c.raw(t);
        VkResult r{};
        if (!c.go()) return VK_ERROR_DEVICE_LOST;
        c.back.raw(r);
        return r;
    });
}

// ---- templates of descriptor updates: only this side can read what they describe ----

struct Template {
    std::vector<VkDescriptorUpdateTemplateEntry> entries;
    VkPipelineBindPoint point;
};

VkResult VKAPI_CALL pnt_vkCreateDescriptorUpdateTemplate(VkDevice, const VkDescriptorUpdateTemplateCreateInfo* info, const VkAllocationCallbacks*,
                                                         VkDescriptorUpdateTemplate* out) {
    auto* t = new Template;
    t->entries.assign(info->pDescriptorUpdateEntries, info->pDescriptorUpdateEntries + info->descriptorUpdateEntryCount);
    t->point = info->pipelineBindPoint;
    *out = uint64_t(uintptr_t(t));
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroyDescriptorUpdateTemplate(VkDevice, VkDescriptorUpdateTemplate t, const VkAllocationCallbacks*) {
    delete reinterpret_cast<Template*>(uintptr_t(t));
}
// The writes that a template and its data stand for.
struct Writes {
    std::vector<VkWriteDescriptorSet> all;
    std::deque<std::vector<VkDescriptorImageInfo>> images;
    std::deque<std::vector<VkDescriptorBufferInfo>> buffers;
    std::deque<std::vector<VkBufferView>> views;
    std::deque<VkWriteDescriptorSetInlineUniformBlock> blocks;

    Writes(VkDescriptorUpdateTemplate which, VkDescriptorSet set, const void* data) {
        for (const auto& e : reinterpret_cast<Template*>(uintptr_t(which))->entries) {
            const auto* p = static_cast<const uint8_t*>(data) + e.offset;
            VkWriteDescriptorSet w{};
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = set;
            w.dstBinding = e.dstBinding;
            w.dstArrayElement = e.dstArrayElement;
            w.descriptorCount = e.descriptorCount;
            w.descriptorType = e.descriptorType;
            auto gather = [&](auto& all) {
                auto& v = all.emplace_back(e.descriptorCount);
                for (uint32_t i = 0; i < e.descriptorCount; ++i) std::memcpy(&v[i], p + i * e.stride, sizeof v[i]);
                return v.data();
            };
            if (e.descriptorType == VK_DESCRIPTOR_TYPE_INLINE_UNIFORM_BLOCK) {
                blocks.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_INLINE_UNIFORM_BLOCK, nullptr, e.descriptorCount, p});
                w.pNext = &blocks.back();
            } else if (e.descriptorType <= VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || e.descriptorType == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT) {
                w.pImageInfo = gather(images);
            } else if (e.descriptorType <= VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) {
                w.pTexelBufferView = gather(views);
            } else {
                w.pBufferInfo = gather(buffers);
            }
            all.push_back(w);
        }
    }
};
void VKAPI_CALL pnt_vkUpdateDescriptorSetWithTemplate(VkDevice d, VkDescriptorSet set, VkDescriptorUpdateTemplate t, const void* data) {
    Writes w(t, set, data);
    pnt_vkUpdateDescriptorSets(d, uint32_t(w.all.size()), w.all.data(), 0, nullptr);
}
void VKAPI_CALL pnt_vkCmdPushDescriptorSetWithTemplate(VkCommandBuffer b, VkDescriptorUpdateTemplate t, VkPipelineLayout layout, uint32_t set,
                                                       const void* data) {
    Writes w(t, 0, data);
    pnt_vkCmdPushDescriptorSet(b, reinterpret_cast<Template*>(uintptr_t(t))->point, layout, set, uint32_t(w.all.size()), w.all.data());
}
void VKAPI_CALL pnt_vkCmdPushDescriptorSetWithTemplate2(VkCommandBuffer b, const VkPushDescriptorSetWithTemplateInfo* i) {
    pnt_vkCmdPushDescriptorSetWithTemplate(b, i->descriptorUpdateTemplate, i->layout, i->set, i->pData);
}

// ---- what a program keeps with objects, and what it tells tools that are not there ----

std::unordered_map<uint64_t, std::unordered_map<uint64_t, uint64_t>> g_private;
VkResult VKAPI_CALL pnt_vkCreatePrivateDataSlot(VkDevice, const VkPrivateDataSlotCreateInfo*, const VkAllocationCallbacks*, VkPrivateDataSlot* out) {
    Guard g;
    static uint64_t next = 0;
    g_private[*out = ++next];
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroyPrivateDataSlot(VkDevice, VkPrivateDataSlot s, const VkAllocationCallbacks*) {
    Guard g;
    g_private.erase(s);
}
VkResult VKAPI_CALL pnt_vkSetPrivateData(VkDevice, VkObjectType, uint64_t h, VkPrivateDataSlot s, uint64_t v) {
    Guard g;
    g_private[s][h] = v;
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkGetPrivateData(VkDevice, VkObjectType, uint64_t h, VkPrivateDataSlot s, uint64_t* out) {
    Guard g;
    auto& of = g_private[s];
    auto i = of.find(h);
    *out = i == of.end() ? 0 : i->second;
}
VkResult VKAPI_CALL pnt_vkSetDebugUtilsObjectNameEXT(VkDevice, const VkDebugUtilsObjectNameInfoEXT*) { return VK_SUCCESS; }
VkResult VKAPI_CALL pnt_vkSetDebugUtilsObjectTagEXT(VkDevice, const VkDebugUtilsObjectTagInfoEXT*) { return VK_SUCCESS; }
void VKAPI_CALL pnt_vkQueueBeginDebugUtilsLabelEXT(VkQueue, const VkDebugUtilsLabelEXT*) {}
void VKAPI_CALL pnt_vkQueueEndDebugUtilsLabelEXT(VkQueue) {}
void VKAPI_CALL pnt_vkQueueInsertDebugUtilsLabelEXT(VkQueue, const VkDebugUtilsLabelEXT*) {}
void VKAPI_CALL pnt_vkCmdBeginDebugUtilsLabelEXT(VkCommandBuffer, const VkDebugUtilsLabelEXT*) {}
void VKAPI_CALL pnt_vkCmdEndDebugUtilsLabelEXT(VkCommandBuffer) {}
void VKAPI_CALL pnt_vkCmdInsertDebugUtilsLabelEXT(VkCommandBuffer, const VkDebugUtilsLabelEXT*) {}
VkResult VKAPI_CALL pnt_vkCreateDebugUtilsMessengerEXT(VkInstance, const VkDebugUtilsMessengerCreateInfoEXT*, const VkAllocationCallbacks*,
                                                       VkDebugUtilsMessengerEXT* out) {
    *out = 1;
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroyDebugUtilsMessengerEXT(VkInstance, VkDebugUtilsMessengerEXT, const VkAllocationCallbacks*) {}
void VKAPI_CALL pnt_vkSubmitDebugUtilsMessageEXT(VkInstance, VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
                                                 const VkDebugUtilsMessengerCallbackDataEXT*) {}

// ---- windows ----

// A surface is the window itself.
HWND window_of(VkSurfaceKHR s) { return reinterpret_cast<HWND>(uintptr_t(s)); }
VkExtent2D client_size(HWND w) {
    RECT r{};
    GetClientRect(w, &r);
    return {uint32_t(r.right), uint32_t(r.bottom)};
}
VkResult VKAPI_CALL pnt_vkCreateWin32SurfaceKHR(VkInstance, const VkWin32SurfaceCreateInfoKHR* info, const VkAllocationCallbacks*, VkSurfaceKHR* out) {
    *out = uint64_t(uintptr_t(info->hwnd));
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroySurfaceKHR(VkInstance, VkSurfaceKHR, const VkAllocationCallbacks*) {}
VkBool32 VKAPI_CALL pnt_vkGetPhysicalDeviceWin32PresentationSupportKHR(VkPhysicalDevice d, uint32_t family) {
    VkQueueFamilyProperties all[16];
    uint32_t n = 16;
    pnt_vkGetPhysicalDeviceQueueFamilyProperties(d, &n, all);
    return family < n && (all[family].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT));
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice d, uint32_t family, VkSurfaceKHR, VkBool32* out) {
    *out = pnt_vkGetPhysicalDeviceWin32PresentationSupportKHR(d, family);
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice, VkSurfaceKHR s, VkSurfaceCapabilitiesKHR* out) {
    if (!IsWindow(window_of(s))) return VK_ERROR_SURFACE_LOST_KHR;
    *out = {};
    out->minImageCount = 2;
    out->maxImageCount = kFrames;
    out->currentExtent = client_size(window_of(s));
    out->minImageExtent = out->maxImageExtent = out->currentExtent;
    out->maxImageArrayLayers = 1;
    out->supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    out->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    out->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    out->supportedUsageFlags = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                               VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceSurfaceCapabilities2KHR(VkPhysicalDevice d, const VkPhysicalDeviceSurfaceInfo2KHR* s,
                                                                   VkSurfaceCapabilities2KHR* out) {
    return pnt_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(d, s->surface, &out->surfaceCapabilities);
}
constexpr VkFormat kFormats[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB};
bool red_first(VkFormat f) { return f == VK_FORMAT_R8G8B8A8_UNORM || f == VK_FORMAT_R8G8B8A8_SRGB; }
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceSurfaceFormatsKHR(VkPhysicalDevice, VkSurfaceKHR, uint32_t* count, VkSurfaceFormatKHR* out) {
    return give(count, out, uint32_t(std::size(kFormats)), [](VkSurfaceFormatKHR& f, uint32_t i) { f = {kFormats[i], VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}; });
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceSurfaceFormats2KHR(VkPhysicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR*, uint32_t* count,
                                                              VkSurfaceFormat2KHR* out) {
    return give(count, out, uint32_t(std::size(kFormats)),
                [](VkSurfaceFormat2KHR& f, uint32_t i) { f.surfaceFormat = {kFormats[i], VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}; });
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceSurfacePresentModesKHR(VkPhysicalDevice, VkSurfaceKHR, uint32_t* count, VkPresentModeKHR* out) {
    static constexpr VkPresentModeKHR all[] = {VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR};
    return give(count, out, uint32_t(std::size(all)), [](VkPresentModeKHR& m, uint32_t i) { m = all[i]; });
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDevicePresentRectanglesKHR(VkPhysicalDevice, VkSurfaceKHR s, uint32_t* count, VkRect2D* out) {
    return give(count, out, 1, [&](VkRect2D& r, uint32_t) { r = {{0, 0}, client_size(window_of(s))}; });
}
VkResult VKAPI_CALL pnt_vkGetDeviceGroupPresentCapabilitiesKHR(VkDevice, VkDeviceGroupPresentCapabilitiesKHR* out) {
    std::memset(out->presentMask, 0, sizeof out->presentMask);
    out->presentMask[0] = 1;
    out->modes = VK_DEVICE_GROUP_PRESENT_MODE_LOCAL_BIT_KHR;
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkGetDeviceGroupSurfacePresentModesKHR(VkDevice, VkSurfaceKHR, VkDeviceGroupPresentModeFlagsKHR* out) {
    *out = VK_DEVICE_GROUP_PRESENT_MODE_LOCAL_BIT_KHR;
    return VK_SUCCESS;
}

// The images of a window are ordinary ones. When one is presented, the GPU copies it into memory that this side sees, and a thread
// waits for that and draws the window with it: so the program goes on with the next image at once.
struct Frame {
    VkImage image = 0;
    VkDeviceMemory image_memory = 0;
    VkBuffer buffer = 0;
    VkDeviceMemory memory = 0;
    void* pixels = nullptr;
    bool flush = false;
    VkFence copied = 0;
    VkCommandBuffer commands = nullptr;
    enum { Free, Acquired, Presented } state = Free;
    uint64_t since = 0;
};
struct Swapchain {
    VkDevice device = nullptr;
    HWND window = nullptr;
    VkExtent2D size{};
    VkFormat format{};
    VkPresentModeKHR mode{};
    VkCommandPool pool = 0;
    uint32_t pool_family = ~0u;
    std::vector<Frame> frames;
    std::mutex lock;
    std::condition_variable changed;
    std::deque<uint32_t> waiting;
    bool ends = false, retired = false;
    uint64_t clock = 0;
    std::thread thread;
};
Swapchain* chain_of(VkSwapchainKHR s) { return reinterpret_cast<Swapchain*>(uintptr_t(s)); }

void show(Swapchain& s) {
    LARGE_INTEGER hz, last{}, now;
    QueryPerformanceFrequency(&hz);
    HDC dc = GetDC(nullptr);
    const int rate = std::clamp(GetDeviceCaps(dc, VREFRESH), 30, 240);
    ReleaseDC(nullptr, dc);
    std::unique_lock lk(s.lock);
    for (;;) {
        s.changed.wait(lk, [&] { return s.ends || !s.waiting.empty(); });
        if (s.waiting.empty()) return;
        const uint32_t i = s.waiting.front();
        s.waiting.pop_front();
        Frame& f = s.frames[i];
        const bool skip = s.mode == VK_PRESENT_MODE_MAILBOX_KHR && !s.waiting.empty();
        lk.unlock();
        const VkResult r = pnt_vkWaitForFences(s.device, 1, &f.copied, 1, 5000000000ull);
        if (r == VK_SUCCESS && !skip) {
            if (f.flush) {
                const VkMappedMemoryRange all{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, f.memory, 0, VK_WHOLE_SIZE};
                pnt_vkInvalidateMappedMemoryRanges(s.device, 1, &all);
            }
            if (s.mode == VK_PRESENT_MODE_FIFO_KHR || s.mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR) {
                // The screen takes one image at a time.
                QueryPerformanceCounter(&now);
                const LONGLONG due = last.QuadPart + hz.QuadPart / rate;
                if (due > now.QuadPart) {
                    LARGE_INTEGER t;
                    t.QuadPart = -((due - now.QuadPart) * 10000000 / hz.QuadPart);
                    static thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 2 /*high resolution*/, TIMER_ALL_ACCESS);
                    if (timer && SetWaitableTimer(timer, &t, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 100);
                    last.QuadPart = due;
                } else {
                    last = now;
                }
            }
            pntvk::PresentWindow w{uint64_t(uintptr_t(s.window)), uint64_t(uintptr_t(f.pixels)), s.size.width, s.size.height, s.size.width * 4,
                                   red_first(s.format)};
            pntvk::Escape e;
            e.op = pntvk::Escape::Present;
            e.p = uint64_t(uintptr_t(&w));
            escape(e);
        }
        lk.lock();
        f.state = Frame::Free;
        s.changed.notify_all();
    }
}

uint32_t memory_type(const VkPhysicalDeviceMemoryProperties& all, uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < all.memoryTypeCount; ++i)
        if ((bits >> i & 1) && (all.memoryTypes[i].propertyFlags & want) == want) return i;
    return ~0u;
}

void free_swapchain(Swapchain* s) {
    {
        std::lock_guard lk(s->lock);
        s->ends = true;
        s->changed.notify_all();
    }
    if (s->thread.joinable()) s->thread.join();
    pnt_vkDeviceWaitIdle(s->device);
    for (auto& f : s->frames) {
        pnt_vkDestroyFence(s->device, f.copied, nullptr);
        pnt_vkDestroyBuffer(s->device, f.buffer, nullptr);
        pnt_vkFreeMemory(s->device, f.memory, nullptr);
        pnt_vkDestroyImage(s->device, f.image, nullptr);
        pnt_vkFreeMemory(s->device, f.image_memory, nullptr);
    }
    pnt_vkDestroyCommandPool(s->device, s->pool, nullptr);
    delete s;
}

VkResult VKAPI_CALL pnt_vkCreateSwapchainKHR(VkDevice d, const VkSwapchainCreateInfoKHR* info, const VkAllocationCallbacks*, VkSwapchainKHR* out) {
    if (info->oldSwapchain) {
        std::lock_guard lk(chain_of(info->oldSwapchain)->lock);
        chain_of(info->oldSwapchain)->retired = true;
    }
    auto* s = new Swapchain;
    s->device = d;
    s->window = window_of(info->surface);
    s->size = info->imageExtent;
    s->format = info->imageFormat;
    s->mode = info->presentMode;
    VkPhysicalDeviceMemoryProperties types{};
    pnt_vkGetPhysicalDeviceMemoryProperties(object(d)->physical, &types);
    s->frames.resize(std::clamp(info->minImageCount, 2u, kFrames));
    VkResult r = VK_SUCCESS;
    auto must = [&](VkResult x) { return r == VK_SUCCESS && (r = x) == VK_SUCCESS; };
    for (auto& f : s->frames) {
        VkImageCreateInfo ic{};
        ic.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        const auto* formats = chained<VkImageFormatListCreateInfo>(info->pNext, VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO);
        VkImageFormatListCreateInfo list{};
        if (formats) list = *formats, list.pNext = nullptr, ic.pNext = &list;
        if (info->flags & VK_SWAPCHAIN_CREATE_MUTABLE_FORMAT_BIT_KHR) ic.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
        ic.imageType = VK_IMAGE_TYPE_2D;
        ic.format = info->imageFormat;
        ic.extent = {info->imageExtent.width, info->imageExtent.height, 1};
        ic.mipLevels = 1;
        ic.arrayLayers = info->imageArrayLayers;
        ic.samples = VK_SAMPLE_COUNT_1_BIT;
        ic.usage = info->imageUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ic.sharingMode = info->imageSharingMode;
        ic.queueFamilyIndexCount = info->queueFamilyIndexCount;
        ic.pQueueFamilyIndices = info->pQueueFamilyIndices;
        if (!must(pnt_vkCreateImage(d, &ic, nullptr, &f.image))) break;
        VkMemoryRequirements need;
        pnt_vkGetImageMemoryRequirements(d, f.image, &need);
        uint32_t type = memory_type(types, need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (type == ~0u) type = memory_type(types, need.memoryTypeBits, 0);
        VkMemoryDedicatedAllocateInfo own{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, f.image, 0};
        VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &own, need.size, type};
        if (!must(pnt_vkAllocateMemory(d, &ma, nullptr, &f.image_memory)) || !must(pnt_vkBindImageMemory(d, f.image, f.image_memory, 0))) break;
        VkBufferCreateInfo bc{};
        bc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bc.size = uint64_t(info->imageExtent.width) * info->imageExtent.height * 4;
        bc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (!must(pnt_vkCreateBuffer(d, &bc, nullptr, &f.buffer))) break;
        pnt_vkGetBufferMemoryRequirements(d, f.buffer, &need);
        // It is read here: from memory that no cache is for, that would take a long time.
        type = memory_type(types, need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (type == ~0u) type = memory_type(types, need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        if (type == ~0u) type = memory_type(types, need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        f.flush = true;
        ma = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, type};
        if (!must(pnt_vkAllocateMemory(d, &ma, nullptr, &f.memory)) || !must(pnt_vkBindBufferMemory(d, f.buffer, f.memory, 0)) ||
            !must(pnt_vkMapMemory(d, f.memory, 0, VK_WHOLE_SIZE, 0, &f.pixels)))
            break;
        const VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        if (!must(pnt_vkCreateFence(d, &fc, nullptr, &f.copied))) break;
    }
    if (r != VK_SUCCESS) {
        free_swapchain(s);
        return r;
    }
    s->thread = std::thread([s] { show(*s); });
    *out = uint64_t(uintptr_t(s));
    return VK_SUCCESS;
}
void VKAPI_CALL pnt_vkDestroySwapchainKHR(VkDevice, VkSwapchainKHR s, const VkAllocationCallbacks*) {
    if (s) free_swapchain(chain_of(s));
}
VkResult VKAPI_CALL pnt_vkGetSwapchainImagesKHR(VkDevice, VkSwapchainKHR s, uint32_t* count, VkImage* out) {
    auto& frames = chain_of(s)->frames;
    return give(count, out, uint32_t(frames.size()), [&](VkImage& i, uint32_t n) { i = frames[n].image; });
}
VkResult VKAPI_CALL pnt_vkAcquireNextImageKHR(VkDevice d, VkSwapchainKHR which, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* out) {
    Swapchain& s = *chain_of(which);
    const VkExtent2D now = client_size(s.window);
    if (!IsWindow(s.window)) return VK_ERROR_SURFACE_LOST_KHR;
    std::unique_lock lk(s.lock);
    if (s.retired || (now.width && now.height && (now.width != s.size.width || now.height != s.size.height))) return VK_ERROR_OUT_OF_DATE_KHR;
    uint32_t best = ~0u;
    auto look = [&] {
        for (uint32_t i = 0; i < s.frames.size(); ++i)
            if (s.frames[i].state == Frame::Free && (best == ~0u || s.frames[i].since < s.frames[best].since)) best = i;
        return best != ~0u;
    };
    if (timeout > 10000000000ull) timeout = 10000000000ull;
    if (!s.changed.wait_for(lk, std::chrono::nanoseconds(timeout), look)) return timeout ? VK_TIMEOUT : VK_NOT_READY;
    s.frames[best].state = Frame::Acquired;
    lk.unlock();
    *out = best;
    if (semaphore || fence) {
        // The image can be drawn to at once: signaled by work that does nothing. The host lets one thread at a time submit.
        Request c(Call::AcquireNextImageKHR);
        c.handle(d);
        c.raw(semaphore);
        c.raw(fence);
        if (!c.go()) return VK_ERROR_DEVICE_LOST;
        VkResult r{};
        c.back.raw(r);
        return r;
    }
    return VK_SUCCESS;
}
VkResult VKAPI_CALL pnt_vkAcquireNextImage2KHR(VkDevice d, const VkAcquireNextImageInfoKHR* i, uint32_t* out) {
    return pnt_vkAcquireNextImageKHR(d, i->swapchain, i->timeout, i->semaphore, i->fence, out);
}

VkResult record_copy(Swapchain& s, Frame& f, uint32_t family) {
    if (s.pool_family != family) {
        if (s.pool) {
            pnt_vkDeviceWaitIdle(s.device);
            pnt_vkDestroyCommandPool(s.device, s.pool, nullptr);
            for (auto& o : s.frames) o.commands = nullptr;
        }
        const VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, family};
        if (VkResult r = pnt_vkCreateCommandPool(s.device, &pc, nullptr, &s.pool); r != VK_SUCCESS) return r;
        s.pool_family = family;
    }
    if (f.commands) return VK_SUCCESS;  // it is the same each time
    const VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, s.pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    if (VkResult r = pnt_vkAllocateCommandBuffers(s.device, &ca, &f.commands); r != VK_SUCCESS) return r;
    object(f.commands)->magic = 0x01CDC0DE;
    const VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    pnt_vkBeginCommandBuffer(f.commands, &bi);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT};
    pnt_vkCmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    VkBufferImageCopy all{};
    all.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    all.imageExtent = {s.size.width, s.size.height, 1};
    pnt_vkCmdCopyImageToBuffer(f.commands, f.image, kWindowLayout, f.buffer, 1, &all);
    mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    pnt_vkCmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    return pnt_vkEndCommandBuffer(f.commands);
}

VkResult VKAPI_CALL pnt_vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* info) {
    VkResult all = VK_SUCCESS;
    std::vector<VkPipelineStageFlags> stages(info->waitSemaphoreCount, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    for (uint32_t i = 0; i < info->swapchainCount; ++i) {
        Swapchain& s = *chain_of(info->pSwapchains[i]);
        Frame& f = s.frames[info->pImageIndices[i]];
        pnt_vkResetFences(s.device, 1, &f.copied);
        VkResult r = record_copy(s, f, object(queue)->family);
        if (r == VK_SUCCESS) {
            VkSubmitInfo si{};
            si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            if (!i) si.waitSemaphoreCount = info->waitSemaphoreCount, si.pWaitSemaphores = info->pWaitSemaphores, si.pWaitDstStageMask = stages.data();
            si.commandBufferCount = 1;
            si.pCommandBuffers = &f.commands;
            r = pnt_vkQueueSubmit(queue, 1, &si, f.copied);
        }
        {
            std::lock_guard lk(s.lock);
            f.since = ++s.clock;
            f.state = r == VK_SUCCESS ? Frame::Presented : Frame::Free;
            if (r == VK_SUCCESS) s.waiting.push_back(info->pImageIndices[i]);
            s.changed.notify_all();
        }
        const VkExtent2D now = client_size(s.window);
        if (r == VK_SUCCESS && now.width && now.height && (now.width != s.size.width || now.height != s.size.height)) r = VK_ERROR_OUT_OF_DATE_KHR;
        if (info->pResults) info->pResults[i] = r;
        if (all == VK_SUCCESS) all = r;
    }
    return all;
}

// ---- names ----

struct Entry {
    const char* name;
    PFN_vkVoidFunction call;
    Call number;
    int level;
};
PFN_vkVoidFunction VKAPI_CALL pnt_vkGetInstanceProcAddr(VkInstance, const char* name);
PFN_vkVoidFunction VKAPI_CALL pnt_vkGetDeviceProcAddr(VkDevice, const char* name);
#define ENTRY(n, level) {"vk" #n, reinterpret_cast<PFN_vkVoidFunction>(pnt_vk##n), Call::n, level},
const Entry kEntries[] = {PNT_VK_CALLS(ENTRY)};
#define ALIAS(a, n) {"vk" #a, "vk" #n},
const char* const kAliases[][2] = {PNT_VK_ALIASES(ALIAS)};

const Entry* find(const char* name) {
    static const auto* all = [] {
        auto* m = new std::unordered_map<std::string_view, const Entry*>;
        for (const auto& e : kEntries) (*m)[e.name] = &e;
        for (const auto& a : kAliases)
            if (auto i = m->find(a[1]); i != m->end()) (*m)[a[0]] = i->second;
        return m;
    }();
    if (!name) return nullptr;
    auto i = all->find(name);
    return i == all->end() ? nullptr : i->second;
}
// Which calls are answered here, whatever the host has.
bool here(Call c) {
    static const auto* all = [] {
        static bool own[size_t(Call::Count)];
        for (const auto& e : kEntries) {
            const std::string_view n = e.name;
            own[size_t(e.number)] = n.ends_with("KHR") || n.find("DebugUtils") != n.npos || n.find("PrivateData") != n.npos ||
                                    n.find("Template") != n.npos || n.starts_with("vkGetDevice");
        }
        return own;
    }();
    return all[size_t(c)];
}
PFN_vkVoidFunction VKAPI_CALL pnt_vkGetInstanceProcAddr(VkInstance, const char* name) {
    const Entry* e = find(name);
    return e ? e->call : nullptr;
}
PFN_vkVoidFunction VKAPI_CALL pnt_vkGetDeviceProcAddr(VkDevice, const char* name) {
    const Entry* e = find(name);
    return e && e->level == 3 && (g_host_has[size_t(e->number)] || here(e->number)) ? e->call : nullptr;
}

}  // namespace

extern "C" {
VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t* version) {
    if (*version > 5) *version = 5;
    return VK_SUCCESS;
}
PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance i, const char* name) { return pnt_vkGetInstanceProcAddr(i, name); }
PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance, const char* name) {
    const Entry* e = find(name);
    return e && e->level == 2 ? e->call : nullptr;
}
}
