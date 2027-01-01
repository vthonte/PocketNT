// pntd3d.dll: the user-mode display driver for the phone's GPU. It keeps no pictures itself: it
// turns the runtime's calls into commands for the process that has the Vulkan driver, and hands
// out the memory textures and buffers go through.
#include <math.h>
#include <string.h>

#include "client.hpp"
#include "ddi.hpp"
#include "shared.hpp"

namespace {

constexpr HRESULT kStillDrawing = HRESULT(0x887B0001);  // DXGI_DDI_ERR_WASSTILLDRAWING, not DXGI's own

// NV12, P010 and P016, the pictures of videos: the brightness of each pixel, then the colours of every four. Here they are two
// images, which shaders see as two anyway.
bool planar(u32 f) { return f >= 103 && f <= 105; }
u32 plane_format(u32 f, u32 plane) { return f == 103 ? (plane ? 49 : 61) : plane ? 35 : 56; }  // R8, R8G8, R16, R16G16
struct Resource {
    u32 id;
    bool buffer, staging;
    u8 usage;
    bool gpu_writes;  // the GPU may have written to it since the processor did
    u32 bytes;        // of a buffer, or of a staging texture in all
    u32 format, dimension, width, height, depth, mips, layers, samples, bind, stride;
    Slice written;    // how many bytes stream output has put in this buffer
    Slice memory;     // a buffer's, a staging or dynamic texture's
    Slice shown;      // of a swap chain's last buffer: the frame that is on the screen, as the present has copied it
    u32 shown_busy;   // the submission that copies it there
    u32 busy;         // the last submission that uses a staging resource
    u32 mapped;       // which part of a dynamic texture
    Surface* surface;
    UINT opened;      // the kernel's handle, of a texture that another device has made
    u32 colors;       // of a planar texture: the image of its second plane
    u8 planes, plane;  // 2 and which one: for what is done to one after the other (plane_of)
    bool tight;       // its rows are without gaps: a frame that the kernel has

    Resource plane_of(u32 n) const {
        Resource p = *this;
        p.format = plane_format(format, n), p.planes = 2, p.plane = u8(n), p.id = n ? colors : id;
        return p;
    }

    struct Part { u32 offset, w, h, d, row, slice; };
    Part part(u32 mip) const {
        auto f = format_info(planar(format) ? plane_format(format, 0) : format);
        Part p{0, max_u(1, width >> mip), max_u(1, height >> mip), max_u(1, depth >> mip), 0, 0};
        if (plane) p.w = (p.w + 1) / 2, p.h = (p.h + 1) / 2;
        p.row = (p.w + f.block - 1) / f.block * f.bytes;
        p.slice = (p.h + f.block - 1) / f.block * p.row;
        return p;
    }
    // A level as programs see it when they map it. Its rows begin at multiples of 64 bytes, as with the drivers for PCs: OpenTTD
    // works out how many texels are in a row in a way that is only right for multiples of 32.
    Part mapped_part(u32 mip) const {
        Part p = part(mip);
        if (tight) return p;
        const u32 rows = p.slice / p.row, unit = format_info(format).bytes == 12 ? 192 : 64;
        p.row = (p.row + unit - 1) / unit * unit;
        p.slice = rows * p.row;
        return p;
    }
    // What a level takes in memory.
    u32 level_size(u32 mip) const {
        Part p = mapped_part(mip);
        if (!planes && !planar(format)) return (p.slice * p.d + 63) & ~63u;
        const u32 rows = max_u(1, height >> mip);
        return (p.row * (rows + (rows + 1) / 2) + 63) & ~63u;
    }
    // Subresource s of a texture that lies in memory: all levels of one layer, then the next.
    Part linear(u32 s) const {
        u32 mip = s % mips, layer = s / mips, at = 0, all = 0;
        for (u32 m = 0; m < mips; ++m) {
            if (m == mip) at = all;
            all += level_size(m);
        }
        Part p = mapped_part(mip);
        p.offset = at + layer * all + (plane ? max_u(1, height >> mip) * p.row : 0);
        return p;
    }
    u32 linear_size() const {
        u32 all = 0;
        for (u32 m = 0; m < mips; ++m) all += level_size(m);
        return all * layers;
    }
};
struct ViewObject {
    u32 id;
    ViewKind kind;
    Resource* of;
    Slice counter;
};
struct Numbered {
    u32 id;
};
struct Query {
    u32 id, kind;
    u32 serial;
    Slice result;
    bool began, ended;
};
struct Device {
    Client* client;
    u32 context;
    Handle runtime, core;
    void* const* kernel;     // D3DDDI_DEVICECALLBACKS
    void* const* callbacks;  // D3D11DDI_CORELAYER_DEVICECALLBACKS
    void** dxgi;             // DXGI_DDI_BASE_CALLBACKS
    HANDLE present;          // the kernel's context
    u32 cs_uav[64];
    bool skip;               // a predicate says not to draw
    Resource* streams[4];
    Resource* vertices;      // in slot 0, for DrawAuto
    UINT vertex_stride, vertex_offset;
    Pace pace;
    u32 direct_slot;
    u32 cur_shader[6];
    u32 cur_cb[6][16], cur_cb_off[6][16];
    u32 cur_srv[6][128];
    u32 cur_sampler[6][16];
    VertexBuffer cur_vb[32];
    u32 cur_ib, cur_ib_fmt, cur_ib_off;
    u32 cur_layout, cur_topology, cur_raster, cur_depth, cur_depth_ref;
    u32 cur_blend, cur_blend_mask;
    float cur_blend_factor[4];
    u32 cur_rtv[8], cur_dsv;
    bool cur_targets_valid, cur_targets_uav;
    u32 cur_vp_count;
    float cur_vp[16][6];
    u32 cur_scissor_count;
    RECT cur_scissor[16];

    void reset_cached_state() {
        memset(cur_shader, 0xFF, sizeof cur_shader);
        memset(cur_cb, 0xFF, sizeof cur_cb);
        memset(cur_cb_off, 0xFF, sizeof cur_cb_off);
        memset(cur_srv, 0xFF, sizeof cur_srv);
        memset(cur_sampler, 0xFF, sizeof cur_sampler);
        memset(cur_vb, 0xFF, sizeof cur_vb);
        cur_ib = cur_ib_fmt = cur_ib_off = ~0u;
        cur_layout = cur_topology = cur_raster = cur_depth = cur_depth_ref = ~0u;
        cur_blend = cur_blend_mask = ~0u;
        cur_targets_valid = false;
        cur_targets_uav = false;
        cur_vp_count = cur_scissor_count = ~0u;
    }
    void forget_buffer(u32 id) {
        for (int s = 0; s < 6; ++s)
            for (int i = 0; i < 16; ++i)
                if (cur_cb[s][i] == id) cur_cb[s][i] = ~0u;
        for (auto& v : cur_vb)
            if (v.buffer == id) v.buffer = ~0u;
        if (cur_ib == id) cur_ib = ~0u;
    }
    void forget_view(u32 id, ViewKind kind) {
        if (kind == ViewKind::Texture) {
            for (int s = 0; s < 6; ++s)
                for (int i = 0; i < 128; ++i)
                    if (cur_srv[s][i] == id) cur_srv[s][i] = ~0u;
        } else if (kind == ViewKind::Target) {
            for (u32 rtv : cur_rtv)
                if (rtv == id) cur_targets_valid = false;
        } else if (kind == ViewKind::Depth) {
            if (cur_dsv == id) cur_targets_valid = false;
        }
    }
    template <Table T>
    void forget_small(u32 id) {
        if constexpr (T == Shaders) {
            for (u32& s : cur_shader)
                if (s == id) s = ~0u;
        } else if constexpr (T == Layouts) {
            if (cur_layout == id) cur_layout = ~0u;
        } else if constexpr (T == Blends) {
            if (cur_blend == id) cur_blend = ~0u;
        } else if constexpr (T == Depths) {
            if (cur_depth == id) cur_depth = ~0u;
        } else if constexpr (T == Rasters) {
            if (cur_raster == id) cur_raster = ~0u;
        } else if constexpr (T == Samplers) {
            for (int s = 0; s < 6; ++s)
                for (int i = 0; i < 16; ++i)
                    if (cur_sampler[s][i] == id) cur_sampler[s][i] = ~0u;
        }
    }

