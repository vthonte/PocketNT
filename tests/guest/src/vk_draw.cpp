// Draws a triangle through pntvk.dll as a program would, copies the picture into memory, and reads it.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

using Handle = void*;
using H = uint64_t;

// A triangle, made by our own SPIR-V writer: its corners are (-0.6, 0.6), (0.6, 0.6), (0, -0.6), and it is red.
static const uint32_t kVertex[] = {
    0x7230203, 0x10000, 0x0, 0x1c, 0x0, 0x20011, 0x1, 0x6000b, 0x1, 0x4c534c47, 0x6474732e, 0x3035342e, 0x0, 0x3000e, 0x0, 0x1,
    0x7000f, 0x0, 0xc, 0x6e69616d, 0x0, 0x8, 0xa, 0x40047, 0x8, 0xb, 0x2a, 0x40047, 0xa, 0xb, 0x0, 0x20013,
    0x2, 0x20014, 0x3, 0x40015, 0x4, 0x20, 0x1, 0x30016, 0x5, 0x20, 0x40017, 0x6, 0x5, 0x4, 0x40020, 0x7,
    0x1, 0x4, 0x4003b, 0x7, 0x8, 0x1, 0x40020, 0x9, 0x3, 0x6, 0x4003b, 0x9, 0xa, 0x3, 0x30021, 0xb,
    0x2, 0x4002b, 0x4, 0xf, 0x0, 0x4002b, 0x4, 0x11, 0x1, 0x4002b, 0x5, 0x13, 0x3f19999a, 0x4002b, 0x5, 0x14,
    0x0, 0x4002b, 0x5, 0x16, 0xbf19999a, 0x4002b, 0x5, 0x1a, 0x3f800000, 0x50036, 0x2, 0xc, 0x0, 0xb, 0x200f8, 0xd,
    0x4003d, 0x4, 0xe, 0x8, 0x500aa, 0x3, 0x10, 0xe, 0xf, 0x500aa, 0x3, 0x12, 0xe, 0x11, 0x600a9, 0x5,
    0x15, 0x12, 0x13, 0x14, 0x600a9, 0x5, 0x17, 0x10, 0x16, 0x15, 0x600a9, 0x5, 0x18, 0x12, 0x13, 0x16,
    0x600a9, 0x5, 0x19, 0x10, 0x13, 0x18, 0x70050, 0x6, 0x1b, 0x17, 0x19, 0x14, 0x1a, 0x3003e, 0xa, 0x1b,
    0x100fd, 0x10038,
};
static const uint32_t kFragment[] = {
    0x7230203, 0x10000, 0x0, 0xd, 0x0, 0x20011, 0x1, 0x6000b, 0x1, 0x4c534c47, 0x6474732e, 0x3035342e, 0x0, 0x3000e, 0x0, 0x1,
    0x6000f, 0x4, 0xb, 0x6e69616d, 0x0, 0x6, 0x30010, 0xb, 0x7, 0x40047, 0x6, 0x1e, 0x0, 0x20013, 0x2, 0x30016,
    0x3, 0x20, 0x40017, 0x4, 0x3, 0x4, 0x40020, 0x5, 0x3, 0x4, 0x4003b, 0x5, 0x6, 0x3, 0x4002b, 0x3,
    0x7, 0x3f800000, 0x4002b, 0x3, 0x8, 0x0, 0x7002c, 0x4, 0x9, 0x7, 0x8, 0x8, 0x7, 0x30021, 0xa, 0x2,
    0x50036, 0x2, 0xb, 0x0, 0xa, 0x200f8, 0xc, 0x3003e, 0x6, 0x9, 0x100fd, 0x10038,
};

