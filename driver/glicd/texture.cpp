// Textures. The first level alone is made at first; room for the smaller ones comes when they do.
#include "gl.hpp"

#include <math.h>
#include <string.h>

#include <algorithm>

namespace gl {

int target_slot(GLenum target) {
    switch (target) {
    case GL_TEXTURE_1D: return 0;
    case GL_TEXTURE_2D: return 1;
    case GL_TEXTURE_3D: return 2;
    case GL_TEXTURE_CUBE_MAP: return 3;
    case GL_TEXTURE_1D_ARRAY: return 4;
    case GL_TEXTURE_2D_ARRAY: return 5;
    case GL_TEXTURE_RECTANGLE: return 6;
    case GL_TEXTURE_BUFFER: return 7;
    case GL_TEXTURE_2D_MULTISAMPLE: return 8;
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY: return 9;
    case GL_TEXTURE_CUBE_MAP_ARRAY: return 10;
    }
    return -1;
}
GLenum target_of(const std::string& sampler) {
    std::string k = sampler.substr(sampler.find("sampler") + 7);
    if (k.size() > 6 && k.compare(k.size() - 6, 6, "Shadow") == 0) k.resize(k.size() - 6);
    static const struct { const char* n; GLenum t; } all[] = {
        {"1D", GL_TEXTURE_1D}, {"2D", GL_TEXTURE_2D}, {"3D", GL_TEXTURE_3D}, {"Cube", GL_TEXTURE_CUBE_MAP}, {"1DArray", GL_TEXTURE_1D_ARRAY}, {"2DArray", GL_TEXTURE_2D_ARRAY},
        {"2DRect", GL_TEXTURE_RECTANGLE}, {"Buffer", GL_TEXTURE_BUFFER}, {"2DMS", GL_TEXTURE_2D_MULTISAMPLE}, {"2DMSArray", GL_TEXTURE_2D_MULTISAMPLE_ARRAY}, {"CubeArray", GL_TEXTURE_CUBE_MAP_ARRAY}};
    for (auto& a : all) if (k == a.n) return a.t;
    return GL_TEXTURE_2D;
}

int Texture::all_levels() const {
    if (target == GL_TEXTURE_RECTANGLE || samples > 1) return 1;
    int most = std::max(w, target == GL_TEXTURE_1D_ARRAY ? 1 : h), n = 1;
    if (target == GL_TEXTURE_3D) most = std::max(most, d);
    while (most >>= 1) ++n;
    return n;
}

static ULONGLONG key(int level, int layer, int more = 0) { return ULONGLONG(1) << 63 | ULONGLONG(more) << 48 | ULONGLONG(u_short(layer)) << 16 | ULONGLONG(level); }
static DXGI_FORMAT any_kind(DXGI_FORMAT f) {  // of the same size, to be looked at in several ways
    switch (f) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT: return DXGI_FORMAT_R32G32B32A32_TYPELESS;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_UINT: case DXGI_FORMAT_R16G16B16A16_SINT: return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT: return DXGI_FORMAT_R32G32_TYPELESS;
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_UINT: case DXGI_FORMAT_R8G8B8A8_SINT: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16_UINT: case DXGI_FORMAT_R16G16_SINT: return DXGI_FORMAT_R16G16_TYPELESS;
    case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT: return DXGI_FORMAT_R32_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R10G10B10A2_UINT: return DXGI_FORMAT_R10G10B10A2_TYPELESS;
    case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_SNORM: case DXGI_FORMAT_R8G8_UINT: case DXGI_FORMAT_R8G8_SINT: return DXGI_FORMAT_R8G8_TYPELESS;
    case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_SNORM: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SINT: return DXGI_FORMAT_R16_TYPELESS;
    case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_R8_UINT: case DXGI_FORMAT_R8_SINT: return DXGI_FORMAT_R8_TYPELESS;
    case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB: return DXGI_FORMAT_BC1_TYPELESS;
    case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB: return DXGI_FORMAT_BC2_TYPELESS;
    case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB: return DXGI_FORMAT_BC3_TYPELESS;
    case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB: return DXGI_FORMAT_BC7_TYPELESS;
    default: return f;
    }
}
bool Texture::remake(Device& dev, bool write, bool other_formats) {
    Texture& t = origin ? *origin : *this;
    write = write || t.written, other_formats = other_formats || t.recast;
    if (t.gpu && (write != t.written || other_formats != t.recast)) {
        const u_int had = t.present;
        t.written = write, t.recast = other_formats;
        if (!t.make(dev, t.f, t.w, t.h, t.d, t.levels, t.samples)) return false;
        t.present = had;
    }
    return sync(), bool(gpu);
}
void Texture::sync() {
    if (origin && gpu.get() != origin->gpu.get()) gpu = origin->gpu, views.clear(), targets.clear(), depths.clear(), images.clear();
}