    void error(HRESULT e) { reinterpret_cast<void (WINAPI*)(Handle, HRESULT)>(callbacks[0])(core, e); }
};

Device& dev(Handle h) { return *static_cast<Device*>(h.p); }

template <typename R, typename... A>
void* fn(R (WINAPI* f)(A...)) { return reinterpret_cast<void*>(f); }

// The lock, with this device's commands.
struct Use : Locked {
    Device& d;
    explicit Use(Handle h) : Use(dev(h)) {}
    explicit Use(Device& d) : Locked(*d.client), d(d) {
        if (c.context != d.context) {
            auto* k = c.command<ContextCmd>(Op::Context);
            k->id = d.context;
            k->end = 0;
            c.push();
            c.context = d.context;
            d.reset_cached_state();
        }
    }
    template <typename T>
    T& add(Op op, u32 extra = 0) { return *c.command<T>(op, extra); }
    void object(Op op, u32 id, u32 value = 0) {
        auto& k = add<ObjectCmd>(op);
        k.id = id, k.value = value;
        c.push();
    }
};

// ---- buffers and textures ----

struct MipInfo { UINT w, h, d, pw, ph, pd; };
struct Data { const void* memory; UINT row, slice; };
struct CreateResourceArgs {  // D3D11DDIARG_CREATERESOURCE
    const MipInfo* mips;
    const Data* data;
    UINT dimension, usage, bind, map, misc, format, samples, quality, levels, layers;
    void* primary;
    UINT stride;
};
enum { kBuffer = 1, kTexture1D, kTexture2D, kTexture3D, kCube, kBufferEx };
enum { kDynamic = 2, kStaging = 3 };

struct Box { INT left, top, front, right, bottom, back; };

void transfer(Use& u, Op op, const Resource& image, u32 sub, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, Place at, u32 row, u32 slice) {
    auto& k = u.add<TransferCmd>(op);
    k.image = image.id;
    k.mip = sub % image.mips;
    k.layer = sub / image.mips;
    k.x = x, k.y = y, k.z = z, k.w = w, k.h = h, k.d = d;
    k.at = at;
    k.row_pitch = row, k.slice_pitch = slice;
    u.c.push();
}

// Memory for texels: Vulkan wants the offset to be a multiple of their size.
Slice take_texels(Client& c, u32 size, u32 bytes, u32& skip) {
    Slice s = c.take(size + (bytes == 12 ? 12 : 0), Upload);
    skip = bytes == 12 ? (12 - s.offset % 12) % 12 : 0;
    return s;
}

void upload(Use& u, const Resource& r, u32 sub, const Box* box, const void* data, u32 row, u32 slice) {
    if (planar(r.format)) {
        const Box all{0, 0, 0, INT(max_u(1, r.width >> sub % r.mips)), INT(max_u(1, r.height >> sub % r.mips)), 1}, &b = box ? *box : all;
        const Box half{b.left / 2, b.top / 2, b.front, (b.right + 1) / 2, (b.bottom + 1) / 2, b.back};
        upload(u, r.plane_of(0), sub, &b, data, row, slice);
        return upload(u, r.plane_of(1), sub, &half, static_cast<const u8*>(data) + u64(row) * u32(b.bottom - b.top), row, slice);
    }
    auto f = format_info(r.format);
    auto p = r.part(sub % r.mips);
    Box b = box ? *box : Box{0, 0, 0, INT(p.w), INT(p.h), INT(p.d)};
    if (b.right <= b.left || b.bottom <= b.top || b.back <= b.front) return;
    u32 w = u32(b.right - b.left), h = u32(b.bottom - b.top), d = u32(b.back - b.front);
    u32 bytes = (w + f.block - 1) / f.block * f.bytes, rows = (h + f.block - 1) / f.block, total = bytes * rows * d, skip;
    Slice s = take_texels(u.c, total, f.bytes, skip);
    if (!s) return u.d.error(E_OUTOFMEMORY);
    copy_rows(u.c.at(s) + skip, bytes, bytes * rows, static_cast<const u8*>(data), row, slice, bytes, rows, d);
    transfer(u, Op::ImageUpload, r, sub, u32(b.left), u32(b.top), u32(b.front), w, h, d, s.place(skip), bytes, bytes * rows);
    u.c.give(s);
    if (total >= 65536) u.c.wake();
}

void move_buffer(Use& u, Resource& r) {
    auto& k = u.add<BufferCmd>(Op::MoveBuffer);
    k.id = r.id, k.size_bytes = r.bytes;
    k.at = r.memory.place();
    u.c.push();
}

// Memory the kernel can show, and the kernel's object for it.
HRESULT make_surface(Device& d, Resource& r, HANDLE runtime) {
    auto* s = new Surface;
    u32 share = 0;
    auto part = r.part(0);
    s->pitch = part.row;
    const u32 bytes = planar(r.format) ? part.slice + r.plane_of(1).part(0).slice : part.slice;
    {
        Use u(d);
        s->memory = u.c.take(direct_tail(bytes) + sizeof(DirectFrame), Readback);
        if (runtime && s->memory) g_shares.sweep(u), share = g_shares.add(r.id, r.colors);
    }
    HRESULT e = E_OUTOFMEMORY;
    if (s->memory) {
        s->direct = reinterpret_cast<DirectFrame*>(d.client->at(s->memory) + direct_tail(bytes));
        s->direct->serial = 0;
        // First as the kernel's Object::what, then what another device needs that opens it.
        SharedTexture what{{0, r.width, r.height, 1, r.format, s->pitch, bytes, 1 | kDirectTail},
                           GetCurrentProcessId(), r.id, r.colors, share, r.dimension, r.depth, r.mips, r.layers, r.samples, r.bind};
        AllocationInfo info{0, d.client->at(s->memory), &what, sizeof what, 0, 0};
        AllocateArgs al{nullptr, 0, runtime, 0, 1, &info};
        e = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, AllocateArgs*)>(d.kernel[0])(d.runtime.p, &al);
        s->allocation = info.handle;
        if (Use u(d); share && e >= 0) g_shares.find(r.id)->allocation = info.handle;
        if (e < 0) Use(d).c.give(s->memory);
    }
    if (e < 0) {
        say("[pntd3d] no allocation to present: %08x", unsigned(e));
        delete s;
        return e;
    }
    r.surface = s;
    return S_OK;
}

SIZE_T WINAPI size_resource(Handle, const CreateResourceArgs*) { return sizeof(Resource); }
void create_resource_in(Use& u, const CreateResourceArgs* a, Handle to) {
    auto& r = *static_cast<Resource*>(to.p);
    memset(&r, 0, sizeof r);
    r.buffer = a->dimension == kBuffer || a->dimension == kBufferEx;
    r.staging = a->usage == kStaging;
    r.usage = u8(a->usage);
    r.format = a->format;
    r.width = a->mips[0].w;
    r.height = r.buffer ? 1 : max_u(1, a->mips[0].h);
    r.depth = r.buffer ? 1 : max_u(1, a->mips[0].d);
    r.mips = max_u(1, a->levels);
    r.layers = max_u(1, a->layers);
    r.samples = max_u(1, a->samples);
    r.bind = (a->bind & 0x7F) | (a->bind & 0x100 ? 0x80 : 0);  // here 0x80 is PRESENT and 0x100 unordered access
    r.stride = a->stride;
    r.dimension = a->dimension;
    if (r.buffer) {
        r.bytes = r.width;
        r.id = u.c.new_id(Buffers);
        r.memory = u.c.take((r.bytes + 15) & ~15u, r.staging ? Readback : Upload);
        if (!r.memory) return u.d.error(E_OUTOFMEMORY);
        if (a->data) memcpy(u.c.at(r.memory), a->data[0].memory, r.bytes);
        else memset(u.c.at(r.memory), 0, r.bytes);
        auto& k = u.add<BufferCmd>(Op::CreateBuffer);
        k.id = r.id, k.size_bytes = r.bytes, k.at = r.memory.place(), k.bind = r.bind, k.stride = r.stride;
        u.c.push();
        return;
    }
    if (r.dimension == kCube) r.layers = max_u(r.layers, 6);
    if (r.staging) {
        r.bytes = r.linear_size();
        r.memory = u.c.take(r.bytes + 16, Readback);
        if (!r.memory) return u.d.error(E_OUTOFMEMORY);
        if (a->data)
            for (u32 s = 0; s < r.mips * r.layers; ++s) {
                auto p = r.linear(s);
                const u32 rows = p.slice / p.row + (planar(r.format) ? (p.h + 1) / 2 : 0);
                copy_rows(u.c.at(r.memory) + p.offset, p.row, p.slice, static_cast<const u8*>(a->data[s].memory), a->data[s].row, a->data[s].slice, r.part(s % r.mips).row, rows, p.d);
            }
        return;
    }
    const bool two = planar(r.format);
    r.id = u.c.new_id(Images);
    if (two) r.colors = u.c.new_id(Images);
    for (u32 n = 0; n < (two ? 2 : 1); ++n) {
        auto& k = u.add<ImageCmd>(Op::CreateImage);
        k.id = n ? r.colors : r.id, k.format = two ? plane_format(r.format, n) : r.format;
        k.dimension = r.dimension == kTexture1D ? 1 : r.dimension == kTexture3D ? 3 : 2;
        k.width = n ? (r.width + 1) / 2 : r.width, k.height = n ? (r.height + 1) / 2 : r.height;
        k.depth = r.depth, k.mips = r.mips, k.layers = r.layers, k.samples = r.samples;
        k.bind = r.bind | (a->misc & 1 ? 0x28 : 0);
        k.misc = r.dimension == kCube ? 4 : 0;
        u.c.push();
    }
    if (a->data && r.samples == 1)
        for (u32 s = 0; s < r.mips * r.layers; ++s) upload(u, r, s, nullptr, a->data[s].memory, a->data[s].row, a->data[s].slice);
}
void WINAPI create_resource(Handle h, const CreateResourceArgs* a, Handle to, Handle runtime) {
    {
        Use u(h);
        create_resource_in(u, a, to);
    }
    auto& r = *static_cast<Resource*>(to.p);
    // What is shared (2, or one of the later kinds) or shown has to be known to the kernel.
    if ((a->misc & 2) && !r.buffer && r.id) make_surface(dev(h), r, runtime.p);
}

struct OpenResourceArgs {  // D3D10DDIARG_OPENRESOURCE
    UINT count;
    const OpenedAllocation* infos;
    UINT kernel;
    const void* data;
    UINT size;
};
SIZE_T WINAPI size_opened(Handle, const OpenResourceArgs*) { return sizeof(Resource); }
void WINAPI open_resource(Handle h, const OpenResourceArgs* a, Handle to, Handle runtime) {
    Use u(h);
    auto& r = *static_cast<Resource*>(to.p);
    memset(&r, 0, sizeof r);
    auto* t = a->count == 1 && a->infos[0].size >= sizeof(SharedTexture) ? a->infos[0].data : nullptr;
    if (!t || t->process != GetCurrentProcessId() || !g_shares.open(t->image, t->serial)) {
        say("[pntd3d] a shared texture cannot be opened");
        return u.d.error(E_INVALIDARG);
    }
    r.id = t->image;
    r.colors = t->colors;
    r.width = t->what[1], r.height = t->what[2], r.format = t->what[4];
    r.dimension = t->dimension, r.depth = t->depth, r.mips = t->mips, r.layers = t->layers, r.samples = t->samples, r.bind = t->bind;
    r.gpu_writes = true;
    r.opened = a->infos[0].handle;
}
void WINAPI destroy_resource(Handle h, Handle o) {
    auto& r = *static_cast<Resource*>(o.p);
    UINT allocation = 0;
    bool shared = false;
    {
        Use u(h);
        for (auto& s : u.d.streams)
            if (s == &r) s = nullptr;
        if (u.d.vertices == &r) u.d.vertices = nullptr;
        u.c.give(r.written);
        if (auto* o = r.id && !r.buffer ? g_shares.find(r.id) : nullptr) {
            shared = true;
            --o->users;
        } else if (r.id) {
            if (r.buffer) u.d.forget_buffer(r.id);
            u.object(r.buffer ? Op::DestroyBuffer : Op::DestroyImage, r.id);
            u.c.free_id(r.buffer ? Buffers : Images, r.id);
            if (r.colors) u.object(Op::DestroyImage, r.colors), u.c.free_id(Images, r.colors);
        }
        u.c.give(r.memory);
        if (r.surface) {
            u.c.shown(2000000);  // the kernel may still read its last frame; no longer, should the GPU's process hang
            u.c.give(r.surface->memory);
            allocation = r.surface->allocation;
            delete r.surface;
        }
        if (r.opened) allocation = r.opened;
        r.id = 0;
    }
    if (allocation) {
        struct { HANDLE resource; UINT count; const UINT* list; } a{nullptr, 1u, &allocation};
        reinterpret_cast<HRESULT (WINAPI*)(HANDLE, const void*)>(dev(h).kernel[1])(dev(h).runtime.p, &a);
    }
    if (shared) {
        Use u(h);
        g_shares.sweep(u);
    }
}

struct Mapped { void* data; UINT row, slice; };

