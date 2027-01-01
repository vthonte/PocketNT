// Direct3D 9 on the phone's GPU: the driver interface that d3d9.dll calls (d3dumddi.h, as Microsoft documents it), as the same
// commands that the driver for Direct3D 10 and later sends (main.cpp). The runtime has made shaders of the fixed functions
// already. What else Direct3D 9 has as states becomes a part of the shaders here (sm9.hpp).
#include <windows.h>
#include <d3d9types.h>
#include <d3d9caps.h>
#include <math.h>
#include <string.h>

#include <map>
#include <vector>

#include "client.hpp"
#include "shared.hpp"
#include "sm9.hpp"

namespace {

// ---- formats ----

// What a view's red, green, blue and alpha read as: ViewCmd::swizzle.
constexpr u32 swizzle(u32 r, u32 g, u32 b, u32 a) { return r | g << 8 | b << 16 | a << 24; }
enum { k0 = 1, k1, kR, kG, kB, kA };
constexpr u32 kPlain = 0, kNoAlpha = swizzle(0, 0, 0, k1), kGray = swizzle(kR, kR, kR, k1), kGrayAlpha = swizzle(kR, kR, kR, kG),
              kOne = swizzle(kR, k1, k1, k1), kTwo = swizzle(kR, kG, k1, k1), kSwapped = swizzle(kB, kG, kR, kA);

// D3DDDIFORMAT, and what of FORMATOP it can do.
enum : u32 {
    OpTexture = 7,  // also of volumes and cubes
    OpTarget = 0x18, OpDepth = 0xC0, OpDisplay = 0xC00, OpFromYuv = 0x2000, OpPlain = 0x4000, OpSrgbRead = 0x8000, OpNoFilter = 0x40000,
    OpArgbGroup = 0x80000, OpSrgbWrite = 0x100000, OpNoBlend = 0x200000, OpMips = 0x400000, OpVertexTexture = 0x800000,
};
constexpr u32 kColorOps = OpTexture | OpTarget | OpPlain | OpMips | OpVertexTexture, kTextureOps = OpTexture | OpPlain | OpVertexTexture;
constexpr u32 four(char a, char b, char c, char d) { return u32(a) | u32(b) << 8 | u32(c) << 16 | u32(d) << 24; }
struct Form {
    u32 name;
    u8 dxgi, srgb;
    u32 swizzle, ops;
};
constexpr Form kForms[] = {
    {D3DFMT_X8R8G8B8, 88, 93, kNoAlpha, kColorOps | OpDisplay | OpFromYuv | OpSrgbRead | OpSrgbWrite | OpArgbGroup},
    {D3DFMT_R5G6B5, 85, 0, kNoAlpha, kColorOps | OpDisplay | OpFromYuv | OpArgbGroup},
    {D3DFMT_A8R8G8B8, 87, 91, kPlain, kColorOps | OpFromYuv | OpSrgbRead | OpSrgbWrite | OpArgbGroup},
    {D3DFMT_A8B8G8R8, 28, 29, kPlain, kColorOps | OpFromYuv | OpSrgbRead | OpSrgbWrite | OpArgbGroup},
    {D3DFMT_X8B8G8R8, 28, 29, kNoAlpha, kColorOps | OpSrgbRead | OpSrgbWrite | OpArgbGroup},
    {D3DFMT_A1R5G5B5, 86, 0, kPlain, kColorOps | OpFromYuv | OpArgbGroup},
    {D3DFMT_X1R5G5B5, 86, 0, kNoAlpha, kColorOps | OpFromYuv | OpArgbGroup},
    {D3DFMT_A4R4G4B4, 115, 0, kPlain, kColorOps},
    {D3DFMT_X4R4G4B4, 115, 0, kNoAlpha, kColorOps},
    {D3DFMT_A2B10G10R10, 24, 0, kPlain, kColorOps | OpFromYuv | OpArgbGroup},
    {D3DFMT_A2R10G10B10, 24, 0, kSwapped, kTextureOps},
    {D3DFMT_A16B16G16R16, 11, 0, kPlain, kColorOps | OpFromYuv | OpArgbGroup},
    {D3DFMT_G16R16, 35, 0, kTwo, kColorOps},
    {D3DFMT_A16B16G16R16F, 10, 0, kPlain, kColorOps | OpFromYuv | OpArgbGroup},
    {D3DFMT_G16R16F, 34, 0, kTwo, kColorOps},
    {D3DFMT_R16F, 54, 0, kOne, kColorOps},
    {D3DFMT_A32B32G32R32F, 2, 0, kPlain, kColorOps},
    {D3DFMT_G32R32F, 16, 0, kTwo, kColorOps},
    {D3DFMT_R32F, 41, 0, kOne, kColorOps},
    {D3DFMT_L8, 61, 0, kGray, kColorOps},
    {D3DFMT_A8L8, 49, 0, kGrayAlpha, kTextureOps},
    {D3DFMT_L16, 56, 0, kGray, kColorOps},
    {D3DFMT_A8, 65, 0, kPlain, kTextureOps},
    {D3DFMT_V8U8, 51, 0, kTwo, kTextureOps},
    {D3DFMT_Q8W8V8U8, 31, 0, kPlain, kTextureOps},
    {D3DFMT_V16U16, 37, 0, kTwo, kTextureOps},
    {D3DFMT_Q16W16V16U16, 13, 0, kPlain, kTextureOps},
    {D3DFMT_DXT1, 71, 72, kPlain, OpTexture | OpSrgbRead | OpVertexTexture},
    {D3DFMT_DXT2, 74, 75, kPlain, OpTexture | OpSrgbRead | OpVertexTexture},
    {D3DFMT_DXT3, 74, 75, kPlain, OpTexture | OpSrgbRead | OpVertexTexture},
    {D3DFMT_DXT4, 77, 78, kPlain, OpTexture | OpSrgbRead | OpVertexTexture},
    {D3DFMT_DXT5, 77, 78, kPlain, OpTexture | OpSrgbRead | OpVertexTexture},
    {four('A', 'T', 'I', '1'), 80, 0, swizzle(kR, k0, k0, k1), OpTexture},
    {four('A', 'T', 'I', '2'), 83, 0, swizzle(kG, kR, k1, k1), OpTexture},
    {D3DFMT_D24S8, 45, 0, kPlain, OpDepth},
    {D3DFMT_D24X8, 45, 0, kPlain, OpDepth},
    {D3DFMT_D16, 55, 0, kPlain, OpDepth},
    {D3DFMT_D16_LOCKABLE, 55, 0, kPlain, OpDepth},
    {D3DFMT_D32F_LOCKABLE, 40, 0, kPlain, OpDepth},
};
const Form* form_of(u32 name) {
    for (auto& f : kForms)
        if (f.name == name) return &f;
    return nullptr;
}

// ---- the interface's structures ----

struct SurfaceInfo { UINT width, height, depth; const void* memory; UINT row, slice; };
struct CreateResourceArgs {  // D3DDDIARG_CREATERESOURCE2
    UINT format, pool, samples, quality;
    const SurfaceInfo* surfaces;
    UINT count, levels, fvf, source, refresh[2];
    HANDLE resource;
    UINT flags, rotation;
};
enum : u32 {  // D3DDDI_RESOURCEFLAGS
    FTarget = 1, FDepth = 2, FDynamic = 4, FAutoMips = 0x10, FShared = 0x800, FPrimary = 0x8000, FTexture = 0x10000, FCube = 0x20000, FVolume = 0x40000,
    FVertices = 0x80000, FIndices = 0x100000,
};
struct OpenResourceArgs { UINT count; const OpenedAllocation* infos; UINT kernel; const void* data; UINT size; HANDLE resource; };
struct LockArgs {
    HANDLE resource;
    UINT sub;
    union { struct { UINT offset, size; } range; RECT area; struct { UINT left, top, right, bottom, front, back; } box; };
    void* data;
    UINT row, slice, flags;
};
enum : u32 { LReadOnly = 1, LWriteOnly = 2, LNoOverwrite = 4, LDiscard = 8, LRange = 0x10, LArea = 0x20, LBox = 0x40, LNotifyOnly = 0x80 };
struct UnlockArgs { HANDLE resource; UINT sub, flags; };
struct BltArgs { HANDLE from; UINT from_sub; RECT from_rect; HANDLE to; UINT to_sub; RECT to_rect; UINT key, flags; };
struct VolBltArgs { HANDLE to, from; UINT x, y, z; struct { UINT left, top, right, bottom, front, back; } box; };
struct BufBltArgs { HANDLE to, from; UINT offset; struct { UINT offset, size; } range; };
struct TexBltArgs { HANDLE to, from; UINT face; POINT at; RECT rect; };
struct ColorFillArgs { HANDLE resource; UINT sub; RECT rect; UINT color; };
struct StageStateArgs { UINT stage, state, value; };
struct StateArgs { UINT state, value; };
struct ConstArgs { UINT first, count; };
struct StreamArgs { UINT stream; HANDLE buffer; UINT offset, stride; };
struct StreamUmArgs { UINT stream, stride; };
struct FreqArgs { UINT stream, divider; };
struct IndicesArgs { HANDLE buffer; UINT stride; };
struct DrawArgs { UINT type, start, count; };
struct DrawIndexedArgs { UINT type; INT base; UINT least, vertices, start, count; };
struct DrawIndexed2Args { UINT type; INT base; UINT least, vertices, start, count; };  // base and start in bytes
struct ClearArgs { UINT flags, color; float depth; UINT stencil; };
struct ShaderArgs { UINT size; HANDLE shader; };
struct DeclArgs { UINT count; HANDLE decl; };
struct ViewportArgs { UINT x, y, w, h; };
struct RangeArgs { float least, most; };
struct PlaneArgs { UINT index; float plane[4]; };
struct TargetArgs { UINT index; HANDLE resource; UINT sub; };
struct CreateQueryArgs { UINT kind; HANDLE query; };
struct IssueArgs { HANDLE query; UINT flags; };
struct QueryDataArgs { HANDLE query; void* data; };
struct MipArgs { HANDLE resource; UINT filter; };
struct PresentSource { HANDLE resource; UINT sub; };
struct PresentArgs { const PresentSource* from; UINT count; HANDLE to; UINT to_sub, flags, interval; };
struct DisplayModeArgs { HANDLE resource; UINT sub; };
struct ResidencyArgs { const HANDLE* resources; UINT* status; UINT count; };
struct CapsArgs { UINT type; void *info, *data; UINT size; };
struct CreateDeviceArgs {
    HANDLE device;
    UINT interface_version, version;
    void* const* kernel;
    void* commands; UINT commands_size; void* allocations; UINT allocations_size; void* patches; UINT patches_size;
    void** funcs;
    UINT flags;
};
struct AdapterFuncs { void *caps, *create_device, *close; };
struct OpenAdapterArgs { HANDLE adapter; UINT interface_version, version; const void* callbacks; AdapterFuncs* funcs; UINT driver_version; };
struct PresentCallbackArgs {  // D3DDDICB_PRESENT
    UINT from, to;
    HANDLE context;
    UINT count;
    HANDLE more[64];
    UINT *more_from, *more_to;
    UINT size;
    void* data;
    BOOLEAN composition;
    BOOL override_interval;
    UINT interval;
};

// ---- objects ----

struct SystemPart { u8* memory; u32 row, slice; };
struct Waiting { u32 sub, serial, bytes, rows, row, x, y; Slice from; };  // a picture on its way to the program's memory
struct ViewOf { u32 id, sub; bool srgb; };
struct Texture9 {
    HANDLE runtime = nullptr;
    const Form* form = nullptr;
    u32 id = 0, flags = 0;
    bool buffer = false, system = false;
    u32 bytes = 0;                       // of a buffer
    u32 width = 1, height = 1, depth = 1, mips = 1, layers = 1, samples = 1;
    std::vector<SystemPart> parts;       // of a resource in the program's memory
    std::vector<Waiting> waiting;
    Slice memory;                        // a buffer's; of a texture that is locked, all its levels
    u32 busy = 0, written = 0;           // the last submission that reads a buffer, and that writes to it
    std::vector<u8> fresh;               // by subresource: `memory` has what the image has
    LockArgs locked{};
    std::vector<ViewOf> views, targets, singles;  // of all; to draw on; of one subresource
    Texture9* plain = nullptr;           // one sample, in a format that can be shown
    Surface* surface = nullptr;
    UINT opened = 0;
    bool shared = false;

    struct Part { u32 offset, w, h, d, row, slice, rows; };
    Part part(u32 sub) const {
        const u32 mip = sub % mips;
        const auto f = format_info(form->dxgi);
        auto of = [&](u32 m) {
            Part p{0, max_u(1, width >> m), max_u(1, height >> m), max_u(1, depth >> m), 0, 0, 0};
            p.row = ((p.w + f.block - 1) / f.block * f.bytes + 63) & ~63u;
            p.rows = (p.h + f.block - 1) / f.block;
            p.slice = p.rows * p.row;
            return p;
        };
        u32 at = 0, all = 0;
        for (u32 m = 0; m < mips; ++m) {
            if (m == mip) at = all;
            const Part p = of(m);
            all += p.slice * p.d;
        }
        Part p = of(mip);
        p.offset = at + sub / mips * all;
        return p;
    }
    u32 size() const {
        const Part last = part(mips * layers - 1);
        return last.offset + last.slice * last.d;
    }
    bool deep() const { return form && form->ops & OpDepth; }
};
struct Shader9 {
    sm9::Shader s;
    std::map<sm9::VertexKey, u32> vertex;
    std::map<sm9::PixelKey, u32> pixel;
};
struct Layout9 { const Shader9* shader; u32 divider[16]; u32 id; u8 kinds[16]; u32 streams, instanced; };
struct Decl9 {
    std::vector<D3DVERTEXELEMENT9> elements;
    bool transformed = false;
    std::vector<sm9::Passed> passed;     // of vertices in window coordinates
    std::map<std::pair<u32, u32>, u32> shaders;  // for those, by what the pixel shader reads and which coordinates each stage has
    std::vector<Layout9> layouts;
};
struct Query9 { u32 id, kind, serial; Slice result; bool ended; };
struct Stream9 { Texture9* buffer; const u8* memory; u32 offset, stride, divider; };

enum : u32 { DTargets = 1, DShaders = 2, DRaster = 4, DDepth = 8, DBlend = 16, DView = 32, DTextures = 64, DSamplers = 128, DVertexConstants = 256, DPixelConstants = 512, DVertexOwn = 1024, DPixelOwn = 2048, DAll = 0xFFF };
enum StageNumber { PS, VS, GS };
constexpr u32 kSamplers = 20;            // 16 of pixel shaders, 4 of vertex shaders

struct Device9 {
    Client* client;
    u32 context;
    HANDLE runtime;
    void* kernel[16];                    // D3DDDI_DEVICECALLBACKS, those in use
    HANDLE present = nullptr;
    Pace pace{};

    u32 dirty = DAll;
    u32 rs[256] = {};
    u32 stage[kSamplers][40] = {};
    Texture9* textures[kSamplers] = {};
    Texture9* targets[4] = {};
    u32 target_subs[4] = {};
    Texture9* depth = nullptr;
    Shader9 *vs = nullptr, *ps = nullptr, *flat = nullptr;
    Decl9* decl = nullptr;
    Stream9 streams[16] = {};
    Texture9* indices = nullptr;
    const u8* index_memory = nullptr;
    u32 index_size = 2;
    ViewportArgs viewport{};
    RangeArgs range{0, 1};
    RECT scissor{};
    float winfo[2] = {1, 1};
    float planes[6][4] = {};
    float constants[2][256][4] = {};     // of pixel and of vertex shaders
    int ints[2][16][4] = {}, bools[2][16] = {};
    u32 sent[2] = {};                    // how many of the constants the GPU has
    const Shader9* sent_for[2] = {};     // whose own constants are among them