bool Texture::make(Device& dev, const TextureFormat* format, int width_, int height_, int depth_, int count, int many) {
    const Texture old = *this;
    f = format, w = width_, h = height_, d = depth_, levels = count, samples = many;
    gpu.reset(), views.clear(), targets.clear(), depths.clear(), images.clear();
    origin.reset(), from_level = from_layer = 0;
    const DXGI_FORMAT kind = recast ? any_kind(f->resource) : f->resource;
    const UINT bind = (written && samples == 1 && !f->depth() && f->target != DXGI_FORMAT_UNKNOWN ? D3D11_BIND_UNORDERED_ACCESS : 0) | D3D11_BIND_SHADER_RESOURCE | (f->depth() ? D3D11_BIND_DEPTH_STENCIL : f->target != DXGI_FORMAT_UNKNOWN ? D3D11_BIND_RENDER_TARGET : 0);
    const UINT misc = bind & D3D11_BIND_RENDER_TARGET && samples == 1 && !f->whole() ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    HRESULT r;
    if (target == GL_TEXTURE_3D) {
        const D3D11_TEXTURE3D_DESC t{UINT(w), UINT(h), UINT(d), UINT(levels), kind, D3D11_USAGE_DEFAULT, bind, 0, misc};
        r = dev.device->CreateTexture3D(&t, nullptr, reinterpret_cast<ID3D11Texture3D**>(gpu.put()));
    } else if (target == GL_TEXTURE_1D || target == GL_TEXTURE_1D_ARRAY) {
        const D3D11_TEXTURE1D_DESC t{UINT(w), UINT(levels), UINT(layers()), kind, D3D11_USAGE_DEFAULT, bind, 0, misc};
        r = dev.device->CreateTexture1D(&t, nullptr, reinterpret_cast<ID3D11Texture1D**>(gpu.put()));
    } else {
        // Compressed ones have whole blocks for Direct3D at the first level.
        const UINT round = f->block ? 3 : 0;
        const D3D11_TEXTURE2D_DESC t{(UINT(w) + round) & ~round, (UINT(h) + round) & ~round, UINT(levels), UINT(layers()), kind, {UINT(samples), 0}, D3D11_USAGE_DEFAULT, bind, 0,
                                     misc | (target == GL_TEXTURE_CUBE_MAP || target == GL_TEXTURE_CUBE_MAP_ARRAY ? UINT(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0)};
        r = dev.device->CreateTexture2D(&t, nullptr, reinterpret_cast<ID3D11Texture2D**>(gpu.put()));
    }
    if (FAILED(r)) {
        say("[pntgl] no texture %04x of %d x %d x %d, %d levels, format %04x: %08lx", target, w, h, d, levels, f->internal, r);
        gpu.reset(), levels = 0, present = 0;
        return false;
    }
    present = 0;
    if (old.gpu && old.f == f && old.samples == samples && old.layers() == layers())
        for (int l = 0; l < std::min(levels, old.levels); ++l) {
            if (!(old.present >> l & 1) || old.width(l) != width(l) || old.height(l) != height(l) || old.depth(l) != depth(l)) continue;
            for (int k = 0; k < layers(); ++k) dev.context->CopySubresourceRegion(gpu.get(), sub(l, k), 0, 0, 0, old.gpu.get(), old.sub(l, k), nullptr);
            present |= 1u << l;
        }
    return true;
}

ID3D11ShaderResourceView* Texture::view(Device& dev) {
    D3D11_SHADER_RESOURCE_VIEW_DESC v{};
    if (target == GL_TEXTURE_BUFFER) {
        ID3D11Buffer* b = buffer ? buffer->on_gpu(dev, buffer->storage) : nullptr;
        if (!b || !f || buffer_at >= buffer->data.size()) return nullptr;
        if (b != seen) views.clear(), seen = b;
        auto& to = views[0];
        if (!to) {
            v.Format = f->view, v.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            const size_t bytes = size_t(std::max(1, pixel_bytes(f->format, f->type))), have = buffer->data.size() - buffer_at;
            v.Buffer.FirstElement = UINT(buffer_at / bytes), v.Buffer.NumElements = UINT((buffer_size ? std::min(buffer_size, have) : have) / bytes);
            if (FAILED(dev.device->CreateShaderResourceView(b, &v, to.put()))) return nullptr;
        }
        return to.get();
    }
    sync();
    if (!gpu) return nullptr;
    int from = std::clamp(base, 0, levels - 1), to = from;
    while (to < std::min(levels - 1, max) && present >> (to + 1) & 1) ++to;
    auto& at = views[ULONGLONG(stencil) << 16 | ULONGLONG(from) << 8 | ULONGLONG(to)];
    if (at) return at.get();
    const UINT n = UINT(to - from + 1), first = UINT(from_level + from), count = UINT(layers()), at0 = UINT(from_layer);
    v.Format = !stencil ? f->view : f->resource == DXGI_FORMAT_R24G8_TYPELESS ? DXGI_FORMAT_X24_TYPELESS_G8_UINT : f->resource == DXGI_FORMAT_R32G8X24_TYPELESS ? DXGI_FORMAT_X32_TYPELESS_G8X24_UINT : f->view;
    switch (target) {
    case GL_TEXTURE_1D: v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE1D, v.Texture1D = {first, n}; break;
    case GL_TEXTURE_1D_ARRAY: v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE1DARRAY, v.Texture1DArray = {first, n, at0, count}; break;
    case GL_TEXTURE_2D_ARRAY: v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {first, n, at0, count}; break;
    case GL_TEXTURE_3D: v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D, v.Texture3D = {first, n}; break;
    case GL_TEXTURE_CUBE_MAP:
        if (origin) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY, v.TextureCubeArray = {first, n, at0, 1};
        else v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE, v.TextureCube = {first, n};
        break;
    case GL_TEXTURE_CUBE_MAP_ARRAY: v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY, v.TextureCubeArray = {first, n, at0, count / 6}; break;
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY: v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY, v.Texture2DMSArray = {at0, count}; break;
    case GL_TEXTURE_2D_MULTISAMPLE: v.ViewDimension = samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D, v.Texture2D = {0, 1}; break;
    default: v.ViewDimension = samples > 1 ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D, v.Texture2D = {first, n};
        if (samples == 1 && origin && origin->layers() > 1) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {first, n, at0, 1};
    }
    if (FAILED(dev.device->CreateShaderResourceView(gpu.get(), &v, at.put()))) say("[pntgl] no view of a texture %04x, format %04x", target, f->internal);
    return at.get();
}


// A level, all of its layers (layer -1) or one, as something that a shader reads and writes by whole places.
ID3D11View* Texture::image(Device& dev, int level, int layer, const TextureFormat* as, bool write) {
    if (target == GL_TEXTURE_BUFFER) {
        const int bytes = pixel_bytes(as->format, as->type);
        return buffer && bytes ? buffer->part(dev, buffer_at, buffer_size, as->target, bytes, write) : nullptr;
    }
    sync();
    if (!gpu || level < 0 || level >= levels || samples > 1 || as->target == DXGI_FORMAT_UNKNOWN) return nullptr;
    const Texture& own = origin ? *origin : *this;
    if ((write && !own.written) || (as->target != own.f->resource && !own.recast && any_kind(own.f->resource) != own.f->resource))
        if (!remake(dev, write, as->target != own.f->resource)) return nullptr;
    auto& at = images[ULONGLONG(as->target) << 40 | key(level, layer, write)];
    if (at) return at.get();
    const bool array = target == GL_TEXTURE_2D_ARRAY || target == GL_TEXTURE_CUBE_MAP || target == GL_TEXTURE_CUBE_MAP_ARRAY || own.layers() > 1;
    const UINT l = UINT(from_level + level), first = UINT(from_layer + std::max(layer, 0)), n = layer < 0 ? UINT(layers()) : 1;
    HRESULT r;
    if (write) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC v{};
        v.Format = as->target;
        if (target == GL_TEXTURE_3D) v.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE3D, v.Texture3D = {l, layer < 0 ? 0 : UINT(layer), layer < 0 ? UINT(depth(level)) : 1};
        else if (target == GL_TEXTURE_1D) v.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE1D, v.Texture1D = {l};
        else if (target == GL_TEXTURE_1D_ARRAY) v.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE1DARRAY, v.Texture1DArray = {l, first, n};
        else if (array) v.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {l, first, n};
        else v.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D, v.Texture2D = {l};
        r = dev.device->CreateUnorderedAccessView(gpu.get(), &v, reinterpret_cast<ID3D11UnorderedAccessView**>(at.put()));
    } else {
        D3D11_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = as->target;
        if (target == GL_TEXTURE_3D) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D, v.Texture3D = {l, 1};
        else if (target == GL_TEXTURE_1D) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE1D, v.Texture1D = {l, 1};
        else if (target == GL_TEXTURE_1D_ARRAY) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE1DARRAY, v.Texture1DArray = {l, 1, first, n};
        else if (array) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {l, 1, first, n};
        else v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, v.Texture2D = {l, 1};
        r = dev.device->CreateShaderResourceView(gpu.get(), &v, reinterpret_cast<ID3D11ShaderResourceView**>(at.put()));
    }
    if (FAILED(r)) say("[pntgl] no image of a texture %04x, format %04x as %04x: %08lx", target, f->internal, as->internal, r);
    return at.get();
}

ID3D11ShaderResourceView* Texture::view(Device& dev, int level, int layer) {
    sync();
    if (!gpu || level >= levels || target == GL_TEXTURE_3D || target == GL_TEXTURE_1D || target == GL_TEXTURE_1D_ARRAY || samples > 1) return nullptr;
    auto& at = views[key(level, layer)];
    if (at) return at.get();
    D3D11_SHADER_RESOURCE_VIEW_DESC v{};
    v.Format = f->view;
    if ((origin ? origin->layers() : layers()) == 1) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, v.Texture2D = {UINT(from_level + level), 1};
    else v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {UINT(from_level + level), 1, UINT(from_layer + layer), 1};
    dev.device->CreateShaderResourceView(gpu.get(), &v, at.put());
    return at.get();
}

ID3D11RenderTargetView* Texture::draw_on(Device& dev, int level, int layer, bool srgb) {
    sync();
    if (!gpu || level >= levels || f->depth() || f->target == DXGI_FORMAT_UNKNOWN) return nullptr;
    const int whole = origin ? origin->layers() : layers();
    auto& at = targets[key(level, layer, srgb)];
    if (at) return at.get();
    D3D11_RENDER_TARGET_VIEW_DESC v{};
    v.Format = srgb ? f->view : f->target;
    const UINT l = UINT(from_level + level), first = UINT(from_layer + std::max(layer, 0)), n = layer < 0 ? UINT(target == GL_TEXTURE_3D ? depth(level) : layers()) : 1;
    if (target == GL_TEXTURE_3D) v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE3D, v.Texture3D = {l, first, n};
    else if (target == GL_TEXTURE_1D) v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE1D, v.Texture1D = {l};
    else if (target == GL_TEXTURE_1D_ARRAY) v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE1DARRAY, v.Texture1DArray = {l, first, n};
    else if (samples > 1 && whole == 1) v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DMS;
    else if (samples > 1) v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY, v.Texture2DMSArray = {first, n};
    else if (whole == 1) v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D, v.Texture2D = {l};
    else v.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {l, first, n};
    if (FAILED(dev.device->CreateRenderTargetView(gpu.get(), &v, at.put()))) say("[pntgl] nothing can be drawn on a texture %04x, format %04x", target, f->internal);
    return at.get();
}