void WINAPI map(Handle h, Handle o, UINT sub, UINT type, UINT flags, Mapped* m) {
    Use u(h);
    auto& r = *static_cast<Resource*>(o.p);
    if (type == 4 || (!r.staging && type != 5)) {  // WRITE_DISCARD: another piece of memory
        if (!r.staging) {
            Slice s = u.c.take(r.buffer ? (r.bytes + 15) & ~15u : r.linear_size() + 16, Upload);
            if (!s) return u.d.error(E_OUTOFMEMORY);
            u.c.give(r.memory);
            r.memory = s;
            if (r.buffer) move_buffer(u, r);
        }
    } else if (r.staging) {
        if (!u.c.done(r.busy) || r.busy == u.c.serial()) {
            if (flags & 0x100000) {  // DONOTWAIT
                if (r.busy == u.c.serial()) u.c.flush();
                if (!u.c.done(r.busy)) return u.d.error(kStillDrawing);
            }
            if (!u.c.wait(r.busy)) return u.d.error(HRESULT(0x887A0005));  // DXGI_ERROR_DEVICE_REMOVED
        }
    }
    u8* p = u.c.at(r.memory);
    if (r.buffer) {
        *m = {p, r.bytes, r.bytes};
        return;
    }
    auto q = r.linear(sub);
    r.mapped = sub;
    *m = {p + q.offset, q.row, planar(r.format) ? q.slice + (q.h + 1) / 2 * q.row : q.slice};
}
void WINAPI unmap(Handle h, Handle o, UINT sub) {
    auto& r = *static_cast<Resource*>(o.p);
    if (r.buffer || r.staging) return;
    Use u(h);  // a dynamic texture
    if (planar(r.format)) {
        for (u32 n = 0; n < 2; ++n) {
            Resource one = r.plane_of(n);
            auto p = one.linear(sub);
            transfer(u, Op::ImageUpload, one, sub, 0, 0, 0, p.w, p.h, p.d, r.memory.place(p.offset), p.row, p.slice);
        }
        return;
    }
    auto p = r.linear(sub);
    transfer(u, Op::ImageUpload, r, sub, 0, 0, 0, p.w, p.h, p.d, r.memory.place(p.offset), p.row, p.slice);
}
BOOL WINAPI staging_busy(Handle h, Handle o) {
    Use u(h);
    auto& r = *static_cast<Resource*>(o.p);
    return r.busy == u.c.serial() || !u.c.done(r.busy);
}

void copy_buffer(Use& u, Resource& to, u32 at, const Resource* from, u32 from_at, Place place, u32 bytes) {
    auto& k = u.add<CopyBufferCmd>(Op::CopyBuffer);
    k.to = to.id, k.to_offset = at, k.from = from ? from->id : 0, k.from_offset = from_at, k.bytes = bytes, k.place = place;
    u.c.push();
    to.gpu_writes = true;
    to.busy = u.c.serial();
    if (from) const_cast<Resource*>(from)->busy = u.c.serial();
}

void WINAPI update(Handle h, Handle o, UINT sub, const Box* box, const void* data, UINT row, UINT slice) {
    Use u(h);
    auto& r = *static_cast<Resource*>(o.p);
    if (!r.buffer) return upload(u, r, sub, box, data, row, slice);
    u32 at = box ? u32(box->left) : 0, end = box ? min_u(u32(box->right), r.bytes) : r.bytes;
    if (end <= at) return;
    bool all = at == 0 && end == r.bytes, shared = r.bind & 0x90;  // the GPU writes there: views may have its address
    if (!shared && (all || (!r.gpu_writes && r.bytes <= 65536))) {
        // Drawing goes on undisturbed when the buffer moves to memory with the new contents.
        Slice s = u.c.take((r.bytes + 15) & ~15u, Upload);
        if (!s) return u.d.error(E_OUTOFMEMORY);
        u8* p = u.c.at(s);
        if (!all) memcpy(p, u.c.at(r.memory), r.bytes);
        memcpy(p + at, data, end - at);
        u.c.give(r.memory);
        r.memory = s;
        r.gpu_writes = false;
        move_buffer(u, r);
        return;
    }
    Slice s = u.c.take(end - at, Upload);
    if (!s) return u.d.error(E_OUTOFMEMORY);
    memcpy(u.c.at(s), data, end - at);
    copy_buffer(u, r, at, nullptr, 0, s.place(), end - at);
    u.c.give(s);
}

void copy_part(Use& u, Resource& to, u32 to_sub, u32 x, u32 y, u32 z, Resource& from, u32 from_sub, const Box* box) {
    if (to.buffer) {
        u32 a = box ? u32(box->left) : 0, b = box ? u32(box->right) : from.bytes;
        b = min_u(b, from.bytes);
        if (b > a && x < to.bytes) copy_buffer(u, to, x, &from, a, {}, min_u(b - a, to.bytes - x));
        return;
    }
    if (from.shown) {
        Resource frame = from;
        frame.staging = true, frame.tight = true, frame.memory = from.shown, frame.shown = {}, frame.busy = from.shown_busy;
        return copy_part(u, to, to_sub, x, y, z, frame, from_sub, box);
    }
    if (planar(from.format) && planar(to.format)) {
        for (u32 n = 0; n < 2; ++n) {
            Resource t = to.plane_of(n), f = from.plane_of(n);
            const Box part = box ? (n ? Box{box->left / 2, box->top / 2, 0, (box->right + 1) / 2, (box->bottom + 1) / 2, 1} : *box) : Box{};
            copy_part(u, t, to_sub, n ? x / 2 : x, n ? y / 2 : y, z, f, from_sub, box ? &part : nullptr);
            to.busy = t.busy, from.busy = f.busy;
        }
        return;
    }
    auto p = from.part(from_sub % from.mips);
    Box b = box ? *box : Box{0, 0, 0, INT(p.w), INT(p.h), INT(p.d)};
    if (b.right <= b.left || b.bottom <= b.top || b.back <= b.front) return;
    u32 w = u32(b.right - b.left), h = u32(b.bottom - b.top), d = u32(b.back - b.front);
    auto offset = [](const Resource& r, u32 sub, u32 x, u32 y, u32 z, Resource::Part& q) {
        auto f = format_info(r.format);
        q = r.linear(sub);
        return q.offset + z * q.slice + y / f.block * q.row + x / f.block * f.bytes;
    };
    Resource::Part q;
    if (to.staging && from.staging) {
        u.c.wait(from.busy);
        u.c.wait(to.busy);
        auto f = format_info(from.format);
        Resource::Part r;
        u32 at = offset(from, from_sub, u32(b.left), u32(b.top), u32(b.front), q), dst = offset(to, to_sub, x, y, z, r);
        copy_rows(u.c.at(to.memory) + dst, r.row, r.slice, u.c.at(from.memory) + at, q.row, q.slice, (w + f.block - 1) / f.block * f.bytes, (h + f.block - 1) / f.block, d);
    } else if (to.staging) {
        u32 at = offset(to, to_sub, x, y, z, q);
        transfer(u, Op::ImageReadback, from, from_sub, u32(b.left), u32(b.top), u32(b.front), w, h, d, to.memory.place(at), q.row, q.slice);
        to.busy = u.c.serial();
    } else if (from.staging) {
        u32 at = offset(from, from_sub, u32(b.left), u32(b.top), u32(b.front), q);
        transfer(u, Op::ImageUpload, to, to_sub, x, y, z, w, h, d, from.memory.place(at), q.row, q.slice);
        from.busy = u.c.serial();
    } else {
        auto& k = u.add<CopyImageCmd>(Op::CopyImage);
        k.to = to.id, k.to_mip = to_sub % to.mips, k.to_layer = to_sub / to.mips, k.x = x, k.y = y, k.z = z;
        k.from = from.id, k.from_mip = from_sub % from.mips, k.from_layer = from_sub / from.mips;
        k.fx = u32(b.left), k.fy = u32(b.top), k.fz = u32(b.front), k.w = w, k.h = h, k.d = d, k.format = 0;
        u.c.push();
    }
}
void WINAPI copy_region(Handle h, Handle to, UINT to_sub, UINT x, UINT y, UINT z, Handle from, UINT from_sub, const Box* box) {
    Use u(h);
    copy_part(u, *static_cast<Resource*>(to.p), to_sub, x, y, z, *static_cast<Resource*>(from.p), from_sub, box);
}
// Direct3D 11.1 has flags after the parameters of some functions.
void WINAPI update1(Handle h, Handle o, UINT sub, const Box* box, const void* data, UINT row, UINT slice, UINT) { update(h, o, sub, box, data, row, slice); }
void WINAPI copy_region1(Handle h, Handle to, UINT to_sub, UINT x, UINT y, UINT z, Handle from, UINT from_sub, const Box* box, UINT) {
    copy_region(h, to, to_sub, x, y, z, from, from_sub, box);
}
void WINAPI copy(Handle h, Handle to, Handle from) {
    Use u(h);
    auto &t = *static_cast<Resource*>(to.p), &f = *static_cast<Resource*>(from.p);
    for (u32 s = 0, n = t.buffer ? 1 : t.mips * t.layers; s < n; ++s) copy_part(u, t, s, 0, 0, 0, f, s, nullptr);
}
void WINAPI resolve(Handle h, Handle to, UINT to_sub, Handle from, UINT from_sub, UINT format) {
    Use u(h);
    auto &t = *static_cast<Resource*>(to.p), &f = *static_cast<Resource*>(from.p);
    auto& k = u.add<CopyImageCmd>(Op::Resolve);
    memset(static_cast<void*>(&k.to), 0, sizeof k - sizeof(Command));
    k.to = t.id, k.to_mip = to_sub % t.mips, k.to_layer = to_sub / t.mips;
    k.from = f.id, k.from_mip = from_sub % f.mips, k.from_layer = from_sub / f.mips, k.format = format;
    u.c.push();
}

// ---- views ----

struct ViewArgs {  // D3D11DDIARG_CREATESHADERRESOURCEVIEW and the others
    Handle resource;
    UINT format, dimension;
    UINT v[4];
};

void WINAPI create_view(Use& u, ViewKind kind, const ViewArgs* a, const UINT* v, void* to) {
    auto& o = *static_cast<ViewObject*>(to);
    memset(static_cast<void*>(&o), 0, sizeof o);
    auto& r = *static_cast<Resource*>(a->resource.p);
    o.kind = kind;
    o.of = &r;
    o.id = u.c.new_id(Views);
    ViewCmd k{};
    k.id = o.id, k.resource = r.id, k.kind = kind, k.format = a->format, k.mips = 1;
    if (r.colors && format_info(a->format).bytes > format_info(plane_format(r.format, 0)).bytes) k.resource = r.colors;
    enum { DBuffer = 1, D1, D2, D2MS, D3, DCube, D1A, D2A, D2MSA, DCubeA };
    bool ms = r.samples > 1;
    switch (a->dimension) {
    case kBuffer:
    case kBufferEx:
        k.dimension = DBuffer, k.first = v[0], k.count = v[1];
        if (a->dimension == kBufferEx || kind == ViewKind::Uav) k.flags = v[2];
        break;
    case kTexture3D:
        if (kind == ViewKind::Texture) k.dimension = D3, k.mip = v[0], k.mips = v[1];
        else k.dimension = kind == ViewKind::Uav ? D3 : D2A, k.mip = v[0], k.first = v[1], k.count = v[2];
        break;
    case kCube:
        if (kind == ViewKind::Texture) {
            k.mip = v[0], k.mips = v[1], k.first = v[2], k.count = max_u(1, v[3]) * 6;
            k.dimension = v[3] > 1 ? DCubeA : DCube;
            break;
        }
        [[fallthrough]];
    default: {
        bool one = a->dimension == kTexture1D;
        k.mip = v[0], k.first = v[1];
        if (kind == ViewKind::Texture) k.mips = v[2], k.count = v[3];
        else k.count = v[2];
        bool array = k.count > 1;
        k.dimension = one ? (array ? D1A : D1) : ms ? (array ? D2MSA : D2MS) : array ? D2A : D2;
    }
    }
    if (!r.buffer) {
        if (k.mips > r.mips - min_u(k.mip, r.mips)) k.mips = r.mips - min_u(k.mip, r.mips);
        u32 all = r.dimension == kTexture3D ? max_u(1, r.depth >> k.mip) : r.layers;
        if (k.count > all - min_u(k.first, all)) k.count = all - min_u(k.first, all);
    }
    if (kind == ViewKind::Uav && r.buffer && (k.flags & 6)) {  // a hidden counter
        o.counter = u.c.take(256, Upload);
        if (o.counter) *reinterpret_cast<u32*>(u.c.at(o.counter)) = 0, k.counter = o.counter.place();
    }
    auto& c = u.add<ViewCmd>(Op::CreateView);
    k.op = c.op, k.size = c.size;
    c = k;
    u.c.push();
}
SIZE_T WINAPI size_view(Handle, const void*) { return sizeof(ViewObject); }
template <ViewKind K>
void WINAPI create_view(Handle h, const ViewArgs* a, Handle to, Handle) {
    Use u(h);
    create_view(u, K, a, a->v + (K == ViewKind::Depth ? 1 : 0), to.p);  // a depth view has flags first
}
void WINAPI destroy_view(Handle h, Handle o) {
    Use u(h);
    auto& v = *static_cast<ViewObject*>(o.p);
    u.d.forget_view(v.id, v.kind);
    u.object(Op::DestroyView, v.id);
    u.c.free_id(Views, v.id);
    u.c.give(v.counter);
}

