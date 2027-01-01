// Drawing: OpenGL's state and arrays as Direct3D's.
#include "gl.hpp"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <utility>

namespace gl {

namespace {

// State objects, by what they were made of.
template <typename Object, typename Desc>
struct Cache {
    struct Less { bool operator()(const Desc& a, const Desc& b) const { return memcmp(&a, &b, sizeof a) < 0; } };
    std::map<Desc, Com<Object>, Less> all;
    template <typename Make>
    Object* get(const Desc& d, Make make) {
        auto [i, fresh] = all.try_emplace(d);
        if (fresh) make(&d, i->second.put());
        return i->second.get();
    }
};
Cache<ID3D11BlendState, D3D11_BLEND_DESC> blends;
Cache<ID3D11DepthStencilState, D3D11_DEPTH_STENCIL_DESC> depths;
Cache<ID3D11RasterizerState, D3D11_RASTERIZER_DESC> rasters;

// Room for what is written for one draw: vertices from memory, indices, constants.
struct Stream {
    UINT kind;
    UINT size = 0, at = 0;
    Com<ID3D11Buffer> buffer;
    // Where the bytes now are, or -1.
    int put(Device& d, const void* data, UINT n, UINT align) {
        at = (at + align - 1) / align * align;
        D3D11_MAP how = D3D11_MAP_WRITE_NO_OVERWRITE;
        if (!buffer || at + n > size) {
            how = D3D11_MAP_WRITE_DISCARD, at = 0;
            if (n > size || !buffer) {
                size = std::max<UINT>(n * 2, 1 << 20);
                const D3D11_BUFFER_DESC b{size, D3D11_USAGE_DYNAMIC, kind, D3D11_CPU_ACCESS_WRITE, 0, 0};
                if (FAILED(d.device->CreateBuffer(&b, nullptr, buffer.put()))) return size = 0, -1;
            }
        }
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(d.context->Map(buffer.get(), 0, how, 0, &m))) return -1;
        memcpy(static_cast<u_char*>(m.pData) + at, data, n);
        d.context->Unmap(buffer.get(), 0);
        const int here = int(at);
        at += n;
        return here;
    }
};
Stream vertices{D3D11_BIND_VERTEX_BUFFER}, indices{D3D11_BIND_INDEX_BUFFER};

Com<ID3D11Buffer> driver_constants;
struct Values {
    int first_vertex; float size, window[2], clip[8];
    int instance = 0, number = 0, indirect_at = -1; float turned = -1; UINT groups[3] = {}, fill = 0; float depth_from[2] = {0.5f, 0.5f}, fill2[2] = {};
    UINT swizzles[16][4];
} driver_values = {INT_MIN};  // as kHelpers in glsl.cpp has them
static_assert(offsetof(Values, swizzles) == 96);

D3D11_BLEND blend_of(GLenum f, bool alpha) {
    switch (f) {
    case GL_ZERO: return D3D11_BLEND_ZERO;
    case GL_ONE: return D3D11_BLEND_ONE;
    case GL_SRC_COLOR: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case GL_ONE_MINUS_SRC_COLOR: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case GL_DST_COLOR: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case GL_ONE_MINUS_DST_COLOR: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    case GL_SRC_ALPHA: return D3D11_BLEND_SRC_ALPHA;
    case GL_ONE_MINUS_SRC_ALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
    case GL_DST_ALPHA: return D3D11_BLEND_DEST_ALPHA;
    case GL_ONE_MINUS_DST_ALPHA: return D3D11_BLEND_INV_DEST_ALPHA;
    case GL_SRC_ALPHA_SATURATE: return alpha ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA_SAT;
    case GL_SRC1_COLOR: return alpha ? D3D11_BLEND_SRC1_ALPHA : D3D11_BLEND_SRC1_COLOR;
    case GL_ONE_MINUS_SRC1_COLOR: return alpha ? D3D11_BLEND_INV_SRC1_ALPHA : D3D11_BLEND_INV_SRC1_COLOR;
    case GL_SRC1_ALPHA: return D3D11_BLEND_SRC1_ALPHA;
    case GL_ONE_MINUS_SRC1_ALPHA: return D3D11_BLEND_INV_SRC1_ALPHA;
    case GL_CONSTANT_COLOR: case GL_CONSTANT_ALPHA: return D3D11_BLEND_BLEND_FACTOR;
    case GL_ONE_MINUS_CONSTANT_COLOR: case GL_ONE_MINUS_CONSTANT_ALPHA: return D3D11_BLEND_INV_BLEND_FACTOR;
    default: return D3D11_BLEND_ONE;
    }
}
D3D11_BLEND_OP blend_op(GLenum f) {
    return f == GL_FUNC_SUBTRACT ? D3D11_BLEND_OP_SUBTRACT : f == GL_FUNC_REVERSE_SUBTRACT ? D3D11_BLEND_OP_REV_SUBTRACT : f == GL_MIN ? D3D11_BLEND_OP_MIN : f == GL_MAX ? D3D11_BLEND_OP_MAX : D3D11_BLEND_OP_ADD;
}
D3D11_COMPARISON_FUNC compare(GLenum f) { return f >= GL_NEVER && f <= GL_ALWAYS ? D3D11_COMPARISON_FUNC(f - GL_NEVER + 1) : D3D11_COMPARISON_ALWAYS; }
D3D11_STENCIL_OP stencil_op(GLenum f) {
    switch (f) {
    case GL_ZERO: return D3D11_STENCIL_OP_ZERO;
    case GL_REPLACE: return D3D11_STENCIL_OP_REPLACE;
    case GL_INCR: return D3D11_STENCIL_OP_INCR_SAT;
    case GL_DECR: return D3D11_STENCIL_OP_DECR_SAT;
    case GL_INCR_WRAP: return D3D11_STENCIL_OP_INCR;
    case GL_DECR_WRAP: return D3D11_STENCIL_OP_DECR;
    case GL_INVERT: return D3D11_STENCIL_OP_INVERT;
    default: return D3D11_STENCIL_OP_KEEP;
    }
}

void state(Context& c, Device& d, const Targets& s, bool widened) {
    ID3D11DeviceContext& x = *d.context.get();
    x.OMSetRenderTargets(s.count, s.color, s.depth);

    D3D11_BLEND_DESC b;
    memset(&b, 0, sizeof b);
    b.AlphaToCoverageEnable = c.enabled(GL_SAMPLE_ALPHA_TO_COVERAGE);
    const bool blend = c.enabled(GL_BLEND);
    auto& t = b.RenderTarget[0];
    t.BlendEnable = blend;
    t.SrcBlend = blend_of(c.blend_src, false), t.DestBlend = blend_of(c.blend_dst, false), t.BlendOp = blend_op(c.blend_op);
    t.SrcBlendAlpha = blend_of(c.blend_src_alpha, true), t.DestBlendAlpha = blend_of(c.blend_dst_alpha, true), t.BlendOpAlpha = blend_op(c.blend_op_alpha);
    for (int k = 0; k < 8; ++k) {
        if (k) b.RenderTarget[k] = b.RenderTarget[0];
        if (c.blends_apart) {
            const auto& e = c.blends[k];
            auto& to = b.RenderTarget[k];
            to.SrcBlend = blend_of(e.src, false), to.DestBlend = blend_of(e.dst, false), to.BlendOp = blend_op(e.op);
            to.SrcBlendAlpha = blend_of(e.src_alpha, true), to.DestBlendAlpha = blend_of(e.dst_alpha, true), to.BlendOpAlpha = blend_op(e.op_alpha);
            b.IndependentBlendEnable = TRUE;
        }
        b.RenderTarget[k].BlendEnable = blend && !c.no_blend[k];
        if (c.no_blend[k] != c.no_blend[0]) b.IndependentBlendEnable = TRUE;
        b.RenderTarget[k].RenderTargetWriteMask = 0;
        for (int i = 0; i < 4; ++i) b.RenderTarget[k].RenderTargetWriteMask |= c.color_mask[k][i] << i;
        if (memcmp(c.color_mask[k], c.color_mask[0], 4 * sizeof(bool))) b.IndependentBlendEnable = TRUE;
    }
    x.OMSetBlendState(blends.get(b, [&](auto* p, auto** o) { d.device->CreateBlendState(p, o); }), c.blend_color, c.enabled(GL_SAMPLE_MASK) ? c.sample_mask : ~0u);

    D3D11_DEPTH_STENCIL_DESC z;
    memset(&z, 0, sizeof z);
    z.DepthEnable = c.enabled(GL_DEPTH_TEST);
    z.DepthWriteMask = c.depth_mask ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    z.DepthFunc = compare(c.depth_func);
    z.StencilEnable = c.enabled(GL_STENCIL_TEST);
    z.StencilReadMask = UINT8(c.stencil[0].mask), z.StencilWriteMask = UINT8(c.stencil[0].write);
    auto side = [](const Context::Stencil& s) { return D3D11_DEPTH_STENCILOP_DESC{stencil_op(s.fail), stencil_op(s.depth_fail), stencil_op(s.pass), compare(s.func)}; };
    z.FrontFace = side(c.stencil[0]), z.BackFace = side(c.stencil[1]);
    x.OMSetDepthStencilState(depths.get(z, [&](auto* p, auto** o) { d.device->CreateDepthStencilState(p, o); }), c.stencil[0].ref);

    D3D11_RASTERIZER_DESC r;
    memset(&r, 0, sizeof r);
    r.FillMode = c.polygon == GL_LINE ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
    r.CullMode = widened || !c.enabled(GL_CULL_FACE) || c.cull == GL_FRONT_AND_BACK ? D3D11_CULL_NONE : c.cull == GL_FRONT ? D3D11_CULL_FRONT : D3D11_CULL_BACK;
    r.FrontCounterClockwise = (c.front == GL_CW) != c.upper_left;  // the picture is upside down for Direct3D
    if (c.enabled(GL_POLYGON_OFFSET_FILL)) r.DepthBias = INT(lroundf(c.offset_units)), r.SlopeScaledDepthBias = c.offset_factor;
    r.DepthClipEnable = !c.enabled(GL_DEPTH_CLAMP);
    r.ScissorEnable = TRUE;
    r.MultisampleEnable = c.enabled(GL_MULTISAMPLE);
    x.RSSetState(rasters.get(r, [&](auto* p, auto** o) { d.device->CreateRasterizerState(p, o); }));

    const D3D11_VIEWPORT v{float(c.viewport[0]), float(c.viewport[1]), float(c.viewport[2]), float(c.viewport[3]), float(std::min(c.depth_range[0], c.depth_range[1])),
                           float(std::max(c.depth_range[0], c.depth_range[1]))};
    if (c.many_ports) {
        D3D11_VIEWPORT all[16];
        D3D11_RECT cuts[16];
        for (int i = 0; i < 16; ++i) {
            const auto& p = c.ports[i];
            all[i] = {p.at[0], p.at[1], p.at[2], p.at[3], float(std::min(p.range[0], p.range[1])), float(std::max(p.range[0], p.range[1]))};
            cuts[i] = {0, 0, s.w, s.h};
            if (p.cuts) cuts[i] = {std::max(p.cut[0], 0), std::max(p.cut[1], 0), std::max(p.cut[0] + p.cut[2], 0), std::max(p.cut[1] + p.cut[3], 0)};
            if (c.enabled(GL_RASTERIZER_DISCARD)) cuts[i] = {};
        }
        x.RSSetViewports(16, all), x.RSSetScissorRects(16, cuts);
        return;
    }
    x.RSSetViewports(1, &v);
    D3D11_RECT cut{0, 0, s.w, s.h};
    if (c.enabled(GL_SCISSOR_TEST))
        cut = {std::max(c.scissor[0], 0), std::max(c.scissor[1], 0), std::max(c.scissor[0] + c.scissor[2], 0), std::max(c.scissor[1] + c.scissor[3], 0)};
    if (c.enabled(GL_RASTERIZER_DISCARD)) cut = {};
    x.RSSetScissorRects(1, &cut);
}

int bytes_of(GLenum type) {
    switch (type) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
    case GL_SHORT: case GL_UNSIGNED_SHORT: case GL_HALF_FLOAT: return 2;
    case GL_DOUBLE: return 8;
    default: return 4;
    }
}
// Direct3D's format for an attribute, or unknown when it has none and the values are to be turned into float.
DXGI_FORMAT format_of(const Attribute& a) {
    const int n = a.size;
    auto pick = [&](DXGI_FORMAT one, DXGI_FORMAT two, DXGI_FORMAT four) { return n == 1 ? one : n == 2 ? two : n == 4 ? four : DXGI_FORMAT_UNKNOWN; };
#define PICK(bits, kind) pick(DXGI_FORMAT_R##bits##_##kind, DXGI_FORMAT_R##bits##G##bits##_##kind, DXGI_FORMAT_R##bits##G##bits##B##bits##A##bits##_##kind)
    if (n == GL_BGRA) return a.type == GL_UNSIGNED_BYTE && a.normalized ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_UNKNOWN;
    if (a.type == GL_FLOAT) return n == 3 ? DXGI_FORMAT_R32G32B32_FLOAT : PICK(32, FLOAT);
    if (a.type == GL_HALF_FLOAT) return PICK(16, FLOAT);
    if (a.integer) switch (a.type) {
        case GL_BYTE: return PICK(8, SINT);
        case GL_UNSIGNED_BYTE: return PICK(8, UINT);
        case GL_SHORT: return PICK(16, SINT);
        case GL_UNSIGNED_SHORT: return PICK(16, UINT);
        case GL_INT: return n == 3 ? DXGI_FORMAT_R32G32B32_SINT : PICK(32, SINT);
        case GL_UNSIGNED_INT: return n == 3 ? DXGI_FORMAT_R32G32B32_UINT : PICK(32, UINT);
        }
    if (a.normalized) switch (a.type) {
        case GL_BYTE: return PICK(8, SNORM);
        case GL_UNSIGNED_BYTE: return PICK(8, UNORM);
        case GL_SHORT: return PICK(16, SNORM);
        case GL_UNSIGNED_SHORT: return PICK(16, UNORM);
        case GL_UNSIGNED_INT_2_10_10_10_REV: return n == 4 ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_UNKNOWN;
        }
#undef PICK
    return DXGI_FORMAT_UNKNOWN;
}
template <typename T>
T read(const u_char* p) { T v; memcpy(&v, p, sizeof v); return v; }
}  // namespace

