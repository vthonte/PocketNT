// What pntvk.dll makes on the phone's GPU besides pictures: buffers, images and their memory, fences, semaphores, pools.
#include <windows.h>

#include <cstdint>
#include <cstdio>

using Fn = void (*)();
using Handle = void*;

struct BufferInfo { uint32_t type; const void* next; uint32_t flags; uint64_t size; uint32_t usage, sharing, families; const uint32_t* family; };
struct ImageInfo {
    uint32_t type; const void* next; uint32_t flags, kind, format, width, height, depth, mips, layers, samples, tiling, usage, sharing, families;
    const uint32_t* family; uint32_t layout;
};
struct ViewInfo { uint32_t type; const void* next; uint32_t flags; uint64_t image; uint32_t kind, format, map[4], aspect, mip, mips, layer, layers; };
struct MemoryInfo { uint32_t type; const void* next; uint64_t size; uint32_t index; };
struct Needs { uint64_t size, alignment; uint32_t types; };
struct FenceInfo { uint32_t type; const void* next; uint32_t flags; };
struct PoolInfo { uint32_t type; const void* next; uint32_t flags, family; };

static Fn(WINAPI* g_proc)(Handle, const char*);
template <typename... A>
static int call(const char* name, A... args) {
    auto f = reinterpret_cast<int(WINAPI*)(A...)>(g_proc(nullptr, name));
    if (!f) {
        std::printf("no %s\n", name);
        return -100;
    }
    return f(args...);
}
static void show(const char* what, int r) { std::printf("%s: %d\n", what, r); }

static DWORD WINAPI other(void* device) {  // asks for something while the main thread waits
    Sleep(200);
    uint64_t f = 0;
    FenceInfo info{8, nullptr, 0};
    const ULONGLONG start = GetTickCount64();
    const int r = call("vkCreateFence", device, &info, nullptr, &f);
    const bool quick = GetTickCount64() - start < 500;
    call("vkDestroyFence", device, f, nullptr);
    return r == 0 && quick;
}

int main() {
    HMODULE icd = nullptr;
#ifdef __x86_64__
    icd = LoadLibraryW(L"pntvk64.dll");  // beside the one for ARM64
#endif
    if (!icd) icd = LoadLibraryW(L"pntvk.dll");
    g_proc = reinterpret_cast<decltype(g_proc)>(reinterpret_cast<void*>(GetProcAddress(icd, "vk_icdGetInstanceProcAddr")));
    if (!g_proc) return std::puts("no pntvk.dll"), 1;
    Handle instance = nullptr, gpus[8] = {}, device = nullptr;
    uint32_t n = 8;
    if (call("vkCreateInstance", nullptr, nullptr, &instance) || call("vkEnumeratePhysicalDevices", instance, &n, gpus) || !n)
        return std::puts("gpu: none"), 0;
    // One queue, and nothing else.
    const float first = 1;
    struct { uint32_t type; const void* next; uint32_t flags, family, count; const float* order; } queue{2, nullptr, 0, 0, 1, &first};
    struct {
        uint32_t type; const void* next; uint32_t flags, queues; const void* queue; uint32_t layers; const void* layer; uint32_t more; const void* names;
        const void* features;
    } made{3, nullptr, 0, 1, &queue, 0, nullptr, 0, nullptr, nullptr};
    show("device", call("vkCreateDevice", gpus[0], &made, nullptr, &device));
    if (!device) return 2;

    uint64_t buffer = 0, image = 0, view = 0, memory[2] = {}, fence[2] = {}, semaphore = 0, pool = 0;
    BufferInfo bi{12, nullptr, 0, 65536, 0x80 | 2, 0, 0, nullptr};
    show("buffer", call("vkCreateBuffer", device, &bi, nullptr, &buffer));
    Needs needs{};
    call("vkGetBufferMemoryRequirements", device, buffer, &needs);
    show("its size is enough", needs.size >= 65536 && needs.types);
    MemoryInfo mi{5, nullptr, needs.size, static_cast<uint32_t>(__builtin_ctz(needs.types | 1u << 31))};
    show("memory", call("vkAllocateMemory", device, &mi, nullptr, &memory[0]));
    show("bound", call("vkBindBufferMemory", device, buffer, memory[0], uint64_t{0}));

    ImageInfo ii{14, nullptr, 0, 1, 37, 64, 64, 1, 1, 1, 1, 0, 0x10 | 1, 0, 0, nullptr, 0};
    show("image", call("vkCreateImage", device, &ii, nullptr, &image));
    needs = {};
    call("vkGetImageMemoryRequirements", device, image, &needs);
    show("its size is enough", needs.size >= 64 * 64 * 4 && needs.types);
    mi.size = needs.size;
    mi.index = static_cast<uint32_t>(__builtin_ctz(needs.types | 1u << 31));
    show("memory", call("vkAllocateMemory", device, &mi, nullptr, &memory[1]));
    show("bound", call("vkBindImageMemory", device, image, memory[1], uint64_t{0}));
    ViewInfo vi{15, nullptr, 0, image, 1, 37, {}, 1, 0, 1, 0, 1};
    show("view", call("vkCreateImageView", device, &vi, nullptr, &view));


    FenceInfo fi{8, nullptr, 1};
    show("fence, signaled", call("vkCreateFence", device, &fi, nullptr, &fence[0]));
    fi.flags = 0;
    show("fence", call("vkCreateFence", device, &fi, nullptr, &fence[1]));
    show("status", call("vkGetFenceStatus", device, fence[0]));
    show("status", call("vkGetFenceStatus", device, fence[1]));
    show("any of both", call("vkWaitForFences", device, 2u, fence, 0u, uint64_t{1000000000}));
    HANDLE t = CreateThread(nullptr, 0, other, device, 0, nullptr);
    const ULONGLONG start = GetTickCount64();
    show("both", call("vkWaitForFences", device, 2u, fence, 1u, uint64_t{1000000000}));
    const ULONGLONG took = GetTickCount64() - start;
    show("after a second", took >= 980 && took < 2000);
    DWORD quick = 0;
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &quick);
    show("another thread need not wait", static_cast<int>(quick));
    show("reset", call("vkResetFences", device, 1u, fence));
    show("status", call("vkGetFenceStatus", device, fence[0]));

    FenceInfo none{9, nullptr, 0};
    show("semaphore", call("vkCreateSemaphore", device, &none, nullptr, &semaphore));
    PoolInfo pi{39, nullptr, 2, 0};
    show("pool", call("vkCreateCommandPool", device, &pi, nullptr, &pool));
    show("pool reset", call("vkResetCommandPool", device, pool, 0u));
    show("idle", call("vkDeviceWaitIdle", device));

    call("vkDestroyImageView", device, view, nullptr);
    call("vkDestroyImage", device, image, nullptr);
    call("vkDestroyFence", device, fence[0], nullptr);
    call("vkDestroyDevice", device, nullptr);  // with the rest still there
    device = nullptr;
    show("device again", call("vkCreateDevice", gpus[0], &made, nullptr, &device));
    call("vkDestroyDevice", device, nullptr);
    call("vkDestroyInstance", instance, nullptr);
}