// ---- state objects ----

SIZE_T WINAPI size_small(Handle, const void*) { return sizeof(Numbered); }
template <Table T, Op O>
void WINAPI destroy_small(Handle h, Handle o) {
    Use u(h);
    u32 id = static_cast<Numbered*>(o.p)->id;
    u.d.forget_small<T>(id);
    u.object(O, id);
    if (T != Layouts) u.c.free_id(T, id);
}
u32 id_of(Handle h) { return h.p ? static_cast<Numbered*>(h.p)->id : 0; }
static_assert(offsetof(ViewObject, id) == 0 && offsetof(Resource, id) == 0);

struct ElementArgs { UINT slot, offset, format, per_instance, step, reg; };
struct LayoutArgs { const ElementArgs* elements; UINT count; };
void WINAPI create_layout(Handle h, const LayoutArgs* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Layouts);
    auto& k = u.add<LayoutCmd>(Op::CreateLayout, a->count * sizeof(LayoutElement));
    k.id = id, k.count = a->count;
    static_assert(sizeof(ElementArgs) == sizeof(LayoutElement));
    memcpy(static_cast<void*>(&k + 1), a->elements, a->count * sizeof(LayoutElement));
    u.c.push();
}
struct TargetBlendArgs1 { BOOL enable, logic; UINT src, dst, op, src_alpha, dst_alpha, op_alpha, logic_op; u8 mask; };  // Direct3D 11.1
struct TargetBlendArgs { BOOL enable; UINT src, dst, op, src_alpha, dst_alpha, op_alpha; u8 mask; };
template <typename T>
struct BlendArgs { BOOL coverage, independent; T target[8]; };
template <typename T>
void WINAPI create_blend(Handle h, const BlendArgs<T>* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Blends);
    auto& k = u.add<BlendCmd>(Op::CreateBlend);
    k.id = id, k.coverage = a->coverage, k.logic = 0;
    if constexpr (std::is_same_v<T, TargetBlendArgs1>) k.logic = a->target[0].logic ? a->target[0].logic_op + 1 : 0;  // one for all targets
    for (int i = 0; i < 8; ++i) {
        auto& t = a->target[a->independent ? i : 0];
        k.target[i] = {u32(t.enable), t.src, t.dst, t.op, t.src_alpha, t.dst_alpha, t.op_alpha, t.mask};
    }
    u.c.push();
}
struct DepthArgs { BOOL enable; UINT write, func; BOOL stencil, front_on, back_on; u8 read_mask, write_mask; StencilFace front, back; };
void WINAPI create_depth(Handle h, const DepthArgs* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Depths);
    auto& k = u.add<DepthCmd>(Op::CreateDepth);
    k.id = id, k.enable = a->enable, k.write = a->write, k.func = a->func, k.stencil = a->stencil, k.read_mask = a->read_mask, k.write_mask = a->write_mask;
    k.front = a->front, k.back = a->back;
    u.c.push();
}
struct RasterArgs { UINT fill, cull; BOOL ccw; INT bias; float clamp, slope; BOOL clip, scissor, multisample, line_aa; };
struct RasterArgs1 : RasterArgs { UINT forced; };  // Direct3D 11.1
template <typename T>
void WINAPI create_raster(Handle h, const T* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Rasters);
    auto& k = u.add<RasterCmd>(Op::CreateRaster);
    k.id = id, k.forced = 0;
    static_assert(sizeof(RasterArgs1) == 11 * sizeof(UINT));  // and RasterCmd goes on like it
    memcpy(&k.fill, a, sizeof *a);
    u.c.push();
}
struct SamplerArgs { UINT filter, address[3]; float bias; UINT anisotropy, func; float border[4], min, max; };
void WINAPI create_sampler(Handle h, const SamplerArgs* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Samplers);
    auto& k = u.add<SamplerCmd>(Op::CreateSampler);
    k.id = id;
    memcpy(&k.filter, a, sizeof *a);
    u.c.push();
}

void send_shader(Use& u, u32 id, const UINT* code, const StreamEntry* so, u32 n, const UINT* strides, u32 stride_count, u32 raster) {
    auto& k = u.add<ShaderCmd>(Op::CreateShader, code[1] * 4 + n * sizeof(StreamEntry));
    k.id = id, k.words = code[1], k.so_count = n, k.raster_stream = raster;
    for (u32 i = 0; i < 4; ++i) k.so_stride[i] = i < stride_count ? strides[i] : 0;
    memcpy(static_cast<void*>(&k + 1), code, code[1] * 4);
    memcpy(reinterpret_cast<UINT*>(&k + 1) + code[1], so, n * sizeof(StreamEntry));
    u.c.push();
    u.c.wake();
}
SIZE_T WINAPI size_shader(Handle, const UINT*, const void*) { return sizeof(Numbered); }
void WINAPI create_shader(Handle h, const UINT* code, Handle to, Handle, const void*) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Shaders);
    send_shader(u, id, code, nullptr, 0, nullptr, 0, 0);
}
void WINAPI create_compute_shader(Handle h, const UINT* code, Handle to, Handle) { create_shader(h, code, to, {}, nullptr); }
struct StreamArgs { UINT stream, slot, reg; u8 mask; };
struct GeometryArgs { const UINT* code; const StreamArgs* entries; UINT count; const UINT* strides; UINT stride_count, raster; };
SIZE_T WINAPI size_geometry(Handle, const GeometryArgs*, const void*) { return sizeof(Numbered); }
void WINAPI create_geometry(Handle h, const GeometryArgs* a, Handle to, Handle, const void*) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Shaders);
    std::vector<StreamEntry> e;
    u32 at[4] = {};
    for (u32 i = 0; i < a->count; ++i) {
        auto& s = a->entries[i];
        u32 n = u32(__builtin_popcount(s.mask)), slot = s.slot & 3;
        if (s.reg != ~0u && n) e.push_back({u8(s.stream), u8(s.reg), u8(__builtin_ctz(s.mask)), u8(n), u8(slot), {}, at[slot]});
        at[slot] += n * 4;
    }
    UINT strides[4];
    for (u32 i = 0; i < 4; ++i) strides[i] = i < a->stride_count && a->strides && a->strides[i] ? a->strides[i] : at[i];
    static const UINT nothing[] = {0x00010040, 3, 0x0100003E};  // vs_4_0, ret: only the declaration matters
    send_shader(u, id, a->code ? a->code : nothing, e.data(), u32(e.size()), strides, 4, a->raster);
}

// ---- the pipeline's state ----

enum StageNumber { PS, VS, GS, HS, DS, CS };

template <StageNumber S>
void WINAPI set_shader(Handle h, Handle o) {
    Use u(h);
    const u32 id = id_of(o);
    if (u.d.cur_shader[S] == id) return;
    u.d.cur_shader[S] = id;
    u.object(Op::Shader, id, S);
}
template <StageNumber S>
void WINAPI set_shader_ifaces(Handle h, Handle o, UINT, const UINT*, const void*) { set_shader<S>(h, o); }

template <Op O, StageNumber S>
void WINAPI set_slots(Handle h, UINT start, UINT n, const Handle* o) {
    constexpr UINT kLimit = O == Op::Textures ? 128 : 16;
    if (!n || start >= kLimit) return;
    if (n > kLimit - start) n = kLimit - start;
    Use u(h);
    u32* cur = O == Op::Textures ? u.d.cur_srv[S] : u.d.cur_sampler[S];
    u32 ids[kLimit];
    UINT lo = n, hi = 0;
    for (UINT i = 0; i < n; ++i) {
        ids[i] = id_of(o[i]);
        if (cur[start + i] != ids[i]) {
            cur[start + i] = ids[i];
            if (lo == n) lo = i;
            hi = i + 1;
        }
    }
    if (lo >= hi) return;
    const UINT m = hi - lo;
    auto& k = u.add<BindCmd>(O, m * 4);
    k.stage = S, k.start = start + lo, k.count = m, k.parts = 0;
    memcpy(&k + 1, ids + lo, m * 4);
    u.c.push();
}

// Of each buffer the part from first[i] on, in constants of 16 bytes. What lies behind count[i] can still be read.
template <StageNumber S>
void set_constants_range(Handle h, UINT start, UINT n, const Handle* o, const UINT* first, const UINT* count) {
    if (!n || start >= 16) return;
    if (n > 16 - start) n = 16 - start;
    Use u(h);
    u32 ids[16], offs[16];
    const bool ranged = first && count;
    UINT lo = n, hi = 0;
    for (UINT i = 0; i < n; ++i) {
        auto* r = static_cast<Resource*>(o[i].p);
        ids[i] = id_of(o[i]);
        offs[i] = ranged && r && first[i] * 16 < r->bytes ? first[i] * 16 : 0;
        const UINT slot = start + i;
        if (u.d.cur_cb[S][slot] != ids[i] || u.d.cur_cb_off[S][slot] != offs[i]) {
            u.d.cur_cb[S][slot] = ids[i];
            u.d.cur_cb_off[S][slot] = offs[i];
            if (lo == n) lo = i;
            hi = i + 1;
        }
    }
    if (lo >= hi) return;
    const UINT m = hi - lo;
    bool any_off = false;
    for (UINT i = lo; i < hi; ++i) any_off |= offs[i] != 0;
    auto& k = u.add<BindCmd>(Op::Constants, m * (any_off ? 8 : 4));
    k.stage = S, k.start = start + lo, k.count = m, k.parts = any_off;
    auto* p = reinterpret_cast<u32*>(&k + 1);
    memcpy(p, ids + lo, m * 4);
    if (any_off) memcpy(p + m, offs + lo, m * 4);
    u.c.push();
}
template <StageNumber S>
void WINAPI set_constants0(Handle h, UINT start, UINT n, const Handle* o) {
    set_constants_range<S>(h, start, n, o, nullptr, nullptr);
}
template <StageNumber S>
void WINAPI set_constants(Handle h, UINT start, UINT n, const Handle* o, const UINT* first, const UINT* count) {
    set_constants_range<S>(h, start, n, o, first, count);
}