    // What the commands have set last.
    struct Current {
        u32 shader[3], layout, topology, raster, depth, stencil_ref, blend, blend_mask, factor, targets[5], textures[2][16], samplers[2][16];
        VertexBuffer streams[16];
        u32 index, index_format;
        float view[6];
        int scissor[4];
        bool constants[3];
    } cur;
    u32 buffers[3][2] = {};              // for the constants of each stage: the program's, and ours
    u32 stream_buffer = 0, more_streams[16] = {}, index_buffer = 0, quad_buffer = 0;
    u32 quad_shaders[2] = {}, quad_samplers[2] = {}, quad_states[3] = {};
    std::map<std::vector<u32>, u32> blends, depths, rasters, samplers;
    std::map<u32, u32> geometry;
    u32 black[3] = {};                   // what no texture reads as
    u32 black_images[3] = {};
    Slice kept[8];                       // the memory of the buffers for constants and for the program's vertices
    std::vector<Texture9*> all_shared;

    void forget() {
        memset(static_cast<void*>(&cur), 0xFF, sizeof cur);
        cur.constants[0] = cur.constants[1] = cur.constants[2] = false;
        dirty = DAll;
        sent[0] = sent[1] = 0;
    }
};
Device9& dev(HANDLE h) { return *static_cast<Device9*>(h); }
Texture9* tex(HANDLE h) { return static_cast<Texture9*>(h); }

struct Use : Locked {
    Device9& d;
    explicit Use(HANDLE h) : Use(dev(h)) {}
    explicit Use(Device9& d) : Locked(*d.client), d(d) {
        if (c.context == d.context) return;
        auto* k = c.command<ContextCmd>(Op::Context);
        k->id = d.context, k->end = 0;
        c.push();
        c.context = d.context;
        d.forget();
    }
    template <typename T>
    T& add(Op op, u32 extra = 0) { return *c.command<T>(op, extra); }
    void object(Op op, u32 id, u32 value = 0) {
        auto& k = add<ObjectCmd>(op);
        k.id = id, k.value = value;
        c.push();
    }
};

float float_of(u32 x) {
    float f;
    memcpy(&f, &x, 4);
    return f;
}
void color_of(u32 argb, float* f) {
    f[0] = float(argb >> 16 & 255) / 255, f[1] = float(argb >> 8 & 255) / 255, f[2] = float(argb & 255) / 255, f[3] = float(argb >> 24) / 255;
}

// ---- textures ----

void transfer(Use& u, Op op, const Texture9& t, u32 sub, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, Place at, u32 row, u32 slice) {
    auto& k = u.add<TransferCmd>(op);
    k.image = t.id, k.mip = sub % t.mips, k.layer = sub / t.mips;
    k.x = x, k.y = y, k.z = z, k.w = w, k.h = h, k.d = d;
    k.at = at, k.row_pitch = row, k.slice_pitch = slice, k.pad = 0;
    u.c.push();
}
struct Part3 { u32 x, y, z, w, h, d; };
HRESULT upload(Use& u, Texture9& t, u32 sub, const Part3& p, const u8* from, u32 row, u32 slice) {
    if (!p.w || !p.h || !p.d) return S_OK;
    const auto f = format_info(t.form->dxgi);
    const u32 bytes = (p.w + f.block - 1) / f.block * f.bytes, rows = (p.h + f.block - 1) / f.block, total = bytes * rows * p.d;
    Slice s = u.c.take(total, Upload);
    if (!s) return E_OUTOFMEMORY;
    copy_rows(u.c.at(s), bytes, bytes * rows, from, row, slice, bytes, rows, p.d);
    transfer(u, Op::ImageUpload, t, sub, p.x, p.y, p.z, p.w, p.h, p.d, s.place(), bytes, bytes * rows);
    u.c.give(s);
    if (total >= 65536) u.c.wake();
    return S_OK;
}
void drawn_on(Texture9& t, u32 sub) {
    if (sub < t.fresh.size()) t.fresh[sub] = 0;
}

u32 make_view(Use& u, const Texture9& t, ViewKind kind, u32 format, u32 dimension, u32 mip, u32 mips, u32 first, u32 count, u32 swizzle) {
    const u32 id = u.c.new_id(Views);
    auto& k = u.add<ViewCmd>(Op::CreateView);
    memset(static_cast<void*>(&k.id), 0, sizeof k - sizeof(Command));
    k.id = id, k.resource = t.id, k.kind = kind, k.format = format, k.dimension = dimension;
    k.mip = mip, k.mips = mips, k.first = first, k.count = count, k.swizzle = swizzle;
    u.c.push();
    return id;
}
enum { D2 = 3, D2MS = 4, D3 = 5, DCube = 6 };
u32 view_of(Use& u, Texture9& t, bool srgb) {
    srgb = srgb && t.form->srgb;
    for (auto& v : t.views)
        if (v.srgb == srgb) return v.id;
    const u32 dimension = t.depth > 1 || t.flags & FVolume ? D3 : t.flags & FCube ? DCube : D2;
    const u32 id = make_view(u, t, ViewKind::Texture, srgb ? t.form->srgb : t.form->dxgi, dimension, 0, t.mips, 0, t.layers, t.form->swizzle);
    t.views.push_back({id, 0, srgb});
    return id;
}
u32 single_view(Use& u, Texture9& t, u32 sub) {
    for (auto& v : t.singles)
        if (v.sub == sub) return v.id;
    const u32 id = make_view(u, t, ViewKind::Texture, t.form->dxgi, D2, sub % t.mips, 1, sub / t.mips, 1, t.form->swizzle);
    t.singles.push_back({id, sub, false});
    return id;
}
u32 target_of(Use& u, Texture9& t, u32 sub, bool srgb) {
    srgb = srgb && t.form->srgb;
    for (auto& v : t.targets)
        if (v.sub == sub && v.srgb == srgb) return v.id;
    const u32 id = make_view(u, t, t.deep() ? ViewKind::Depth : ViewKind::Target, srgb ? t.form->srgb : t.form->dxgi, t.samples > 1 ? D2MS : D2, sub % t.mips, 1, sub / t.mips, 1, 0);
    t.targets.push_back({id, sub, srgb});
    return id;
}

void create_image(Use& u, Texture9& t) {
    t.id = u.c.new_id(Images);
    auto& k = u.add<ImageCmd>(Op::CreateImage);
    k.id = t.id, k.format = t.form->dxgi, k.dimension = t.flags & FVolume ? 3 : 2;
    k.width = t.width, k.height = t.height, k.depth = t.depth, k.mips = t.mips, k.layers = t.layers, k.samples = t.samples;
    // Surfaces are filled with colors and stretched to, whether or not they are to be drawn on.
    const bool target = t.form->ops & OpTarget && (t.flags & (FTarget | FAutoMips) || !(t.flags & (FTexture | FCube | FVolume)));
    k.bind = t.deep() ? 0x40 : 8 | (target ? 0x20 : 0);
    k.misc = t.flags & FCube ? 4 : 0;
    k.pad = 0;
    u.c.push();
}

HRESULT make_surface(Device9& d, Texture9& t, HANDLE runtime) {
    auto* s = new Surface;
    const auto f = format_info(t.form->dxgi);
    s->pitch = t.width * f.bytes;
    const u32 bytes = s->pitch * t.height;
    u32 share = 0;
    {
        Use u(d);
        s->memory = u.c.take(bytes, Readback);
        if (runtime && s->memory) g_shares.sweep(u), share = g_shares.add(t.id);
    }
    HRESULT e = E_OUTOFMEMORY;
    if (s->memory) {
        SharedTexture what{{0, t.width, t.height, 1, t.form->dxgi, s->pitch, bytes, 1}, GetCurrentProcessId(), t.id, 0, share, 3, t.depth, t.mips, t.layers, t.samples, 0x28};
        AllocationInfo info{0, d.client->at(s->memory), &what, sizeof what, 0, 0};
        AllocateArgs a{nullptr, 0, runtime, 0, 1, &info};
        e = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, AllocateArgs*)>(d.kernel[0])(d.runtime, &a);
        s->allocation = info.handle;
        Use u(d);
        if (share && e >= 0) g_shares.find(t.id)->allocation = info.handle;
        if (e < 0) u.c.give(s->memory);
    }
    if (e < 0) {
        say("[pntd3d] no allocation to present: %08x", unsigned(e));
        delete s;
        return e;
    }
    t.surface = s;
    t.shared = share;
    return S_OK;
}

void move_buffer(Use& u, u32 id, const Slice& s, u32 bytes) {
    auto& k = u.add<BufferCmd>(Op::MoveBuffer);
    memset(static_cast<void*>(&k.id), 0, sizeof k - sizeof(Command));
    k.id = id, k.at = s.place(), k.size_bytes = bytes;
    u.c.push();
}
u32 new_buffer(Use& u, u32 bytes, const Slice& s, u32 bind) {
    const u32 id = u.c.new_id(Buffers);
    auto& k = u.add<BufferCmd>(Op::CreateBuffer);
    k.id = id, k.size_bytes = bytes, k.at = s.place(), k.bind = bind, k.stride = 0;
    u.c.push();
    return id;
}

HRESULT WINAPI create_resource(HANDLE h, CreateResourceArgs* a) {
    Device9& d = dev(h);
    auto* t = new Texture9;
    t->runtime = a->resource, t->flags = a->flags;
    t->buffer = a->flags & (FVertices | FIndices) || a->format == D3DFMT_VERTEXDATA || a->format == D3DFMT_INDEX16 || a->format == D3DFMT_INDEX32;
    t->system = a->pool == 1;
    t->width = a->surfaces[0].width, t->height = max_u(1, a->surfaces[0].height), t->depth = max_u(1, a->surfaces[0].depth);
    t->form = form_of(a->format);
    if (t->system) {
        t->mips = max_u(1, a->levels), t->layers = max_u(1, a->count / t->mips);
        t->bytes = t->width;
        for (UINT i = 0; i < a->count; ++i) t->parts.push_back({static_cast<u8*>(const_cast<void*>(a->surfaces[i].memory)), a->surfaces[i].row, a->surfaces[i].slice});
        a->resource = t;
        return S_OK;
    }
    if (t->buffer) {
        t->bytes = t->width, t->height = 1;
        Use u(d);
        t->memory = u.c.take(t->bytes + 16, Upload);
        if (!t->memory) {
            delete t;
            return E_OUTOFMEMORY;
        }
        memset(u.c.at(t->memory), 0, t->bytes);
        t->id = new_buffer(u, t->bytes, t->memory, a->flags & FIndices ? 2 : 1);
        a->resource = t;
        return S_OK;
    }
    if (!t->form) {
        say("[pntd3d] Direct3D 9: a surface of format %u", a->format);
        delete t;
        return E_INVALIDARG;
    }
    t->layers = a->flags & FCube ? 6 : 1;
    t->mips = max_u(1, a->levels);
    if (a->flags & FAutoMips)
        for (t->mips = 1; (t->width | t->height) >> t->mips;) ++t->mips;
    t->samples = a->samples > 1 ? a->samples : 1;
    {
        Use u(d);
        create_image(u, *t);
    }
    if (a->flags & (FShared | FPrimary))
        if (HRESULT e = make_surface(d, *t, a->flags & FShared ? a->resource : nullptr); e < 0) {
            Use u(d);
            u.object(Op::DestroyImage, t->id);
            u.c.free_id(Images, t->id);
            delete t;
            return e;
        }
    if (t->shared) d.all_shared.push_back(t);
    a->resource = t;
    return S_OK;
}
HRESULT WINAPI open_resource(HANDLE h, OpenResourceArgs* a) {
    Use u(h);
    const SharedTexture* s = a->count == 1 && a->infos[0].size >= sizeof(SharedTexture) ? a->infos[0].data : nullptr;
    const Form* form = nullptr;
    for (auto& f : kForms)
        if (s && !form && (f.dxgi == s->what[4] || (f.srgb && f.srgb == s->what[4]))) form = &f;
    if (!form || s->process != GetCurrentProcessId() || !g_shares.open(s->image, s->serial)) {
        say("[pntd3d] a shared texture cannot be opened");
        return E_INVALIDARG;
    }
    auto* t = new Texture9;
    t->runtime = a->resource, t->form = form, t->id = s->image, t->flags = FTexture | FTarget | FShared;
    t->width = s->what[1], t->height = s->what[2], t->depth = s->depth, t->mips = s->mips, t->layers = s->layers, t->samples = s->samples;
    t->opened = a->infos[0].handle, t->shared = true;
    u.d.all_shared.push_back(t);
    a->resource = t;
    return S_OK;
}

void drop_views(Use& u, Texture9& t) {
    for (auto* list : {&t.views, &t.targets, &t.singles}) {
        for (auto& v : *list) u.object(Op::DestroyView, v.id), u.c.free_id(Views, v.id);
        list->clear();
    }
}
HRESULT WINAPI destroy_resource(HANDLE h, HANDLE o) {
    Device9& d = dev(h);
    Texture9* t = tex(o);
    UINT allocation = t->opened;
    {
        Use u(d);
        for (auto& x : d.textures) if (x == t) x = nullptr;
        for (auto& x : d.targets) if (x == t) x = nullptr;
        for (auto& x : d.streams) if (x.buffer == t) x.buffer = nullptr;
        if (d.depth == t) d.depth = nullptr;
        if (d.indices == t) d.indices = nullptr;
        for (auto& w : t->waiting) u.c.give(w.from);
        drop_views(u, *t);
        for (size_t i = 0; i < d.all_shared.size(); ++i)
            if (d.all_shared[i] == t) d.all_shared.erase(d.all_shared.begin() + long(i--));
        if (auto* s = t->shared && t->id ? g_shares.find(t->id) : nullptr) --s->users;
        else if (t->id) {
            u.object(t->buffer ? Op::DestroyBuffer : Op::DestroyImage, t->id);
            u.c.free_id(t->buffer ? Buffers : Images, t->id);
        }
        u.c.give(t->memory);
        if (t->surface) {
            u.c.shown(2000000);
            u.c.give(t->surface->memory);
            allocation = t->surface->allocation;
            delete t->surface;
        }
        d.forget();  // the numbers can be others' soon
    }
    if (allocation) {
        struct { HANDLE resource; UINT count; const UINT* list; } a{nullptr, 1u, &allocation};
        reinterpret_cast<HRESULT (WINAPI*)(HANDLE, const void*)>(d.kernel[1])(d.runtime, &a);
    }
    if (t->plain) destroy_resource(h, t->plain);
    if (t->shared) {
        Use u(d);
        g_shares.sweep(u);
    }
    delete t;
    return S_OK;
}

// ---- locks ----