void unpack(GLenum type, bool normalized, u_int v, float* to) {
    const bool s = type == GL_INT_2_10_10_10_REV;
    for (int i = 0; i < 4; ++i) {
        const int bits = i == 3 ? 2 : 10;
        const u_int u = v >> 10 * i & ((1u << bits) - 1);
        const int w = s ? int(u << (32 - bits)) >> (32 - bits) : int(u);
        to[i] = normalized ? s ? std::max(float(w) / float((1 << (bits - 1)) - 1), -1.f) : float(u) / float((1u << bits) - 1) : float(w);
    }
}
// One vertex's attribute as four numbers: float, or int where the shader wants whole ones.
void convert(const Attribute& a, const u_char* p, void* to) {
    int whole[4] = {0, 0, 0, 1};
    float real[4] = {0, 0, 0, 1};
    if (a.type == GL_INT_2_10_10_10_REV || a.type == GL_UNSIGNED_INT_2_10_10_10_REV) {
        unpack(a.type, a.normalized, read<u_int>(p), real);
        if (a.size == GL_BGRA) std::swap(real[0], real[2]);
        memcpy(to, real, sizeof real);
        return;
    }
    const int n = a.size == GL_BGRA ? 4 : a.size, step = bytes_of(a.type);
    for (int i = 0; i < n; ++i, p += step) {
        double v = 0, most = 1;
        switch (a.type) {
        case GL_BYTE: v = read<signed char>(p), most = 127; break;
        case GL_UNSIGNED_BYTE: v = *p, most = 255; break;
        case GL_SHORT: v = read<short>(p), most = 32767; break;
        case GL_UNSIGNED_SHORT: v = read<u_short>(p), most = 65535; break;
        case GL_INT: v = read<int>(p), most = 2147483647.; break;
        case GL_UNSIGNED_INT: v = read<u_int>(p), most = 4294967295.; break;
        case GL_HALF_FLOAT: v = half(read<u_short>(p)); break;
        case GL_DOUBLE: v = read<double>(p); break;
        default: v = read<float>(p);
        }
        whole[i] = a.type == GL_UNSIGNED_INT ? int(u_int(v)) : a.integer ? int(v) : 0;
        real[i] = float(a.normalized ? std::max(v / most, -1.) : v);
    }
    if (a.size == GL_BGRA) std::swap(real[0], real[2]);
    a.integer ? memcpy(to, whole, sizeof whole) : memcpy(to, real, sizeof real);
}
int bytes_of(const Attribute& a) {
    return (a.type == GL_INT_2_10_10_10_REV || a.type == GL_UNSIGNED_INT_2_10_10_10_REV ? 1 : a.size == GL_BGRA ? 4 : a.size) * bytes_of(a.type);
}