void WINAPI set_layout(Handle h, Handle o) {
    Use u(h);
    const u32 id = id_of(o);
    if (u.d.cur_layout == id) return;
    u.d.cur_layout = id;
    u.object(Op::Layout, id);
}
void WINAPI set_topology(Handle h, UINT t) {
    Use u(h);
    if (u.d.cur_topology == t) return;
    u.d.cur_topology = t;
    u.object(Op::Topology, t);
}
void WINAPI set_raster(Handle h, Handle o) {
    Use u(h);
    const u32 id = id_of(o);
    if (u.d.cur_raster == id) return;
    u.d.cur_raster = id;
    u.object(Op::Raster, id);
}
void WINAPI set_depth(Handle h, Handle o, UINT ref) {
    Use u(h);
    const u32 id = id_of(o);
    if (u.d.cur_depth == id && u.d.cur_depth_ref == ref) return;
    u.d.cur_depth = id, u.d.cur_depth_ref = ref;
    u.object(Op::DepthState, id, ref);
}
void WINAPI set_blend(Handle h, Handle o, const float* f, UINT mask) {
    Use u(h);
    const u32 id = id_of(o);
    const float factor[4] = {f ? f[0] : 1.f, f ? f[1] : 1.f, f ? f[2] : 1.f, f ? f[3] : 1.f};
    if (u.d.cur_blend == id && u.d.cur_blend_mask == mask && !memcmp(u.d.cur_blend_factor, factor, sizeof factor)) return;
    u.d.cur_blend = id, u.d.cur_blend_mask = mask;
    memcpy(u.d.cur_blend_factor, factor, sizeof factor);
    auto& k = u.add<BlendStateCmd>(Op::Blend);
    k.id = id, k.mask = mask;
    memcpy(k.factor, factor, sizeof factor);
    u.c.push();
}
void WINAPI set_vertex_buffers(Handle h, UINT start, UINT n, const Handle* o, const UINT* strides, const UINT* offsets) {
    if (!n || start >= 32) return;
    if (n > 32 - start) n = 32 - start;
    Use u(h);
    if (!start) u.d.vertices = static_cast<Resource*>(o[0].p), u.d.vertex_stride = strides[0], u.d.vertex_offset = offsets[0];
    VertexBuffer vbs[32];
    UINT lo = n, hi = 0;
    for (UINT i = 0; i < n; ++i) {
        vbs[i] = {id_of(o[i]), strides[i], offsets[i]};
        auto& cur = u.d.cur_vb[start + i];
        if (cur.buffer != vbs[i].buffer || cur.stride != vbs[i].stride || cur.offset != vbs[i].offset) {
            cur = vbs[i];
            if (lo == n) lo = i;
            hi = i + 1;
        }
    }
    if (lo >= hi) return;
    const UINT m = hi - lo;
    auto& k = u.add<VertexBuffersCmd>(Op::VertexBuffers, m * sizeof(VertexBuffer));
    k.start = start + lo, k.count = m;
    memcpy(&k + 1, vbs + lo, m * sizeof(VertexBuffer));
    u.c.push();
}
void WINAPI set_index_buffer(Handle h, Handle o, UINT format, UINT offset) {
    Use u(h);
    const u32 id = id_of(o);
    if (u.d.cur_ib == id && u.d.cur_ib_fmt == format && u.d.cur_ib_off == offset) return;
    u.d.cur_ib = id, u.d.cur_ib_fmt = format, u.d.cur_ib_off = offset;
    auto& k = u.add<IndexBufferCmd>(Op::IndexBuffer);
    k.buffer = id, k.format = format, k.offset = offset;
    u.c.push();
}
void WINAPI set_viewports(Handle h, UINT n, UINT, const float (*v)[6]) {
    Use u(h);
    const u32 count = min_u(n, 16);
    if (u.d.cur_vp_count == count && (!count || !memcmp(u.d.cur_vp, v, count * sizeof u.d.cur_vp[0]))) return;
    u.d.cur_vp_count = count;
    if (count) memcpy(u.d.cur_vp, v, count * sizeof u.d.cur_vp[0]);
    auto& k = u.add<ViewportsCmd>(Op::Viewports);
    k.count = count;
    if (count) memcpy(k.v, v, count * sizeof k.v[0]);
    u.c.push();
}
void WINAPI set_scissors(Handle h, UINT n, UINT, const RECT* r) {
    Use u(h);
    const u32 count = min_u(n, 16);
    if (u.d.cur_scissor_count == count && (!count || !memcmp(u.d.cur_scissor, r, count * sizeof u.d.cur_scissor[0]))) return;
    u.d.cur_scissor_count = count;
    if (count) memcpy(u.d.cur_scissor, r, count * sizeof u.d.cur_scissor[0]);
    auto& k = u.add<ScissorsCmd>(Op::Scissors);
    k.count = count;
    if (count) memcpy(k.r, r, count * sizeof k.r[0]);
    u.c.push();
}
void WINAPI set_targets(Handle h, const Handle* t, UINT n, UINT, Handle depth, const Handle* uav, const UINT* counts, UINT uav_start, UINT uav_count, UINT, UINT) {
    Use u(h);
    u32 target[8] = {};
    for (UINT i = 0; i < n && i < 8; ++i) target[i] = id_of(t[i]);
    const u32 dsv = id_of(depth), uc = min_u(uav_count, 64);
    if (!uc && !u.d.cur_targets_uav && u.d.cur_targets_valid && u.d.cur_dsv == dsv && !memcmp(u.d.cur_rtv, target, sizeof target)) return;
    memcpy(u.d.cur_rtv, target, sizeof target);
    u.d.cur_dsv = dsv;
    u.d.cur_targets_valid = true;
    u.d.cur_targets_uav = uc != 0;
    auto& k = u.add<TargetsCmd>(Op::Targets);
    memset(k.target, 0, sizeof k - sizeof(Command));
    memcpy(k.target, target, sizeof target);
    k.depth = dsv;
    k.uav_start = uav_start, k.uav_count = uc;
    for (UINT i = 0; i < uc; ++i) {
        k.uav[i] = id_of(uav[i]);
        k.counts[i] = counts ? counts[i] : ~0u;
        if (uav[i].p) static_cast<ViewObject*>(uav[i].p)->of->gpu_writes = true;
    }
    u.c.push();
}
void WINAPI set_uavs(Handle h, UINT start, UINT n, const Handle* uav, const UINT* counts) {
    Use u(h);
    auto& k = u.add<UavsCmd>(Op::ComputeUavs);
    for (UINT i = 0; i < 64; ++i) k.counts[i] = ~0u;
    for (UINT i = 0; i < n && start + i < 64; ++i) {
        u.d.cs_uav[start + i] = id_of(uav[i]);
        k.counts[start + i] = counts ? counts[i] : ~0u;
        if (uav[i].p) static_cast<ViewObject*>(uav[i].p)->of->gpu_writes = true;
    }
    k.start = 0, k.count = 64;
    memcpy(k.uav, u.d.cs_uav, sizeof k.uav);
    u.c.push();
}
void WINAPI set_streams(Handle h, UINT n, UINT, const Handle* o, const UINT* offsets) {
    Use u(h);
    for (UINT i = 0; i < n && i < 4; ++i) {  // how far stream output has come in each buffer
        auto* r = static_cast<Resource*>(o[i].p);
        if (!r || r->written) continue;
        r->written = u.c.take(256, Upload);  // may submit what there is, so not in the middle of a command
        if (r->written) memset(u.c.at(r->written), 0, 4);
    }
    auto& k = u.add<StreamTargetsCmd>(Op::StreamTargets);
    for (UINT i = 0; i < 4; ++i) {
        auto* r = i < n ? static_cast<Resource*>(o[i].p) : nullptr;
        k.buffer[i] = r ? r->id : 0;
        k.offset[i] = r && offsets ? offsets[i] : ~0u;
        if (r) r->gpu_writes = true;
        u.d.streams[i] = r;
        k.counter[i] = r ? r->written.place() : Place{};
    }
    u.c.push();
}

// ---- drawing ----

void draw_command(Handle h, Op op, u32 count, u32 instances, u32 start, int base, u32 first) {
    Use u(h);
    if (u.d.skip) return;
    auto& k = u.add<DrawCmd>(op);
    k.count = count, k.instances = instances, k.start = start, k.base = base, k.first_instance = first;
    u.c.push();
}
void WINAPI draw(Handle h, UINT n, UINT start) { draw_command(h, Op::Draw, n, 1, start, 0, 0); }
void WINAPI draw_indexed(Handle h, UINT n, UINT start, INT base) { draw_command(h, Op::DrawIndexed, n, 1, start, base, 0); }
void WINAPI draw_instanced(Handle h, UINT n, UINT instances, UINT start, UINT first) { draw_command(h, Op::Draw, n, instances, start, 0, first); }
void WINAPI draw_indexed_instanced(Handle h, UINT n, UINT instances, UINT start, INT base, UINT first) { draw_command(h, Op::DrawIndexed, n, instances, start, base, first); }
void indirect(Handle h, Op op, Handle b, UINT offset, bool indexed) {
    Use u(h);
    if (u.d.skip) return;
    auto& k = u.add<IndirectCmd>(op);
    k.buffer = id_of(b), k.offset = offset, k.indexed = indexed;
    u.c.push();
}
void WINAPI draw_indexed_indirect(Handle h, Handle b, UINT offset) { indirect(h, Op::DrawIndirect, b, offset, true); }
void WINAPI draw_indirect(Handle h, Handle b, UINT offset) { indirect(h, Op::DrawIndirect, b, offset, false); }
void WINAPI dispatch(Handle h, UINT x, UINT y, UINT z) {
    Use u(h);
    if (u.d.skip) return;
    auto& k = u.add<DispatchCmd>(Op::Dispatch);
    k.x = x, k.y = y, k.z = z;
    u.c.push();
}
void WINAPI dispatch_indirect(Handle h, Handle b, UINT offset) { indirect(h, Op::DispatchIndirect, b, offset, false); }
void WINAPI draw_auto(Handle h) {  // as many vertices as stream output has written
    Use u(h);
    if (u.d.skip || !u.d.vertices || !u.d.vertices->written) return;
    auto& k = u.add<CopyCountCmd>(Op::DrawAuto);
    k.counter = u.d.vertices->written.place(), k.offset = u.d.vertex_stride, k.to = u.d.vertex_offset;
    u.c.push();
}