ID3D11DepthStencilView* Texture::depth_of(Device& dev, int level, int layer) {
    sync();
    if (!gpu || level >= levels || !f->depth()) return nullptr;
    const int whole = origin ? origin->layers() : layers();
    auto& at = depths[key(level, layer)];
    if (at) return at.get();
    D3D11_DEPTH_STENCIL_VIEW_DESC v{};
    v.Format = f->target;
    const UINT l = UINT(from_level + level), first = UINT(from_layer + std::max(layer, 0)), n = layer < 0 ? UINT(layers()) : 1;
    if (samples > 1 && whole == 1) v.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
    else if (samples > 1) v.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY, v.Texture2DMSArray = {first, n};
    else if (whole == 1) v.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D, v.Texture2D = {l};
    else v.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY, v.Texture2DArray = {l, first, n};
    if (FAILED(dev.device->CreateDepthStencilView(gpu.get(), &v, at.put()))) say("[pntgl] no depth on a texture %04x, format %04x", target, f->internal);
    return at.get();
}

ID3D11SamplerState* sampler(Device& d, const Sampling& s, bool compares, bool rectangle) {
    struct Less { bool operator()(const D3D11_SAMPLER_DESC& a, const D3D11_SAMPLER_DESC& b) const { return memcmp(&a, &b, sizeof a) < 0; } };
    static auto& all = *new std::map<D3D11_SAMPLER_DESC, Com<ID3D11SamplerState>, Less>;  // never freed: when a process ends, it is too late for Direct3D
    D3D11_SAMPLER_DESC w;
    memset(&w, 0, sizeof w);
    const bool levels = !rectangle && s.min != GL_NEAREST && s.min != GL_LINEAR;
    const bool min = s.min == GL_LINEAR || s.min == GL_LINEAR_MIPMAP_NEAREST || s.min == GL_LINEAR_MIPMAP_LINEAR;
    const bool between = s.min == GL_NEAREST_MIPMAP_LINEAR || s.min == GL_LINEAR_MIPMAP_LINEAR;
    // The numbers are made of bits: 1 between levels, 4 when larger, 16 when smaller, 85 with anisotropy, 128 to compare.
    int filter = between | (s.mag == GL_LINEAR) << 2 | min << 4;
    if (s.anisotropy > 1 && min && levels) filter = D3D11_FILTER_ANISOTROPIC;
    w.Filter = D3D11_FILTER(filter | (compares ? 128 : 0));
    auto wrap = [](GLenum v) {
        switch (v) {
        case GL_REPEAT: return D3D11_TEXTURE_ADDRESS_WRAP;
        case GL_MIRRORED_REPEAT: return D3D11_TEXTURE_ADDRESS_MIRROR;
        case GL_CLAMP_TO_BORDER: return D3D11_TEXTURE_ADDRESS_BORDER;
        case GL_MIRROR_CLAMP_TO_EDGE: return D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
        default: return D3D11_TEXTURE_ADDRESS_CLAMP;
        }
    };
    w.AddressU = wrap(s.wrap[0]), w.AddressV = wrap(s.wrap[1]), w.AddressW = wrap(s.wrap[2]);
    if (rectangle && w.AddressU == D3D11_TEXTURE_ADDRESS_WRAP) w.AddressU = w.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    w.MipLODBias = std::clamp(s.bias, -16.f, 15.99f);
    w.MaxAnisotropy = UINT(std::clamp(s.anisotropy, 1.f, 16.f));
    w.ComparisonFunc = !compares ? D3D11_COMPARISON_NEVER : s.compare >= GL_NEVER && s.compare <= GL_ALWAYS ? D3D11_COMPARISON_FUNC(s.compare - GL_NEVER + 1) : D3D11_COMPARISON_LESS_EQUAL;
    memcpy(w.BorderColor, s.border, sizeof w.BorderColor);
    w.MinLOD = levels ? std::max(s.min_lod, -1000.f) : 0, w.MaxLOD = levels ? std::max(s.max_lod, w.MinLOD) : 0;
    auto [i, fresh] = all.try_emplace(w);
    if (fresh) d.device->CreateSamplerState(&w, i->second.put());
    return i->second.get();
}

u_char* Context::pixels(const Store& s, GLenum target, const void* at, int w, int h, int d, int bytes, size_t* row, size_t* image) {
    *row = (size_t(s.row ? s.row : w) * bytes + s.alignment - 1) / s.alignment * s.alignment;
    *image = *row * (s.height ? s.height : h);
    const size_t skip = s.skip_images * *image + s.skip_rows * *row + size_t(s.skip_pixels) * bytes;
    const auto b = bound.find(target);
    if (b == bound.end() || !b->second) return at ? static_cast<u_char*>(const_cast<void*>(at)) + skip : nullptr;
    const size_t from = reinterpret_cast<size_t>(at) + skip;
    if (w && h && d && from + (d - 1) * *image + (h - 1) * *row + size_t(w) * bytes > b->second->data.size()) return fail(GL_INVALID_OPERATION), nullptr;
    if (b->second->newer) {
        Lock l(*Device::get());
        b->second->here(*Device::get());
    }
    if (target == GL_PIXEL_PACK_BUFFER && w && h && d) b->second->touch(from, from + (d - 1) * *image + (h - 1) * *row + size_t(w) * bytes);
    return b->second->data.data() + from;
}