bool in_use(Use& u, const Texture9& b) { return b.busy && (b.busy == u.c.serial() || !u.c.done(b.busy)); }
// Buffers go to other memory instead of waiting for the GPU.
bool move_away(Use& u, Texture9& b, bool with_contents) {
    if (!in_use(u, b)) return true;
    if (with_contents && b.written && !u.c.done(b.written)) u.c.wait(b.written);
    Slice s = u.c.take(b.bytes + 16, Upload);
    if (!s) return false;
    if (with_contents) memcpy(u.c.at(s), u.c.at(b.memory), b.bytes);
    u.c.give(b.memory);
    b.memory = s, b.busy = b.written = 0;
    move_buffer(u, b.id, s, b.bytes);
    return true;
}
// Pictures that were on their way to the program's memory.
void arrive(Use& u, Texture9& t) {
    for (auto& w : t.waiting) {
        u.c.wait(w.serial);
        const auto f = format_info(t.form->dxgi);
        auto& p = t.parts[w.sub];
        copy_rows(p.memory + size_t(w.y / f.block) * p.row + w.x / f.block * f.bytes, p.row, 0, u.c.at(w.from), w.row, 0, w.bytes, w.rows, 1);
        u.c.give(w.from);
    }
    t.waiting.clear();
}

HRESULT WINAPI lock(HANDLE h, LockArgs* a) {
    Use u(h);
    Texture9& t = *tex(a->resource);
    if (t.system) {
        arrive(u, t);
        if (a->flags & LNotifyOnly || a->sub >= t.parts.size()) return S_OK;
        auto& p = t.parts[a->sub];
        a->data = p.memory, a->row = p.row, a->slice = p.slice;
        if (t.buffer && a->flags & LRange) a->data = p.memory + a->range.offset;
        return S_OK;
    }
    if (t.buffer) {
        const u32 from = a->flags & LRange ? a->range.offset : 0, size = a->flags & LRange && a->range.size ? a->range.size : t.bytes;
        if (!(a->flags & (LReadOnly | LNoOverwrite)) || (a->flags & LDiscard)) {
            const bool all = a->flags & LDiscard || (a->flags & LWriteOnly && !from && size >= t.bytes);
            if (!move_away(u, t, !all)) return E_OUTOFMEMORY;
        } else if (t.written && !u.c.done(t.written)) {
            u.c.wait(t.written);
        }
        a->data = u.c.at(t.memory) + from, a->row = a->slice = t.bytes;
        return S_OK;
    }
    if (t.samples > 1) return E_INVALIDARG;
    if (!t.memory) {
        t.memory = u.c.take(t.size() + 16, Readback);
        if (!t.memory) return E_OUTOFMEMORY;
        t.fresh.assign(t.mips * t.layers, 0);
    }
    const auto p = t.part(a->sub);
    const bool part = a->flags & (LArea | LBox);
    if (!(a->flags & LDiscard) && (!t.fresh[a->sub] || t.shared) && !(a->flags & LWriteOnly && part)) {
        transfer(u, Op::ImageReadback, t, a->sub, 0, 0, 0, p.w, p.h, p.d, t.memory.place(p.offset), p.row, p.slice);
        if (!u.c.wait(u.c.serial())) return HRESULT(0x88760868);  // D3DERR_DEVICELOST
        t.fresh[a->sub] = 1;
    }
    if (a->flags & LDiscard) t.fresh[a->sub] = !part;
    const auto f = format_info(t.form->dxgi);
    const u32 x = a->flags & LBox ? a->box.left : a->flags & LArea ? u32(a->area.left) : 0, y = a->flags & LBox ? a->box.top : a->flags & LArea ? u32(a->area.top) : 0,
              z = a->flags & LBox ? a->box.front : 0;
    a->data = u.c.at(t.memory) + p.offset + z * p.slice + y / f.block * p.row + x / f.block * f.bytes;
    a->row = p.row, a->slice = p.slice;
    t.locked = *a;
    return S_OK;
}
HRESULT WINAPI unlock(HANDLE h, const UnlockArgs* a) {
    Texture9& t = *tex(a->resource);
    if (t.system || t.buffer || !t.memory || t.locked.flags & LReadOnly) return S_OK;
    Use u(h);
    const auto p = t.part(a->sub);
    const auto f = format_info(t.form->dxgi);
    const auto& l = t.locked;
    Part3 b{0, 0, 0, p.w, p.h, p.d};
    if (l.flags & LBox) b = {l.box.left, l.box.top, l.box.front, l.box.right - l.box.left, l.box.bottom - l.box.top, l.box.back - l.box.front};
    else if (l.flags & LArea) b = {u32(l.area.left), u32(l.area.top), 0, u32(l.area.right - l.area.left), u32(l.area.bottom - l.area.top), 1};
    b.w = min_u(b.w, p.w - min_u(b.x, p.w)), b.h = min_u(b.h, p.h - min_u(b.y, p.h));
    return upload(u, t, a->sub, b, u.c.at(t.memory) + p.offset + b.z * p.slice + b.y / f.block * p.row + b.x / f.block * f.bytes, p.row, p.slice);
}

// ---- shaders and states ----

u32 send_shader(Use& u, const std::vector<u32>& code) {
    const u32 id = u.c.new_id(Shaders), words = u32(code.size());
    auto& k = u.add<ShaderCmd>(Op::CreateShader, words * 4);
    memset(static_cast<void*>(&k.id), 0, sizeof k - sizeof(Command));
    k.id = id, k.words = words;
    memcpy(static_cast<void*>(&k + 1), code.data(), words * 4);
    u.c.push();
    u.c.wake();
    return id;
}
HRESULT create_shader(HANDLE h, ShaderArgs* a, const u32* code) {
    auto* s = new Shader9;
    if (!sm9::scan(code, a->size / 4, s->s)) {
        delete s;
        return E_INVALIDARG;
    }
    a->shader = s;
    return S_OK;
}
HRESULT WINAPI create_vertex_shader(HANDLE h, ShaderArgs* a, const u32* code) { return create_shader(h, a, code); }
HRESULT WINAPI delete_shader(HANDLE h, HANDLE o) {
    Use u(h);
    auto* s = static_cast<Shader9*>(o);
    if (!s) return S_OK;
    for (auto& [k, id] : s->vertex) u.object(Op::DestroyShader, id), u.c.free_id(Shaders, id);
    for (auto& [k, id] : s->pixel) u.object(Op::DestroyShader, id), u.c.free_id(Shaders, id);
    Device9& d = u.d;
    if (d.vs == s) d.vs = nullptr;
    if (d.ps == s) d.ps = nullptr;
    delete s;
    d.forget();
    return S_OK;
}
HRESULT WINAPI set_vertex_shader(HANDLE h, HANDLE o) {
    Device9& d = dev(h);
    if (d.vs != o) d.vs = static_cast<Shader9*>(o), d.dirty |= DShaders | DTextures | DSamplers;
    return S_OK;
}
HRESULT WINAPI set_pixel_shader(HANDLE h, HANDLE o) {
    Device9& d = dev(h);
    if (d.ps != o) d.ps = static_cast<Shader9*>(o), d.dirty |= DShaders | DTextures | DSamplers;
    return S_OK;
}

struct Element { u8 dxgi, kind; };
Element element_of(u32 type) {
    switch (type) {
    case D3DDECLTYPE_FLOAT1: return {41, sm9::AsIs};
    case D3DDECLTYPE_FLOAT2: return {16, sm9::AsIs};
    case D3DDECLTYPE_FLOAT3: return {6, sm9::AsIs};
    case D3DDECLTYPE_FLOAT4: return {2, sm9::AsIs};
    case D3DDECLTYPE_D3DCOLOR: return {28, sm9::Bgra};
    case D3DDECLTYPE_UBYTE4: return {30, sm9::Unsigned};
    case D3DDECLTYPE_SHORT2: return {38, sm9::Signed};
    case D3DDECLTYPE_SHORT4: return {14, sm9::Signed};
    case D3DDECLTYPE_UBYTE4N: return {28, sm9::AsIs};
    case D3DDECLTYPE_SHORT2N: return {37, sm9::AsIs};
    case D3DDECLTYPE_SHORT4N: return {13, sm9::AsIs};
    case D3DDECLTYPE_USHORT2N: return {35, sm9::AsIs};
    case D3DDECLTYPE_USHORT4N: return {11, sm9::AsIs};
    case D3DDECLTYPE_UDEC3: return {25, sm9::Unsigned};
    case D3DDECLTYPE_DEC3N: return {24, sm9::AsIs};
    case D3DDECLTYPE_FLOAT16_2: return {34, sm9::AsIs};
    case D3DDECLTYPE_FLOAT16_4: return {10, sm9::AsIs};
    }
    return {0, 0};
}
HRESULT WINAPI create_decl(HANDLE, DeclArgs* a, const D3DVERTEXELEMENT9* e) {
    auto* d = new Decl9;
    for (UINT i = 0; i < a->count && e[i].Stream < 16; ++i) {
        d->elements.push_back(e[i]);
        if (e[i].Usage == D3DDECLUSAGE_POSITIONT) d->transformed = true;
    }
    if (d->transformed)
        for (size_t i = 0; i < d->elements.size() && i < 16; ++i)
            if (const u32 to = sm9::link(d->elements[i].Usage, d->elements[i].UsageIndex); to != sm9::kNoLink) d->passed.push_back({u8(i), u8(to), element_of(d->elements[i].Type).kind});
    a->decl = d;
    return S_OK;
}
HRESULT WINAPI delete_decl(HANDLE h, HANDLE o) {
    Use u(h);
    auto* x = static_cast<Decl9*>(o);
    if (!x) return S_OK;
    for (auto& [k, id] : x->shaders) u.object(Op::DestroyShader, id), u.c.free_id(Shaders, id);
    for (auto& l : x->layouts) u.object(Op::DestroyLayout, l.id);
    if (u.d.decl == x) u.d.decl = nullptr;
    delete x;
    u.d.forget();
    return S_OK;
}
HRESULT WINAPI set_decl(HANDLE h, HANDLE o) {
    Device9& d = dev(h);
    if (d.decl != o) d.decl = static_cast<Decl9*>(o), d.dirty |= DShaders | DRaster | DView;
    return S_OK;
}

template <int Vertex>
HRESULT WINAPI set_constants(HANDLE h, const ConstArgs* a, const float* f) {
    Device9& d = dev(h);
    if (a->first >= 256) return S_OK;
    memcpy(d.constants[Vertex][a->first], f, min_u(a->count, 256 - a->first) * 16);
    d.dirty |= Vertex ? DVertexConstants : DPixelConstants;
    return S_OK;
}
template <int Vertex>
HRESULT WINAPI set_ints(HANDLE h, const ConstArgs* a, const int* v) {
    Device9& d = dev(h);
    if (a->first >= 16) return S_OK;
    memcpy(d.ints[Vertex][a->first], v, min_u(a->count, 16 - a->first) * 16);
    d.dirty |= Vertex ? DVertexOwn : DPixelOwn;
    return S_OK;
}
template <int Vertex>
HRESULT WINAPI set_bools(HANDLE h, const ConstArgs* a, const int* v) {
    Device9& d = dev(h);
    if (a->first >= 16) return S_OK;
    memcpy(d.bools[Vertex] + a->first, v, min_u(a->count, 16 - a->first) * 4);
    d.dirty |= Vertex ? DVertexOwn : DPixelOwn;
    return S_OK;
}

HRESULT WINAPI set_state(HANDLE h, const StateArgs* a) {
    Device9& d = dev(h);
    if (a->state >= 256 || d.rs[a->state] == a->value) return S_OK;
    d.rs[a->state] = a->value;
    switch (a->state) {
    case D3DRS_ZENABLE: case D3DRS_ZWRITEENABLE: case D3DRS_ZFUNC: case D3DRS_STENCILENABLE: case D3DRS_STENCILFAIL: case D3DRS_STENCILZFAIL:
    case D3DRS_STENCILPASS: case D3DRS_STENCILFUNC: case D3DRS_STENCILREF: case D3DRS_STENCILMASK: case D3DRS_STENCILWRITEMASK:
    case D3DRS_TWOSIDEDSTENCILMODE: case D3DRS_CCW_STENCILFAIL: case D3DRS_CCW_STENCILZFAIL: case D3DRS_CCW_STENCILPASS: case D3DRS_CCW_STENCILFUNC:
        d.dirty |= DDepth;
        break;
    case D3DRS_FILLMODE: case D3DRS_CULLMODE: case D3DRS_SLOPESCALEDEPTHBIAS: case D3DRS_DEPTHBIAS: case D3DRS_ANTIALIASEDLINEENABLE:
    case D3DRS_MULTISAMPLEANTIALIAS: d.dirty |= DRaster; break;
    case D3DRS_SCISSORTESTENABLE: d.dirty |= DRaster | DView; break;
    case D3DRS_ALPHABLENDENABLE: case D3DRS_SRCBLEND: case D3DRS_DESTBLEND: case D3DRS_BLENDOP: case D3DRS_SEPARATEALPHABLENDENABLE: case D3DRS_SRCBLENDALPHA:
    case D3DRS_DESTBLENDALPHA: case D3DRS_BLENDOPALPHA: case D3DRS_COLORWRITEENABLE: case D3DRS_COLORWRITEENABLE1: case D3DRS_COLORWRITEENABLE2:
    case D3DRS_COLORWRITEENABLE3: case D3DRS_BLENDFACTOR: case D3DRS_MULTISAMPLEMASK: d.dirty |= DBlend; break;
    case D3DRS_SHADEMODE: case D3DRS_ALPHATESTENABLE: case D3DRS_ALPHAFUNC: case D3DRS_FOGENABLE: case D3DRS_FOGTABLEMODE: case D3DRS_POINTSPRITEENABLE:
        d.dirty |= DShaders;
        break;
    case D3DRS_CLIPPLANEENABLE: d.dirty |= DShaders | DVertexOwn; break;
    case D3DRS_ALPHAREF: case D3DRS_FOGCOLOR: case D3DRS_FOGSTART: case D3DRS_FOGEND: case D3DRS_FOGDENSITY: d.dirty |= DPixelOwn; break;
    case D3DRS_POINTSIZE: case D3DRS_POINTSIZE_MIN: case D3DRS_POINTSIZE_MAX: d.dirty |= DVertexOwn; break;
    case D3DRS_SRGBWRITEENABLE: d.dirty |= DTargets; break;
    }
    return S_OK;
}
// D3DDDITEXTURESTAGESTATETYPE: those that are left once the runtime has made shaders of the rest.
enum { TBump = 7, TCoordinates = 11, TTransform = 24, TAddressU = 13, TAddressV, TBorder, TMag, TMin, TMip, TBias, TLevel, TAnisotropy, TBumpScale, TBumpOffset, TAddressW = 25, TSrgb = 29 };
int slot_of(u32 stage) { return stage < 16 ? int(stage) : stage >= 257 && stage < 261 ? int(stage - 257 + 16) : -1; }
HRESULT WINAPI set_stage_state(HANDLE h, const StageStateArgs* a) {
    Device9& d = dev(h);
    const int n = slot_of(a->stage);
    if (n < 0 || a->state >= 40 || d.stage[n][a->state] == a->value) return S_OK;
    d.stage[n][a->state] = a->value;
    if (a->state == TSrgb) d.dirty |= DTextures;
    else if (a->state == TTransform || a->state == TCoordinates) d.dirty |= DShaders;
    else if ((a->state >= TBump && a->state < TBump + 4) || a->state == TBumpScale || a->state == TBumpOffset) d.dirty |= DPixelOwn;
    else d.dirty |= DSamplers;
    return S_OK;
}
HRESULT WINAPI set_texture(HANDLE h, UINT stage, HANDLE t) {
    Device9& d = dev(h);
    const int n = slot_of(stage);
    if (n < 0 || d.textures[n] == t) return S_OK;
    d.textures[n] = tex(t);
    d.dirty |= DTextures;
    if (d.ps && d.ps->s.version < 0x200) d.dirty |= DShaders;  // what kind of texture it is
    return S_OK;
}
HRESULT WINAPI set_target(HANDLE h, const TargetArgs* a) {
    Device9& d = dev(h);
    if (a->index >= 4) return S_OK;
    d.targets[a->index] = tex(a->resource), d.target_subs[a->index] = a->sub;
    d.dirty |= DTargets | DBlend | DTextures;
    return S_OK;
}
HRESULT WINAPI set_depth(HANDLE h, const HANDLE* a) {
    Device9& d = dev(h);
    d.depth = tex(*a);
    d.dirty |= DTargets | DRaster;
    return S_OK;
}
HRESULT WINAPI set_stream(HANDLE h, const StreamArgs* a) {
    if (a->stream >= 16) return S_OK;
    auto& s = dev(h).streams[a->stream];
    s.buffer = tex(a->buffer), s.memory = nullptr, s.offset = a->offset, s.stride = a->stride;
    return S_OK;
}
HRESULT WINAPI set_stream_memory(HANDLE h, const StreamUmArgs* a, const void* memory) {
    if (a->stream >= 16) return S_OK;
    auto& s = dev(h).streams[a->stream];
    s.buffer = nullptr, s.memory = static_cast<const u8*>(memory), s.offset = 0, s.stride = a->stride;
    return S_OK;
}
HRESULT WINAPI set_frequency(HANDLE h, const FreqArgs* a) {
    if (a->stream < 16) dev(h).streams[a->stream].divider = a->divider;
    return S_OK;
}
HRESULT WINAPI set_indices(HANDLE h, const IndicesArgs* a) {
    Device9& d = dev(h);
    d.indices = tex(a->buffer), d.index_memory = nullptr, d.index_size = a->stride;
    return S_OK;
}
HRESULT WINAPI set_index_memory(HANDLE h, UINT size, const void* memory) {
    Device9& d = dev(h);
    d.indices = nullptr, d.index_memory = static_cast<const u8*>(memory), d.index_size = size;
    return S_OK;
}
HRESULT WINAPI set_viewport(HANDLE h, const ViewportArgs* a) {
    Device9& d = dev(h);
    d.viewport = *a;
    d.dirty |= DView | DVertexOwn;
    return S_OK;
}
HRESULT WINAPI set_range(HANDLE h, const RangeArgs* a) {
    Device9& d = dev(h);
    d.range = *a;
    d.dirty |= DView;
    return S_OK;
}
HRESULT WINAPI set_scissor(HANDLE h, const RECT* a) {
    Device9& d = dev(h);
    d.scissor = *a;
    d.dirty |= DView;
    return S_OK;
}
HRESULT WINAPI set_winfo(HANDLE h, const float* a) {
    Device9& d = dev(h);
    if (!memcmp(d.winfo, a, 8)) return S_OK;
    memcpy(d.winfo, a, 8);
    d.dirty |= DShaders;
    return S_OK;
}
HRESULT WINAPI set_plane(HANDLE h, const PlaneArgs* a) {
    Device9& d = dev(h);
    if (a->index < 6) memcpy(d.planes[a->index], a->plane, 16), d.dirty |= DVertexOwn;
    return S_OK;
}