void WINAPI clear_target(Handle h, Handle v, const float* f) {
    Use u(h);
    auto& k = u.add<ClearCmd>(Op::ClearTarget);
    k.view = id_of(v), k.flags = 0;
    memcpy(k.f, f, 16);
    u.c.push();
}
void WINAPI clear_depth(Handle h, Handle v, UINT flags, float depth, u8 stencil) {
    Use u(h);
    auto& k = u.add<ClearCmd>(Op::ClearDepth);
    k.view = id_of(v), k.flags = flags & 3;
    k.f[0] = depth;
    k.u[1] = stencil;
    u.c.push();
}
template <int Numbers>
void WINAPI clear_uav(Handle h, Handle v, const UINT* x) {
    Use u(h);
    auto& k = u.add<ClearCmd>(Op::ClearUav);
    k.view = id_of(v), k.flags = Numbers;
    memcpy(k.u, x, 16);
    u.c.push();
}
enum { HtTarget = 2, HtUav = 12 };  // D3D11DDI_HANDLETYPE
// The whole of a view, or some rectangles.
void WINAPI clear_view(Handle h, UINT type, Handle v, const float* f, const RECT* r, UINT n) {
    if (r && !n) return;
    if (type == HtTarget && !r) return clear_target(h, v, f);
    if (type == HtUav && !r) return clear_uav<0>(h, v, reinterpret_cast<const UINT*>(f));
    if (type != HtTarget) return say("[pntd3d] rectangles of a view of kind %u are not cleared", type);
    Use u(h);
    auto& k = u.add<ClearRectsCmd>(Op::ClearRects, n * sizeof *r);
    k.all.view = id_of(v), k.all.flags = 0, k.count = n;
    memcpy(k.all.f, f, 16);
    static_assert(sizeof(RECT) == 16);
    memcpy(static_cast<void*>(&k + 1), r, n * sizeof *r);
    u.c.push();
}
void WINAPI generate_mips(Handle h, Handle v) { Use(h).object(Op::GenerateMips, id_of(v)); }
void WINAPI copy_count(Handle h, Handle to, UINT offset, Handle view) {
    Use u(h);
    auto& v = *static_cast<ViewObject*>(view.p);
    auto& r = *static_cast<Resource*>(to.p);
    auto& k = u.add<CopyCountCmd>(Op::CopyCount);
    k.to = r.id, k.offset = offset, k.counter = v.counter.place();
    u.c.push();
    r.gpu_writes = true;
    r.busy = u.c.serial();
}
void WINAPI flush(Handle h) { Use(h).c.flush(); }
BOOL WINAPI flush1(Handle h, UINT) {
    flush(h);
    return TRUE;
}

BOOL WINAPI flush2(Handle h, UINT, UINT) {
    flush(h);
    return TRUE;
}

// ---- queries ----

enum { QEvent, QOcclusion, QTimestamp, QDisjoint, QStatistics, QOcclusionAny, QStreamStatistics, QStreamOverflow, QStatistics11 };
struct QueryArgs { UINT kind, misc; };
SIZE_T WINAPI size_query(Handle, const void*) { return sizeof(Query); }
void WINAPI create_query(Handle h, const QueryArgs* a, Handle to, Handle) {
    Use u(h);
    auto& q = *static_cast<Query*>(to.p);
    memset(static_cast<void*>(&q), 0, sizeof q);
    q.kind = a->kind;
    q.id = u.c.new_id(Queries);
}
bool counts_stream(const Query& q) { return q.kind == QStreamStatistics || q.kind == QStreamOverflow || q.kind == 9 || q.kind == 13; }  // of stream 0
bool measured(const Query& q) { return counts_stream(q) || q.kind == QOcclusion || q.kind == QOcclusionAny || q.kind == QTimestamp; }
QueryType type_of(const Query& q) { return counts_stream(q) ? QueryType::StreamOut : q.kind == QTimestamp ? QueryType::Timestamp : q.kind == QOcclusionAny ? QueryType::OcclusionAny : QueryType::Occlusion; }
void query_command(Use& u, Op op, const Query& q) {
    auto& k = u.add<QueryCmd>(op);
    k.id = q.id, k.type = u32(type_of(q)), k.result = q.result.place();
    u.c.push();
}
void WINAPI destroy_query(Handle h, Handle o) {
    Use u(h);
    auto& q = *static_cast<Query*>(o.p);
    if (measured(q)) u.object(Op::DestroyQuery, q.id);
    u.c.give(q.result);
    u.c.free_id(Queries, q.id);
}
void WINAPI begin_query(Handle h, Handle o) {
    Use u(h);
    auto& q = *static_cast<Query*>(o.p);
    q.began = true;
    if (measured(q)) query_command(u, Op::BeginQuery, q);
}
void WINAPI end_query(Handle h, Handle o) {
    Use u(h);
    auto& q = *static_cast<Query*>(o.p);
    q.ended = true;
    if (measured(q)) {
        u.c.give(q.result);  // an earlier result may still be on its way there
        q.result = u.c.take(256, Upload);
        if (q.result) query_command(u, Op::EndQuery, q);
    }
    q.serial = u.c.serial();
}
bool query_result(Use& u, Query& q, void* data, UINT size, bool may_flush, bool wait) {
    if (q.ended && q.kind != QDisjoint) {
        if (wait) {
            u.c.wait(q.serial);
        } else {
            if (q.serial == u.c.serial() && may_flush) u.c.flush();
            if (q.serial == u.c.serial() || !u.c.done(q.serial)) return false;
        }
    }
    u64 v[11] = {};
    if (measured(q) && q.result)
        for (int i = 0; i < 2; ++i) v[i] = reinterpret_cast<QueryResult*>(u.c.at(q.result))->value[i];  // written and needed, of a stream
    u32 n = 8;
    switch (q.kind) {
    case QEvent: v[0] = 1, n = 4; break;
    case QOcclusionAny: n = 4; break;
    case QDisjoint: v[0] = u.c.header().timestamp_frequency, n = 16; break;
    case QStatistics: n = 64; break;
    case QStatistics11: n = 88; break;
    case QStreamOverflow: case 13: v[0] = v[1] > v[0], n = 4; break;
    case 14: case 15: case 16: n = 4; break;
    case QStreamStatistics: case 9: case 10: case 11: case 12: n = 16; break;
    }
    if (data) memcpy(data, v, min_u(n, size));
    return true;
}
void WINAPI query_data(Handle h, Handle o, void* data, UINT size, UINT flags) {
    bool ready;
    {
        Use u(h);
        ready = query_result(u, *static_cast<Query*>(o.p), data, size, !(flags & 1), false);
    }
    if (!ready) dev(h).error(kStillDrawing);
}
void WINAPI set_predicate(Handle h, Handle o, BOOL value) {
    Use u(h);
    u.d.skip = false;
    if (!o.p) return;
    u64 v[2] = {};
    query_result(u, *static_cast<Query*>(o.p), v, sizeof v, true, true);
    u.d.skip = (u32(v[0]) != 0) == (value != 0);
}

// ---- what there is ----

void WINAPI format_support(Handle h, UINT f, UINT* caps) {
    u32 x = f < sizeof dev(h).client->header().formats ? dev(h).client->header().formats[f] : 0, r = 0;
    u32 ms = dev(h).client->header().max_samples;
    if (x & Sampled) r |= 1 | (x & Filtered ? 0x4000 : 0);
    if (x & (Target | Depth)) r |= (x & Target ? 2 : 0) | (ms ? 8 | 0x10 : 0);
    if (f == 21 || f == 22 || f == 46 || f == 47) r &= ~8u;  // half of a depth buffer: only to read
    if (x & Blendable) r |= 4;
    if (x & Vertex) r |= 0x100;
    if (x & Storage) r |= 0x200 | (dev(h).client->header().loads ? 0x20000 : 0);
    if (x & (Vertex | Sampled) && !(x & NoBuffers)) r |= 0x400;
    *caps = r ? r : 0x80000000;
}
void WINAPI sample_quality(Handle h, UINT f, UINT count, UINT* levels) {
    UINT caps;
    format_support(h, f, &caps);
    bool ok = count == 1 || (count <= 8 && (dev(h).client->header().max_samples & count) && !(count & (count - 1)) && (caps & 8) && !(caps >> 31));
    *levels = ok;

}
void WINAPI sample_quality2(Handle h, UINT f, UINT count, UINT flags, UINT* levels) {
    if (flags) *levels = 0;  // of tiled resources, which there are none of
    else sample_quality(h, f, count, levels);
}
// Where a texture's pieces lie in memory: for resources that say so, which there are none of.
void WINAPI no_layout(Handle, Handle, UINT, UINT* allocation, UINT* layout, UINT* transition, void*) { *allocation = *layout = *transition = 0; }
HRESULT WINAPI no_comment(Handle, Handle, WCHAR*, SIZE_T*) { return E_NOTIMPL; }
void WINAPI counter_info(Handle, UINT* info) { info[0] = info[1] = 0, *reinterpret_cast<u8*>(info + 2) = 0; }
void WINAPI check_counter(Handle h, UINT, void*, UINT*, char*, UINT*, char*, UINT*, char*, UINT*) { dev(h).error(HRESULT(0x887B0002)); }
void WINAPI deferred_sizes(Handle, UINT* n, void*) { *n = 0; }
void WINAPI relocate(Handle, void*) {}
void WINAPI destroy_device(Handle h) {
    Device& d = dev(h);
    {
        Use u(d);
        auto& k = u.add<ContextCmd>(Op::Context);
        k.id = d.context, k.end = 1;
        u.c.push();
        u.c.context = 0;
        u.c.free_id(Contexts, d.context);
        u.c.flush();
    }
    if (d.present) reinterpret_cast<HRESULT (WINAPI*)(HANDLE, const HANDLE*)>(d.kernel[15])(d.runtime.p, &d.present);
}
// In a 32-bit program who is called takes the parameters off the stack, so that their number matters.
template <typename... A>
void WINAPI nothing(Handle, A...) {}
void WINAPI no_direct_flip(Handle, Handle, Handle, UINT, BOOL* yes) { *yes = FALSE; }

template <int N, typename... A>
SIZE_T WINAPI missing(Handle, A...) {
    say("[pntd3d] device function %d is not implemented", N);
    return 64;
}
template <int N>
struct Fill {
    static void at(void** t) {
        if constexpr (N == AbandonCommandList) t[N] = fn(missing<N>);
        else if constexpr (N == CalcDeferredContextHandleSize) t[N] = fn(missing<N, UINT, void*>);
        else if constexpr (N == OpenResource || N == CreateCommandList || N == RecycleCreateCommandList) t[N] = fn(missing<N, const void*, Handle, Handle>);
        else t[N] = fn(missing<N, const void*>);  // the rest of those that are not written over
        if constexpr (N > 0) Fill<N - 1>::at(t);
    }
};

// ---- presenting ----