namespace {

bool cube_face(GLenum t) { return t >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && t <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z; }
GLenum whole_of(GLenum target) { return cube_face(target) ? GL_TEXTURE_CUBE_MAP : target; }
GLenum proxy_of(GLenum t) {
    switch (t) {
    case GL_PROXY_TEXTURE_1D: return GL_TEXTURE_1D;
    case GL_PROXY_TEXTURE_2D: return GL_TEXTURE_2D;
    case GL_PROXY_TEXTURE_3D: return GL_TEXTURE_3D;
    case GL_PROXY_TEXTURE_CUBE_MAP: return GL_TEXTURE_CUBE_MAP;
    case GL_PROXY_TEXTURE_1D_ARRAY: return GL_TEXTURE_1D_ARRAY;
    case GL_PROXY_TEXTURE_2D_ARRAY: return GL_TEXTURE_2D_ARRAY;
    case GL_PROXY_TEXTURE_RECTANGLE: return GL_TEXTURE_RECTANGLE;
    }
    return 0;
}

// The texture that is bound; each target has one without a name, too.
std::shared_ptr<Texture> bound(Context& c, GLenum target) {
    const int slot = target_slot(whole_of(target));
    if (slot < 0) return c.fail(GL_INVALID_ENUM), nullptr;
    auto& t = c.units[c.unit].t[slot];
    if (!t) {
        t = std::make_shared<Texture>(), t->target = whole_of(target);
        if (t->target == GL_TEXTURE_RECTANGLE) t->s.min = GL_LINEAR, t->s.wrap[0] = t->s.wrap[1] = t->s.wrap[2] = GL_CLAMP_TO_EDGE;
    }
    t->sync();
    return t;
}

void APIENTRY GenTextures(GLsizei n, GLuint* to) { NEED(c); for (GLsizei i = 0; i < n; ++i) c->share->textures[to[i] = c->share->next++] = nullptr; }
void APIENTRY BindTexture(GLenum target, GLuint n) {
    NEED(c);
    const int slot = target_slot(target);
    if (slot < 0) return c->fail(GL_INVALID_ENUM);
    Unit& u = c->units[c->unit];
    u.name[slot] = n;
    if (!n) return u.t[slot].reset(), void(bound(*c, target));
    auto& t = c->share->textures[n];
    if (!t) {
        t = std::make_shared<Texture>(), t->target = target;
        if (target == GL_TEXTURE_RECTANGLE) t->s.min = GL_LINEAR, t->s.wrap[0] = t->s.wrap[1] = t->s.wrap[2] = GL_CLAMP_TO_EDGE;
        c->share->next = std::max(c->share->next, n + 1);
    }
    if (t->target != target) return c->fail(GL_INVALID_OPERATION);
    u.t[slot] = t;
}
void APIENTRY DeleteTextures(GLsizei n, const GLuint* names) {
    NEED(c);
    Lock l(*Device::get());
    for (GLsizei i = 0; i < n; ++i) {
        auto t = c->share->textures.find(names[i]);
        if (!names[i] || t == c->share->textures.end()) continue;
        if (t->second) {
            for (auto& u : c->units) for (int k = 0; k < kTargets; ++k) if (u.t[k] == t->second) u.t[k].reset(), u.name[k] = 0;
            release_textures(*c, t->second);
        }
        c->share->textures.erase(t);
    }
}
GLboolean APIENTRY IsTexture(GLuint n) { NEED(c) 0; auto i = c->share->textures.find(n); return i != c->share->textures.end() && i->second; }
void APIENTRY ActiveTexture(GLenum u) { NEED(c); u - GL_TEXTURE0 < 32 ? void(c->unit = int(u - GL_TEXTURE0)) : c->fail(GL_INVALID_ENUM); }

// Bytes for a part of a level, from memory.
void write(Device& dev, Texture& t, int level, int x, int y, int z, int w, int h, int d, const u_char* from, size_t row, size_t image) {
    const bool all = !x && !y && w == t.width(level) && h == t.height(level);
    if (t.target == GL_TEXTURE_3D) {
        const D3D11_BOX b{UINT(x), UINT(y), UINT(z), UINT(x + w), UINT(y + h), UINT(z + d)};
        return dev.context->UpdateSubresource(t.gpu.get(), level, t.f->block ? nullptr : &b, from, UINT(row), UINT(image));
    }
    const bool lines = t.target == GL_TEXTURE_1D_ARRAY;  // the second number is the layer
    const int first = lines ? y : z, count = lines ? h : d, high = lines ? 1 : h, low = lines ? 0 : y;
    const UINT round = t.f->block ? 3 : 0;
    const D3D11_BOX b{UINT(x), UINT(low), 0, (UINT(x + w) + round) & ~round, (UINT(low + high) + round) & ~round, 1};
    for (int k = 0; k < count; ++k)
        dev.context->UpdateSubresource(t.gpu.get(), t.sub(level, first + k), all && !lines ? nullptr : &b, from + k * (lines ? row : image), UINT(row), UINT(image));
}

void upload(Context& c, Device& dev, Texture& t, int level, int x, int y, int z, int w, int h, int d, GLenum format, GLenum type, const void* data) {
    const int bytes = pixel_bytes(format, type);
    if (!bytes) return c.fail(GL_INVALID_OPERATION);
    size_t row, image;
    const u_char* from = c.pixels(c.unpack, GL_PIXEL_UNPACK_BUFFER, data, w, h, d, bytes, &row, &image);
    if (!from || !w || !h || !d) return;
    if (t.f->depth()) return say("[pntgl] depths from memory are not there yet");
    if (t.f->block) return say("[pntgl] pictures are not compressed here"), c.fail(GL_INVALID_OPERATION);
    const Pixels as{t.f->format, t.f->type};
    const bool plain = format == as.format && (type == as.type || (type == GL_UNSIGNED_INT_8_8_8_8_REV && as.type == GL_UNSIGNED_BYTE)) && (t.f->base == as.format || t.f->base == GL_RGBA);
    if (plain) return write(dev, t, level, x, y, z, w, h, d, from, row, image);
    const size_t step = size_t(w) * pixel_bytes(as.format, as.type);
    std::vector<u_char> to(step * h * d);
    for (int k = 0; k < d; ++k)
        for (int j = 0; j < h; ++j) convert({format, type}, from + k * image + j * row, as, to.data() + (size_t(k) * h + j) * step, w, t.f->base);
    write(dev, t, level, x, y, z, w, h, d, to.data(), step, step * h);
}

// Room for a level of this size and format. False: there is none.
bool room(Context& c, Device& dev, Texture& t, int level, const TextureFormat* f, int w, int h, int d) {
    if (t.gpu && t.f == f && t.samples == 1) {
        if (t.width(level) == w && t.height(level) == h && t.depth(level) == d && level < t.all_levels() && level < 32) {
            if (level < t.levels || t.make(dev, f, t.w, t.h, t.d, t.all_levels())) return t.present |= 1u << level, true;
            return c.fail(GL_OUT_OF_MEMORY), false;
        }
    }
    const bool lines = t.target == GL_TEXTURE_1D_ARRAY;
    const int first_w = w << level, first_h = lines ? h : t.target == GL_TEXTURE_1D ? 1 : h << level, first_d = t.target == GL_TEXTURE_3D ? d << level : d;
    int n = 1;
    if (level) {
        Texture q;
        q.target = t.target, q.w = first_w, q.h = first_h, q.d = first_d;
        n = q.all_levels();
    }
    if (level >= n || !t.make(dev, f, first_w, first_h, first_d, n)) return c.fail(GL_OUT_OF_MEMORY), false;
    return t.present |= 1u << level, true;
}

void image(GLenum target, GLint level, GLint internal, int w, int h, int d, GLenum format, GLenum type, const void* data) {
    NEED(c);
    const TextureFormat* f = texture_format(GLenum(internal), type);
    if (!f) return say("[pntgl] texture format %04x is not known", internal), c->fail(GL_INVALID_ENUM);
    if (level < 0 || level > 14 || w < 0 || h < 0 || d < 0) return c->fail(GL_INVALID_VALUE);
    const GLenum real = proxy_of(target);
    if ((target == GL_TEXTURE_3D || real == GL_TEXTURE_3D) && (f->base == GL_DEPTH_COMPONENT || f->base == GL_DEPTH_STENCIL)) return c->fail(GL_INVALID_OPERATION);  // there are none
    const int most = target == GL_TEXTURE_3D || real == GL_TEXTURE_3D ? 2048 : 16384;
    const bool fits = w <= most && h <= most && d <= 2048;
    if (real) {
        c->proxy = {};
        if (fits) c->proxy.w = w, c->proxy.h = h, c->proxy.d = d, c->proxy.f = f;
        return;
    }
    if (!fits) return c->fail(GL_INVALID_VALUE);
    if (!pixel_bytes(format, type)) return c->fail(GL_INVALID_OPERATION);
    const auto t = bound(*c, target);
    if (!t) return;
    if (t->fixed) return c->fail(GL_INVALID_OPERATION);
    Device& dev = *Device::get();
    Lock l(dev);
    if (!w || !h || !d) return t->gpu.reset(), t->views.clear(), t->levels = 0, void(t->present = 0);
    if (f->block) f = texture_format(f->base);  // it may be kept without being compressed
    if (room(*c, dev, *t, level, f, w, h, d)) upload(*c, dev, *t, level, 0, 0, cube_face(target) ? int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0, w, h, d, format, type, data);
}
void APIENTRY TexImage3D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLsizei d, GLint, GLenum f, GLenum k, const void* p) { image(t, l, i, w, h, d, f, k, p); }
void APIENTRY TexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint, GLenum f, GLenum k, const void* p) { image(t, l, i, w, h, 1, f, k, p); }
void APIENTRY TexImage1D(GLenum t, GLint l, GLint i, GLsizei w, GLint, GLenum f, GLenum k, const void* p) { image(t, l, i, w, 1, 1, f, k, p); }

