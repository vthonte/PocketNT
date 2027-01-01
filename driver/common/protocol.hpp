// How the user-mode display driver (driver/umd, a Windows DLL) talks to the process that has
// the phone's Vulkan driver (driver/gpu), and to the kernel in between.
//
// Commands go through a ring in shared memory. Everything the processor writes for the GPU or
// reads from it (vertices, constants, textures on their way) is in arenas: Vulkan memory that is
// mapped in both processes. The driver hands out pieces of them itself, and takes a piece back
// once the GPU has finished the submission that used it last.
#pragma once
#include <stdint.h>

namespace gpu {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

constexpr u32 kRingSize = 16u << 20;   // a power of two; the ring follows the header's page
constexpr u32 kHeader = 4096;
constexpr u32 kGpuAdapter = 0x40000080;  // the kernel's handle of the adapter
constexpr int kSocketFd = 3, kRingFd = 4;  // what the Vulkan process gets from the kernel; 0 to 2 are the usual ones
constexpr u32 kArenaTail = 65536;        // the end of an arena stays free: constants are bound 64 KB at a time

struct Place {  // memory in an arena
    u32 arena = 0, offset = 0;
};

constexpr u32 kDirectSlots = 3;
// A frame that went to the display directly. It lies behind the memory that a copy would be in (kDirectTail in what the driver tells
// of that), for the present of that memory.
struct DirectFrame {
    u32 serial;         // the submission that draws it; 0: the memory has a copy
    u32 swap_id, slot;
    Place at;           // where the copy would be
    u32 pitch, width, height;
};
constexpr u32 kDirectTail = 0x80000000;
constexpr u32 direct_tail(u32 bytes) { return (bytes + 63) & ~63u; }

struct Header {
    volatile u32 head;       // bytes written, ever
    volatile u32 tail;       // bytes read, ever
    volatile u32 completed;  // the last submission the GPU has finished
    volatile u32 sleeping;   // the reader waits for a wake
    volatile u32 waiting;    // somebody waits for `completed`
    volatile u32 lost;       // the reader is gone, or could not start
    volatile u32 ready;
    volatile u32 submitted;  // the last submission that was given to the GPU
    u32 max_samples;         // bits: 2, 4, 8
    u32 level_11_1;          // the GPU has what feature level 11.1 asks for
    u64 timestamp_frequency;
    u8 formats[192];         // Features of each DXGI format
    u32 wireframe;           // it draws only the edges of triangles if told so
    u32 loads;               // shaders can read what they write to whatever its format
    volatile u32 answers, answer;  // Remote: how many arenas were asked for and answered, and the number of the last one or 0
    // Frames that go to the display without a copy that the processor can read (DirectPresentCmd).
    volatile u32 direct_present;   // the GPU process can do it
    volatile u32 direct_swap_id;   // the images to present to, or 0: with a copy, as always
    volatile u32 direct_width, direct_height;
    volatile u32 direct_want, direct_have;  // the kernel asks for a copy after all: of direct_read
    DirectFrame direct_read;
};
enum Features : u8 { Sampled = 1, Target = 2, Blendable = 4, Depth = 8, Vertex = 16, Storage = 32, NoBuffers = 64, Filtered = 128 };

// D3DKMTEscape on the GPU adapter: driver-private data for the kernel.
struct Escape {
    static constexpr u32 kMagic = 0x47544E50;  // "PNTG"
    enum : u32 { Connect = 1, AddArena, Wake, Wait, Known, Shown };
    u32 magic, op;
    u32 a, b;   // AddArena: kind, and out its number. Wait: the submission, milliseconds. Known: a shared allocation, and out
                // whether a device or a handle still holds it. Shown: waits up to a microseconds (~0: as long as it takes) until the
                // kernel has read every frame presented, and out for how many microseconds the last one has been in its window
    u64 p;      // Connect: out the ring's address. AddArena: size, and out its address
};

// The kernel to the Vulkan process, on their socket; the answer comes with the arena's descriptor.
struct ArenaRequest {
    u32 kind, pad;
    u64 size;
};
// Where the Vulkan process is outside of the virtual machine that Windows is in (macos/): the shared memory is in files that
// both have mapped, and this goes through a stream. Info is answered with the DeviceInfo. Otherwise what comes back are single
// bytes, each of which only says that something in the header has changed.
struct Remote {
    enum : u32 { Ring, Wake, Arena, Info };
    u32 what, kind;
    u64 size;
    char file[48];
};
enum ArenaKind : u32 {
    Upload,      // write-combined: fast to write, slow to read
    Readback,    // cached
    DirectSwap,  // Android AHardwareBuffer triple-buffered swapchain: size = (width << 32) | height
};


enum class Op : u32 {
    Pad, Flush, Present, Context,
    CreateImage, DestroyImage, CreateBuffer, MoveBuffer, DestroyBuffer, CreateView, DestroyView, CreateShader, DestroyShader, CreateLayout,
    DestroyLayout, CreateBlend, DestroyBlend, CreateDepth, DestroyDepth, CreateRaster, DestroyRaster, CreateSampler, DestroySampler,
    ImageUpload, ImageReadback, CopyBuffer, CopyImage, Resolve, GenerateMips,
    VertexBuffers, IndexBuffer, Topology, Layout, Shader, Constants, Textures, Samplers, Targets, ComputeUavs, Viewports, Scissors, Blend,
    DepthState, Raster, StreamTargets,
    ClearTarget, ClearDepth, ClearUav, ClearRects, Draw, DrawIndexed, DrawIndirect, Dispatch, DispatchIndirect, DrawAuto, BeginQuery, EndQuery, Predicate,
    CreateQuery, DestroyQuery, CopyCount, DirectPresent,
};

struct Command {
    Op op;
    u32 size;  // with this header, a multiple of 8
};

// Objects are numbered by the driver, each kind on its own; number 0 is none.
struct FlushCmd : Command { u32 serial, pad; };
struct ContextCmd : Command { u32 id, end; };
struct ObjectCmd : Command { u32 id, value; };
struct PresentCmd : Command { u32 image, layer; Place to; u32 pitch, width, height, pad; };
struct DirectPresentCmd : Command { u32 image, layer, width, height, slot, swap_id; };
struct ImageCmd : Command {
    u32 id, format, dimension;  // 1 to 3
    u32 width, height, depth, mips, layers, samples, bind, misc, pad;
};
struct BufferCmd : Command { u32 id, size_bytes; Place at; u32 bind, stride; };
enum class ViewKind : u32 { Texture, Target, Depth, Uav };
struct ViewCmd : Command {
    u32 id, resource;
    ViewKind kind;
    u32 format, dimension;  // dxbc::Dim
    u32 first, count;       // elements of a buffer; first layer and layers of an image (or depth slices)
    u32 mip, mips, flags;   // Uav flags: 1 raw, 2 append, 4 counter; Depth flags: 1 and 2 read-only
    Place counter;
    u32 swizzle;            // Texture: what red, green, blue and alpha read as, a byte each: 0 themselves, 1 nought, 2 one, 3 to 6 red to alpha
};
struct ShaderCmd : Command { u32 id, words, so_count, raster_stream; u32 so_stride[4]; /* code, then the stream output entries */ };
struct StreamEntry { u8 stream, reg, first, count, slot, pad[3]; u32 offset; };
struct LayoutElement { u32 slot, offset, format, per_instance, step, reg; };
struct LayoutCmd : Command { u32 id, count; /* elements */ };
struct BlendTarget { u32 enable, src, dst, op, src_alpha, dst_alpha, op_alpha, mask; };
struct BlendCmd : Command { u32 id, coverage, logic /* 0, or the operation and 1 */, pad; BlendTarget target[8]; };
struct StencilFace { u32 fail, depth_fail, pass, func; };
struct DepthCmd : Command { u32 id, enable, write, func, stencil, read_mask, write_mask, pad; StencilFace front, back; };
struct RasterCmd : Command { u32 id, fill, cull, ccw; int32_t bias; float clamp, slope; u32 depth_clip, scissor, multisample, line_aa, forced /* samples */; };
struct SamplerCmd : Command { u32 id, filter, address[3]; float lod_bias; u32 anisotropy, func; float border[4], min_lod, max_lod; };
struct TransferCmd : Command {
    u32 image, mip, layer;
    u32 x, y, z, w, h, d;
    Place at;
    u32 row_pitch, slice_pitch, pad;
};
struct CopyBufferCmd : Command { u32 to, from; u32 to_offset, from_offset, bytes, pad; Place place; /* when from is 0 */ };
struct CopyImageCmd : Command { u32 to, to_mip, to_layer, x, y, z, from, from_mip, from_layer, fx, fy, fz, w, h, d, format; };
struct VertexBuffer { u32 buffer, stride, offset; };
struct VertexBuffersCmd : Command { u32 start, count; /* VertexBuffer, padded */ };
struct IndexBufferCmd : Command { u32 buffer, format, offset, pad; };
struct BindCmd : Command { u32 stage, start, count, parts; /* numbers, padded; with parts, for each the first byte of a constant buffer */ };
struct TargetsCmd : Command { u32 target[8], depth, uav_start, uav_count, pad; u32 uav[64], counts[64]; };
struct UavsCmd : Command { u32 start, count; u32 uav[64], counts[64]; };
struct ViewportsCmd : Command { u32 count, pad; float v[16][6]; };
struct ScissorsCmd : Command { u32 count, pad; int32_t r[16][4]; };
struct BlendStateCmd : Command { u32 id, mask; float factor[4]; };
struct StreamTargetsCmd : Command { u32 buffer[4], offset[4]; Place counter[4]; };
struct ClearCmd : Command { u32 view, flags; union { float f[4]; u32 u[4]; }; };  // flags: Depth 1 and stencil 2; UAVs: 1 as numbers
struct ClearRectsCmd : Command { ClearCmd all; /* of a depth buffer too, by its flags */ u32 count, pad; /* left, top, right, bottom of each */ };
struct DrawCmd : Command { u32 count, instances, start; int32_t base; u32 first_instance, pad; };
struct IndirectCmd : Command { u32 buffer, offset, indexed, pad; };
struct DispatchCmd : Command { u32 x, y, z, pad; };
struct QueryCmd : Command { u32 id, type; Place result; };  // CreateQuery and EndQuery say where the result goes
struct CopyCountCmd : Command { u32 to, offset; Place counter; };

enum class QueryType : u32 { Occlusion, OcclusionAny, Timestamp, Statistics, StreamOut };

// A query's result in its arena.
struct QueryResult {
    volatile u64 value[11];
};

// What the Vulkan backend says of the phone's GPU, for Windows programs that ask which
// graphics hardware is there (DXGI, D3DKMT, SMBIOS consumers). `pntgpu --info` sends this
// over its output socket; it holds no pointers and is shared between Android and the kernel.
struct DeviceInfo {
    static constexpr u32 kMagic = 0x494E4650;  // "PNFI"
    static constexpr u32 kVersion = 1;
    static constexpr u32 kMaxHeaps = 8;
    static constexpr u32 kHeapDeviceLocal = 1;  // VkMemoryHeap::flags
    static constexpr u32 kHeapMultiInstance = 2;
    static constexpr u32 kHeapHostVisible = 0x100;  // set here: some memory type in the heap is host visible

    u32 magic = kMagic;
    u32 version = kVersion;
    u32 valid = 0;  // 1: the fields below came from a Vulkan physical device
    char deviceName[128] = {};
    u32 vendorId = 0, deviceId = 0, deviceType = 0;
    u32 apiVersion = 0, driverVersion = 0;
    u32 driverId = 0;
    char driverName[64] = {}, driverInfo[64] = {};
    u8 deviceUuid[16] = {}, driverUuid[16] = {};
    u32 maxImageDimension2D = 0, maxComputeWorkGroupInvocations = 0, maxVertexInputBindings = 0;
    u32 featureFlags = 0;  // Vulkan features, in the order of the bits set by --info
    u32 heapCount = 0, hasMemoryBudget = 0;
    struct Heap {
        u64 size = 0, budget = 0, usage = 0;
        u32 flags = 0;
        u32 reserved = 0;
    } heaps[kMaxHeaps] = {};
};

}  // namespace gpu