struct BufferInfo { uint32_t type; const void* next; uint32_t flags; uint64_t size; uint32_t usage, sharing, families; const uint32_t* family; };
struct ImageInfo {
    uint32_t type; const void* next; uint32_t flags, kind, format, width, height, depth, mips, layers, samples, tiling, usage, sharing, families;
    const uint32_t* family; uint32_t layout;
};
struct ViewInfo { uint32_t type; const void* next; uint32_t flags; H image; uint32_t kind, format, map[4], aspect, mip, mips, layer, layers; };
struct MemoryInfo { uint32_t type; const void* next; uint64_t size; uint32_t index; };
struct Needs { uint64_t size, alignment; uint32_t types; };
struct MemoryTypes { uint32_t count; struct { uint32_t flags, heap; } type[32]; uint32_t heaps; struct { uint64_t size; uint32_t flags; } heap[16]; };
struct FenceInfo { uint32_t type; const void* next; uint32_t flags; };
struct PoolInfo { uint32_t type; const void* next; uint32_t flags, family; };
struct ShaderInfo { uint32_t type; const void* next; uint32_t flags; size_t size; const uint32_t* code; };
struct Attachment { uint32_t flags, format, samples, load, store, stencil_load, stencil_store, before, after; };
struct Reference { uint32_t attachment, layout; };
struct Subpass {
    uint32_t flags, point, inputs; const Reference* input; uint32_t colors; const Reference *color, *resolve, *depth; uint32_t keeps; const uint32_t* keep;
};
struct PassInfo {
    uint32_t type; const void* next; uint32_t flags, attachments; const Attachment* attachment; uint32_t subpasses; const Subpass* subpass;
    uint32_t dependencies; const void* dependency;
};
struct FrameInfo { uint32_t type; const void* next; uint32_t flags; H pass; uint32_t views; const H* view; uint32_t width, height, layers; };
struct LayoutInfo { uint32_t type; const void* next; uint32_t flags, sets; const H* set; uint32_t ranges; const void* range; };
struct Stage { uint32_t type; const void* next; uint32_t flags, stage; H module; const char* name; const void* special; };
struct VertexInput { uint32_t type; const void* next; uint32_t flags, bindings; const void* binding; uint32_t attributes; const void* attribute; };
struct Assembly { uint32_t type; const void* next; uint32_t flags, topology, restart; };
struct View { float x, y, width, height, near_depth, far_depth; };
struct Rect { int32_t x, y; uint32_t width, height; };
struct Views { uint32_t type; const void* next; uint32_t flags, views; const View* view; uint32_t scissors; const Rect* scissor; };
struct Raster {
    uint32_t type; const void* next; uint32_t flags, clamp, discard, mode, cull, front, bias; float bias_constant, bias_clamp, bias_slope, line;
};
struct Samples { uint32_t type; const void* next; uint32_t flags, count, shading; float least; const uint32_t* mask; uint32_t coverage, one; };
struct BlendOne { uint32_t on, factors[6], write; };
struct Blend { uint32_t type; const void* next; uint32_t flags, logic, op, count; const BlendOne* one; float constants[4]; };
struct PipelineInfo {
    uint32_t type; const void* next; uint32_t flags, stages; const Stage* stage; const VertexInput* vertex; const Assembly* assembly;
    const void* tessellation; const Views* views; const Raster* raster; const Samples* samples; const void* depth; const Blend* blend;
    const void* dynamic; H layout, pass; uint32_t subpass; H base; int32_t base_index;
};
struct CommandsInfo { uint32_t type; const void* next; H pool; uint32_t level, count; };
struct BeginInfo { uint32_t type; const void* next; uint32_t flags; const void* inherit; };
struct PassBegin { uint32_t type; const void* next; H pass, frame; Rect area; uint32_t clears; const float* clear; };
struct Submit {
    uint32_t type; const void* next; uint32_t waits; const H* wait; const uint32_t* stage; uint32_t commands; const Handle* command;
    uint32_t signals; const H* signal;
};
struct ImageCopy { uint64_t offset; uint32_t row, rows, aspect, mip, layer, layers; int32_t x, y, z; uint32_t width, height, depth; };
struct BufferCopy { uint64_t from, to, size; };

using Fn = void (*)();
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

static Handle g_device, g_queue;
static MemoryTypes g_types;

static H memory_for(const Needs& needs, uint32_t flags) {
    H m = 0;
    for (uint32_t i = 0; i < g_types.count; ++i)
        if (needs.types >> i & 1 && (g_types.type[i].flags & flags) == flags) {
            MemoryInfo mi{5, nullptr, needs.size, i};
            if (call("vkAllocateMemory", g_device, &mi, nullptr, &m) == 0) return m;
        }
    return 0;
}

static H buffer(uint64_t size, uint32_t usage, H& memory) {
    H b = 0;
    BufferInfo bi{12, nullptr, 0, size, usage, 0, 0, nullptr};
    call("vkCreateBuffer", g_device, &bi, nullptr, &b);
    Needs needs{};
    call("vkGetBufferMemoryRequirements", g_device, b, &needs);
    memory = memory_for(needs, 2 | 4);  // the processor sees it, without flushing
    call("vkBindBufferMemory", g_device, b, memory, uint64_t{0});
    return b;
}