struct PresentArgs {  // DXGI_DDI_ARG_PRESENT
    Handle device, from;
    UINT from_sub;
    Handle to;
    UINT to_sub;
    void* context;
    UINT flags, interval;
};
struct PresentCallbackArgs {  // DXGIDDICB_PRESENT
    UINT from, to;
    void* dxgi;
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

// Has a picture copied to where the kernel can read it.
HRESULT copy_out(Device& d, Resource& r, UINT sub) {
    if (!r.surface)
        if (HRESULT e = make_surface(d, r, nullptr); e < 0) return e;
    Use u(d);
    auto& k = u.add<PresentCmd>(Op::Present);
    k.image = r.id, k.layer = sub / r.mips, k.to = r.surface->memory.place(), k.pitch = r.surface->pitch, k.width = r.width, k.height = r.height;
    u.c.push();
    return S_OK;
}
HRESULT WINAPI present(PresentArgs* a) {
    Device& d = dev(a->device);
    auto& r = *static_cast<Resource*>(a->from.p);
    // The GPU starts on the frame, and nobody waits for it here: the kernel does, in the call or after it (NtGdiDdDDIPresent), while
    // the program records the next frame. There is one copy for the kernel to read, so the frame before has to be read first.
    d.pace.before(*d.client);
    const auto& hdr = d.client->header();
    const u32 active_swap = hdr.direct_swap_id;
    const bool fmt_ok = (r.format >= 87 && r.format <= 88) || (r.format >= 90 && r.format <= 93) || (r.format >= 27 && r.format <= 29);
    const bool use_direct = active_swap != 0 && fmt_ok && !a->to.p &&
                            r.width == hdr.direct_width && r.height == hdr.direct_height;
    if (use_direct) {
        if (!r.surface)
            if (HRESULT e = make_surface(d, r, nullptr); e < 0) return e;
        const u32 slot = d.direct_slot++ % kDirectSlots;
        {
            Use u(d);
            auto& k = u.add<DirectPresentCmd>(Op::DirectPresent);
            k.image = r.id;
            k.layer = a->from_sub / r.mips;
            k.width = r.width;
            k.height = r.height;
            k.slot = slot;
            k.swap_id = active_swap;
            u.c.push();
            r.surface->serial = u.c.flush();
            if (u.c.lost()) return HRESULT(0x887A0005);
        }
        *r.surface->direct = {r.surface->serial, active_swap, slot, r.surface->memory.place(), r.surface->pitch, r.width, r.height};
    } else {
        if (HRESULT e = copy_out(d, r, a->from_sub); e < 0) return e;
        r.surface->direct->serial = 0;
        if (Use u(d); r.surface->serial = u.c.flush(), u.c.lost()) return HRESULT(0x887A0005);
    }
    const LONGLONG sent = ticks();
    PresentCallbackArgs p;
    memset(&p, 0, sizeof p);
    p.from = r.surface->allocation;
    if (a->to.p) {
        auto* t = static_cast<Resource*>(a->to.p);
        p.to = t->surface ? t->surface->allocation : 0;
    }
    p.dxgi = a->context;
    p.context = d.present;
    const HRESULT e = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, PresentCallbackArgs*)>(d.dxgi[0])(d.runtime.p, &p);
    d.pace.after(*d.client, sent);
    return e;
}
struct Surface1 { Handle resource; UINT sub; };
struct Present1Args {  // DXGI_DDI_ARG_PRESENT1
    Handle device;
    const Surface1* from;
    UINT count;
    Handle to;
    UINT to_sub;
    void* context;
    UINT flags, interval;
};
HRESULT WINAPI present1(Present1Args* a) {
    // DirectComposition shows all textures that it has drawn on at once. The kernel hears of the last, and reads the others too.
    const Surface1& last = a->from[a->count - 1];
    for (const Surface1* s = a->from; s != &last; ++s)
        if (HRESULT e = copy_out(dev(a->device), *static_cast<Resource*>(s->resource.p), s->sub); e < 0) return e;
    PresentArgs p{a->device, last.resource, last.sub, a->to, a->to_sub, a->context, a->flags, a->interval};
    return present(&p);
}
struct RotateArgs { Handle device; const Handle* resources; UINT count; };
HRESULT WINAPI rotate(RotateArgs* a) {
    // A present copies, so the first buffer stays what is drawn to. The last one is now the frame that was shown: if the next one is
    // new in parts only, Direct3D takes from there what else has changed since the buffer was drawn to.
    auto &first = *static_cast<Resource*>(a->resources[0].p), &last = *static_cast<Resource*>(a->resources[a->count - 1].p);
    if (&first != &last && first.surface) last.shown = first.surface->memory, last.shown_busy = first.surface->serial;
    return S_OK;
}
struct GammaCaps { BOOL scale; float max, min; UINT points; float at[1025]; };
struct GammaArgs { Handle device; GammaCaps* caps; };
HRESULT WINAPI gamma_caps(GammaArgs* a) {
    a->caps->scale = FALSE, a->caps->max = 1, a->caps->min = 0, a->caps->points = 17;
    for (int i = 0; i < 17; ++i) a->caps->at[i] = float(i) / 16;
    return S_OK;
}
HRESULT WINAPI fine(void*) { return S_OK; }
struct ResidencyArgs { Handle device; const Handle* resources; UINT* status; SIZE_T count; };
HRESULT WINAPI residency(ResidencyArgs* a) {
    for (SIZE_T i = 0; i < a->count; ++i) a->status[i] = 1;  // fully resident
    return S_OK;
}
struct BltArgs { Handle device, to; UINT to_sub, left, top, right, bottom; Handle from; UINT from_sub, flags, rotate; };
HRESULT WINAPI blt(BltArgs* a) {
    Use u(a->device);
    auto &t = *static_cast<Resource*>(a->to.p), &f = *static_cast<Resource*>(a->from.p);
    if (f.samples > 1 && t.samples == 1) {
        auto& k = u.add<CopyImageCmd>(Op::Resolve);
        memset(static_cast<void*>(&k.to), 0, sizeof k - sizeof(Command));
        k.to = t.id, k.to_mip = a->to_sub % t.mips, k.to_layer = a->to_sub / t.mips, k.from = f.id, k.from_layer = a->from_sub / f.mips;
        u.c.push();
    } else {
        copy_part(u, t, a->to_sub, a->left, a->top, 0, f, a->from_sub, nullptr);
    }
    return S_OK;
}

struct Blt1Args { Handle device, to; UINT to_sub, left, top, right, bottom; Handle from; UINT from_sub, from_left, from_top, from_right, from_bottom, flags, rotate; };
HRESULT WINAPI blt1(Blt1Args* a) {
    Use u(a->device);
    Box b{INT(a->from_left), INT(a->from_top), 0, INT(a->from_right), INT(a->from_bottom), 1};
    copy_part(u, *static_cast<Resource*>(a->to.p), a->to_sub, a->left, a->top, 0, *static_cast<Resource*>(a->from.p), a->from_sub, &b);
    return S_OK;
}
struct ReclaimArgs { Handle device; const Handle* resources; BOOL* discarded; UINT count; };
HRESULT WINAPI reclaim(ReclaimArgs* a) {  // what was offered is still there: nobody took it
    for (UINT i = 0; a->discarded && i < a->count; ++i) a->discarded[i] = FALSE;
    return S_OK;
}

// ---- video ----

// The phone's GPU decodes and converts no video here, and says so: players then decode on the processor and draw the
// pictures as textures. All they need for that is a device.
HRESULT WINAPI no_video(Handle) { return E_NOTIMPL; }
SIZE_T WINAPI small(Handle, const void*) { return 64; }
void WINAPI no_profiles(Handle, UINT* n) { *n = 0; }
void WINAPI no_decoder_format(Handle, const GUID*, UINT, BOOL* yes) { *yes = FALSE; }
void WINAPI no_configs(Handle, const void*, UINT* n) { *n = 0; }
void WINAPI no_processor_format(Handle, Handle, UINT, UINT* what) { *what = 0; }
void WINAPI no_processor(Handle, Handle, UINT* caps) { memset(caps, 0, 9 * sizeof *caps); }
HRESULT WINAPI no_protection(Handle, const GUID*, const GUID*, void*) { return HRESULT(0x8876087A); }

void WINAPI no_capabilities(Handle, UINT, UINT size, void* data) { memset(data, 0, size); }
struct ConversionArgs { UINT from, from_colors, to, to_colors; BOOL supported; };
void WINAPI no_conversion(Handle, Handle, ConversionArgs* a) { a->supported = FALSE; }
void WINAPI no_private_data(Handle, const GUID*, const GUID*, const GUID*, UINT* in, UINT* out) { *in = *out = 0; }

struct VideoInput { BOOL relocate; void** funcs; };
HRESULT WINAPI sub_object(Handle, UINT id, SIZE_T size, void* in, SIZE_T, void*) {
    if ((id != 2 && id != 3) || size < sizeof(VideoInput)) {
        say("[pntd3d] no part %u, asked with %u bytes", id, unsigned(size));
        return E_NOTIMPL;
    }
    void** t = static_cast<VideoInput*>(in)->funcs;
    for (int i = 0; i < (id == 3 ? kVideoFunctions2 : kVideoFunctions); ++i) t[i] = fn(no_video);
    for (int i : {7, 14, 22, 48, 51, 54, 60, 71}) t[i] = fn(small);  // CalcPrivate...Size
    t[VideoDecoderProfileCount] = fn(no_profiles);
    t[CheckVideoDecoderFormat] = fn(no_decoder_format);
    t[VideoDecoderConfigCount] = t[VideoDecoderBufferTypeCount] = fn(no_configs);
    t[CheckVideoProcessorFormat] = fn(no_processor_format);
    t[VideoProcessorCaps] = fn(no_processor);
    t[ContentProtectionCaps] = fn(no_protection);
    if (id == 3) {
        t[QueryVideoCapabilities] = fn(no_capabilities);
        t[CheckVideoProcessorFormatConversion] = fn(no_conversion);
        t[GetCryptoSessionPrivateDataSize] = fn(no_private_data);
    }
    return S_OK;
}

// ---- the adapter ----

// D3D11_1_DDI_INTERFACE_VERSION of the WDK's d3d10umddi.h: major 11, minor 15. Its build is 0.
constexpr UINT k11_1 = 11 << 16 | 15;
// D3DWDDM2_0_DDI_INTERFACE_VERSION: minor 32, build 9. Only drivers with it get fences that programs wait for (CreateFence),
// which is what new programs share textures with.
constexpr UINT k2_0 = 11 << 16 | 32;

SIZE_T WINAPI size_device(Handle, const UINT*) { return sizeof(Device); }

HRESULT WINAPI create_device(Handle, CreateDeviceArgs* a) {
    Client* client = Client::get();
    if (!client) return E_FAIL;
    auto& d = *static_cast<Device*>(a->device.p);
    memset(static_cast<void*>(&d), 0, sizeof d);
    d.reset_cached_state();
    d.client = client;
    d.runtime = a->runtime;
    d.core = a->core;
    d.kernel = a->kernel;
    d.callbacks = a->core_callbacks;
    {
        Locked l(*client);
        d.context = client->new_id(Contexts);
    }
    struct {
        UINT node, engine, flags;
        void* data;
        UINT size;
        HANDLE context;
        void* commands; UINT commands_size; void* allocations; UINT allocations_size; void* patches; UINT patches_size;
        u64 address;
    } ctx = {};
    HRESULT e = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, void*)>(d.kernel[14])(d.runtime.p, &ctx);
    if (e < 0) return e;
    d.present = ctx.context;

    void** t = a->funcs;
    const bool newest = a->interface_version >= k2_0;
    if (newest) Fill<kFunctions - 1>::at(t);
    else if (a->interface_version >= k11_1) Fill<kFunctions11_1 - 1>::at(t);
    else Fill<Discard - 1>::at(t);
    const bool later = a->interface_version >= k11_1;
    t[DefaultConstantBufferUpdateSubresourceUP] = t[ResourceUpdateSubresourceUP] = later ? fn(update1) : fn(update);