bool inside(const Texture& t, int level, int x, int y, int z, int w, int h, int d) {
    return t.gpu && level >= 0 && level < t.levels && x >= 0 && y >= 0 && z >= 0 && w >= 0 && h >= 0 && d >= 0 && x + w <= t.width(level) && y + h <= t.height(level) &&
           z + d <= (t.target == GL_TEXTURE_CUBE_MAP ? 6 : t.depth(level));
}
void part(GLenum target, GLint level, int x, int y, int z, int w, int h, int d, GLenum format, GLenum type, const void* data) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t) return;
    if (cube_face(target)) z = int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
    if (!inside(*t, level, x, y, z, w, h, d)) return c->fail(t->gpu ? GL_INVALID_VALUE : GL_INVALID_OPERATION);
    Device& dev = *Device::get();
    Lock l(dev);
    upload(*c, dev, *t, level, x, y, z, w, h, d, format, type, data);
}
void APIENTRY TexSubImage3D(GLenum t, GLint l, GLint x, GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum f, GLenum k, const void* p) { part(t, l, x, y, z, w, h, d, f, k, p); }
void APIENTRY TexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum k, const void* p) { part(t, l, x, y, 0, w, h, 1, f, k, p); }
void APIENTRY TexSubImage1D(GLenum t, GLint l, GLint x, GLsizei w, GLenum f, GLenum k, const void* p) { part(t, l, x, 0, 0, w, 1, 1, f, k, p); }

// Compressed bytes, as they are: rows of blocks without gaps.
void blocks(Context& c, Device& dev, Texture& t, int level, int x, int y, int z, int w, int h, int d, GLsizei size, const void* data) {
    const size_t row = size_t(w + 3) / 4 * t.f->block, image = row * ((h + 3) / 4);
    if (size_t(size) < image * d) return c.fail(GL_INVALID_VALUE);
    size_t a, b;
    const Context::Store plain{1};
    if (const u_char* from = c.pixels(plain, GL_PIXEL_UNPACK_BUFFER, data, size, 1, 1, 1, &a, &b)) write(dev, t, level, x, y, z, w, h, d, from, row, image);
}
void compressed(GLenum target, GLint level, GLenum internal, int w, int h, int d, GLsizei size, const void* data) {
    NEED(c);
    const TextureFormat* f = texture_format(internal);
    if (!f || !f->block) return c->fail(GL_INVALID_ENUM);
    if (level < 0 || level > 14 || w < 0 || h < 0 || d < 0 || w > 16384 || h > 16384 || d > 2048) return c->fail(GL_INVALID_VALUE);
    if (proxy_of(target)) return c->proxy.w = w, c->proxy.h = h, c->proxy.d = d, void(c->proxy.f = f);
    const auto t = bound(*c, target);
    if (!t) return;
    Device& dev = *Device::get();
    Lock l(dev);
    if (!w || !h || !d) return;
    if (room(*c, dev, *t, level, f, w, h, d)) blocks(*c, dev, *t, level, 0, 0, cube_face(target) ? int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0, w, h, d, size, data);
}
void compressed_part(GLenum target, GLint level, int x, int y, int z, int w, int h, int d, GLenum internal, GLsizei size, const void* data) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t) return;
    if (cube_face(target)) z = int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
    if (!inside(*t, level, x, y, z, w, h, d)) return c->fail(GL_INVALID_VALUE);
    if (!t->f->block || t->f != texture_format(internal) || x % 4 || y % 4) return c->fail(GL_INVALID_OPERATION);
    Device& dev = *Device::get();
    Lock l(dev);
    blocks(*c, dev, *t, level, x, y, z, w, h, d, size, data);
}
void APIENTRY CompressedTexImage3D(GLenum t, GLint l, GLenum i, GLsizei w, GLsizei h, GLsizei d, GLint, GLsizei n, const void* p) { compressed(t, l, i, w, h, d, n, p); }
void APIENTRY CompressedTexImage2D(GLenum t, GLint l, GLenum i, GLsizei w, GLsizei h, GLint, GLsizei n, const void* p) { compressed(t, l, i, w, h, 1, n, p); }
void APIENTRY CompressedTexSubImage3D(GLenum t, GLint l, GLint x, GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum f, GLsizei n, const void* p) { compressed_part(t, l, x, y, z, w, h, d, f, n, p); }
void APIENTRY CompressedTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLsizei n, const void* p) { compressed_part(t, l, x, y, 0, w, h, 1, f, n, p); }

void APIENTRY CompressedTexImage1D(GLenum, GLint, GLenum, GLsizei, GLint, GLsizei, const void*) { NEED(c); c->fail(GL_INVALID_ENUM); }  // no format has lines alone
void APIENTRY CompressedTexSubImage1D(GLenum, GLint, GLint, GLsizei, GLenum, GLsizei, const void*) { NEED(c); c->fail(GL_INVALID_ENUM); }

void storage(GLenum target, GLsizei levels, GLenum internal, int w, int h, int d, int samples = 1) {
    NEED(c);
    const TextureFormat* f = texture_format(internal);
    if (!f) return c->fail(GL_INVALID_ENUM);
    const auto t = bound(*c, target);
    if (!t) return;
    if (levels < 1 || w < 1 || h < 1 || d < 1) return c->fail(GL_INVALID_VALUE);
    if (t->fixed) return c->fail(GL_INVALID_OPERATION);
    Device& dev = *Device::get();
    Lock l(dev);
    if (!t->make(dev, f, w, h, d, levels, samples)) return c->fail(GL_OUT_OF_MEMORY);
    t->present = (1u << levels) - 1, t->fixed = target != GL_TEXTURE_2D_MULTISAMPLE && target != GL_TEXTURE_2D_MULTISAMPLE_ARRAY;
}
void APIENTRY TexStorage3D(GLenum t, GLsizei n, GLenum f, GLsizei w, GLsizei h, GLsizei d) { storage(t, n, f, w, h, d); }
void APIENTRY TexStorage2D(GLenum t, GLsizei n, GLenum f, GLsizei w, GLsizei h) { storage(t, n, f, w, h, 1); }
void APIENTRY TexStorage1D(GLenum t, GLsizei n, GLenum f, GLsizei w) { storage(t, n, f, w, 1, 1); }
void APIENTRY TexImage2DMultisample(GLenum t, GLsizei samples, GLenum f, GLsizei w, GLsizei h, GLboolean) { storage(t, 1, f, w, h, 1, samples > 1 ? 4 : 1); }
void APIENTRY TexImage3DMultisample(GLenum t, GLsizei, GLenum f, GLsizei w, GLsizei h, GLsizei d, GLboolean) { storage(t, 1, f, w, h, d, 4); }

void APIENTRY TexBuffer(GLenum target, GLenum internal, GLuint n) {
    NEED(c);
    const auto t = bound(*c, target);
    const TextureFormat* f = texture_format(internal);
    if (!t) return;
    if (target != GL_TEXTURE_BUFFER || !f) return c->fail(GL_INVALID_ENUM);
    Lock l(*Device::get());
    const auto b = c->share->buffers.find(n);
    t->f = f, t->buffer = b == c->share->buffers.end() ? nullptr : b->second, t->views.clear(), t->seen = nullptr, t->buffer_at = t->buffer_size = 0;
}