// ---- drawing ----

void set_shader(Use& u, StageNumber stage, u32 id) {
    if (u.d.cur.shader[stage] == id) return;
    u.d.cur.shader[stage] = id;
    u.object(Op::Shader, id, stage);
}
void bind(Use& u, Op op, u32 stage, u32 start, u32 count, const u32* ids) {
    auto& k = u.add<BindCmd>(op, count * 4);
    k.stage = stage, k.start = start, k.count = count, k.parts = 0;
    memcpy(static_cast<void*>(&k + 1), ids, count * 4);
    u.c.push();
}
// Those of `now` that `cur` does not have yet.
void bind_new(Use& u, Op op, u32 stage, u32* cur, const u32* now, u32 used) {
    for (u32 i = 0; i < 16; ++i) {
        if (!(used >> i & 1) || cur[i] == now[i]) continue;
        u32 end = i;
        while (end < 16 && used >> end & 1 && cur[end] != now[end]) cur[end] = now[end], ++end;
        bind(u, op, stage, i, end - i, now + i);
        i = end;
    }
}
void set_targets(Use& u, const u32 (&ids)[5]) {
    if (!memcmp(u.d.cur.targets, ids, sizeof ids)) return;
    memcpy(u.d.cur.targets, ids, sizeof ids);
    auto& k = u.add<TargetsCmd>(Op::Targets);
    memset(static_cast<void*>(k.target), 0, sizeof k - sizeof(Command));
    memcpy(k.target, ids, 16);
    k.depth = ids[4];
    u.c.push();
}
void set_view(Use& u, const float (&v)[6]) {
    if (!memcmp(u.d.cur.view, v, sizeof v)) return;
    memcpy(u.d.cur.view, v, sizeof v);
    auto& k = u.add<ViewportsCmd>(Op::Viewports);
    k.count = 1, k.pad = 0;
    memcpy(k.v, v, sizeof v);
    u.c.push();
}
void set_topology(Use& u, u32 t) {
    if (u.d.cur.topology == t) return;
    u.d.cur.topology = t;
    u.object(Op::Topology, t);
}
void set_layout(Use& u, u32 id) {
    if (u.d.cur.layout == id) return;
    u.d.cur.layout = id;
    u.object(Op::Layout, id);
}
void set_raster(Use& u, u32 id) {
    if (u.d.cur.raster == id) return;
    u.d.cur.raster = id;
    u.object(Op::Raster, id);
}
void set_depth_state(Use& u, u32 id, u32 ref) {
    if (u.d.cur.depth == id && u.d.cur.stencil_ref == ref) return;
    u.d.cur.depth = id, u.d.cur.stencil_ref = ref;
    u.object(Op::DepthState, id, ref);
}
void set_blend(Use& u, u32 id, u32 mask, u32 factor) {
    auto& c = u.d.cur;
    if (c.blend == id && c.blend_mask == mask && c.factor == factor) return;
    c.blend = id, c.blend_mask = mask, c.factor = factor;
    auto& k = u.add<BlendStateCmd>(Op::Blend);
    k.id = id, k.mask = mask;
    color_of(factor, k.factor);
    u.c.push();
}
// A state as an object of the GPU's: each is made once.
template <typename T>
u32 state(Use& u, std::map<std::vector<u32>, u32>& all, Op op, int table, const T& is) {
    const u32 n = (sizeof(T) - sizeof(Command)) / 4 - 1;
    std::vector<u32> key(n);
    memcpy(key.data(), &is.id + 1, n * 4);
    auto [i, fresh] = all.try_emplace(std::move(key));
    if (!fresh) return i->second;
    i->second = u.c.new_id(table);
    auto& k = u.add<T>(op);
    memcpy(static_cast<void*>(&k.id + 1), &is.id + 1, n * 4);
    k.id = i->second;
    u.c.push();
    return i->second;
}

void raster_state(Use& u) {
    Device9& d = u.d;
    RasterCmd k{};
    k.fill = d.rs[D3DRS_FILLMODE] == D3DFILL_WIREFRAME ? 2 : 3;
    k.cull = d.rs[D3DRS_CULLMODE] < 2 ? 1 : d.rs[D3DRS_CULLMODE];
    // A depth buffer's bias is in steps of what it can tell apart.
    const float steps = d.depth && d.depth->form->dxgi == 55 ? 65536.f : 16777216.f;
    k.bias = int(float_of(d.rs[D3DRS_DEPTHBIAS]) * steps);
    k.slope = float_of(d.rs[D3DRS_SLOPESCALEDEPTHBIAS]);
    k.depth_clip = !(d.decl && d.decl->transformed);
    k.scissor = d.rs[D3DRS_SCISSORTESTENABLE] != 0;
    k.multisample = d.rs[D3DRS_MULTISAMPLEANTIALIAS] != 0;
    k.line_aa = 0;
    set_raster(u, state(u, d.rasters, Op::CreateRaster, Rasters, k));
}
void depth_state(Use& u) {
    Device9& d = u.d;
    auto* r = d.rs;
    DepthCmd k{};
    k.enable = r[D3DRS_ZENABLE] != 0, k.write = k.enable && r[D3DRS_ZWRITEENABLE], k.func = r[D3DRS_ZFUNC] ? r[D3DRS_ZFUNC] : 4;
    k.front = k.back = {1, 1, 1, 8};
    if (r[D3DRS_STENCILENABLE]) {
        k.stencil = 1, k.read_mask = r[D3DRS_STENCILMASK] & 255, k.write_mask = r[D3DRS_STENCILWRITEMASK] & 255;
        k.front = k.back = {r[D3DRS_STENCILFAIL], r[D3DRS_STENCILZFAIL], r[D3DRS_STENCILPASS], r[D3DRS_STENCILFUNC]};
        if (r[D3DRS_TWOSIDEDSTENCILMODE]) k.back = {r[D3DRS_CCW_STENCILFAIL], r[D3DRS_CCW_STENCILZFAIL], r[D3DRS_CCW_STENCILPASS], r[D3DRS_CCW_STENCILFUNC]};
    }
    set_depth_state(u, state(u, d.depths, Op::CreateDepth, Depths, k), r[D3DRS_STENCILENABLE] ? r[D3DRS_STENCILREF] & 255 : 0);
}
void blend_state(Use& u) {
    Device9& d = u.d;
    auto* r = d.rs;
    BlendCmd k{};
    BlendTarget t{};
    t.enable = r[D3DRS_ALPHABLENDENABLE] != 0;
    if (t.enable) {
        t.src = r[D3DRS_SRCBLEND], t.dst = r[D3DRS_DESTBLEND], t.op = r[D3DRS_BLENDOP];
        if (t.src == D3DBLEND_BOTHSRCALPHA) t.src = D3DBLEND_SRCALPHA, t.dst = D3DBLEND_INVSRCALPHA;
        if (t.src == D3DBLEND_BOTHINVSRCALPHA) t.src = D3DBLEND_INVSRCALPHA, t.dst = D3DBLEND_SRCALPHA;
        const bool apart = r[D3DRS_SEPARATEALPHABLENDENABLE];
        t.src_alpha = apart ? r[D3DRS_SRCBLENDALPHA] : t.src, t.dst_alpha = apart ? r[D3DRS_DESTBLENDALPHA] : t.dst, t.op_alpha = apart ? r[D3DRS_BLENDOPALPHA] : t.op;
        if (!t.op) t.op = 1;
        if (!t.op_alpha) t.op_alpha = 1;
    } else {
        t.src = t.src_alpha = 2, t.dst = t.dst_alpha = 1, t.op = t.op_alpha = 1;
    }
    constexpr u32 masks[] = {D3DRS_COLORWRITEENABLE, D3DRS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3};
    for (u32 i = 0; i < 8; ++i) k.target[i] = t, k.target[i].mask = i < 4 ? r[masks[i]] & 15 : 15;
    const bool many = d.targets[0] && d.targets[0]->samples > 1;
    set_blend(u, state(u, d.blends, Op::CreateBlend, Blends, k), many ? r[D3DRS_MULTISAMPLEMASK] : ~0u, r[D3DRS_BLENDFACTOR]);
}
u32 sampler_state(Use& u, u32 n) {
    auto* s = u.d.stage[n];
    SamplerCmd k{};
    const u32 min = s[TMin], mag = s[TMag], mip = s[TMip];
    if (min == D3DTEXF_ANISOTROPIC || (mag == D3DTEXF_ANISOTROPIC && min >= D3DTEXF_LINEAR)) k.filter = 0x55;
    else k.filter = (min >= D3DTEXF_LINEAR ? 0x10 : 0) | (mag >= D3DTEXF_LINEAR ? 4 : 0) | (mip >= D3DTEXF_LINEAR ? 1 : 0);
    const u32 address[] = {s[TAddressU], s[TAddressV], s[TAddressW]};
    for (int i = 0; i < 3; ++i) k.address[i] = address[i] >= 1 && address[i] <= 5 ? address[i] : 1;
    k.lod_bias = float_of(s[TBias]);
    k.anisotropy = s[TAnisotropy] < 1 ? 1 : s[TAnisotropy] > 16 ? 16 : s[TAnisotropy];
    k.func = 1;
    color_of(s[TBorder], k.border);
    k.min_lod = float(s[TLevel]);
    k.max_lod = mip ? 1000.f : k.min_lod;
    return state(u, u.d.samplers, Op::CreateSampler, Samplers, k);
}

u32 black(Use& u, u32 kind) {  // 0 2D, 1 cube, 2 volume
    Device9& d = u.d;
    if (d.black[kind]) return d.black[kind];
    Texture9 t;
    t.form = form_of(D3DFMT_A8R8G8B8);
    t.flags = kind == 1 ? FCube : kind == 2 ? FVolume : FTexture;
    t.layers = kind == 1 ? 6 : 1;
    create_image(u, t);
    const u32 pixel = 0xFF000000;
    for (u32 i = 0; i < t.layers; ++i) upload(u, t, i, {0, 0, 0, 1, 1, 1}, reinterpret_cast<const u8*>(&pixel), 4, 4);
    d.black_images[kind] = t.id;
    return d.black[kind] = view_of(u, t, false);
}
u32 kind_of(const Texture9* t) { return !t ? 0 : t->flags & FCube ? 1 : t->flags & FVolume ? 2 : 0; }

// Puts bytes where buffer `id` is from now on. `slot` has the memory it was in.
u8* fill_buffer(Use& u, u32& id, u32 bytes, Slice& slot, u32 bind) {
    Slice s = u.c.take(bytes, Upload);
    if (!s) return nullptr;
    u.c.give(slot);
    slot = s;
    if (id) move_buffer(u, id, s, bytes);
    else id = new_buffer(u, bytes, s, bind);
    return u.c.at(s);
}