template <typename F>
static int submit(Handle commands, H fence, F record) {
    BeginInfo bi{42, nullptr, 1, nullptr};
    if (int r = call("vkBeginCommandBuffer", commands, &bi)) return r;
    record();
    if (int r = call("vkEndCommandBuffer", commands)) return r;
    Submit s{4, nullptr, 0, nullptr, nullptr, 1, &commands, 0, nullptr};
    if (int r = call("vkQueueSubmit", g_queue, 1u, &s, fence)) return r;
    if (int r = call("vkWaitForFences", g_device, 1u, &fence, 1u, uint64_t{5000000000})) return r;
    return call("vkResetFences", g_device, 1u, &fence);
}

static void pixel(const char* what, const uint8_t* p) { std::printf("%s: %d,%d,%d,%d\n", what, p[0], p[1], p[2], p[3]); }

int main() {
    HMODULE icd = nullptr;
#ifdef __x86_64__
    icd = LoadLibraryW(L"pntvk64.dll");  // beside the one for ARM64
#endif
    if (!icd) icd = LoadLibraryW(L"pntvk.dll");
    g_proc = reinterpret_cast<decltype(g_proc)>(reinterpret_cast<void*>(GetProcAddress(icd, "vk_icdGetInstanceProcAddr")));
    if (!g_proc) return std::puts("no pntvk.dll"), 1;
    Handle instance = nullptr, gpus[8] = {};
    uint32_t n = 8;
    if (call("vkCreateInstance", nullptr, nullptr, &instance) || call("vkEnumeratePhysicalDevices", instance, &n, gpus) || !n)
        return std::puts("gpu: none"), 0;
    call("vkGetPhysicalDeviceMemoryProperties", gpus[0], &g_types);
    // One queue, and nothing else.
    const float first = 1;
    struct { uint32_t type; const void* next; uint32_t flags, family, count; const float* order; } queue{2, nullptr, 0, 0, 1, &first};
    struct {
        uint32_t type; const void* next; uint32_t flags, queues; const void* queue; uint32_t layers; const void* layer; uint32_t more; const void* names;
        const void* features;
    } made{3, nullptr, 0, 1, &queue, 0, nullptr, 0, nullptr, nullptr};
    show("device", call("vkCreateDevice", gpus[0], &made, nullptr, &g_device));
    if (!g_device) return 2;
    call("vkGetDeviceQueue", g_device, 0u, 0u, &g_queue);
    show("queue", g_queue != nullptr);

    constexpr uint32_t kSize = 64;
    H image = 0, view = 0, pass = 0, frame = 0, layout = 0, vertex = 0, fragment = 0, pipeline = 0, pool = 0, fence = 0;
    ImageInfo ii{14, nullptr, 0, 1, 37, kSize, kSize, 1, 1, 1, 1, 0, 0x10 | 1, 0, 0, nullptr, 0};
    call("vkCreateImage", g_device, &ii, nullptr, &image);
    Needs needs{};
    call("vkGetImageMemoryRequirements", g_device, image, &needs);
    H image_memory = memory_for(needs, 0);
    show("image", call("vkBindImageMemory", g_device, image, image_memory, uint64_t{0}));
    ViewInfo vi{15, nullptr, 0, image, 1, 37, {}, 1, 0, 1, 0, 1};
    show("view", call("vkCreateImageView", g_device, &vi, nullptr, &view));

    Attachment at{0, 37, 1, 1, 0, 2, 1, 0, 6};  // cleared, kept, and ready to be copied from
    Reference color{0, 2};
    Subpass sub{0, 0, 0, nullptr, 1, &color, nullptr, nullptr, 0, nullptr};
    PassInfo pass_info{38, nullptr, 0, 1, &at, 1, &sub, 0, nullptr};
    show("pass", call("vkCreateRenderPass", g_device, &pass_info, nullptr, &pass));
    sub.depth = &color;
    H none = 0;
    show("pass with depth", call("vkCreateRenderPass", g_device, &pass_info, nullptr, &none));
    FrameInfo fi{37, nullptr, 0, pass, 1, &view, kSize, kSize, 1};
    show("frame", call("vkCreateFramebuffer", g_device, &fi, nullptr, &frame));
    LayoutInfo li{30, nullptr, 0, 0, nullptr, 0, nullptr};
    show("layout", call("vkCreatePipelineLayout", g_device, &li, nullptr, &layout));
    ShaderInfo vs{16, nullptr, 0, sizeof kVertex, kVertex}, fs{16, nullptr, 0, sizeof kFragment, kFragment};
    show("vertex shader", call("vkCreateShaderModule", g_device, &vs, nullptr, &vertex));
    show("fragment shader", call("vkCreateShaderModule", g_device, &fs, nullptr, &fragment));

    Stage stages[2] = {{18, nullptr, 0, 1, vertex, "main", nullptr}, {18, nullptr, 0, 16, fragment, "main", nullptr}};
    VertexInput input{19, nullptr, 0, 0, nullptr, 0, nullptr};
    Assembly assembly{20, nullptr, 0, 3, 0};
    View whole{0, 0, kSize, kSize, 0, 1};
    Rect left{0, 0, kSize / 2 + 4, kSize};  // nothing is drawn to the right of it
    Views views{22, nullptr, 0, 1, &whole, 1, &left};
    Raster raster{23, nullptr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    Samples samples{24, nullptr, 0, 1, 0, 0, nullptr, 0, 0};
    BlendOne one{0, {}, 15};
    Blend blend{26, nullptr, 0, 0, 0, 1, &one, {}};
    PipelineInfo pi{28, nullptr, 0, 2, stages, &input, &assembly, nullptr, &views, &raster, &samples, nullptr, &blend, nullptr, layout, pass, 0, 0, -1};
    show("pipeline", call("vkCreateGraphicsPipelines", g_device, H{0}, 1u, &pi, nullptr, &pipeline));
    one.on = 1;
    show("pipeline that blends", call("vkCreateGraphicsPipelines", g_device, H{0}, 1u, &pi, nullptr, &none));

    PoolInfo pool_info{39, nullptr, 2, 0};
    call("vkCreateCommandPool", g_device, &pool_info, nullptr, &pool);
    Handle commands = nullptr;
    CommandsInfo ci{40, nullptr, pool, 0, 1};
    show("commands", call("vkAllocateCommandBuffers", g_device, &ci, &commands));
    FenceInfo none_yet{8, nullptr, 0};
    call("vkCreateFence", g_device, &none_yet, nullptr, &fence);

    show("drawn", submit(commands, fence, [&] {
        const float blue[4] = {0, 0, 1, 1};
        PassBegin pb{43, nullptr, pass, frame, {0, 0, kSize, kSize}, 1, blue};
        call("vkCmdBeginRenderPass", commands, &pb, 0u);
        call("vkCmdBindPipeline", commands, 0u, pipeline);
        call("vkCmdDraw", commands, 3u, 1u, 0u, 0u);
        call("vkCmdEndRenderPass", commands);
    }));

    // The whole picture, and behind it a part of it, in rows that are longer than it.
    constexpr uint64_t kBytes = kSize * kSize * 4, kPart = kBytes, kAll = kBytes + 40 * 8 * 4;
    H memory[2] = {}, a = buffer(kAll, 3, memory[0]), b = buffer(kAll, 3, memory[1]);
    void* p = nullptr;
    show("mapped", call("vkMapMemory", g_device, memory[0], uint64_t{0}, kAll, 0u, &p));
    if (!p) return 3;
    std::memset(p, 7, kAll);
    call("vkUnmapMemory", g_device, memory[0]);
    show("picture copied", submit(commands, fence, [&] {
        ImageCopy copies[2] = {{0, 0, 0, 1, 0, 0, 1, 0, 0, 0, kSize, kSize, 1}, {kPart, 40, 0, 1, 0, 0, 1, 28, 32, 0, 16, 8, 1}};
        call("vkCmdCopyImageToBuffer", commands, image, 6u, a, 2u, copies);
    }));
    show("buffer copied", submit(commands, fence, [&] {
        BufferCopy all{0, 0, kAll};
        call("vkCmdCopyBuffer", commands, a, b, 1u, &all);
    }));
    show("mapped", call("vkMapMemory", g_device, memory[1], uint64_t{0}, kAll, 0u, &p));
    const auto* seen = static_cast<const uint8_t*>(p);
    const auto at_pixel = [&](uint32_t x, uint32_t y) { return seen + (y * kSize + x) * 4; };
    pixel("center", at_pixel(32, 32));
    pixel("corner", at_pixel(0, 0));
    pixel("above it", at_pixel(32, 4));
    pixel("below it", at_pixel(32, 60));
    pixel("right of the scissor", at_pixel(37, 40));
    pixel("part, left", seen + kPart + 7 * 40 * 4);
    pixel("part, right", seen + kPart + (7 * 40 + 15) * 4);
    pixel("part, between rows", seen + kPart + 20 * 4);
    call("vkUnmapMemory", g_device, memory[1]);

    call("vkDestroyCommandPool", g_device, pool, nullptr);  // and its commands
    call("vkDestroyPipeline", g_device, pipeline, nullptr);
    call("vkDestroyFramebuffer", g_device, frame, nullptr);
    call("vkDestroyDevice", g_device, nullptr);  // with the rest still there
    call("vkDestroyInstance", instance, nullptr);
    std::puts("done");
}