void APIENTRY GenerateMipmap(GLenum target) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t) return;
    if (!t->gpu) return c->fail(GL_INVALID_OPERATION);
    if (t->f->block || t->f->whole() || t->f->target == DXGI_FORMAT_UNKNOWN || t->f->depth() || t->samples > 1) return;
    Device& dev = *Device::get();
    Lock l(dev);
    if (t->levels < t->all_levels() && !t->fixed && !t->make(dev, t->f, t->w, t->h, t->d, t->all_levels())) return c->fail(GL_OUT_OF_MEMORY);
    const int last = std::min(t->levels - 1, t->max);
    for (int i = t->base; i <= last; ++i) t->present |= 1u << i;
    ID3D11RenderTargetView* none = nullptr;
    dev.context->OMSetRenderTargets(1, &none, nullptr);
    forget(dev);
    if (ID3D11ShaderResourceView* v = t->view(dev)) dev.context->GenerateMips(v);
}

// A texture's own way to be looked at, or a sampler object's.
template <typename T>
bool set_sampling(Context& c, Sampling& s, GLenum what, const T* v) {
    const GLenum e = GLenum(v[0]);
    const float x = float(v[0]);
    switch (what) {
    case GL_TEXTURE_MIN_FILTER:
        if (e != GL_NEAREST && e != GL_LINEAR && (e < GL_NEAREST_MIPMAP_NEAREST || e > GL_LINEAR_MIPMAP_LINEAR)) return c.fail(GL_INVALID_ENUM), true;
        return s.min = e, true;
    case GL_TEXTURE_MAG_FILTER: return e == GL_NEAREST || e == GL_LINEAR ? void(s.mag = e) : c.fail(GL_INVALID_ENUM), true;
    case GL_TEXTURE_WRAP_S: return s.wrap[0] = e, true;
    case GL_TEXTURE_WRAP_T: return s.wrap[1] = e, true;
    case GL_TEXTURE_WRAP_R: return s.wrap[2] = e, true;
    case GL_TEXTURE_MIN_LOD: return s.min_lod = x, true;
    case GL_TEXTURE_MAX_LOD: return s.max_lod = x, true;
    case GL_TEXTURE_LOD_BIAS: return s.bias = x, true;
    case GL_TEXTURE_MAX_ANISOTROPY_EXT: return x < 1 ? c.fail(GL_INVALID_VALUE) : void(s.anisotropy = x), true;
    case GL_TEXTURE_COMPARE_MODE: return s.compare_mode = e, true;
    case GL_TEXTURE_COMPARE_FUNC: return s.compare = e, true;
    }
    return false;
}
template <typename T>
int get_sampling(const Sampling& s, GLenum what, T* to) {
    switch (what) {
    case GL_TEXTURE_MIN_FILTER: return *to = T(s.min), 1;
    case GL_TEXTURE_MAG_FILTER: return *to = T(s.mag), 1;
    case GL_TEXTURE_WRAP_S: return *to = T(s.wrap[0]), 1;
    case GL_TEXTURE_WRAP_T: return *to = T(s.wrap[1]), 1;
    case GL_TEXTURE_WRAP_R: return *to = T(s.wrap[2]), 1;
    case GL_TEXTURE_MIN_LOD: return *to = T(s.min_lod), 1;
    case GL_TEXTURE_MAX_LOD: return *to = T(s.max_lod), 1;
    case GL_TEXTURE_LOD_BIAS: return *to = T(s.bias), 1;
    case GL_TEXTURE_MAX_ANISOTROPY_EXT: return *to = T(s.anisotropy), 1;
    case GL_TEXTURE_COMPARE_MODE: return *to = T(s.compare_mode), 1;
    case GL_TEXTURE_COMPARE_FUNC: return *to = T(s.compare), 1;
    case GL_TEXTURE_BORDER_COLOR: return std::copy(s.border, s.border + 4, to), 4;
    }
    return 0;
}
template <typename T>
void parameter(GLenum target, GLenum what, const T* v, bool many) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t || set_sampling(*c, t->s, what, v)) return;
    switch (what) {
    case GL_TEXTURE_BORDER_COLOR:
        if (!many) return c->fail(GL_INVALID_ENUM);
        for (int i = 0; i < 4; ++i) t->s.border[i] = std::is_same_v<T, GLint> ? float((2. * v[i] + 1) / 4294967295.) : float(v[i]);
        return;
    case GL_TEXTURE_BASE_LEVEL: return int(v[0]) < 0 ? c->fail(GL_INVALID_VALUE) : void(t->base = int(v[0]));
    case GL_TEXTURE_MAX_LEVEL: return int(v[0]) < 0 ? c->fail(GL_INVALID_VALUE) : void(t->max = int(v[0]));
    case GL_TEXTURE_SWIZZLE_R: case GL_TEXTURE_SWIZZLE_G: case GL_TEXTURE_SWIZZLE_B: case GL_TEXTURE_SWIZZLE_A: case GL_TEXTURE_SWIZZLE_RGBA: {
        const bool all = what == GL_TEXTURE_SWIZZLE_RGBA;
        if (all && !many) return c->fail(GL_INVALID_ENUM);
        for (int i = 0; i < (all ? 4 : 1); ++i) {
            const GLenum e = GLenum(int(v[i]));
            if (e != GL_ZERO && e != GL_ONE && (e < GL_RED || e > GL_ALPHA)) return c->fail(GL_INVALID_ENUM);
            t->swizzle[all ? i : int(what - GL_TEXTURE_SWIZZLE_R)] = e;
        }
        return;
    }
    case GL_DEPTH_STENCIL_TEXTURE_MODE: return void(t->stencil = GLenum(v[0]) == GL_STENCIL_INDEX);
    case GL_TEXTURE_PRIORITY: case GL_DEPTH_TEXTURE_MODE: case GL_GENERATE_MIPMAP: return;
    }
    say("[pntgl] glTexParameter: %04x is not there yet", what);
    c->fail(GL_INVALID_ENUM);
}
void APIENTRY TexParameteri(GLenum t, GLenum w, GLint v) { parameter(t, w, &v, false); }
void APIENTRY TexParameterf(GLenum t, GLenum w, GLfloat v) { parameter(t, w, &v, false); }
void APIENTRY TexParameteriv(GLenum t, GLenum w, const GLint* v) { parameter(t, w, v, true); }
void APIENTRY TexParameterfv(GLenum t, GLenum w, const GLfloat* v) { parameter(t, w, v, true); }
template <typename T>
void get_parameter(GLenum target, GLenum what, T* to) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t || get_sampling(t->s, what, to)) return;
    switch (what) {
    case GL_TEXTURE_BASE_LEVEL: return void(*to = T(t->base));
    case GL_TEXTURE_MAX_LEVEL: return void(*to = T(t->max));
    case GL_TEXTURE_IMMUTABLE_FORMAT: return void(*to = T(t->fixed));
    case GL_TEXTURE_IMMUTABLE_LEVELS: case GL_TEXTURE_VIEW_NUM_LEVELS: return void(*to = T(t->fixed ? t->levels : 0));
    case GL_TEXTURE_VIEW_NUM_LAYERS: return void(*to = T(t->fixed ? t->layers() : 0));
    case GL_TEXTURE_VIEW_MIN_LEVEL: return void(*to = T(t->from_level));
    case GL_TEXTURE_VIEW_MIN_LAYER: return void(*to = T(t->from_layer));
    case GL_DEPTH_STENCIL_TEXTURE_MODE: return void(*to = T(t->stencil ? GL_STENCIL_INDEX : GL_DEPTH_COMPONENT));
    case GL_IMAGE_FORMAT_COMPATIBILITY_TYPE: return void(*to = T(GL_IMAGE_FORMAT_COMPATIBILITY_BY_SIZE));
    case GL_TEXTURE_SWIZZLE_R: case GL_TEXTURE_SWIZZLE_G: case GL_TEXTURE_SWIZZLE_B: case GL_TEXTURE_SWIZZLE_A: return void(*to = T(t->swizzle[what - GL_TEXTURE_SWIZZLE_R]));
    case GL_TEXTURE_SWIZZLE_RGBA: return void(std::copy(t->swizzle, t->swizzle + 4, to));
    }
    c->fail(GL_INVALID_ENUM);
}
// Borders of whole numbers are kept as real ones: textures of whole numbers have no other use for them here.
void APIENTRY TexParameterIuiv(GLenum t, GLenum w, const GLuint* v) {
    if (w != GL_TEXTURE_BORDER_COLOR) return parameter(t, w, v, true);
    const GLfloat f[] = {GLfloat(v[0]), GLfloat(v[1]), GLfloat(v[2]), GLfloat(v[3])};
    parameter(t, w, f, true);
}
void APIENTRY TexParameterIiv(GLenum t, GLenum w, const GLint* v) {
    if (w != GL_TEXTURE_BORDER_COLOR) return parameter(t, w, v, true);
    const GLfloat f[] = {GLfloat(v[0]), GLfloat(v[1]), GLfloat(v[2]), GLfloat(v[3])};
    parameter(t, w, f, true);
}
void APIENTRY GetTexParameterIiv(GLenum t, GLenum w, GLint* to) { get_parameter(t, w, to); }
void APIENTRY GetTexParameterIuiv(GLenum t, GLenum w, GLuint* to) { get_parameter(t, w, to); }
void APIENTRY GetTexParameteriv(GLenum t, GLenum w, GLint* to) { get_parameter(t, w, to); }
void APIENTRY GetTexParameterfv(GLenum t, GLenum w, GLfloat* to) { get_parameter(t, w, to); }