void send_constants(Use& u, StageNumber stage, const Shader9* s) {
    Device9& d = u.d;
    const u32 flag = stage == VS ? DVertexConstants : DPixelConstants, need = s ? s->s.relative ? 256 : min_u(256, s->s.floats) : 0;
    const Shader9* own = s && s->s.relative && !s->s.constants.empty() ? s : nullptr;
    if (!need || (!(d.dirty & flag) && d.sent[stage] >= need && d.sent_for[stage] == own)) return;
    u8* p = fill_buffer(u, d.buffers[stage][0], need * 16, d.kept[stage], 4);
    if (!p) return;
    memcpy(p, d.constants[stage], need * 16);
    if (own)
        for (auto& [n, c] : own->s.constants)
            if (n < 256) memcpy(p + n * 16, c.data(), 16);
    d.sent[stage] = need, d.sent_for[stage] = own;
    d.dirty &= ~flag;
}
void send_own(Use& u, StageNumber stage) {
    Device9& d = u.d;
    const u32 flag = stage == VS ? DVertexOwn : DPixelOwn;
    if (!(d.dirty & flag)) return;
    float v[sm9::kOwnEnd][4] = {};
    memcpy(v[sm9::kInts], d.ints[stage], sizeof d.ints[stage]);
    memcpy(v[sm9::kBools], d.bools[stage], sizeof d.bools[stage]);
    if (stage == VS) {
        memcpy(v[sm9::kPlanes], d.planes, sizeof d.planes);
        const float w = float(max_u(1, d.viewport.w)), h = float(max_u(1, d.viewport.h));
        const float window[] = {2 / w, -2 / h, -1 - 2 * float(d.viewport.x) / w, 1 + 2 * float(d.viewport.y) / h};
        memcpy(v[sm9::kWindow], window, 16);
        float most = float_of(d.rs[D3DRS_POINTSIZE_MAX]);
        const float point[] = {1 / w, 1 / h, float_of(d.rs[D3DRS_POINTSIZE]), most > 0 ? most : 8192.f};
        memcpy(v[sm9::kPoint], point, 16);
    } else {
        color_of(d.rs[D3DRS_FOGCOLOR], v[sm9::kFogColor]);
        const float values[] = {float_of(d.rs[D3DRS_FOGSTART]), float_of(d.rs[D3DRS_FOGEND]), float_of(d.rs[D3DRS_FOGDENSITY]), float(d.rs[D3DRS_ALPHAREF] & 255) / 255};
        memcpy(v[sm9::kFogValues], values, 16);
        for (u32 i = 0; i < 8; ++i) {
            for (u32 k = 0; k < 4; ++k) v[sm9::kBump + i * 2][k] = float_of(d.stage[i][TBump + k]);
            v[sm9::kBump + i * 2 + 1][0] = float_of(d.stage[i][TBumpScale]), v[sm9::kBump + i * 2 + 1][1] = float_of(d.stage[i][TBumpOffset]);
        }
    }
    u8* p = fill_buffer(u, d.buffers[stage][1], sizeof v, d.kept[2 + stage], 4);
    if (p) memcpy(p, v, sizeof v), d.dirty &= ~flag;
}
void bind_constants(Use& u, StageNumber stage) {
    Device9& d = u.d;
    if (d.cur.constants[stage]) return;
    const StageNumber from = stage == GS ? VS : stage;
    for (u32 i = 0; i < 2; ++i)
        if (!d.buffers[from][i]) fill_buffer(u, d.buffers[from][i], 4096, d.kept[i * 2 + from], 4), d.dirty |= DAll;
    bind(u, Op::Constants, stage, 0, 2, d.buffers[from]);
    d.cur.constants[stage] = true;
}

const Layout9* layout_of(Use& u) {
    Device9& d = u.d;
    Decl9& x = *d.decl;
    const Shader9* s = x.transformed ? nullptr : d.vs;
    u32 divider[16];
    for (u32 i = 0; i < 16; ++i) divider[i] = d.streams[i].divider & 0x80000000 ? d.streams[i].divider : 0;
    for (auto& l : x.layouts)
        if (l.shader == s && !memcmp(l.divider, divider, sizeof divider)) return &l;
    Layout9 l{};
    l.shader = s;
    memcpy(l.divider, divider, sizeof divider);
    LayoutElement e[16];
    u32 n = 0;
    auto add = [&](const D3DVERTEXELEMENT9& v, u32 reg) {
        const Element f = element_of(v.Type);
        if (!f.dxgi || n == 16 || reg >= 16) return;
        const u32 step = divider[v.Stream] & 0x7FFFFFFF;
        e[n++] = {v.Stream, v.Offset, f.dxgi, divider[v.Stream] != 0, step, reg};
        l.kinds[reg] = f.kind;
        l.streams |= 1u << v.Stream;
        if (divider[v.Stream]) l.instanced |= 1u << v.Stream;
    };
    if (!s) {
        for (auto& p : x.passed) add(x.elements[p.reg], p.reg);
    } else {
        for (auto& i : s->s.inputs)
            for (auto& v : x.elements)
                if (v.Usage == i.usage && v.UsageIndex == i.index) {
                    add(v, i.reg);
                    break;
                }
    }
    l.id = u.c.new_id(Layouts);
    auto& k = u.add<LayoutCmd>(Op::CreateLayout, n * sizeof(LayoutElement));
    k.id = l.id, k.count = n;
    memcpy(static_cast<void*>(&k + 1), e, n * sizeof(LayoutElement));
    u.c.push();
    x.layouts.push_back(l);
    return &x.layouts.back();
}