#define STAGE(p, S)                                                       \
    t[p##SetConstantBuffers] = later ? fn(set_constants<S>) : fn(set_constants0<S>); \
    t[p##SetShaderResources] = fn(set_slots<Op::Textures, S>);            \
    t[p##SetSamplers] = fn(set_slots<Op::Samplers, S>);                   \
    t[p##SetShader] = fn(set_shader<S>);                                  \
    t[p##SetShaderWithIfaces] = fn(set_shader_ifaces<S>);
    STAGE(Vs, VS) STAGE(Ps, PS) STAGE(Gs, GS) STAGE(Hs, HS) STAGE(Ds, DS) STAGE(Cs, CS)
#undef STAGE
    t[DrawIndexed] = fn(draw_indexed);
    t[Draw] = fn(draw);
    t[DrawIndexedInstanced] = fn(draw_indexed_instanced);
    t[DrawInstanced] = fn(draw_instanced);
    t[DrawIndexedInstancedIndirect] = fn(draw_indexed_indirect);
    t[DrawInstancedIndirect] = fn(draw_indirect);
    t[DrawAuto] = fn(draw_auto);
    t[Dispatch] = fn(dispatch);
    t[DispatchIndirect] = fn(dispatch_indirect);
    for (int i : {DynamicIABufferMapNoOverwrite, DynamicConstantBufferMapDiscard, DynamicIABufferMapDiscard, DynamicResourceMapDiscard, StagingResourceMap, ResourceMap})
        t[i] = fn(map);
    for (int i : {DynamicIABufferUnmap, DynamicConstantBufferUnmap, DynamicResourceUnmap, StagingResourceUnmap, ResourceUnmap}) t[i] = fn(unmap);
    t[ResourceIsStagingBusy] = fn(staging_busy);
    t[IaSetInputLayout] = fn(set_layout);
    t[IaSetVertexBuffers] = fn(set_vertex_buffers);
    t[IaSetIndexBuffer] = fn(set_index_buffer);
    t[IaSetTopology] = fn(set_topology);
    t[SetRenderTargets] = fn(set_targets);
    t[SetBlendState] = fn(set_blend);
    t[SetDepthStencilState] = fn(set_depth);
    t[SetRasterizerState] = fn(set_raster);
    t[SetViewports] = fn(set_viewports);
    t[SetScissorRects] = fn(set_scissors);
    t[SoSetTargets] = fn(set_streams);
    t[CsSetUnorderedAccessViews] = fn(set_uavs);
    t[QueryBegin] = fn(begin_query);
    t[QueryEnd] = fn(end_query);
    t[QueryGetData] = fn(query_data);
    t[SetPredication] = fn(set_predicate);
    t[ResourceCopyRegion] = t[ResourceConvertRegion] = later ? fn(copy_region1) : fn(copy_region);
    t[ResourceCopy] = t[ResourceConvert] = fn(copy);
    t[ResourceResolveSubresource] = fn(resolve);
    t[ClearRenderTargetView] = fn(clear_target);
    t[ClearDepthStencilView] = fn(clear_depth);
    t[ClearUnorderedAccessViewUint] = fn(clear_uav<1>);
    t[ClearUnorderedAccessViewFloat] = fn(clear_uav<0>);
    t[Flush] = later ? fn(flush1) : fn(flush);
    t[GenMips] = fn(generate_mips);
    t[CopyStructureCount] = fn(copy_count);
    t[ResourceReadAfterWriteHazard] = fn(nothing<Handle>);
    t[ShaderResourceViewReadAfterWriteHazard] = fn(nothing<Handle, Handle>);
    t[SetTextFilterSize] = fn(nothing<UINT, UINT>);
    t[SetResourceMinLOD] = fn(nothing<Handle, float>);
    t[RelocateDeviceFuncs] = fn(relocate);
    t[CalcPrivateResourceSize] = fn(size_resource);
    t[CreateResource] = fn(create_resource);
    t[DestroyResource] = fn(destroy_resource);
    t[CalcPrivateOpenedResourceSize] = fn(size_opened);
    t[OpenResource] = fn(open_resource);
    t[CalcPrivateShaderResourceViewSize] = t[CalcPrivateRenderTargetViewSize] = t[CalcPrivateDepthStencilViewSize] = t[CalcPrivateUnorderedAccessViewSize] = fn(size_view);
    void (WINAPI* views[])(Handle, const ViewArgs*, Handle, Handle) = {create_view<ViewKind::Texture>, create_view<ViewKind::Target>, create_view<ViewKind::Depth>, create_view<ViewKind::Uav>};
    t[CreateShaderResourceView] = fn(views[0]);
    t[CreateRenderTargetView] = fn(views[1]);
    t[CreateDepthStencilView] = fn(views[2]);
    t[CreateUnorderedAccessView] = fn(views[3]);
    t[DestroyShaderResourceView] = t[DestroyRenderTargetView] = t[DestroyDepthStencilView] = t[DestroyUnorderedAccessView] = fn(destroy_view);
    t[CalcPrivateElementLayoutSize] = t[CalcPrivateBlendStateSize] = t[CalcPrivateDepthStencilStateSize] = t[CalcPrivateRasterizerStateSize] = t[CalcPrivateSamplerSize] = fn(size_small);
    t[CreateElementLayout] = fn(create_layout);
    t[DestroyElementLayout] = fn(destroy_small<Layouts, Op::DestroyLayout>);
    t[CreateBlendState] = later ? fn(create_blend<TargetBlendArgs1>) : fn(create_blend<TargetBlendArgs>);
    t[DestroyBlendState] = fn(destroy_small<Blends, Op::DestroyBlend>);
    t[CreateDepthStencilState] = fn(create_depth);
    t[DestroyDepthStencilState] = fn(destroy_small<Depths, Op::DestroyDepth>);
    t[CreateRasterizerState] = later ? fn(create_raster<RasterArgs1>) : fn(create_raster<RasterArgs>);
    t[DestroyRasterizerState] = fn(destroy_small<Rasters, Op::DestroyRaster>);
    t[CreateSampler] = fn(create_sampler);
    t[DestroySampler] = fn(destroy_small<Samplers, Op::DestroySampler>);
    t[CalcPrivateShaderSize] = t[CalcPrivateTessellationShaderSize] = fn(size_shader);
    t[CreateVertexShader] = t[CreatePixelShader] = t[CreateGeometryShader] = t[CreateHullShader] = t[CreateDomainShader] = fn(create_shader);
    t[CreateComputeShader] = fn(create_compute_shader);
    t[CalcPrivateGeometryShaderWithStreamOutput] = fn(size_geometry);
    t[CreateGeometryShaderWithStreamOutput] = fn(create_geometry);
    t[DestroyShader] = fn(destroy_small<Shaders, Op::DestroyShader>);
    t[CalcPrivateQuerySize] = fn(size_query);
    t[CreateQuery] = fn(create_query);
    t[DestroyQuery] = fn(destroy_query);
    t[CheckFormatSupport] = fn(format_support);
    t[CheckMultisampleQualityLevels] = fn(sample_quality);
    t[CheckCounterInfo] = fn(counter_info);
    t[CheckCounter] = fn(check_counter);
    t[CheckDeferredContextHandleSizes] = fn(deferred_sizes);
    t[DestroyDevice] = fn(destroy_device);
    if (later) {
        t[Discard] = fn(nothing<UINT, Handle, const RECT*, UINT>);
        t[AssignDebugBinary] = fn(nothing<Handle, UINT, const void*>);
        t[DynamicConstantBufferMapNoOverwrite] = fn(map);
        t[CheckDirectFlipSupport] = fn(no_direct_flip);
        t[ClearView] = fn(clear_view);
        if (a->sub_object) *static_cast<void**>(a->sub_object) = fn(sub_object);
    }
    if (newest) {
        t[CheckMultisampleQualityLevels] = fn(sample_quality2);
        t[SetMarker] = fn(nothing<>);
        t[SetMarkerMode] = fn(nothing<UINT, UINT>);
        t[SetHardwareProtection] = fn(nothing<Handle, BOOL>);
        t[SetHardwareProtectionState] = fn(nothing<BOOL>);
        t[Flush] = fn(flush2);
        t[GetResourceLayout] = fn(no_layout);
        t[RetrieveShaderComment] = fn(no_comment);
    }

    d.dxgi = reinterpret_cast<void**>(a->dxgi.callbacks);
    void** g = a->dxgi.funcs;
    g[0] = fn(present);
    g[1] = fn(gamma_caps);
    g[2] = fn(fine);       // SetDisplayMode
    g[3] = fn(fine);       // SetResourcePriority
    g[4] = fn(residency);
    g[5] = fn(rotate);
    g[6] = fn(blt);
    g[7] = fn(fine);       // ResolveSharedResource
    if (later) {
        g[8] = fn(blt1);
        g[9] = fn(fine);   // OfferResources
        g[10] = fn(reclaim);
        for (int i = 11; i < 15; ++i) g[i] = fn(no_video);  // planes of a screen
    }
    if (newest) {
        g[15] = fn(no_video);
        g[16] = fn(present1);
        g[17] = fn(no_video);  // CheckPresentDurationSupport
        for (int i = 18; i < 21; ++i) g[i] = fn(no_video);  // TrimResidencySet, planes in other color spaces
    }
    return S_OK;
}

HRESULT WINAPI close_adapter(Handle) { return S_OK; }
HRESULT WINAPI versions(Handle, UINT32* n, UINT64* v) {
    if (v && *n >= 1) v[0] = 0x000B000A00020009;  // Direct3D 11.0
    if (v && *n >= 2) v[1] = u64(k11_1) << 32;
    if (v && *n >= 3) v[2] = u64(k2_0) << 32 | 9 << 16;
    *n = 3;
    return S_OK;
}
HRESULT WINAPI caps(Handle, const CapsArgs* a) {
    memset(a->data, 0, a->size);
    const bool more = Client::get()->header().level_11_1;
    if (a->type == 130) *static_cast<UINT*>(a->data) = more ? 0xF : 0x7;  // 3DPIPELINESUPPORT: 10.0, 10.1, 11.0, 11.1
    if (a->type == 131) *static_cast<UINT*>(a->data) = more;              // D3D11_OPTIONS: logic operations, without which there is no 11.1
    // ARCHITECTURE_INFO: it draws in tiles. Direct2D asks for that before it draws with more samples than its target has, which 11.1
    // promises and no phone's GPU can do.
    if (a->type == 132) *static_cast<UINT*>(a->data) = 1;
    if (a->type == 145) *static_cast<UINT*>(a->data) = 1;    // MEMORY_ARCHITECTURE: one memory for both
    if (a->type == 153) *static_cast<UINT*>(a->data) = 40;   // GPUVA_CAPS: address bits of a resource
    if (a->type == 129) *static_cast<UINT*>(a->data) = 0x2 | (Client::get()->header().loads ? 0x20 : 0);  // SHADER: compute shaders; typed loads of every format
    return S_OK;
}

}  // namespace

extern "C" HRESULT WINAPI OpenAdapter10_2(OpenAdapterArgs* a) {
    if (!Client::get()) return E_FAIL;
    *a->funcs = {size_device, create_device, close_adapter, versions, caps};
    a->adapter.p = a;
    return S_OK;
}