int bits_of(DXGI_FORMAT f) {  // of the first part
    switch (f) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: case DXGI_FORMAT_R32G32_FLOAT: case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT: case DXGI_FORMAT_R32_UINT:
    case DXGI_FORMAT_R32_SINT: case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT: return 32;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16_FLOAT: case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16_UNORM: return 16;
    case DXGI_FORMAT_R11G11B10_FLOAT: return 11;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return 10;
    default: return 8;
    }
}
template <typename T>
void level_parameter(GLenum target, GLint level, GLenum what, T* to) {
    NEED(c);
    int w = 0, h = 0, d = 0;
    const TextureFormat* f = nullptr;
    if (proxy_of(target)) w = c->proxy.w, h = c->proxy.h, d = c->proxy.d, f = c->proxy.f;
    else {
        const auto t = bound(*c, target);
        if (!t) return;
        if (t->gpu && level >= 0 && level < t->levels && t->present >> level & 1) w = t->width(level), h = t->height(level), d = t->depth(level);
        f = t->f;
    }
    const GLenum b = f ? f->base : 0;
    const bool light = b == GL_LUMINANCE || b == GL_LUMINANCE_ALPHA, red = f && !f->depth() && !light && b != GL_ALPHA && b != GL_INTENSITY;
    const int bits = f && !f->depth() ? bits_of(f->view) : 0;
    const bool green = red && b != GL_RED && b != GL_RED_INTEGER, blue = green && b != GL_RG && b != GL_RG_INTEGER, alpha = b == GL_RGBA || b == GL_RGBA_INTEGER || b == GL_ALPHA || b == GL_LUMINANCE_ALPHA;
    switch (what) {
    case GL_TEXTURE_WIDTH: return void(*to = T(w));
    case GL_TEXTURE_HEIGHT: return void(*to = T(h));
    case GL_TEXTURE_DEPTH: return void(*to = T(d));
    case GL_TEXTURE_INTERNAL_FORMAT: return void(*to = T(f ? f->internal : GL_RGBA));
    case GL_TEXTURE_BORDER: return void(*to = 0);
    case GL_TEXTURE_RED_SIZE: return void(*to = T(red ? bits : 0));
    case GL_TEXTURE_GREEN_SIZE: return void(*to = T(green ? bits : 0));
    case GL_TEXTURE_BLUE_SIZE: return void(*to = T(blue ? bits : 0));
    case GL_TEXTURE_ALPHA_SIZE: return void(*to = T(alpha ? bits == 10 ? 2 : bits : 0));
    case GL_TEXTURE_LUMINANCE_SIZE: return void(*to = T(light ? 8 : 0));
    case GL_TEXTURE_INTENSITY_SIZE: return void(*to = T(b == GL_INTENSITY ? 8 : 0));
    case GL_TEXTURE_DEPTH_SIZE: return void(*to = T(!f || !f->depth() ? 0 : f->type == GL_UNSIGNED_SHORT ? 16 : f->type == DEPTH_LOW ? 24 : 32));
    case GL_TEXTURE_STENCIL_SIZE: return void(*to = T(b == GL_DEPTH_STENCIL ? 8 : 0));
    case GL_TEXTURE_COMPRESSED: return void(*to = T(f && f->block));
    case GL_TEXTURE_COMPRESSED_IMAGE_SIZE: return void(*to = T(f && f->block ? (w + 3) / 4 * ((h + 3) / 4) * d * f->block : 0));
    }
    c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetTexLevelParameteriv(GLenum t, GLint l, GLenum w, GLint* to) { level_parameter(t, l, w, to); }
void APIENTRY GetTexLevelParameterfv(GLenum t, GLint l, GLenum w, GLfloat* to) { level_parameter(t, l, w, to); }

void APIENTRY GetTexImage(GLenum target, GLint level, GLenum format, GLenum type, GLvoid* to) {
    NEED(c);
    const auto t = bound(*c, target);
    const int bytes = pixel_bytes(format, type);
    if (!t) return;
    if (!bytes) return c->fail(GL_INVALID_ENUM);
    if (!t->gpu || level < 0 || level >= t->levels) return c->fail(GL_INVALID_VALUE);
    if (t->f->block) return say("[pntgl] glGetTexImage of a compressed texture is not there yet"), c->fail(GL_INVALID_OPERATION);
    const bool lines = t->target == GL_TEXTURE_1D_ARRAY;
    const int w = t->width(level), h = t->height(level), d = cube_face(target) ? 1 : t->depth(level), first = cube_face(target) ? int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0;
    size_t row, image;
    u_char* p = c->pixels(c->pack, GL_PIXEL_PACK_BUFFER, to, w, h, d, bytes, &row, &image);
    if (!p) return;
    Device& dev = *Device::get();
    Lock l(dev);
    bool good = true;
    if (lines) for (int k = 0; k < h; ++k) good &= read_back(dev, t->gpu.get(), t->sub(level, k), 0, t->f, 0, 0, w, 1, w, 1, {format, type}, p + k * row, row);
    else for (int k = 0; k < d; ++k)
        good &= read_back(dev, t->gpu.get(), t->sub(level, first + k), t->target == GL_TEXTURE_3D ? k : 0, t->f, 0, 0, w, h, w, h, {format, type}, p + k * image, row);
    if (!good) c->fail(GL_OUT_OF_MEMORY);
}

void copy_part(GLenum target, GLint level, int x, int y, int z, int from_x, int from_y, int w, int h) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t) return;
    if (cube_face(target)) z = int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X);
    if (!inside(*t, level, x, y, z, w, h, 1)) return c->fail(t->gpu ? GL_INVALID_VALUE : GL_INVALID_OPERATION);
    Device& dev = *Device::get();
    Lock l(dev);
    if (w && h && !copy_to_texture(*c, dev, *t, level, z, x, y, from_x, from_y, w, h)) c->fail(GL_INVALID_OPERATION);
}
void APIENTRY CopyTexSubImage3D(GLenum t, GLint l, GLint x, GLint y, GLint z, GLint a, GLint b, GLsizei w, GLsizei h) { copy_part(t, l, x, y, z, a, b, w, h); }
void APIENTRY CopyTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLint a, GLint b, GLsizei w, GLsizei h) { copy_part(t, l, x, y, 0, a, b, w, h); }
void APIENTRY CopyTexSubImage1D(GLenum t, GLint l, GLint x, GLint a, GLint b, GLsizei w) { copy_part(t, l, x, 0, 0, a, b, w, 1); }
void APIENTRY CopyTexImage2D(GLenum t, GLint l, GLenum internal, GLint x, GLint y, GLsizei w, GLsizei h, GLint) {
    const TextureFormat* f = texture_format(internal);
    image(t, l, GLint(internal), w, h, 1, f && f->depth() ? f->base : f && f->whole() ? GL_RGBA_INTEGER : GL_RGBA, f && f->base == GL_DEPTH_STENCIL ? GL_UNSIGNED_INT_24_8 : GL_UNSIGNED_BYTE, nullptr);
    if (w && h) copy_part(t, l, 0, 0, 0, x, y, w, h);
}
void APIENTRY CopyTexImage1D(GLenum t, GLint l, GLenum internal, GLint x, GLint y, GLsizei w, GLint) { image(t, l, GLint(internal), w, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr), copy_part(t, l, 0, 0, 0, x, y, w, 1); }