// Everything that a draw needs besides its vertices. False: it draws nothing.
bool prepare(Use& u, u32 type, const Layout9*& layout) {
    Device9& d = u.d;
    if (!d.decl || (!d.vs && !d.decl->transformed)) return false;
    if (!d.ps && !d.flat) {  // the color of the vertices
        static const u32 code[] = {0xFFFF0200, 0x0200001F, 0x80000000, 0x900F0000, 0x02000001, 0x800F0800, 0x90E40000, 0x0000FFFF};
        d.flat = new Shader9;
        sm9::scan(code, 8, d.flat->s);
    }
    Shader9* ps = d.ps ? d.ps : d.flat;
    const bool transformed = d.decl->transformed;
    const Shader9* vs = transformed ? nullptr : d.vs;
    layout = layout_of(u);
    set_layout(u, layout->id);

    const u32 planes = transformed ? 0 : d.rs[D3DRS_CLIPPLANEENABLE] & 0x3F;
    const bool fog = d.rs[D3DRS_FOGENABLE] && ps->s.version < 0x300;
    // Which shaders: these may differ with the vertices, too.
    {
        sm9::PixelKey k;
        memset(static_cast<void*>(&k), 0, sizeof k);
        if (fog) k.fog = u8(d.rs[D3DRS_FOGTABLEMODE] ? sm9::VertexFog + d.rs[D3DRS_FOGTABLEMODE] : u32(sm9::VertexFog)), k.fog_w = d.winfo[0] != 1 || d.winfo[1] != 1;
        if (k.fog > sm9::Linear) k.fog = sm9::Linear;
        if (d.rs[D3DRS_ALPHATESTENABLE] && d.rs[D3DRS_ALPHAFUNC] < 8) k.compare = u8(d.rs[D3DRS_ALPHAFUNC]);
        k.flat = d.rs[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
        if (ps->s.version < 0x200)
            for (u32 i = 0; i < 6; ++i) {
                k.dims |= kind_of(d.textures[i]) << i * 2;
                if (ps->s.version < 0x104 && d.stage[i][TTransform] & 256) k.projected |= u8(1u << i);
            }
        auto [i, fresh] = ps->pixel.try_emplace(k);
        if (fresh) i->second = send_shader(u, sm9::pixel(ps->s, k));
        set_shader(u, PS, i->second);
        u32 want = ps->s.reads & ~1u;
        if (k.fog == sm9::VertexFog) want |= 1u << sm9::kFog;
        const bool sprites = type == D3DPT_POINTLIST && d.rs[D3DRS_POINTSPRITEENABLE], sized = vs && vs->s.writes >> sm9::kSize & 1;
        const bool square = type == D3DPT_POINTLIST && (sprites || sized || float_of(d.rs[D3DRS_POINTSIZE]) > 1);
        u32 geometry = 0;
        const u32 linked = want | (square && sized ? 1u << sm9::kSize : 0);
        if (transformed) {
            // Any stage's coordinates can be any of the vertices'.
            u32 sets = 0;
            for (u32 i = 0; i < 8; ++i) sets |= (d.stage[i][TCoordinates] & 7) << i * 4;
            auto [v, fresh] = d.decl->shaders.try_emplace({linked, sets});
            if (fresh) {
                std::vector<sm9::Passed> in;
                for (auto& p : d.decl->passed) {
                    if (p.to < sm9::kTexCoord || p.to >= sm9::kTexCoord + 8) in.push_back(p);
                    for (u32 i = 0; i < 8; ++i)
                        if (p.to == sm9::kTexCoord + (sets >> i * 4 & 7)) in.push_back({p.reg, u8(sm9::kTexCoord + i), p.kind});
                }
                v->second = send_shader(u, sm9::transformed(in, linked));
            }
            set_shader(u, VS, v->second);
        } else {
            sm9::VertexKey q;
            memset(static_cast<void*>(&q), 0, sizeof q);
            q.want = linked, q.planes = planes;
            memcpy(q.kinds, layout->kinds, sizeof q.kinds);
            auto [v, fresh] = d.vs->vertex.try_emplace(q);
            if (fresh) v->second = send_shader(u, sm9::vertex(d.vs->s, q));
            set_shader(u, VS, v->second);
        }
        if (square) {
            const u32 key = want | u32(sprites) << 29 | u32(sized) << 30;
            auto [g, fresh] = d.geometry.try_emplace(planes ? key ^ planes * 0x02000001 : key);
            if (fresh) g->second = send_shader(u, sm9::points(want, sprites, sized, planes));
            geometry = g->second;
        }
        set_shader(u, GS, geometry);
    }
    send_constants(u, VS, vs), send_constants(u, PS, ps);
    send_own(u, VS), send_own(u, PS);
    bind_constants(u, VS), bind_constants(u, PS);
    if (d.cur.shader[GS]) bind_constants(u, GS);

    if (d.dirty & DTargets) {
        u32 ids[5] = {};
        const bool srgb = d.rs[D3DRS_SRGBWRITEENABLE];
        for (u32 i = 0; i < 4; ++i)
            if (d.targets[i]) ids[i] = target_of(u, *d.targets[i], d.target_subs[i], srgb);
        if (d.depth) ids[4] = target_of(u, *d.depth, 0, false);
        set_targets(u, ids);
    }
    for (u32 i = 0; i < 4; ++i)
        if (d.targets[i]) drawn_on(*d.targets[i], d.target_subs[i]);
    if (d.depth) drawn_on(*d.depth, 0);
    if (d.dirty & DRaster) raster_state(u);
    if (d.dirty & DDepth) depth_state(u);
    if (d.dirty & DBlend) blend_state(u);
    if (d.dirty & DView) {
        // Pixels have their middle at whole numbers here, so everything is half a pixel further. A little less than that: many programs draw
        // so that a pixel's middle is just between two of a texture's, and then it has to be the later one with every GPU.
        constexpr float kMiddle = 0.5f - 1.f / 128;
        const auto& v = d.viewport;
        set_view(u, {float(v.x) + kMiddle, float(v.y) + kMiddle, float(v.w), float(v.h), transformed ? 0.f : d.range.least, transformed ? 1.f : d.range.most});
        if (d.rs[D3DRS_SCISSORTESTENABLE]) {
            const int r[4] = {int(d.scissor.left), int(d.scissor.top), int(d.scissor.right), int(d.scissor.bottom)};
            if (memcmp(d.cur.scissor, r, sizeof r)) {
                memcpy(d.cur.scissor, r, sizeof r);
                auto& k = u.add<ScissorsCmd>(Op::Scissors);
                k.count = 1, k.pad = 0;
                memcpy(k.r, r, sizeof r);
                u.c.push();
            }
        }
    }
    if (d.dirty & (DTextures | DSamplers)) {
        for (u32 stage = 0; stage < 2; ++stage) {
            const Shader9* s = stage == VS ? vs : ps;
            const u32 used = s ? s->s.samplers & (stage == VS ? 0xF : 0xFFFF) : 0;
            u32 ids[16] = {}, how[16] = {};
            for (u32 i = 0; i < 16; ++i) {
                if (!(used >> i & 1)) continue;
                const u32 n = stage == VS ? 16 + i : i;
                Texture9* t = d.textures[n];
                const bool itself = t && t == d.targets[0] && t->mips == 1;
                ids[i] = t && t->id && !itself ? view_of(u, *t, d.stage[n][TSrgb] & 1) : black(u, kind_of(t));
                how[i] = sampler_state(u, n);
            }
            bind_new(u, Op::Textures, stage, d.cur.textures[stage], ids, used);
            bind_new(u, Op::Samplers, stage, d.cur.samplers[stage], how, used);
        }
    }
    d.dirty &= DVertexConstants | DPixelConstants | DVertexOwn | DPixelOwn;
    return true;
}

// Vertices first to first + count of each stream, wherever they are. Those that are not in a buffer of the GPU's go to one, which
// then begins with the first: `shift` is to be taken from the numbers of vertices if there is any such.
bool bind_streams(Use& u, const Layout9& l, int first, u32 count, u32 instances, bool& moved) {
    Device9& d = u.d;
    moved = false;
    for (u32 i = 0; i < 16; ++i)
        if (l.streams >> i & 1 && !(l.instanced >> i & 1) && (d.streams[i].memory || (d.streams[i].buffer && d.streams[i].buffer->system))) moved = true;
    for (u32 i = 0; i < 16; ++i) {
        if (!(l.streams >> i & 1)) continue;
        auto& s = d.streams[i];
        const bool instanced = l.instanced >> i & 1;
        const u8* memory = s.memory ? s.memory : s.buffer && s.buffer->system ? s.buffer->parts[0].memory + s.offset : nullptr;
        VertexBuffer v{0, s.stride, 0};
        if (memory) {
            const u32 n = instanced ? instances : count, bytes = max_u(s.stride, 1) * n + 16;
            u8* p = fill_buffer(u, d.more_streams[i], bytes, i ? d.kept[6] : d.kept[4], 1);
            if (!p) return false;
            memcpy(p, memory + (instanced ? 0 : INT64(first) * s.stride), s.stride ? s.stride * n : 16);
            v.buffer = d.more_streams[i];
            if (i) u.c.give(d.kept[6]), d.kept[6] = {};
        } else if (s.buffer) {
            v.buffer = s.buffer->id, v.offset = s.offset + (moved && !instanced ? u32(first * int(s.stride)) : 0);
            s.buffer->busy = u.c.serial();
        }
        if (!memcmp(&d.cur.streams[i], &v, sizeof v)) continue;
        d.cur.streams[i] = v;
        auto& k = u.add<VertexBuffersCmd>(Op::VertexBuffers, sizeof v);
        k.start = i, k.count = 1;
        memcpy(static_cast<void*>(&k + 1), &v, sizeof v);
        u.c.push();
    }
    return true;
}
void bind_indices(Use& u, u32 id, u32 size) {
    const u32 format = size == 4 ? 42 : 57;
    if (u.d.cur.index == id && u.d.cur.index_format == format) return;
    u.d.cur.index = id, u.d.cur.index_format = format;
    auto& k = u.add<IndexBufferCmd>(Op::IndexBuffer);
    k.buffer = id, k.format = format, k.offset = 0, k.pad = 0;
    u.c.push();
}
u32 points_of(u32 type, u32 n) { return type == D3DPT_LINELIST ? n * 2 : type == D3DPT_LINESTRIP ? n + 1 : type == D3DPT_TRIANGLELIST ? n * 3 : type >= D3DPT_TRIANGLESTRIP ? n + 2 : n; }
void draw_command(Use& u, Op op, u32 count, u32 instances, u32 start, int base) {
    auto& k = u.add<DrawCmd>(op);
    k.count = count, k.instances = instances, k.start = start, k.base = base, k.first_instance = 0, k.pad = 0;
    u.c.push();
}
u32 instances_of(const Device9& d, const Layout9& l) { return l.instanced && d.streams[0].divider & 0x40000000 ? max_u(1, d.streams[0].divider & 0x3FFFFFFF) : 1; }

// A fan as a list. `at` says which vertex comes at a place in it.
template <typename F>
bool fan(Use& u, u32 triangles, F at) {
    Device9& d = u.d;
    auto* p = reinterpret_cast<u32*>(fill_buffer(u, d.index_buffer, triangles * 12, d.kept[5], 2));
    if (!p) return false;
    // The color of a flat triangle is its first vertex's, which is not the one that they all share.
    for (u32 i = 0; i < triangles; ++i) *p++ = at(i + 1), *p++ = at(i + 2), *p++ = at(0);
    bind_indices(u, d.index_buffer, 4);
    return true;
}
// The edges of triangles, for a GPU that cannot draw only those: these lines have no back to be left out.
bool edges(const Device9& d, u32 type) { return type >= D3DPT_TRIANGLELIST && d.rs[D3DRS_FILLMODE] == D3DFILL_WIREFRAME && !d.client->header().wireframe; }
template <typename F>
bool edge_list(Use& u, u32 type, u32 triangles, F at) {
    Device9& d = u.d;
    auto* p = reinterpret_cast<u32*>(fill_buffer(u, d.index_buffer, triangles * 24, d.kept[5], 2));
    if (!p) return false;
    for (u32 i = 0; i < triangles; ++i) {
        const u32 a = at(type == D3DPT_TRIANGLELIST ? i * 3 : type == D3DPT_TRIANGLEFAN ? 0 : i), b = at(type == D3DPT_TRIANGLELIST ? i * 3 + 1 : i + 1), c = at(type == D3DPT_TRIANGLELIST ? i * 3 + 2 : i + 2);
        for (u32 x : {a, b, b, c, c, a}) *p++ = x;
    }
    bind_indices(u, d.index_buffer, 4);
    set_topology(u, 2);
    return true;
}
void draw(Use& u, u32 type, u32 start, u32 count) {
    const Layout9* l;
    const u32 n = points_of(type, count);
    bool moved;
    if (!count || !prepare(u, type, l)) return;
    const u32 instances = instances_of(u.d, *l);
    if (!bind_streams(u, *l, int(start), n, instances, moved)) return;
    if (moved) start = 0;
    if (edges(u.d, type)) {
        if (edge_list(u, type, count, [](u32 i) { return i; })) draw_command(u, Op::DrawIndexed, count * 6, instances, 0, int(start));
        return;
    }
    if (type == D3DPT_TRIANGLEFAN) {
        if (!fan(u, count, [](u32 i) { return i; })) return;
        set_topology(u, 4);
        return draw_command(u, Op::DrawIndexed, count * 3, instances, 0, int(start));
    }
    set_topology(u, type);
    draw_command(u, Op::Draw, n, instances, start, 0);
}
void draw_indexed(Use& u, u32 type, int base, u32 least, u32 vertices, u32 start, u32 count) {
    Device9& d = u.d;
    const Layout9* l;
    const u32 n = points_of(type, count);
    const u8* memory = d.index_memory ? d.index_memory : d.indices && d.indices->system ? d.indices->parts[0].memory : nullptr;
    bool moved;
    if (!count || (!memory && !d.indices) || !prepare(u, type, l)) return;
    const u32 instances = instances_of(d, *l);
    if (!bind_streams(u, *l, base + int(least), vertices, instances, moved)) return;
    if (moved) base = -int(least);
    const u8* from = memory ? memory : u.c.at(d.indices->memory);
    auto at = [from, start, size = d.index_size](u32 i) { return size == 4 ? reinterpret_cast<const u32*>(from)[start + i] : reinterpret_cast<const uint16_t*>(from)[start + i]; };
    if (edges(d, type)) {
        if (edge_list(u, type, count, at)) draw_command(u, Op::DrawIndexed, count * 6, instances, 0, base);
        return;
    }
    if (type == D3DPT_TRIANGLEFAN) {
        if (!fan(u, count, at)) return;
        set_topology(u, 4);
        return draw_command(u, Op::DrawIndexed, count * 3, instances, 0, base);
    }
    if (memory) {
        u8* p = fill_buffer(u, d.index_buffer, n * d.index_size, d.kept[5], 2);
        if (!p) return;
        memcpy(p, memory + size_t(start) * d.index_size, n * d.index_size);
        start = 0;
        bind_indices(u, d.index_buffer, d.index_size);
    } else {
        d.indices->busy = u.c.serial();
        bind_indices(u, d.indices->id, d.index_size);
    }
    set_topology(u, type);
    draw_command(u, Op::DrawIndexed, n, instances, start, base);
}
HRESULT WINAPI draw_primitive(HANDLE h, const DrawArgs* a, const UINT*) {
    Use u(h);
    draw(u, a->type, a->start, a->count);
    return S_OK;
}
HRESULT WINAPI draw_indexed_primitive(HANDLE h, const DrawIndexedArgs* a) {
    Use u(h);
    draw_indexed(u, a->type, a->base, a->least, a->vertices, a->start, a->count);
    return S_OK;
}
// Of vertices that the runtime has worked on: where they begin is in bytes. A buffer that
// holds quads of different sizes does not begin each at a whole number of its own vertices,
// so the rest of the division goes into where the stream begins, for this draw only.
struct ByteBegin {
    Device9& d;
    u32 offset;
    const u8* memory;
    ByteBegin(Device9& d, int bytes) : d(d), offset(d.streams[0].offset), memory(d.streams[0].memory) {
        const int rest = bytes - bytes / int(max_u(1, d.streams[0].stride)) * int(max_u(1, d.streams[0].stride));
        d.streams[0].offset += u32(rest);
        if (d.streams[0].memory) d.streams[0].memory += rest;
    }
    ~ByteBegin() { d.streams[0].offset = offset, d.streams[0].memory = memory; }
};
HRESULT WINAPI draw_primitive2(HANDLE h, const DrawArgs* a) {
    Use u(h);
    ByteBegin begin(u.d, int(a->start));
    draw(u, a->type, a->start / max_u(1, u.d.streams[0].stride), a->count);
    return S_OK;
}
HRESULT WINAPI draw_indexed_primitive2(HANDLE h, const DrawIndexed2Args* a, UINT size, const void* indices, const UINT*) {
    Use u(h);
    Device9& d = u.d;
    if (indices) d.indices = nullptr, d.index_memory = static_cast<const u8*>(indices), d.index_size = size;
    ByteBegin begin(d, a->base);
    draw_indexed(u, a->type, a->base / int(max_u(1, d.streams[0].stride)), a->least, a->vertices, a->start / max_u(1, d.index_size), a->count);
    return S_OK;
}
HRESULT WINAPI no_patch(HANDLE, const void*, const void*, const void*) { return S_OK; }

bool whole(const Texture9& t, u32 sub, const RECT& r) {
    return r.left <= 0 && r.top <= 0 && u32(r.right) >= max_u(1, t.width >> sub % t.mips) && u32(r.bottom) >= max_u(1, t.height >> sub % t.mips);
}
void clear_view(Use& u, Texture9& t, u32 sub, u32 view, const ClearCmd& how, u32 n, const RECT* r) {
    drawn_on(t, sub);
    if (n == 1 && whole(t, sub, *r)) {
        auto& k = u.add<ClearCmd>(t.deep() ? Op::ClearDepth : Op::ClearTarget);
        k.view = view, k.flags = how.flags;
        memcpy(k.u, how.u, 16);
        return u.c.push();
    }
    auto& k = u.add<ClearRectsCmd>(Op::ClearRects, n * sizeof *r);
    k.all.view = view, k.all.flags = how.flags, k.count = n, k.pad = 0;
    memcpy(k.all.u, how.u, 16);
    memcpy(static_cast<void*>(&k + 1), r, n * sizeof *r);
    u.c.push();
}
HRESULT WINAPI clear(HANDLE h, const ClearArgs* a, UINT n, const RECT* r) {
    Use u(h);
    Device9& d = u.d;
    const RECT all{0, 0, 16384, 16384};
    if (!n || !r) n = 1, r = &all;
    if (a->flags & D3DCLEAR_TARGET)
        for (u32 i = 0; i < 4; ++i) {
            if (!d.targets[i]) continue;
            ClearCmd k{};
            color_of(a->color, k.f);
            clear_view(u, *d.targets[i], d.target_subs[i], target_of(u, *d.targets[i], d.target_subs[i], d.rs[D3DRS_SRGBWRITEENABLE]), k, n, r);
        }
    if (d.depth && a->flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) {
        ClearCmd k{};
        k.flags = (a->flags & D3DCLEAR_ZBUFFER ? 1 : 0) | (a->flags & D3DCLEAR_STENCIL && d.depth->form->name == D3DFMT_D24S8 ? 2 : 0);
        k.f[0] = a->depth, k.u[1] = a->stencil & 255;
        if (k.flags) clear_view(u, *d.depth, 0, target_of(u, *d.depth, 0, false), k, n, r);
    }
    return S_OK;
}

// ---- copies ----

void quad(Use& u, u32 view, u32 from_w, u32 from_h, const RECT& from, Texture9& to, u32 sub, const RECT& r, bool smooth) {
    Device9& d = u.d;
    if (!d.quad_shaders[0]) {
        d.quad_shaders[0] = send_shader(u, sm9::copy_vertex()), d.quad_shaders[1] = send_shader(u, sm9::copy_pixel());
        for (u32 i = 0; i < 2; ++i) {
            SamplerCmd k{};
            k.filter = i ? 0x14 : 0, k.address[0] = k.address[1] = k.address[2] = 3, k.anisotropy = 1, k.func = 1;
            d.quad_samplers[i] = state(u, d.samplers, Op::CreateSampler, Samplers, k);
        }
        RasterCmd raster{};
        raster.fill = 3, raster.cull = 1, raster.multisample = 1;
        d.quad_states[0] = state(u, d.rasters, Op::CreateRaster, Rasters, raster);
        DepthCmd depth{};
        depth.func = 8, depth.front = depth.back = {1, 1, 1, 8};
        d.quad_states[1] = state(u, d.depths, Op::CreateDepth, Depths, depth);
        BlendCmd blend{};
        for (auto& t : blend.target) t = {0, 2, 1, 1, 2, 1, 1, 15};
        d.quad_states[2] = state(u, d.blends, Op::CreateBlend, Blends, blend);
    }
    const float w = float(max_u(1, to.width >> sub % to.mips)), h = float(max_u(1, to.height >> sub % to.mips));
    const float v[8] = {2 * float(r.left) / w - 1, 1 - 2 * float(r.top) / h, 2 * float(r.right) / w - 1, 1 - 2 * float(r.bottom) / h,
                        float(from.left) / float(from_w), float(from.top) / float(from_h), float(from.right) / float(from_w), float(from.bottom) / float(from_h)};
    u8* p = fill_buffer(u, d.quad_buffer, sizeof v, d.kept[7], 4);
    if (!p) return;
    memcpy(p, v, sizeof v);
    set_targets(u, {target_of(u, to, sub, false), 0, 0, 0, 0});
    set_view(u, {0, 0, w, h, 0, 1});
    set_raster(u, d.quad_states[0]), set_depth_state(u, d.quad_states[1], 0), set_blend(u, d.quad_states[2], ~0u, 0);
    set_shader(u, VS, d.quad_shaders[0]), set_shader(u, PS, d.quad_shaders[1]), set_shader(u, GS, 0);
    set_layout(u, 0), set_topology(u, 5);
    bind(u, Op::Constants, VS, 0, 1, &d.quad_buffer);
    bind(u, Op::Textures, PS, 0, 1, &view), bind(u, Op::Samplers, PS, 0, 1, &d.quad_samplers[smooth]);
    draw_command(u, Op::Draw, 4, 1, 0, 0);
    d.cur.constants[VS] = false, d.cur.textures[PS][0] = d.cur.samplers[PS][0] = ~0u;
    d.dirty |= DTargets | DRaster | DDepth | DBlend | DView | DTextures | DSamplers;
    drawn_on(to, sub);
}
void copy_image(Use& u, Op op, const Texture9& from, u32 from_sub, u32 fx, u32 fy, Texture9& to, u32 to_sub, u32 x, u32 y, u32 w, u32 h) {
    auto& k = u.add<CopyImageCmd>(op);
    k.to = to.id, k.to_mip = to_sub % to.mips, k.to_layer = to_sub / to.mips, k.x = x, k.y = y, k.z = 0;
    k.from = from.id, k.from_mip = from_sub % from.mips, k.from_layer = from_sub / from.mips, k.fx = fx, k.fy = fy, k.fz = 0;
    k.w = w, k.h = h, k.d = 1, k.format = op == Op::Resolve ? to.form->dxgi : 0;
    u.c.push();
    drawn_on(to, to_sub);
}
// The same picture with one sample for each pixel.
Texture9& resolved(Use& u, Texture9& t) {
    if (!t.plain) {
        t.plain = new Texture9;
        t.plain->form = t.form, t.plain->width = t.width, t.plain->height = t.height, t.plain->flags = FTarget;
        create_image(u, *t.plain);
    }
    copy_image(u, Op::Resolve, t, 0, 0, 0, *t.plain, 0, 0, 0, t.width, t.height);
    return *t.plain;
}
HRESULT blt(Use& u, Texture9& from, u32 from_sub, RECT f, Texture9& to, u32 to_sub, RECT r, bool smooth) {
    const u32 w = u32(f.right - f.left), h = u32(f.bottom - f.top);
    if (f.right <= f.left || f.bottom <= f.top || r.right == r.left || r.bottom == r.top) return S_OK;
    if (from.system) {
        if (from_sub >= from.parts.size()) return E_INVALIDARG;
        arrive(u, from);
        const auto i = format_info(from.form->dxgi);
        auto& p = from.parts[from_sub];
        if (to.system || w != u32(r.right - r.left) || h != u32(r.bottom - r.top) || to.form->dxgi != from.form->dxgi) {
            say("[pntd3d] Direct3D 9: a copy of %ux%u from the program's memory cannot be made", w, h);
            return S_OK;
        }
        drawn_on(to, to_sub);
        return upload(u, to, to_sub, {u32(r.left), u32(r.top), 0, w, h, 1}, p.memory + size_t(f.top / i.block) * p.row + f.left / i.block * i.bytes, p.row, p.slice);
    }
    Texture9& source = from.samples > 1 ? resolved(u, from) : from;
    if (&source != &from) from_sub = 0;
    if (to.system) {
        const auto i = format_info(source.form->dxgi);
        const u32 bytes = (w + i.block - 1) / i.block * i.bytes, rows = (h + i.block - 1) / i.block;
        Slice s = u.c.take(bytes * rows, Readback);
        if (!s) return E_OUTOFMEMORY;
        transfer(u, Op::ImageReadback, source, from_sub, u32(f.left), u32(f.top), 0, w, h, 1, s.place(), bytes, bytes * rows);
        to.waiting.push_back({to_sub, u.c.serial(), bytes, rows, bytes, u32(r.left), u32(r.top), s});
        return S_OK;
    }
    const bool same = w == u32(r.right - r.left) && h == u32(r.bottom - r.top) && to.form->dxgi == source.form->dxgi;
    if (same && to.samples == 1) {
        copy_image(u, Op::CopyImage, source, from_sub, u32(f.left), u32(f.top), to, to_sub, u32(r.left), u32(r.top), w, h);
        return S_OK;
    }
    if (source.deep() || to.deep()) return S_OK;
    quad(u, single_view(u, source, from_sub), max_u(1, source.width >> from_sub % source.mips), max_u(1, source.height >> from_sub % source.mips), f, to, to_sub, r, smooth);
    return S_OK;
}
HRESULT WINAPI blit(HANDLE h, const BltArgs* a) {
    Use u(h);
    return blt(u, *tex(a->from), a->from_sub, a->from_rect, *tex(a->to), a->to_sub, a->to_rect, a->flags & 2);
}
HRESULT WINAPI color_fill(HANDLE h, const ColorFillArgs* a) {
    Use u(h);
    Texture9& t = *tex(a->resource);
    if (t.system || t.deep()) return S_OK;
    ClearCmd k{};
    color_of(a->color, k.f);
    clear_view(u, t, a->sub, target_of(u, t, a->sub, false), k, 1, &a->rect);
    return S_OK;
}
HRESULT WINAPI vol_blt(HANDLE h, const VolBltArgs* a) {
    Use u(h);
    Texture9 &from = *tex(a->from), &to = *tex(a->to);
    if (!from.system || to.system) return E_NOTIMPL;
    const auto f = format_info(from.form->dxgi);
    const u32 skip = [&] { u32 n = 0; while (n + 1 < from.mips && max_u(1, from.width >> n) > to.width) ++n; return n; }();
    for (u32 m = 0; m < to.mips && skip + m < from.mips; ++m) {
        const u32 s = skip + m;
        auto end = [&](u32 v) { return max_u(1, (v + (1u << s) - 1) >> s); };
        const u32 l = a->box.left >> s, t = a->box.top >> s, z = a->box.front >> s;
        auto& p = from.parts[s];
        drawn_on(to, m);
        const HRESULT e = upload(u, to, m, {a->x >> m, a->y >> m, a->z >> m, end(a->box.right) - l, end(a->box.bottom) - t, end(a->box.back) - z},
                                 p.memory + size_t(z) * p.slice + size_t(t / f.block) * p.row + l / f.block * f.bytes, p.row, p.slice);
        if (e < 0) return e;
    }
    return S_OK;
}
HRESULT WINAPI tex_blt(HANDLE h, const TexBltArgs* a) {
    Use u(h);
    Texture9 &from = *tex(a->from), &to = *tex(a->to);
    // The runtime may give one with more levels than the other: those of the same size belong together.
    u32 skip = 0;
    while (skip + 1 < from.mips && (max_u(1, from.width >> skip) > to.width || max_u(1, from.height >> skip) > to.height)) ++skip;
    const u32 block = format_info(from.form->dxgi).block;
    for (u32 m = 0; m < to.mips && skip + m < from.mips; ++m) {
        const u32 s = skip + m, w = max_u(1, from.width >> s), hh = max_u(1, from.height >> s);
        RECT r{a->rect.left >> s, a->rect.top >> s, (a->rect.right + (1 << s) - 1) >> s, (a->rect.bottom + (1 << s) - 1) >> s};
        r.left -= r.left % LONG(block), r.top -= r.top % LONG(block);
        r.right = LONG(min_u(w, (u32(r.right) + block - 1) / block * block)), r.bottom = LONG(min_u(hh, (u32(r.bottom) + block - 1) / block * block));
        if (r.right <= r.left) r.right = r.left + 1;
        if (r.bottom <= r.top) r.bottom = r.top + 1;
        LONG x = a->at.x >> m, y = a->at.y >> m;
        x -= x % LONG(block), y -= y % LONG(block);
        const HRESULT e = blt(u, from, a->face * from.mips + s, r, to, a->face * to.mips + m, {x, y, x + r.right - r.left, y + r.bottom - r.top}, false);
        if (e < 0) return e;
    }
    return S_OK;
}
HRESULT WINAPI buf_blt(HANDLE h, const BufBltArgs* a) {
    Use u(h);
    Texture9 &from = *tex(a->from), &to = *tex(a->to);
    if (!from.system || to.system || a->offset >= to.bytes) return S_OK;
    const u32 size = min_u(a->range.size, to.bytes - a->offset);
    const u8* data = from.parts[0].memory + a->range.offset;
    if (in_use(u, to) && to.bytes > 65536 && size < to.bytes / 2) {  // the GPU puts it there, in its turn
        Slice s = u.c.take(size, Upload);
        if (!s) return E_OUTOFMEMORY;
        memcpy(u.c.at(s), data, size);
        auto& k = u.add<CopyBufferCmd>(Op::CopyBuffer);
        k.to = to.id, k.to_offset = a->offset, k.from = k.from_offset = 0, k.bytes = size, k.pad = 0, k.place = s.place();
        u.c.push();
        u.c.give(s);
        to.busy = to.written = u.c.serial();
        return S_OK;
    }
    if (!move_away(u, to, size < to.bytes)) return E_OUTOFMEMORY;
    memcpy(u.c.at(to.memory) + a->offset, data, size);
    return S_OK;
}
HRESULT WINAPI make_mips(HANDLE h, const MipArgs* a) {
    Use u(h);
    Texture9& t = *tex(a->resource);
    if (t.system || t.mips < 2) return S_OK;
    u.object(Op::GenerateMips, view_of(u, t, false));
    for (u32 i = 0; i < t.fresh.size(); ++i)
        if (i % t.mips) t.fresh[i] = 0;
    return S_OK;
}

// ---- queries ----

enum { QEvent = 8, QOcclusion, QTimestamp, QDisjoint, QFrequency };
void query_command(Use& u, Op op, const Query9& q) {
    auto& k = u.add<QueryCmd>(op);
    k.id = q.id, k.type = u32(q.kind == QTimestamp ? QueryType::Timestamp : QueryType::Occlusion), k.result = q.result.place();
    u.c.push();
}
HRESULT WINAPI create_query(HANDLE h, CreateQueryArgs* a) {
    if (a->kind < QEvent || a->kind > QFrequency) return HRESULT(0x8876086A);  // D3DERR_NOTAVAILABLE
    Use u(h);
    a->query = new Query9{u.c.new_id(Queries), a->kind, 0, {}, false};
    return S_OK;
}
bool measured(const Query9& q) { return q.kind == QOcclusion || q.kind == QTimestamp; }
HRESULT WINAPI destroy_query(HANDLE h, HANDLE o) {
    Use u(h);
    auto* q = static_cast<Query9*>(o);
    if (measured(*q)) u.object(Op::DestroyQuery, q->id);
    u.c.give(q->result);
    u.c.free_id(Queries, q->id);
    delete q;
    return S_OK;
}
HRESULT WINAPI issue_query(HANDLE h, const IssueArgs* a) {
    Use u(h);
    auto& q = *static_cast<Query9*>(a->query);
    if (a->flags & 1 && measured(q)) query_command(u, Op::BeginQuery, q);
    if (!(a->flags & 2)) return S_OK;
    q.ended = true;
    if (measured(q)) {
        u.c.give(q.result);
        q.result = u.c.take(256, Upload);
        if (q.result) query_command(u, Op::EndQuery, q);
    }
    q.serial = u.c.serial();
    return S_OK;
}
HRESULT WINAPI query_data(HANDLE h, const QueryDataArgs* a) {
    Use u(h);
    auto& q = *static_cast<Query9*>(a->query);
    if (q.ended && q.kind != QFrequency && q.kind != QDisjoint) {
        if (q.serial == u.c.serial()) u.c.flush();
        if (!u.c.done(q.serial)) return u.c.lost() ? HRESULT(0x88760868) : S_FALSE;
    }
    const u64 v = measured(q) && q.result ? reinterpret_cast<QueryResult*>(u.c.at(q.result))->value[0] : 0;
    switch (q.kind) {
    case QEvent: *static_cast<BOOL*>(a->data) = TRUE; break;
    case QOcclusion: *static_cast<DWORD*>(a->data) = DWORD(v > 0xFFFFFFFF ? 0xFFFFFFFF : v); break;
    case QTimestamp: memcpy(a->data, &v, 8); break;
    case QDisjoint: *static_cast<BOOL*>(a->data) = FALSE; break;
    case QFrequency: {
        const u64 f = u.c.header().timestamp_frequency;
        memcpy(a->data, &f, 8);
        break;
    }
    }
    return S_OK;
}

// ---- presenting ----

// Also before each present, which sends everything itself; others can only see what is in shared textures.
HRESULT WINAPI flush1(HANDLE h, UINT) {
    Use u(h);
    if (u.d.all_shared.empty()) u.c.wake();
    else u.c.flush();
    return S_OK;
}
HRESULT WINAPI present(HANDLE h, const PresentArgs* a) {
    Device9& d = dev(h);
    if (!a->count || !a->from[0].resource) return S_OK;
    Texture9* t = tex(a->from[0].resource);
    d.pace.before(*d.client);
    const u32 format = t->form->dxgi;
    const bool shown = format == 85 || format == 87 || format == 88 || format == 24 || format == 28 || format == 10;
    if (t->samples > 1 || !shown) {
        Use u(d);
        Texture9* from = t->samples > 1 ? &resolved(u, *t) : t;
        if (!shown) {  // in colors that the kernel knows
            Texture9*& to = from->plain;
            if (!to) {
                to = new Texture9;
                to->form = form_of(D3DFMT_X8R8G8B8), to->width = t->width, to->height = t->height, to->flags = FTarget;
                create_image(u, *to);
            }
            const RECT all{0, 0, LONG(t->width), LONG(t->height)};
            quad(u, single_view(u, *from, 0), t->width, t->height, all, *to, 0, all, false);
            from = to;
        }
        t = from;
    }
    if (!t->surface)
        if (HRESULT e = make_surface(d, *t, nullptr); e < 0) return e;
    {
        Use u(d);
        auto& k = u.add<PresentCmd>(Op::Present);
        k.image = t->id, k.layer = 0, k.to = t->surface->memory.place(), k.pitch = t->surface->pitch, k.width = t->width, k.height = t->height, k.pad = 0;
        u.c.push();
        t->surface->serial = u.c.flush();
        if (u.c.lost()) return HRESULT(0x88760868);
    }
    const LONGLONG sent = ticks();
    PresentCallbackArgs p;
    memset(&p, 0, sizeof p);
    p.from = t->surface->allocation, p.context = d.present;
    if (auto* to = tex(a->to)) p.to = to->surface ? to->surface->allocation : 0;
    const HRESULT e = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, PresentCallbackArgs*)>(d.kernel[5])(d.runtime, &p);
    d.pace.after(*d.client, sent);
    return e;
}
HRESULT WINAPI set_display_mode(HANDLE h, const DisplayModeArgs* a) {
    Device9& d = dev(h);
    Texture9& t = *tex(a->resource);
    if (!t.surface) return S_OK;
    struct { UINT allocation, format; } m{t.surface->allocation, 0};
    return reinterpret_cast<HRESULT (WINAPI*)(HANDLE, void*)>(d.kernel[4])(d.runtime, &m);
}
HRESULT WINAPI residency(HANDLE, const ResidencyArgs* a) {
    for (UINT i = 0; a->status && i < a->count; ++i) a->status[i] = 1;  // where the GPU reaches it
    return S_OK;
}
HRESULT WINAPI nothing(HANDLE, const void*) { return S_OK; }
HRESULT WINAPI nothing3(HANDLE, const void*, const void*) { return S_OK; }
HRESULT WINAPI no_info(HANDLE, UINT, void*, UINT) { return E_NOTIMPL; }
HRESULT WINAPI validate(HANDLE, UINT* passes) {
    *passes = 1;
    return S_OK;
}
struct ReclaimArgs { const HANDLE* resources; BOOL* discarded; UINT count; };
HRESULT WINAPI reclaim(HANDLE, const ReclaimArgs* a) {
    for (UINT i = 0; a->discarded && i < a->count; ++i) a->discarded[i] = FALSE;
    return S_OK;
}
struct DirectFlipArgs { HANDLE from, to; UINT flags; BOOL yes; };
HRESULT WINAPI no_direct_flip(HANDLE, DirectFlipArgs* a) {
    a->yes = FALSE;
    return S_OK;
}