namespace {

bool input(Context& c, Device& d, const Draw& w, int low, int high) {
    Program& p = *c.program;
    ID3D11DeviceContext& x = *d.context.get();
    D3D11_INPUT_ELEMENT_DESC e[16];
    ID3D11Buffer* buffers[16] = {};
    UINT strides[16] = {}, offsets[16] = {};
    UINT n = 0;
    Program::LayoutKey key;
    std::vector<u_char> made;
    for (const glsl::Variable& v : p.l.attributes) {
        int places = v.type.cols;
        for (int k : v.type.dims) places *= k;
        for (int k = 0; k < places && n < 16; ++k, ++n) {
            const int at = v.location + k;
            if (at >= 16) return false;
            const Attribute& a = c.array->a[at];
            const bool whole = v.type.base != glsl::Base::Float;
            DXGI_FORMAT f = whole ? DXGI_FORMAT_R32G32B32A32_SINT : DXGI_FORMAT_R32G32B32A32_FLOAT;
            if (v.type.base == glsl::Base::Uint) f = DXGI_FORMAT_R32G32B32A32_UINT;
            UINT divisor = 0;
            if (!a.on || (!a.buffer && !a.pointer)) {  // the same for all
                const int here = vertices.put(d, &c.attribute[at], 16, 16);
                if (here < 0) return false;
                buffers[n] = vertices.buffer.get(), offsets[n] = here;
            } else {
                divisor = a.divisor;
                const int size = bytes_of(a);
                const UINT stride = a.stride ? a.stride : size;
                const DXGI_FORMAT own = format_of(a);
                const size_t offset = reinterpret_cast<size_t>(a.pointer);
                const UINT align = std::min(size, 4);
                if (a.buffer && own != DXGI_FORMAT_UNKNOWN && a.integer == whole && offset % align == 0 && stride % align == 0 && stride <= 2048) {
                    f = own, buffers[n] = a.buffer->on_gpu(d), strides[n] = stride, offsets[n] = UINT(offset);
                    if (!buffers[n]) return false;
                } else if (!a.buffer && !divisor && own != DXGI_FORMAT_UNKNOWN && a.integer == whole) {  // as it is, but close together
                    const UINT step = UINT(size + 3) & ~3u;
                    made.resize(size_t(high - low + 1) * step);
                    const u_char* p = a.pointer + ptrdiff_t(low) * stride;
                    for (u_char *q = made.data(), *end = q + made.size(); q != end; q += step, p += stride) memcpy(q, p, size);
                    const int here = vertices.put(d, made.data(), UINT(made.size()), 16);
                    if (here < 0) return false;
                    f = own, buffers[n] = vertices.buffer.get(), strides[n] = step, offsets[n] = UINT(here) - UINT(low) * step;
                } else {
                    const int from = divisor ? 0 : low, to = divisor ? (w.instances - 1) / int(divisor) + int(w.instance) : high;
                    if (a.buffer) a.buffer->here(d);
                    made.assign(size_t(to - from + 1) * 16, 0);
                    const u_char* base = a.buffer ? a.buffer->data.data() + offset : a.pointer;
                    for (int i = from; i <= to; ++i) {
                        if (i < 0 || (a.buffer && offset + size_t(i) * stride + size > a.buffer->data.size())) continue;
                        convert(a, base + size_t(i) * stride, made.data() + size_t(i - from) * 16);
                    }
                    const UINT skip = UINT(from) * 16;  // vertex `from` is the first that is there
                    std::vector<u_char> room;
                    if (skip) room.assign(skip, 0), room.insert(room.end(), made.begin(), made.end()), made.swap(room);
                    const int here = vertices.put(d, made.data(), UINT(made.size()), 16);
                    if (here < 0) return false;
                    buffers[n] = vertices.buffer.get(), strides[n] = 16, offsets[n] = here;
                }
            }
            e[n] = {"ATTR", UINT(at), f, n, 0, divisor ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA, divisor};
            key.at[n] = u_char(at), key.format[n] = u_short(f), key.divisor[n] = divisor;
        }
    }
    key.n = u_char(n);
    ID3D11InputLayout* layout = nullptr;
    bool found = false;
    for (auto& [k, v] : p.layouts)
        if (k == key) { layout = v.get(), found = true; break; }
    if (!found && n) {
        Com<ID3D11InputLayout> made_layout;
        if (FAILED(d.device->CreateInputLayout(e, n, p.code->GetBufferPointer(), p.code->GetBufferSize(), made_layout.put())))
            say("[pntgl] no input layout for the program");
        layout = made_layout.get();
        p.layouts.emplace_back(key, std::move(made_layout));
    }
    x.IASetInputLayout(layout);
    if (n) x.IASetVertexBuffers(0, n, buffers, strides, offsets);
    return !n || layout;
}

void constants(Context& c, Device& d, const Values& values, bool swizzled) {
    ID3D11DeviceContext& x = *d.context.get();
    Program& p = *c.program;
    const bool has_gs = !p.l.geometry.empty();
    if (p.constants) {
        if (p.dirty) x.UpdateSubresource(p.constants.get(), 0, nullptr, p.uniforms.data(), 0, 0);
        ID3D11Buffer* b = p.constants.get();
        p.compute ? x.CSSetConstantBuffers(0, 1, &b) : (x.VSSetConstantBuffers(0, 1, &b), x.PSSetConstantBuffers(0, 1, &b));
        if (has_gs) x.GSSetConstantBuffers(0, 1, &b);
    }
    p.dirty = false;
    if (p.block_buffers.size() < p.l.blocks.size()) p.block_buffers.resize(p.l.blocks.size());
    for (size_t i = 0; i < p.l.blocks.size(); ++i) {
        const Range& r = c.uniform_ranges[p.block_binding[i]];
        if (!r.buffer) continue;
        // A constant buffer can be nothing else for Direct3D, so the part gets one of its own.
        const size_t want = size_t(p.l.blocks[i].size), padded = (want + 15) / 16 * 16;
        if (!padded) continue;
        const size_t have = r.offset < r.buffer->data.size() ? r.buffer->data.size() - r.offset : 0;
        const size_t copy = std::min(want, have);
        const u_char* src = r.buffer->data.data() + r.offset;
        auto& slot = p.block_buffers[i];
        if (r.buffer->newer && copy) {  // from there to there
            ID3D11Buffer* from = r.buffer->on_gpu(d);
            const D3D11_BUFFER_DESC desc{UINT(padded), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
            if (!from || (!slot.gpu && FAILED(d.device->CreateBuffer(&desc, nullptr, slot.gpu.put())))) continue;
            const D3D11_BOX part{UINT(r.offset), 0, 0, UINT(r.offset + copy), 1, 1};
            x.CopySubresourceRegion(slot.gpu.get(), 0, 0, 0, 0, from, 0, &part);
            slot.bytes.clear();
        } else if (!slot.gpu || slot.bytes.size() != padded) {
            slot.bytes.assign(padded, 0);
            memcpy(slot.bytes.data(), src, copy);
            const D3D11_BUFFER_DESC desc{UINT(padded), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
            const D3D11_SUBRESOURCE_DATA data{slot.bytes.data(), 0, 0};
            if (FAILED(d.device->CreateBuffer(&desc, &data, slot.gpu.put()))) {
                slot.bytes.clear();
                continue;
            }
        } else {
            bool tail_dirty = false;
            for (size_t k = copy; k < padded; ++k)
                if (slot.bytes[k]) { tail_dirty = true; break; }
            if (tail_dirty || memcmp(slot.bytes.data(), src, copy) != 0) {
                memcpy(slot.bytes.data(), src, copy);
                memset(slot.bytes.data() + copy, 0, padded - copy);
                x.UpdateSubresource(slot.gpu.get(), 0, nullptr, slot.bytes.data(), 0, 0);
            }
        }
        ID3D11Buffer* raw = slot.gpu.get();
        p.compute ? x.CSSetConstantBuffers(UINT(i) + 1, 1, &raw) : (x.VSSetConstantBuffers(UINT(i) + 1, 1, &raw), x.PSSetConstantBuffers(UINT(i) + 1, 1, &raw));
        if (has_gs) x.GSSetConstantBuffers(UINT(i) + 1, 1, &raw);
    }
    if (!driver_constants) {
        const D3D11_BUFFER_DESC b{sizeof(Values), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        if (SUCCEEDED(d.device->CreateBuffer(&b, nullptr, driver_constants.put()))) d.driver_constants_bound = false;
    }
    if (driver_constants) {
        const size_t n_bytes = swizzled ? sizeof(Values) : offsetof(Values, swizzles);
        if (memcmp(&driver_values, &values, n_bytes) != 0) {
            memcpy(&driver_values, &values, n_bytes);
            x.UpdateSubresource(driver_constants.get(), 0, nullptr, &driver_values, 0, 0);
        }
        if (!d.driver_constants_bound) {
            ID3D11Buffer* b = driver_constants.get();
            x.VSSetConstantBuffers(13, 1, &b), x.GSSetConstantBuffers(13, 1, &b), x.PSSetConstantBuffers(13, 1, &b), x.CSSetConstantBuffers(13, 1, &b);
            d.driver_constants_bound = true;
        }
    }
}

// The pictures the program looks at, for all of its shaders. True: some have their parts in another order.
bool pictures(Context& c, Device& d, Values* values) {
    ID3D11DeviceContext& x = *d.context.get();
    const Program& p = *c.program;
    ID3D11ShaderResourceView* views[16] = {};
    ID3D11SamplerState* samplers[16] = {};
    int n = 0;
    bool swizzled = false;
    for (const glsl::Variable& v : p.l.samplers) {
        const GLenum target = target_of(v.type.sampler);
        const int slot = target_slot(target), count = v.type.dims.empty() ? 1 : v.type.dims[0];
        const bool compares = v.type.sampler.size() > 6 && v.type.sampler.compare(v.type.sampler.size() - 6, 6, "Shadow") == 0;
        for (int k = 0; k < count && v.location + k < 16; ++k) {
            const int unit = p.units[v.location + k];
            if (unit < 0 || unit >= 32) continue;
            const Unit& u = c.units[unit];
            n = std::max(n, v.location + k + 1);
            if (!u.t[slot]) continue;
            const bool stencil = u.t[slot]->stencil && u.t[slot]->f && u.t[slot]->f->base == GL_DEPTH_STENCIL;  // for Direct3D it is the second part
            if (stencil || memcmp(u.t[slot]->swizzle, kStraight, sizeof kStraight)) {
                if (!swizzled) {
                    for (auto& s : values->swizzles) for (UINT i = 0; i < 4; ++i) s[i] = i;
                    swizzled = true;
                }
                for (int i = 0; i < 4; ++i) {
                    const GLenum e = u.t[slot]->swizzle[i];
                    values->swizzles[v.location + k][i] = e == GL_ZERO ? 4 : e == GL_ONE ? 5 : stencil ? e == GL_RED ? 1 : e == GL_ALPHA ? 5 : 4 : e - GL_RED;
                }
            }
            views[v.location + k] = u.t[slot]->view(d);
            samplers[v.location + k] = sampler(d, u.sampler ? *u.sampler : u.t[slot]->s, compares, target == GL_TEXTURE_RECTANGLE);
        }
    }
    if (!n) return false;
    if (p.compute) return x.CSSetShaderResources(0, n, views), x.CSSetSamplers(0, n, samplers), swizzled;
    x.VSSetShaderResources(0, n, views), x.PSSetShaderResources(0, n, views);
    x.VSSetSamplers(0, n, samplers), x.PSSetSamplers(0, n, samplers);
    if (!p.l.geometry.empty()) x.GSSetShaderResources(0, n, views), x.GSSetSamplers(0, n, samplers);
    return swizzled;
}

// Storage blocks and images, for all of the program's shaders. How many can be written.
UINT stores(Context& c, Device& d, ID3D11UnorderedAccessView* (&written)[64]) {
    ID3D11DeviceContext& x = *d.context.get();
    Program& p = *c.program;
    auto look = [&](int at, ID3D11View* v) {
        ID3D11ShaderResourceView* s = static_cast<ID3D11ShaderResourceView*>(v);
        if (p.compute) return x.CSSetShaderResources(UINT(at), 1, &s);
        x.VSSetShaderResources(UINT(at), 1, &s), x.PSSetShaderResources(UINT(at), 1, &s);
        if (!p.l.geometry.empty()) x.GSSetShaderResources(UINT(at), 1, &s);
    };
    // First everything is made, since what is made anew goes to another place.
    auto range = [&](size_t i) -> const Range& { return p.l.buffers[i].counters ? c.counter_ranges[p.buffer_binding[i] & 7] : c.storage_ranges[p.buffer_binding[i]]; };
    for (size_t i = 0; i < p.l.buffers.size(); ++i) {
        const glsl::Block& b = p.l.buffers[i];
        const Range& r = range(i);
        bool also_written = false;
        if (!b.written && r.buffer)
            for (size_t k = 0; k < p.l.buffers.size(); ++k) also_written |= p.l.buffers[k].written && range(k).buffer == r.buffer;
        ID3D11View* v = !r.buffer ? nullptr : also_written ? r.buffer->as_it_was(d, r.offset, r.size) : r.buffer->part(d, r.offset, r.size, DXGI_FORMAT_UNKNOWN, 4, b.written);
        if (b.written) written[b.binding - p.l.first_written] = static_cast<ID3D11UnorderedAccessView*>(v);
        else look(b.binding, v);
    }
    size_t unit = 0;
    for (const glsl::Variable& i : p.l.images)
        for (int k = 0; k < (i.type.dims.empty() ? 1 : i.type.dims[0]); ++k, ++unit) {
            const int n = p.image_units[unit];
            const Context::Image* m = n >= 0 && n < 8 ? &c.images[n] : nullptr;
            ID3D11View* v = m && m->t && m->f ? m->t->image(d, m->level, m->layer, m->f, i.flat) : nullptr;
            if (i.flat) written[i.location + k - p.l.first_written] = static_cast<ID3D11UnorderedAccessView*>(v);
            else look(i.location + k, v);
        }
    return UINT(p.l.written);
}
void stored(Context& c) {  // what is here of them is old now
    const Program& p = *c.program;
    for (size_t i = 0; i < p.l.buffers.size(); ++i)
        if (const glsl::Block& b = p.l.buffers[i]; b.written)
            if (const Range& r = b.counters ? c.counter_ranges[p.buffer_binding[i] & 7] : c.storage_ranges[p.buffer_binding[i]]; r.buffer) r.buffer->newer = true;
    size_t unit = 0;
    for (const glsl::Variable& i : p.l.images)
        for (int k = 0; k < (i.type.dims.empty() ? 1 : i.type.dims[0]); ++k, ++unit)
            if (const int n = p.image_units[unit]; i.flat && n >= 0 && n < 8 && c.images[n].t && c.images[n].t->buffer) c.images[n].t->buffer->newer = true;
}
void only_driver(Device& d, const Values& v) {
    if (!memcmp(&driver_values, &v, offsetof(Values, swizzles))) return;
    memcpy(&driver_values, &v, offsetof(Values, swizzles));
    d.context->UpdateSubresource(driver_constants.get(), 0, nullptr, &driver_values, 0, 0);
}
// Where a shader looks that could take its numbers from a buffer, but has them from the program. Mali's GPU stops when there is none at all.
ID3D11ShaderResourceView* no_arguments(Device& d) {
    static Com<ID3D11Buffer> b;
    static Com<ID3D11ShaderResourceView> v;
    if (v) return v.get();
    static const UINT zeros[8] = {};
    const D3D11_BUFFER_DESC w{sizeof zeros, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
    const D3D11_SUBRESOURCE_DATA init{zeros, 0, 0};
    D3D11_SHADER_RESOURCE_VIEW_DESC r{DXGI_FORMAT_R32_TYPELESS, D3D11_SRV_DIMENSION_BUFFEREX, {}};
    r.BufferEx = {0, 8, D3D11_BUFFEREX_SRV_FLAG_RAW};
    if (SUCCEEDED(d.device->CreateBuffer(&w, &init, b.put()))) d.device->CreateShaderResourceView(b.get(), &r, v.put());
    return v.get();
}
// What the GPU has written for a draw, brought here.
Draw known(Device& d, const Draw& w) {
    w.args->here(d);
    Draw k = w;
    k.args = nullptr, k.rest = nullptr;
    const u_char* p = w.args->data.data() + w.args_at;
    k.count = read<int>(p), k.instances = read<int>(p + 4);
    if (w.type) k.at = reinterpret_cast<const void*>(size_t(read<u_int>(p + 8)) * (w.type == GL_UNSIGNED_BYTE ? 1 : w.type == GL_UNSIGNED_SHORT ? 2 : 4)), k.base = read<int>(p + 12), k.instance = read<u_int>(p + 16);
    else k.first = read<int>(p + 8), k.instance = read<u_int>(p + 12);
    return k;
}

}  // namespace

void dispatch(UINT gx, UINT gy, UINT gz, Buffer* args, size_t at) {
    NEED(c);
    if (!c->program || !c->program->compute) return c->fail(GL_INVALID_OPERATION);
    Device& d = *Device::get();
    Lock l(d);
    ID3D11DeviceContext& x = *d.context.get();
    Program& p = *c->program;
    if (args && !args->newer) memcpy(&gx, args->data.data() + at, 4), memcpy(&gy, args->data.data() + at + 4, 4), memcpy(&gz, args->data.data() + at + 8, 4), args = nullptr;
    if (!args && (!gx || !gy || !gz)) return;
    ID3D11RenderTargetView* nothing = nullptr;
    x.OMSetRenderTargets(1, &nothing, nullptr);  // what was drawn on can be looked at
    Values values{};
    values.indirect_at = args ? int(at) : -1, values.groups[0] = gx, values.groups[1] = gy, values.groups[2] = gz, values.turned = -1;
    ID3D11UnorderedAccessView* written[64] = {};
    ID3D11Buffer* there = args ? args->on_gpu(d, true) : nullptr;
    const UINT n = stores(*c, d, written);
    const bool swizzled = pictures(*c, d, &values);
    ID3D11ComputeShader* shader = compute_of(d, p, swizzled);
    if (!shader) return say("[pntgl] a compute shader with turned textures: %s", p.log.c_str()), c->fail(GL_INVALID_OPERATION);
    constants(*c, d, values, swizzled);
    if (args) {
        ID3D11ShaderResourceView* v = static_cast<ID3D11ShaderResourceView*>(args->part(d, 0, 0, DXGI_FORMAT_UNKNOWN, 4, false));
        x.CSSetShaderResources(glsl::kIndirectAt, 1, &v);
    } else {
        ID3D11ShaderResourceView* v = no_arguments(d);
        x.CSSetShaderResources(glsl::kIndirectAt, 1, &v);
    }
    if (n) x.CSSetUnorderedAccessViews(0, n, written, nullptr);
    x.CSSetShader(shader, nullptr, 0);
    args ? x.DispatchIndirect(there, UINT(at)) : x.Dispatch(gx, gy, gz);
    ID3D11UnorderedAccessView* none[64] = {};
    if (n) x.CSSetUnorderedAccessViews(0, n, none, nullptr);
    ID3D11ShaderResourceView* unseen[128] = {};
    x.CSSetShaderResources(0, 128, unseen);
    stored(*c);
}

void draw(const Draw& w) {
    NEED(c);
    if (w.count < 0 || w.instances < 0) return c->fail(GL_INVALID_VALUE);
    if (!w.count || !w.instances) return;
    if (c->old.render != GL_RENDER) return old_select(*c, w);
    if (c->enabled(GL_CULL_FACE) && c->cull == GL_FRONT_AND_BACK && w.mode >= GL_TRIANGLES) return;
    Device& d = *Device::get();
    Lock l(d);
    struct Own {  // without a program there is one for the state
        Context& c;
        bool own = !c.program;
        ~Own() { if (own) c.program.reset(); }
    } own{*c};
    if (own.own) c->program = old_program(*c);
    if (!c->program || c->program->compute) return c->fail(GL_INVALID_OPERATION);
    old_uniforms(*c, *c->program);
    const Targets targets = drawn_on(*c, d);
    if (!targets.count && !targets.depth && !c->feedback.on && !c->program->l.written) return;

    // Indices, as numbers of 32 bits: only where Direct3D cannot take what is there.
    const Buffer* elements = c->array->elements.get();
    const int size = w.type == GL_UNSIGNED_BYTE ? 1 : w.type == GL_UNSIGNED_SHORT ? 2 : 4;
    const u_char* from = nullptr;
    if (w.type) {
        const size_t offset = reinterpret_cast<size_t>(w.at);
        if (elements && !w.args && offset + size_t(w.count) * size > elements->data.size()) return c->fail(GL_INVALID_OPERATION);
        from = elements ? elements->data.data() + offset : static_cast<const u_char*>(w.at);
        if (!from) return;
    }
    const bool restarts = w.type && (c->enabled(GL_PRIMITIVE_RESTART) || c->enabled(GL_PRIMITIVE_RESTART_FIXED_INDEX));
    const u_int all_ones = size == 1 ? 0xFF : size == 2 ? 0xFFFF : ~0u;
    const u_int restart = c->enabled(GL_PRIMITIVE_RESTART_FIXED_INDEX) ? all_ones : c->restart;
    auto index = [&](int i) -> u_int { return !from ? u_int(i) : size == 1 ? from[i] : size == 2 ? read<u_short>(from + i * 2) : read<u_int>(from + i * 4); };

    D3D11_PRIMITIVE_TOPOLOGY how;
    bool strip = false, build = false;
    switch (w.mode) {
    case GL_POINTS: how = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST; break;
    case GL_LINES: how = D3D11_PRIMITIVE_TOPOLOGY_LINELIST; break;
    case GL_LINE_STRIP: how = D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP, strip = true; break;
    case GL_LINE_LOOP: how = D3D11_PRIMITIVE_TOPOLOGY_LINELIST, build = true; break;
    case GL_TRIANGLES: how = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; break;
    case GL_QUAD_STRIP: case GL_TRIANGLE_STRIP: how = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, strip = true; break;
    case GL_TRIANGLE_FAN: case GL_POLYGON: case GL_QUADS: how = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, build = true; break;
    case GL_LINES_ADJACENCY: how = D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ; break;
    case GL_LINE_STRIP_ADJACENCY: how = D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ, strip = true; break;
    case GL_TRIANGLES_ADJACENCY: how = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ; break;
    case GL_TRIANGLE_STRIP_ADJACENCY: how = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ, strip = true; break;
    default: return c->fail(GL_INVALID_ENUM);
    }
    const bool lines = w.mode == GL_LINES || w.mode == GL_LINE_STRIP || w.mode == GL_LINE_LOOP, geometry = !c->program->l.geometry.empty();
    const bool triangles = w.mode == GL_TRIANGLES || w.mode == GL_TRIANGLE_STRIP || w.mode == GL_TRIANGLE_FAN;
    if (geometry) {
        const int corners = c->program->l.corners;
        if (corners != (w.mode == GL_POINTS ? 1 : lines ? 2 : triangles ? 3 : w.mode == GL_LINES_ADJACENCY || w.mode == GL_LINE_STRIP_ADJACENCY ? 4 : w.mode == GL_TRIANGLES_ADJACENCY || w.mode == GL_TRIANGLE_STRIP_ADJACENCY ? 6 : 0))
            return c->fail(GL_INVALID_OPERATION);
    }
    std::vector<u_int> list;
    // A color for all of a triangle or line is its last corner's; for Direct3D it is the first one's.
    const bool turn = c->program->flat && !geometry && w.mode != GL_POINTS && w.mode != GL_POLYGON && w.mode < GL_LINES_ADJACENCY;
    if (turn) build = true, strip = false, how = w.mode == GL_LINES || w.mode == GL_LINE_STRIP || w.mode == GL_LINE_LOOP ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    // Which vertices, for arrays that have to be copied.
    bool copied = false;
    for (const glsl::Variable& v : c->program->l.attributes) {
        const Attribute& a = c->array->a[std::clamp(v.location, 0, 15)];
        copied = copied || (a.on && (!a.buffer || format_of(a) == DXGI_FORMAT_UNKNOWN || a.stride % 4 || reinterpret_cast<size_t>(a.pointer) % 4 || a.stride > 2048 ||
                                     a.integer != (v.type.base != glsl::Base::Float) || v.type.cols > 1));
    }
    const bool looks = build || copied || (w.type && (size == 1 || !elements || reinterpret_cast<size_t>(w.at) % size || (restarts && (!strip || restart != all_ones))));
    if (w.args && looks) {
        draw(known(d, w));
        if (w.rest) for (const Draw& r : *w.rest) draw(known(d, r));
        return;
    }
    if (w.type && elements && looks) c->array->elements->here(d);
    if (build) {
        for (int i = 0; i < w.count;) {  // each part up to a restart
            int end = i;
            while (end < w.count && !(restarts && index(end) == restart)) ++end;
            const int n = end - i;
            auto add = [&](int a) { list.push_back(index(i + a)); };
            auto three = [&](int a, int b, int l) { turn ? (add(l), add(a), add(b)) : (add(a), add(b), add(l)); };
            if (turn && w.mode == GL_LINES) for (int k = 0; k + 1 < n; k += 2) add(k + 1), add(k);
            else if (turn && w.mode == GL_LINE_STRIP) for (int k = 0; k + 1 < n; ++k) add(k + 1), add(k);
            else if (turn && w.mode == GL_TRIANGLES) for (int k = 0; k + 2 < n; k += 3) three(k, k + 1, k + 2);
            else if (turn && w.mode == GL_TRIANGLE_STRIP) for (int k = 0; k + 2 < n; ++k) k % 2 ? three(k + 1, k, k + 2) : three(k, k + 1, k + 2);
            else if (turn && w.mode == GL_QUAD_STRIP) for (int k = 0; k + 3 < n; k += 2) three(k, k + 1, k + 3), three(k + 2, k, k + 3);
            else if (turn && w.mode == GL_TRIANGLE_FAN) for (int k = 1; k + 1 < n; ++k) three(0, k, k + 1);
            else if (turn && w.mode == GL_QUADS) for (int q = 0; q + 3 < n; q += 4) three(q, q + 1, q + 3), three(q + 1, q + 2, q + 3);
            else if (turn) for (int k = 0; n > 1 && k < n; ++k) add((k + 1) % n), add(k);
            else if (w.mode == GL_QUADS) for (int q = 0; q + 3 < n; q += 4) add(q), add(q + 1), add(q + 2), add(q), add(q + 2), add(q + 3);
            else if (w.mode == GL_LINE_LOOP) { for (int k = 0; n > 1 && k < n; ++k) add(k), add((k + 1) % n); }
            else for (int k = 1; k + 1 < n; ++k) add(0), add(k), add(k + 1);
            i = end + 1;
        }
        if (list.empty()) return;
    } else if (from && !w.args) {
        // For Direct3D the highest number of 16 or 32 bits always is a restart in a strip.
        bool rewrite = size == 1 || !elements || reinterpret_cast<size_t>(w.at) % size || (restarts && restart != all_ones);
        if (!rewrite && strip && !restarts && size == 2 && !elements->newer)
            for (int i = 0; i < w.count && !rewrite; ++i) rewrite = index(i) == 0xFFFF;
        if (rewrite || (restarts && !strip)) {
            list.reserve(w.count);
            for (int i = 0; i < w.count; ++i) {
                const u_int v = index(i);
                if (restarts && v == restart) { if (strip) list.push_back(~0u); }
                else list.push_back(v);
            }
        }
    }
    int low = w.first, high = w.first + w.count - 1;
    if (from && copied) {
        low = INT_MAX, high = 0;
        for (int i = 0; i < w.count; ++i)
            if (const u_int v = index(i); !(restarts && v == restart)) low = std::min(low, int(v) + w.base), high = std::max(high, int(v) + w.base);
        if (low > high) return;
    }

    Program& p = *c->program;
    Widen widen = kNothing;  // pixels that Direct3D would leave out
    const bool own_size = c->enabled(GL_PROGRAM_POINT_SIZE) && p.l.sized;
    if (!geometry && !c->feedback.on) widen = w.mode == GL_POINTS && (own_size || c->point_size > 1) ? kPoints : lines && c->line_width >= 1.5f ? kLines : kNothing;
    Values values;
    values.first_vertex = w.type ? w.base : w.first;
    values.instance = int(w.instance), values.number = w.number, values.indirect_at = w.args ? int(w.args_at) + (w.type ? 12 : 8) : -1;
    values.groups[0] = w.type != 0;  // arrays have no base vertex
    values.turned = c->upper_left ? 1 : -1;
    if (const bool back = !c->many_ports && c->depth_range[0] > c->depth_range[1]; c->zero_to_one) values.depth_from[0] = back ? -1 : 1, values.depth_from[1] = back ? 1 : 0;
    else values.depth_from[0] = back ? -0.5f : 0.5f, values.depth_from[1] = 0.5f;
    values.size = widen == kPoints ? own_size ? 0 : c->point_size : roundf(c->line_width);
    for (int i = 0; i < 2; ++i) values.window[i] = float(std::max(c->viewport[2 + i], 1));
    for (int i = 0; i < 8; ++i) values.clip[i] = c->enabled(GL_CLIP_DISTANCE0 + GLenum(i));
    state(*c, d, targets, widen != kNothing);
    ID3D11DeviceContext& x = *d.context.get();
    ID3D11UnorderedAccessView* written[64] = {};
    ID3D11Buffer* args = w.args ? w.args->on_gpu(d, true) : nullptr;
    const bool has_stores = !p.l.buffers.empty() || !p.l.images.empty();
    const UINT writes = has_stores ? stores(*c, d, written) : 0;
    // A buffer or texture that was made anew for this is another one now.
    struct Unwritten {
        Device& d;
        Context& c;
        bool on;
        ~Unwritten() {
            if (!on) return;
            const Targets t = drawn_on(c, d);
            d.context->OMSetRenderTargets(t.count, t.color, t.depth), stored(c);
        }
    } const unwritten{d, *c, writes != 0};
    if (writes) {
        const Targets now = drawn_on(*c, d);
        x.OMSetRenderTargetsAndUnorderedAccessViews(UINT(p.l.first_written), now.color, now.depth, UINT(p.l.first_written), writes, written, nullptr);
    }
    const bool swizzled = pictures(*c, d, &values);
    const Program::Shaders* shaders = shaders_of(d, p, swizzled);
    if (!shaders) return say("[pntgl] a program with turned textures: %s", p.log.c_str()), c->fail(GL_INVALID_OPERATION);
    const bool captures = c->feedback.on && c->feedback.program == c->program;
    x.VSSetShader(shaders->vertex.get(), nullptr, 0);
    x.GSSetShader(captures ? capturing(d, p, swizzled) : widen != kNothing ? widening(d, p, widen) : shaders->geometry.get(), nullptr, 0);
    x.PSSetShader(shaders->fragment.get(), nullptr, 0);
    x.IASetPrimitiveTopology(how);
    constants(*c, d, values, swizzled);
    if (!input(*c, d, w, low, high)) return;
    if (captures && !begin_capture(*c, d)) return c->fail(GL_INVALID_OPERATION);
    std::vector<Draw> again;  // of the rest, those that need more than another call
    bool done = false;
    {
    struct Captured { ID3D11DeviceContext& x; bool on; ~Captured() { if (on) x.SOSetTargets(0, nullptr, nullptr); } } captured{x, captures};
    if (args && p.asks_draw) {
        ID3D11ShaderResourceView* v = static_cast<ID3D11ShaderResourceView*>(w.args->part(d, 0, 0, DXGI_FORMAT_UNKNOWN, 4, false));
        x.VSSetShaderResources(glsl::kIndirectAt, 1, &v);
    } else if (p.asks_draw) {
        ID3D11ShaderResourceView* v = no_arguments(d);
        x.VSSetShaderResources(glsl::kIndirectAt, 1, &v);
    }
    if (!list.empty()) {
        const int at = indices.put(d, list.data(), UINT(list.size() * 4), 4);
        if (at < 0) return;
        x.IASetIndexBuffer(indices.buffer.get(), DXGI_FORMAT_R32_UINT, at);
        x.DrawIndexedInstanced(UINT(list.size()), w.instances, 0, build && !from ? w.first : w.base, w.instance);
    } else if (from) {
        const bool more = w.rest && !looks;
        const UINT at = UINT(reinterpret_cast<size_t>(w.at));
        x.IASetIndexBuffer(c->array->elements->on_gpu(d), size == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT, more ? 0 : at);
        if (args) x.DrawIndexedInstancedIndirect(args, UINT(w.args_at));
        else x.DrawIndexedInstanced(w.count, w.instances, more ? at / size : 0, w.base, w.instance);
        if (more) {
            const bool scan = strip && !restarts && size == 2;
            for (const Draw& r : *w.rest) {
                if (!r.args && (r.count <= 0 || r.instances <= 0)) continue;
                if (scan && !args) { again.push_back(r); continue; }
                values.first_vertex = r.base, values.instance = int(r.instance), values.number = r.number, values.indirect_at = r.args ? int(r.args_at) + 12 : -1;
                if (p.asks_draw) only_driver(d, values);
                if (r.args) x.DrawIndexedInstancedIndirect(args, UINT(r.args_at));
                else x.DrawIndexedInstanced(r.count, r.instances, UINT(reinterpret_cast<size_t>(r.at)) / size, r.base, r.instance);
            }
            done = true;
        }
    } else {
        args ? x.DrawInstancedIndirect(args, UINT(w.args_at)) : x.DrawInstanced(w.count, w.instances, w.first, w.instance);
        if (w.rest && !looks) {
            for (const Draw& r : *w.rest) {
                if (!r.args && (r.count <= 0 || r.instances <= 0)) continue;
                values.first_vertex = r.first, values.instance = int(r.instance), values.number = r.number, values.indirect_at = r.args ? int(r.args_at) + 8 : -1;
                if (p.asks_draw) only_driver(d, values);
                r.args ? x.DrawInstancedIndirect(args, UINT(r.args_at)) : x.DrawInstanced(r.count, r.instances, r.first, r.instance);
            }
            done = true;
        }
    }
    }
    if (w.rest) for (const Draw& r : done ? again : *w.rest) draw(r);
}

namespace {

bool good(GLenum type) {
    if (type == GL_UNSIGNED_BYTE || type == GL_UNSIGNED_SHORT || type == GL_UNSIGNED_INT) return true;
    if (Context* c = current()) c->fail(GL_INVALID_ENUM);
    return false;
}
void many(std::vector<Draw>& all) {
    if (all.empty()) return;
    const std::vector<Draw> rest(all.begin() + 1, all.end());
    if (!rest.empty()) all[0].rest = &rest;
    draw(all[0]);
}
void APIENTRY DrawArraysInstanced(GLenum mode, GLint first, GLsizei n, GLsizei instances) { draw({mode, first, n, 0, instances}); }
void APIENTRY DrawArrays(GLenum mode, GLint first, GLsizei n) { DrawArraysInstanced(mode, first, n, 1); }
void APIENTRY DrawElementsInstancedBaseVertex(GLenum mode, GLsizei n, GLenum type, const void* at, GLsizei instances, GLint base) { if (good(type)) draw({mode, 0, n, base, instances, at, type}); }
void APIENTRY DrawElementsInstanced(GLenum mode, GLsizei n, GLenum type, const void* at, GLsizei instances) { DrawElementsInstancedBaseVertex(mode, n, type, at, instances, 0); }
void APIENTRY DrawElementsBaseVertex(GLenum mode, GLsizei n, GLenum type, const void* at, GLint base) { DrawElementsInstancedBaseVertex(mode, n, type, at, 1, base); }
void APIENTRY DrawElements(GLenum mode, GLsizei n, GLenum type, const void* at) { DrawElementsInstancedBaseVertex(mode, n, type, at, 1, 0); }
void APIENTRY DrawRangeElements(GLenum mode, GLuint, GLuint, GLsizei n, GLenum type, const void* at) { DrawElements(mode, n, type, at); }
void APIENTRY DrawRangeElementsBaseVertex(GLenum mode, GLuint, GLuint, GLsizei n, GLenum type, const void* at, GLint base) { DrawElementsBaseVertex(mode, n, type, at, base); }
void APIENTRY MultiDrawArrays(GLenum mode, const GLint* first, const GLsizei* n, GLsizei draws) {
    std::vector<Draw> all;
    for (GLsizei i = 0; i < draws; ++i) if (n[i] > 0) all.push_back({mode, first[i], n[i]}), all.back().number = i;
    many(all);
}
void APIENTRY MultiDrawElements(GLenum mode, const GLsizei* n, GLenum type, const void* const* at, GLsizei draws) {
    if (!good(type)) return;
    std::vector<Draw> all;
    for (GLsizei i = 0; i < draws; ++i) if (n[i] > 0) all.push_back({mode, 0, n[i], 0, 1, at[i], type}), all.back().number = i;
    many(all);
}
void APIENTRY MultiDrawElementsBaseVertex(GLenum mode, const GLsizei* n, GLenum type, const void* const* at, GLsizei draws, const GLint* base) {
    if (!good(type)) return;
    std::vector<Draw> all;
    for (GLsizei i = 0; i < draws; ++i) if (n[i] > 0) all.push_back({mode, 0, n[i], base[i], 1, at[i], type}), all.back().number = i;
    many(all);
}
void APIENTRY DrawArraysInstancedBaseInstance(GLenum mode, GLint first, GLsizei n, GLsizei instances, GLuint instance) { Draw w{mode, first, n, 0, instances}; w.instance = instance, draw(w); }
void APIENTRY DrawElementsInstancedBaseVertexBaseInstance(GLenum mode, GLsizei n, GLenum type, const void* at, GLsizei instances, GLint base, GLuint instance) {
    if (!good(type)) return;
    Draw w{mode, 0, n, base, instances, at, type};
    w.instance = instance, draw(w);
}
void APIENTRY DrawElementsInstancedBaseInstance(GLenum mode, GLsizei n, GLenum type, const void* at, GLsizei instances, GLuint instance) { DrawElementsInstancedBaseVertexBaseInstance(mode, n, type, at, instances, 0, instance); }
void indirect(GLenum mode, GLenum type, const void* at, GLsizei draws, GLsizei stride) {
    NEED(c);
    const size_t size = type ? 20 : 16, step = stride ? size_t(stride) : size, from = reinterpret_cast<size_t>(at);
    if (draws < 0 || stride < 0 || stride % 4) return c->fail(GL_INVALID_VALUE);
    if (!draws) return;
    Buffer* b = c->bound[GL_DRAW_INDIRECT_BUFFER].get();
    if (b ? from % 4 || from + (draws - 1) * step + size > b->data.size() : c->core || !at) return c->fail(GL_INVALID_OPERATION);
    std::vector<Draw> all;
    for (GLsizei i = 0; i < draws; ++i) {
        Draw w{mode, 0, 1, 0, 1, nullptr, type};
        w.number = i;
        if (b && b->newer) w.args = b, w.args_at = from + i * step;
        else {
            const u_char* p = (b ? b->data.data() + from : static_cast<const u_char*>(at)) + i * step;
            w.count = read<int>(p), w.instances = read<int>(p + 4);
            if (w.count <= 0 || w.instances <= 0) continue;
            if (type) w.at = reinterpret_cast<const void*>(size_t(read<u_int>(p + 8)) * (type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4)), w.base = read<int>(p + 12), w.instance = read<u_int>(p + 16);
            else w.first = read<int>(p + 8), w.instance = read<u_int>(p + 12);
        }
        all.push_back(w);
    }
    many(all);
}
void APIENTRY MultiDrawArraysIndirect(GLenum mode, const void* at, GLsizei draws, GLsizei stride) { indirect(mode, 0, at, draws, stride); }
void APIENTRY MultiDrawElementsIndirect(GLenum mode, GLenum type, const void* at, GLsizei draws, GLsizei stride) { if (good(type)) indirect(mode, type, at, draws, stride); }
void APIENTRY DrawArraysIndirect(GLenum mode, const void* at) { indirect(mode, 0, at, 1, 0); }
void APIENTRY DrawElementsIndirect(GLenum mode, GLenum type, const void* at) { if (good(type)) indirect(mode, type, at, 1, 0); }
void APIENTRY DispatchCompute(GLuint x, GLuint y, GLuint z) { NEED(c); x > 65535 || y > 65535 || z > 65535 ? c->fail(GL_INVALID_VALUE) : dispatch(x, y, z, nullptr, 0); }
void APIENTRY DispatchComputeIndirect(GLintptr at) {
    NEED(c);
    Buffer* b = c->bound[GL_DISPATCH_INDIRECT_BUFFER].get();
    if (at < 0 || at % 4) return c->fail(GL_INVALID_VALUE);
    if (!b || size_t(at) + 12 > b->data.size()) return c->fail(GL_INVALID_OPERATION);
    dispatch(0, 0, 0, b, size_t(at));
}

}  // namespace

void forget(Device& d) { d.last = nullptr, d.driver_constants_bound = false; }

// In a list the arrays are kept as they are now.
std::shared_ptr<VertexArray> kept(const VertexArray& a, int low, int high) {
    auto k = std::make_shared<VertexArray>(a);
    k->elements.reset();
    Lock l(*Device::get());
    for (Attribute& t : k->a) {
        if (t.on && t.buffer) t.buffer->here(*Device::get());
        if (!t.on || (!t.buffer && !t.pointer)) { t.on = false; continue; }
        const size_t size = size_t(bytes_of(t)), stride = t.stride ? size_t(t.stride) : size, step = (size + 3) & ~size_t(3), have = t.buffer ? t.buffer->data.size() : ~size_t(0) >> 1;
        auto b = std::make_shared<Buffer>();
        b->data.resize(size_t(high + 1) * step);
        const u_char* from = t.buffer ? t.buffer->data.data() + reinterpret_cast<size_t>(t.pointer) : t.pointer;
        for (size_t i = size_t(low); i <= size_t(high); ++i)
            if (!t.buffer || reinterpret_cast<size_t>(t.pointer) + i * stride + size <= have) memcpy(b->data.data() + i * step, from + i * stride, size);
        t.buffer = b, t.pointer = nullptr, t.stride = int(step);
    }
    return k;
}
bool listed(Draw w) {
    NEED(c) true;
    if (!c->old.list) return false;
    int low = w.first, high = w.first + w.count - 1;
    auto indices = std::make_shared<std::vector<u_int>>();
    if (w.type) {
        const u_char* from = c->array->elements ? c->array->elements->data.data() + reinterpret_cast<size_t>(w.at) : static_cast<const u_char*>(w.at);
        low = INT_MAX, high = 0;
        for (int i = 0; i < w.count; ++i) {
            const u_int v = w.type == GL_UNSIGNED_BYTE ? from[i] : w.type == GL_UNSIGNED_SHORT ? read<u_short>(from + i * 2) : read<u_int>(from + i * 4);
            indices->push_back(v), low = std::min(low, int(v) + w.base), high = std::max(high, int(v) + w.base);
        }
    }
    if (w.count <= 0 || low < 0 || low > high) return true;
    const auto arrays = kept(*c->array, low, high);
    auto run = [=]() mutable {
        NEED(c);
        const auto before = std::exchange(c->array, arrays);
        if (w.type) w.at = indices->data(), w.type = GL_UNSIGNED_INT;
        draw(w);
        c->array = before;
    };
    c->old.list->commands.push_back(run), c->old.list->open.reset();
    if (c->old.also_run) run();
    return true;
}
void APIENTRY ListedDrawArrays(GLenum mode, GLint first, GLsizei n) { if (!listed({mode, first, n})) DrawArrays(mode, first, n); }
void APIENTRY ListedDrawElements(GLenum mode, GLsizei n, GLenum type, const void* at) { if (good(type) && !listed({mode, 0, n, 0, 1, at, type})) DrawElements(mode, n, type, at); }

const Entry draw_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
    {"glDrawArrays", reinterpret_cast<PROC>(ListedDrawArrays)}, {"glDrawElements", reinterpret_cast<PROC>(ListedDrawElements)},
    F(DrawArraysInstanced), F(DrawElementsInstanced), F(DrawElementsBaseVertex), F(DrawElementsInstancedBaseVertex), F(DrawRangeElements),
    F(DrawRangeElementsBaseVertex), F(MultiDrawArrays), F(MultiDrawElements), F(MultiDrawElementsBaseVertex),
    F(DrawArraysInstancedBaseInstance), F(DrawElementsInstancedBaseVertexBaseInstance), F(DrawElementsInstancedBaseInstance), F(MultiDrawArraysIndirect), F(MultiDrawElementsIndirect), F(DrawArraysIndirect), F(DrawElementsIndirect),
    F(DispatchCompute), F(DispatchComputeIndirect),
#undef F
    {}};

}  // namespace gl