void APIENTRY GenSamplers(GLsizei n, GLuint* to) { NEED(c); for (GLsizei i = 0; i < n; ++i) c->share->samplers[to[i] = c->share->next++] = std::make_shared<Sampling>(); }
void APIENTRY DeleteSamplers(GLsizei n, const GLuint* names) {
    NEED(c);
    for (GLsizei i = 0; i < n; ++i) {
        const auto s = c->share->samplers.find(names[i]);
        if (s == c->share->samplers.end()) continue;
        for (auto& u : c->units) if (u.sampler == s->second) u.sampler.reset(), u.sampler_name = 0;
        c->share->samplers.erase(s);
    }
}
GLboolean APIENTRY IsSampler(GLuint n) { NEED(c) 0; return c->share->samplers.count(n) != 0; }
std::shared_ptr<Sampling> named_sampler(Context& c, GLuint n) { const auto s = c.share->samplers.find(n); return s == c.share->samplers.end() ? nullptr : s->second; }
void APIENTRY BindSampler(GLuint unit, GLuint n) {
    NEED(c);
    if (unit >= 32) return c->fail(GL_INVALID_VALUE);
    const auto s = named_sampler(*c, n);
    if (n && !s) return c->fail(GL_INVALID_OPERATION);
    c->units[unit].sampler = s, c->units[unit].sampler_name = n;
}
template <typename T>
void sampler_parameter(GLuint n, GLenum what, const T* v) {
    NEED(c);
    const auto s = named_sampler(*c, n);
    if (!s) return c->fail(GL_INVALID_OPERATION);
    if (set_sampling(*c, *s, what, v)) return;
    if (what == GL_TEXTURE_BORDER_COLOR) for (int i = 0; i < 4; ++i) s->border[i] = float(v[i]);
    else c->fail(GL_INVALID_ENUM);
}
void APIENTRY SamplerParameteri(GLuint n, GLenum w, GLint v) { sampler_parameter(n, w, &v); }
void APIENTRY SamplerParameterf(GLuint n, GLenum w, GLfloat v) { sampler_parameter(n, w, &v); }
void APIENTRY SamplerParameteriv(GLuint n, GLenum w, const GLint* v) { sampler_parameter(n, w, v); }
void APIENTRY SamplerParameterfv(GLuint n, GLenum w, const GLfloat* v) { sampler_parameter(n, w, v); }
void APIENTRY SamplerParameterIiv(GLuint n, GLenum w, const GLint* v) { sampler_parameter(n, w, v); }
void APIENTRY SamplerParameterIuiv(GLuint n, GLenum w, const GLuint* v) { sampler_parameter(n, w, v); }
template <typename T>
void get_sampler(GLuint n, GLenum what, T* to) {
    NEED(c);
    const auto s = named_sampler(*c, n);
    if (!s) return c->fail(GL_INVALID_OPERATION);
    if (!get_sampling(*s, what, to)) c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetSamplerParameteriv(GLuint n, GLenum w, GLint* to) { get_sampler(n, w, to); }
void APIENTRY GetSamplerParameterfv(GLuint n, GLenum w, GLfloat* to) { get_sampler(n, w, to); }
void APIENTRY GetSamplerParameterIiv(GLuint n, GLenum w, GLint* to) { get_sampler(n, w, to); }
void APIENTRY GetSamplerParameterIuiv(GLuint n, GLenum w, GLuint* to) { get_sampler(n, w, to); }

void APIENTRY GetCompressedTexImage(GLenum target, GLint level, void* to) {
    NEED(c);
    const auto t = bound(*c, target);
    if (!t) return;
    if (!t->gpu || !t->f->block) return c->fail(GL_INVALID_OPERATION);
    if (level < 0 || level >= t->levels) return c->fail(GL_INVALID_VALUE);
    const int w = t->width(level), h = t->height(level), d = cube_face(target) ? 1 : t->depth(level), first = cube_face(target) ? int(target - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0;
    const size_t row = size_t(w + 3) / 4 * t->f->block, rows = size_t(h + 3) / 4;
    size_t a, b;
    const Context::Store plain{1};
    u_char* p = c->pixels(plain, GL_PIXEL_PACK_BUFFER, to, int(row * rows * d), 1, 1, 1, &a, &b);
    if (!p) return;
    Device& dev = *Device::get();
    Lock l(dev);
    const D3D11_TEXTURE2D_DESC desc{UINT(w + 3) & ~3u, UINT(h + 3) & ~3u, 1, 1, t->f->resource, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
    Com<ID3D11Texture2D> here;
    if (t->target == GL_TEXTURE_3D || FAILED(dev.device->CreateTexture2D(&desc, nullptr, here.put()))) return c->fail(GL_OUT_OF_MEMORY);
    for (int k = 0; k < d; ++k) {
        dev.context->CopySubresourceRegion(here.get(), 0, 0, 0, 0, t->gpu.get(), t->sub(level, first + k), nullptr);
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(dev.context->Map(here.get(), 0, D3D11_MAP_READ, 0, &m))) return c->fail(GL_OUT_OF_MEMORY);
        for (size_t y = 0; y < rows; ++y) memcpy(p + (size_t(k) * rows + y) * row, static_cast<u_char*>(m.pData) + y * m.RowPitch, row);
        dev.context->Unmap(here.get(), 0);
    }
}

}  // namespace

const Entry texture_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
#define L(name) {"gl" #name, reinterpret_cast<PROC>(Listed<name>::f)}
    F(GenTextures), L(BindTexture), F(DeleteTextures), F(IsTexture), L(ActiveTexture), F(TexImage1D), F(TexImage2D), F(TexImage3D), F(TexSubImage1D), F(TexSubImage2D), F(TexSubImage3D),
    F(CompressedTexImage2D), F(CompressedTexImage3D), F(CompressedTexSubImage2D), F(CompressedTexSubImage3D), F(TexStorage1D), F(TexStorage2D), F(TexStorage3D), F(TexImage2DMultisample),
    F(TexBuffer), F(GenerateMipmap), L(TexParameteri), L(TexParameterf), F(TexParameteriv), F(TexParameterfv), F(GetTexParameteriv), F(GetTexParameterfv), F(GetTexLevelParameteriv),
    F(GetTexLevelParameterfv), F(GetTexImage), L(CopyTexImage1D), L(CopyTexImage2D), L(CopyTexSubImage1D), L(CopyTexSubImage2D), L(CopyTexSubImage3D), F(GenSamplers), F(DeleteSamplers), F(IsSampler),
    F(BindSampler), F(SamplerParameteri), F(SamplerParameterf), F(SamplerParameteriv), F(SamplerParameterfv), F(SamplerParameterIiv), F(SamplerParameterIuiv), F(GetSamplerParameteriv), F(GetSamplerParameterfv), F(GetSamplerParameterIiv), F(GetSamplerParameterIuiv),
    F(TexParameterIiv), F(TexParameterIuiv), F(GetTexParameterIiv), F(GetTexParameterIuiv), F(CompressedTexImage1D), F(CompressedTexSubImage1D), F(GetCompressedTexImage), F(TexImage3DMultisample),
#undef L
#undef F
    {}};

}  // namespace gl