HRESULT WINAPI destroy_device(HANDLE h) {
    Device9* d = &dev(h);
    {
        Use u(*d);
        if (d->flat)
            for (auto& [k, id] : d->flat->pixel) u.object(Op::DestroyShader, id), u.c.free_id(Shaders, id);
        for (auto& [k, id] : d->geometry) u.object(Op::DestroyShader, id), u.c.free_id(Shaders, id);
        for (u32 id : d->quad_shaders)
            if (id) u.object(Op::DestroyShader, id), u.c.free_id(Shaders, id);
        auto all = [&](auto& list, Op op, int table) {
            for (auto& [k, id] : list) u.object(op, id), u.c.free_id(table, id);
        };
        all(d->blends, Op::DestroyBlend, Blends), all(d->depths, Op::DestroyDepth, Depths), all(d->rasters, Op::DestroyRaster, Rasters), all(d->samplers, Op::DestroySampler, Samplers);
        auto buffer = [&](u32 id) {
            if (id) u.object(Op::DestroyBuffer, id), u.c.free_id(Buffers, id);
        };
        for (auto& b : d->buffers) buffer(b[0]), buffer(b[1]);
        for (u32 id : d->more_streams) buffer(id);
        buffer(d->index_buffer), buffer(d->quad_buffer);
        for (u32 i = 0; i < 3; ++i)
            if (d->black[i]) u.object(Op::DestroyView, d->black[i]), u.c.free_id(Views, d->black[i]), u.object(Op::DestroyImage, d->black_images[i]), u.c.free_id(Images, d->black_images[i]);
        for (auto& s : d->kept) u.c.give(s);
        auto& k = u.add<ContextCmd>(Op::Context);
        k.id = d->context, k.end = 1;
        u.c.push();
        u.c.context = 0;
        u.c.free_id(Contexts, d->context);
        u.c.flush();
    }
    if (d->present) reinterpret_cast<HRESULT (WINAPI*)(HANDLE, const HANDLE*)>(d->kernel[15])(d->runtime, &d->present);
    delete d->flat;
    delete d;
    return S_OK;
}

// ---- what there is ----

void fill_caps(const Header& g, D3DCAPS9& c) {
    c = {};
    c.DeviceType = D3DDEVTYPE_HAL;
    c.Caps = D3DCAPS_READ_SCANLINE;
    c.Caps2 = D3DCAPS2_FULLSCREENGAMMA | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_CANSHARERESOURCE;
    c.Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_LINEAR_TO_SRGB_PRESENTATION | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
    c.PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_TWO | D3DPRESENT_INTERVAL_THREE | D3DPRESENT_INTERVAL_FOUR;
    c.CursorCaps = D3DCURSORCAPS_COLOR;
    c.DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TLVERTEXVIDEOMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY |
                D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_TEXTURENONLOCALVIDMEM | D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX |
                D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_CANBLTSYSTONONLOCAL | D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_PUREDEVICE | 0x06000000;  // shaders and indices of the GPU's own
    c.PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_CLIPTLVERTS |
                          0x2000 /* the fog may be among the vertices */ | D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_INDEPENDENTWRITEMASKS | D3DPMISCCAPS_PERSTAGECONSTANT |
                          D3DPMISCCAPS_SEPARATEALPHABLEND | D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS | D3DPMISCCAPS_MRTPOSTPIXELSHADERBLENDING | D3DPMISCCAPS_POSTBLENDSRGBCONVERT;
    c.RasterCaps = D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_FOGRANGE | D3DPRASTERCAPS_ANISOTROPY |
                   D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_ZFOG | D3DPRASTERCAPS_COLORPERSPECTIVE | D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS |
                   D3DPRASTERCAPS_DEPTHBIAS | (g.max_samples ? D3DPRASTERCAPS_MULTISAMPLE_TOGGLE : 0);
    c.ZCmpCaps = c.AlphaCmpCaps = 0xFF;  // every comparison
    c.SrcBlendCaps = c.DestBlendCaps = 0x3FFF;  // every factor but those of a second color
    c.ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    c.TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE | D3DPTEXTURECAPS_PROJECTED | D3DPTEXTURECAPS_CUBEMAP |
                    D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP | D3DPTEXTURECAPS_MIPCUBEMAP;
    c.TextureFilterCaps = c.CubeTextureFilterCaps = c.VolumeTextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MINFANISOTROPIC |
        D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    c.VertexTextureFilterCaps = c.StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
    c.TextureAddressCaps = c.VolumeTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_BORDER |
        D3DPTADDRESSCAPS_INDEPENDENTUV | D3DPTADDRESSCAPS_MIRRORONCE;
    c.LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP | D3DLINECAPS_FOG;
    c.MaxTextureWidth = c.MaxTextureHeight = 8192, c.MaxVolumeExtent = 2048;
    c.MaxTextureRepeat = c.MaxTextureAspectRatio = 8192, c.MaxAnisotropy = 16;
    c.MaxVertexW = 1e10f, c.GuardBandLeft = c.GuardBandTop = -1e8f, c.GuardBandRight = c.GuardBandBottom = 1e8f;
    c.StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE | D3DSTENCILCAPS_INCRSAT | D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT |
                    D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR | D3DSTENCILCAPS_TWOSIDED;
    c.FVFCaps = D3DFVFCAPS_PSIZE | 8;
    c.TextureOpCaps = 0x03FFFFFF;  // the runtime makes shaders of them all
    c.MaxTextureBlendStages = c.MaxSimultaneousTextures = 8;
    c.VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER |
                             D3DVTXPCAPS_TWEENING | D3DVTXPCAPS_TEXGEN_SPHEREMAP;
    c.MaxActiveLights = 8, c.MaxUserClipPlanes = 6, c.MaxVertexBlendMatrices = 4;
    c.MaxPointSize = 8192;
    c.MaxPrimitiveCount = 0x7FFFFF, c.MaxVertexIndex = 0xFFFFFF, c.MaxStreams = 16, c.MaxStreamStride = 255;
    c.VertexShaderVersion = D3DVS_VERSION(3, 0), c.MaxVertexShaderConst = 256;
    c.PixelShaderVersion = D3DPS_VERSION(3, 0), c.PixelShader1xMaxValue = 3.402823466e38f;
    c.DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES | D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET;
    c.MaxNpatchTessellationLevel = 1;
    c.NumberOfAdaptersInGroup = 0;
    c.DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N | D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
    c.NumSimultaneousRTs = 4;
    c.VS20Caps = {D3DVS20CAPS_PREDICATION, 24, 32, 4};
    c.PS20Caps = {D3DPS20CAPS_ARBITRARYSWIZZLE | D3DPS20CAPS_GRADIENTINSTRUCTIONS | D3DPS20CAPS_PREDICATION | D3DPS20CAPS_NODEPENDENTREADLIMIT | D3DPS20CAPS_NOTEXINSTRUCTIONLIMIT, 24, 32, 4, 512};
    c.MaxVShaderInstructionsExecuted = c.MaxPShaderInstructionsExecuted = 0xFFFFFFFF;
    c.MaxVertexShader30InstructionSlots = c.MaxPixelShader30InstructionSlots = 32768;
}
struct FormatOp { UINT format, ops, flip_samples, blt_samples; UINT more; };
u32 format_ops(const Header& g, FormatOp* to) {
    u32 n = 0;
    for (auto& f : kForms) {
        const u8 can = g.formats[f.dxgi];
        FormatOp o{f.name, f.ops, 0, 0, 0};
        if (f.ops & OpDepth) {
            if (!(can & Depth)) continue;
        } else {
            if (!(can & Sampled)) continue;
            if (!(can & Target)) o.ops &= ~(OpTarget | OpMips | OpSrgbWrite | OpDisplay);
            if (!(can & Filtered)) o.ops = (o.ops | OpNoFilter) & ~OpMips;
            if (o.ops & OpTarget && !(can & Blendable)) o.ops |= OpNoBlend;
        }
        if (o.ops & (OpTarget | OpDepth) && f.name != D3DFMT_D16_LOCKABLE && f.name != D3DFMT_D32F_LOCKABLE)
            o.flip_samples = o.blt_samples = 1 | (g.max_samples & 2 ? 2 : 0) | (g.max_samples & 4 ? 8 : 0) | (g.max_samples & 8 ? 0x80 : 0);
        if (to) to[n] = o;
        ++n;
    }
    return n;
}
HRESULT WINAPI caps(HANDLE, const CapsArgs* a) {
    const Header& g = Client::get()->header();
    enum { CFormatCount = 3, CFormats, CQueryCount = 6, CQueries, CCaps9 = 13, CArchitecture = 34 };
    auto* n = static_cast<UINT*>(a->data);
    switch (a->type) {
    case CFormatCount: *n = format_ops(g, nullptr); return S_OK;
    case CFormats:
        if (a->size < format_ops(g, nullptr) * sizeof(FormatOp)) return E_INVALIDARG;
        format_ops(g, static_cast<FormatOp*>(a->data));
        return S_OK;
    case CQueryCount: *n = g.timestamp_frequency ? 5 : 2; return S_OK;
    case CQueries:
        for (UINT i = 0; i < a->size / 4 && i < 5; ++i) n[i] = QEvent + i;
        return S_OK;
    case CCaps9:
        static_assert(sizeof(D3DCAPS9) == 304);
        if (a->size < sizeof(D3DCAPS9)) return E_INVALIDARG;
        fill_caps(g, *static_cast<D3DCAPS9*>(a->data));
        return S_OK;
    case CArchitecture: *n = 1; return S_OK;  // it draws tile by tile
    }
    return E_NOTIMPL;
}

template <typename R, typename... A>
void* fn(R (WINAPI* f)(A...)) { return reinterpret_cast<void*>(f); }

// Counters of the GPU and marks for tools: there are none, but the runtime takes a driver without these functions for an old one.
struct CounterInfo {
    UINT last, at_once;
    BYTE units;
};
HRESULT WINAPI counter_info(HANDLE, CounterInfo* a) {
    *a = {};
    return S_OK;
}
HRESULT WINAPI counter(HANDLE, UINT, void*, void*, char*, UINT*, char*, UINT*, char*, UINT*) { return E_INVALIDARG; }
HRESULT WINAPI no_update(HANDLE, const void*) { return E_NOTIMPL; }
HRESULT WINAPI marker(HANDLE) { return S_OK; }
HRESULT WINAPI marker_mode(HANDLE, UINT, UINT) { return S_OK; }
HRESULT WINAPI create_device(HANDLE, CreateDeviceArgs* a) {
    Client* client = Client::get();
    if (!client) return E_FAIL;
    auto* d = new Device9;
    d->client = client, d->runtime = a->device;
    memcpy(d->kernel, a->kernel, sizeof d->kernel);  // the runtime's table does not stay
    d->forget();
    // What the runtime does not say because Direct3D begins with it.
    d->rs[D3DRS_ZFUNC] = 4, d->rs[D3DRS_FILLMODE] = 3, d->rs[D3DRS_CULLMODE] = 3, d->rs[D3DRS_SHADEMODE] = 2, d->rs[D3DRS_ALPHAFUNC] = 8, d->rs[D3DRS_BLENDFACTOR] = ~0u;
    d->rs[D3DRS_MULTISAMPLEMASK] = ~0u, d->rs[D3DRS_MULTISAMPLEANTIALIAS] = 1, d->rs[D3DRS_POINTSIZE] = 0x3F800000;
    for (u32 s : {D3DRS_COLORWRITEENABLE, D3DRS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3}) d->rs[s] = 15;
    for (u32 i = 0; i < 8; ++i) d->stage[i][TCoordinates] = i;
    for (auto& s : d->stage) s[TAddressU] = s[TAddressV] = s[TAddressW] = s[TMag] = s[TMin] = s[TAnisotropy] = 1;
    {
        Locked l(*client);
        d->context = client->new_id(Contexts);
    }
    struct {
        UINT node, engine, flags;
        void* data;
        UINT size;
        HANDLE context;
        void* commands; UINT commands_size; void* allocations; UINT allocations_size; void* patches; UINT patches_size;
        u64 address;
    } ctx = {};
    if (HRESULT e = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, void*)>(d->kernel[14])(d->runtime, &ctx); e < 0) {
        delete d;
        return e;
    }
    d->present = ctx.context;
    a->device = d;

    void** t = a->funcs;  // those that a driver for WDDM 2.0 does not have stay empty: the runtime refuses it otherwise
    enum {  // D3DDDI_DEVICEFUNCS, by position
        SetRenderState, UpdateWInfo, ValidateDevice, SetTextureStageState, SetTexture, SetPixelShader, SetPixelShaderConst, SetStreamSourceUm, SetIndices, SetIndicesUm,
        DrawPrimitive, DrawIndexedPrimitive, DrawRectPatch, DrawTriPatch, DrawPrimitive2, DrawIndexedPrimitive2, StateSet = 19, SetPriority, Clear, UpdatePalette, SetPalette,
        SetVertexShaderConst, MultiplyTransform, SetTransform, SetViewport, SetZRange, SetMaterial, SetLight, CreateLight, DestroyLight, SetClipPlane, GetInfo, Lock, Unlock,
        DestroyResource = 38, SetDisplayMode, CreateVertexShaderFunc = 42, DeleteVertexShaderFunc, SetVertexShaderFunc, CreateVertexShaderDecl, DeleteVertexShaderDecl,
        SetVertexShaderDecl, SetVertexShaderConstI, SetVertexShaderConstB, SetScissorRect, SetStreamSource, SetStreamSourceFreq, SetConvolutionKernelMono, ComposeRects, Blt,
        ColorFill, DepthFill, CreateQuery, DestroyQuery, IssueQuery, GetQueryData, SetRenderTarget, SetDepthStencil, GenerateMipSubLevels, SetPixelShaderConstI,
        SetPixelShaderConstB, CreatePixelShader, DeletePixelShader, DestroyDevice = 91, QueryResourceResidency, OpenResource, ResolveSharedResource = 120, VolBlt1, BufBlt1,
        TexBlt1, DiscardResource, OfferResources, ReclaimResources, CheckDirectFlipSupport, CreateResource2, Flush1 = 132, CheckCounterInfo, CheckCounter, UpdateSubresourceUP, Present1,
        SetMarker = 138, SetMarkerMode, TrimResidencySet, GetCaps = 143,
    };
    for (int i : {StateSet, SetPriority, SetPalette, MultiplyTransform, SetTransform, SetMaterial, CreateLight, DestroyLight, SetConvolutionKernelMono, ComposeRects, DepthFill,
                  ResolveSharedResource, DiscardResource, OfferResources, TrimResidencySet}) t[i] = fn(nothing);
    t[UpdatePalette] = t[SetLight] = fn(nothing3);
    t[SetRenderState] = fn(set_state), t[UpdateWInfo] = fn(set_winfo), t[ValidateDevice] = fn(validate), t[SetTextureStageState] = fn(set_stage_state);
    t[SetTexture] = fn(set_texture), t[SetPixelShader] = fn(set_pixel_shader), t[SetVertexShaderFunc] = fn(set_vertex_shader), t[SetVertexShaderDecl] = fn(set_decl);
    t[SetPixelShaderConst] = fn(set_constants<0>), t[SetPixelShaderConstI] = fn(set_ints<0>), t[SetPixelShaderConstB] = fn(set_bools<0>);
    t[SetVertexShaderConst] = fn(set_constants<1>), t[SetVertexShaderConstI] = fn(set_ints<1>), t[SetVertexShaderConstB] = fn(set_bools<1>);
    t[SetStreamSource] = fn(set_stream), t[SetStreamSourceUm] = fn(set_stream_memory), t[SetStreamSourceFreq] = fn(set_frequency);
    t[SetIndices] = fn(set_indices), t[SetIndicesUm] = fn(set_index_memory);
    t[DrawPrimitive] = fn(draw_primitive), t[DrawIndexedPrimitive] = fn(draw_indexed_primitive), t[DrawPrimitive2] = fn(draw_primitive2), t[DrawIndexedPrimitive2] = fn(draw_indexed_primitive2);
    t[DrawRectPatch] = t[DrawTriPatch] = fn(no_patch);
    t[Clear] = fn(clear), t[SetViewport] = fn(set_viewport), t[SetZRange] = fn(set_range), t[SetScissorRect] = fn(set_scissor), t[SetClipPlane] = fn(set_plane);
    t[GetInfo] = fn(no_info), t[Lock] = fn(lock), t[Unlock] = fn(unlock), t[CreateResource2] = fn(create_resource), t[OpenResource] = fn(open_resource);
    t[DestroyResource] = fn(destroy_resource), t[QueryResourceResidency] = fn(residency), t[SetDisplayMode] = fn(set_display_mode);
    t[CreateVertexShaderFunc] = t[CreatePixelShader] = fn(create_vertex_shader), t[DeleteVertexShaderFunc] = t[DeletePixelShader] = fn(delete_shader);
    t[CreateVertexShaderDecl] = fn(create_decl), t[DeleteVertexShaderDecl] = fn(delete_decl);
    t[Blt] = fn(blit), t[ColorFill] = fn(color_fill), t[VolBlt1] = fn(vol_blt), t[BufBlt1] = fn(buf_blt), t[TexBlt1] = fn(tex_blt), t[GenerateMipSubLevels] = fn(make_mips);
    t[CreateQuery] = fn(create_query), t[DestroyQuery] = fn(destroy_query), t[IssueQuery] = fn(issue_query), t[GetQueryData] = fn(query_data);
    t[SetRenderTarget] = fn(set_target), t[SetDepthStencil] = fn(set_depth), t[Flush1] = fn(flush1), t[Present1] = fn(present), t[DestroyDevice] = fn(destroy_device);
    t[ReclaimResources] = fn(reclaim), t[CheckDirectFlipSupport] = fn(no_direct_flip), t[GetCaps] = fn(caps);
    t[CheckCounterInfo] = fn(counter_info), t[CheckCounter] = fn(counter), t[UpdateSubresourceUP] = fn(no_update), t[SetMarker] = fn(marker), t[SetMarkerMode] = fn(marker_mode);
    return S_OK;
}
HRESULT WINAPI close_adapter(HANDLE) { return S_OK; }

}  // namespace

extern "C" HRESULT WINAPI OpenAdapter(OpenAdapterArgs* a) {
    if (a->interface_version != 9 || !Client::get()) {  // DirectDraw and what came before 9: Windows' own driver, which draws with the processor
        HMODULE warp = LoadLibraryW(L"d3d10warp.dll");
        auto open = warp ? reinterpret_cast<HRESULT (WINAPI*)(OpenAdapterArgs*)>(reinterpret_cast<void*>(GetProcAddress(warp, "OpenAdapter"))) : nullptr;
        return open ? open(a) : E_FAIL;
    }
    a->funcs->caps = fn(caps), a->funcs->create_device = fn(create_device), a->funcs->close = fn(close_adapter);
    a->adapter = a->funcs;
    a->driver_version = 0x5002;  // WDDM 2.0
    return S_OK;
}
