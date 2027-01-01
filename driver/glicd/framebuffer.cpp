// What is drawn on and read from: the window or a framebuffer object; clearing, copying, reading back.
#include "gl.hpp"

#include <math.h>
#include <string.h>

#include <algorithm>

namespace gl {

namespace {

const TextureFormat& window_color() { static const TextureFormat& f = *texture_format(GL_RGBA8); return f; }
const TextureFormat& window_depth() { static const TextureFormat& f = *texture_format(GL_DEPTH24_STENCIL8); return f; }

Attachment* at(Framebuffer& f, GLenum what) {
    if (what >= GL_COLOR_ATTACHMENT0 && what < GL_COLOR_ATTACHMENT0 + 8) return &f.color[what - GL_COLOR_ATTACHMENT0];
    return what == GL_DEPTH_ATTACHMENT || what == GL_DEPTH_STENCIL_ATTACHMENT ? &f.depth : what == GL_STENCIL_ATTACHMENT ? &f.stencil : nullptr;
}

// One picture that is read from.
struct Source {
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView* view = nullptr;  // null: it cannot be looked at from a shader
    Texture* t = nullptr;
    const TextureFormat* f = nullptr;
    int level = 0, layer = 0, w = 0, h = 0, samples = 1;
    UINT sub() const { return t ? t->sub(level, layer) : 0; }
    int depth_at() const { return t && t->target == GL_TEXTURE_3D ? layer : 0; }
};
Source of(Device& d, const Attachment& a) {
    Source s;
    if (a.t) a.t->sync();
    if (!a.t || !a.t->gpu || a.level >= a.t->levels) return s;
    s.t = a.t.get(), s.f = a.t->f, s.resource = a.t->gpu.get(), s.level = a.level, s.layer = std::max(a.layer, 0);
    s.w = a.t->width(a.level), s.h = a.t->target == GL_TEXTURE_1D_ARRAY ? 1 : a.t->height(a.level), s.samples = a.t->samples;
    s.view = a.t->view(d, s.level, s.layer);
    return s;
}
Source read_color(Context& c, Device& d) {
    if (c.read_from) {
        const Attachment* a = c.read_from->read == GL_NONE ? nullptr : at(*c.read_from, c.read_from->read);
        return a ? of(d, *a) : Source();
    }
    Source s;
    s.resource = c.surface->color.get(), s.view = c.surface->view.get(), s.f = &window_color(), s.w = c.surface->width, s.h = c.surface->height;
    return s;
}
Source read_depth(Context& c, Device& d) {
    if (c.read_from) return of(d, c.read_from->depth.t ? c.read_from->depth : c.read_from->stencil);
    Source s;
    if (c.surface->depth) s.resource = c.surface->depth.get(), s.view = c.surface->depth_seen.get(), s.f = &window_depth(), s.w = c.surface->width, s.h = c.surface->height;
    return s;
}

// The same with one sample for each pixel, as something new.
Com<ID3D11Texture2D> resolved(Device& d, Source& s, Com<ID3D11ShaderResourceView>& view) {
    Com<ID3D11Texture2D> one;
    if (s.f->depth()) return say("[pntgl] depths with several samples cannot be read yet"), one;
    const D3D11_TEXTURE2D_DESC t{UINT(s.w), UINT(s.h), 1, 1, s.f->target, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    if (FAILED(d.device->CreateTexture2D(&t, nullptr, one.put()))) return one;
    d.context->ResolveSubresource(one.get(), 0, s.resource, s.sub(), s.f->target);
    d.device->CreateShaderResourceView(one.get(), nullptr, view.put());
    s.resource = one.get(), s.view = view.get(), s.t = nullptr, s.samples = 1;
    return one;
}

// A rectangle of `from` on a rectangle of what can be drawn on, both with corners in any order.
void stretch(Device& d, const Source& from, ID3D11RenderTargetView* to, ID3D11DepthStencilView* depth, const int a[4], const int b[4], const D3D11_RECT* cut, bool linear) {
    // Never freed: when a process ends, it is too late for Direct3D.
    static auto& place = *new Com<ID3D11Buffer>;
    static auto& plain = *new Com<ID3D11RasterizerState>;
    static auto& always = *new Com<ID3D11DepthStencilState>;
    static auto& of = *new Com<ID3D11Device>;
    if (of.get() != d.device.get()) {
        of = d.device;
        const D3D11_BUFFER_DESC p{16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        d.device->CreateBuffer(&p, nullptr, place.put());
        D3D11_RASTERIZER_DESC r{};
        r.FillMode = D3D11_FILL_SOLID, r.CullMode = D3D11_CULL_NONE, r.ScissorEnable = TRUE;
        d.device->CreateRasterizerState(&r, plain.put());
        D3D11_DEPTH_STENCIL_DESC z{};
        z.DepthEnable = TRUE, z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, z.DepthFunc = D3D11_COMPARISON_ALWAYS;
        d.device->CreateDepthStencilState(&z, always.put());
    }
    const float sx = float(a[2] - a[0]) / float(b[2] - b[0]), sy = float(a[3] - a[1]) / float(b[3] - b[1]);
    const float numbers[] = {sx, sy, float(a[0]) - float(b[0]) * sx, float(a[1]) - float(b[1]) * sy};
    ID3D11DeviceContext& x = *d.context.get();
    x.UpdateSubresource(place.get(), 0, nullptr, numbers, 0, 0);
    x.OMSetRenderTargets(to ? 1 : 0, to ? &to : nullptr, depth);
    x.OMSetBlendState(nullptr, nullptr, ~0u);
    x.OMSetDepthStencilState(depth ? always.get() : nullptr, 0);
    x.RSSetState(plain.get());
    const D3D11_RECT box{std::max(0, std::min(b[0], b[2])), std::max(0, std::min(b[1], b[3])), std::max({0, b[0], b[2]}), std::max({0, b[1], b[3]})};
    // The triangle covers all that a texture can have.
    const D3D11_VIEWPORT port{0, 0, 16384, 16384, 0, 1};
    x.RSSetViewports(1, &port);
    D3D11_RECT r = box;
    if (cut) r = {std::max(r.left, cut->left), std::max(r.top, cut->top), std::min(r.right, cut->right), std::min(r.bottom, cut->bottom)};
    if (r.left >= r.right || r.top >= r.bottom) return;
    x.RSSetScissorRects(1, &r);
    x.IASetInputLayout(nullptr);
    x.IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x.VSSetShader(d.over_all.get(), nullptr, 0);
    x.GSSetShader(nullptr, nullptr, 0);
    x.PSSetShader(!depth ? d.part.get() : from.samples > 1 ? d.part_of_many.get() : d.part_of_depth.get(), nullptr, 0);
    ID3D11Buffer* k = place.get();
    ID3D11ShaderResourceView *v = from.view, *none = nullptr;
    Sampling how;
    how.min = how.mag = linear ? GL_LINEAR : GL_NEAREST, how.wrap[0] = how.wrap[1] = GL_CLAMP_TO_EDGE;
    ID3D11SamplerState* s = sampler(d, how, false, false);
    x.PSSetConstantBuffers(0, 1, &k), x.PSSetShaderResources(0, 1, &v), x.PSSetSamplers(0, 1, &s);
    x.Draw(3, 0);
    x.PSSetShaderResources(0, 1, &none);
    forget(d);
}

struct Goal { ID3D11Resource* resource; UINT sub; int w, h, depth_at; const TextureFormat* f; int samples; ID3D11RenderTargetView* target; ID3D11DepthStencilView* depth; };

// Copies, or draws where the sizes or formats differ.
bool blit(Device& d, Source from, const Goal& to, const int a[4], const int b[4], const D3D11_RECT* cut, bool linear) {
    if (!from.resource || !to.resource) return true;  // nothing there: nothing is done
    Com<ID3D11Texture2D> one;
    Com<ID3D11ShaderResourceView> view;
    if (from.samples > 1 && to.samples == 1 && from.f->depth()) {  // the first sample's
        if (from.t) from.view = from.t->view(d);
        if (!from.view || !to.depth) return say("[pntgl] such a copy of depths is not there yet"), false;
        return stretch(d, from, nullptr, to.depth, a, b, cut, false), true;
    }
    if (from.samples > 1 && to.samples == 1) {
        one = resolved(d, from, view);
        if (!one) return false;
    }
    const bool same_size = a[2] - a[0] == b[2] - b[0] && a[3] - a[1] == b[3] - b[1] && a[2] > a[0] && a[3] > a[1];
    const bool inside = a[0] >= 0 && a[1] >= 0 && a[2] <= from.w && a[3] <= from.h && b[0] >= 0 && b[1] >= 0 && b[2] <= to.w && b[3] <= to.h;
    const bool uncut = !cut || (cut->left <= b[0] && cut->top <= b[1] && cut->right >= b[2] && cut->bottom >= b[3]);
    const bool whole = !a[0] && !a[1] && !b[0] && !b[1] && a[2] == from.w && a[3] == from.h && b[2] == to.w && b[3] == to.h;
    const bool kept = from.f->resource == to.f->resource && (from.f->base == to.f->base || to.f->base == GL_RGBA) && from.samples == to.samples;
    if (kept && same_size && inside && uncut && (whole || (!from.f->depth() && from.samples == 1)) && !(from.resource == to.resource && from.sub() == to.sub)) {
        ID3D11RenderTargetView* none = nullptr;
        d.context->OMSetRenderTargets(1, &none, nullptr);
        forget(d);
        const D3D11_BOX part{UINT(a[0]), UINT(a[1]), UINT(from.depth_at()), UINT(a[2]), UINT(a[3]), UINT(from.depth_at()) + 1};
        d.context->CopySubresourceRegion(to.resource, to.sub, UINT(b[0]), UINT(b[1]), UINT(to.depth_at), from.resource, from.sub(), whole && !from.depth_at() ? nullptr : &part);
        return true;
    }
    if (from.f->whole() || to.f->whole()) return say("[pntgl] whole numbers can only be copied as they are"), false;
    if (from.resource == to.resource || !from.view) {  // by way of another one
        if (from.f->depth()) return say("[pntgl] such a copy of depths is not there yet"), false;
        const D3D11_TEXTURE2D_DESC t{UINT(from.w), UINT(from.h), 1, 1, from.f->target, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        if (FAILED(d.device->CreateTexture2D(&t, nullptr, one.put()))) return false;
        const D3D11_BOX part{0, 0, UINT(from.depth_at()), UINT(from.w), UINT(from.h), UINT(from.depth_at()) + 1};
        d.context->CopySubresourceRegion(one.get(), 0, 0, 0, 0, from.resource, from.sub(), &part);
        if (FAILED(d.device->CreateShaderResourceView(one.get(), nullptr, view.put()))) return false;
        from.view = view.get();
    }
    if (!to.target && !to.depth) return false;
    stretch(d, from, to.target, to.depth, a, b, cut, linear);
    return true;
}

Goal goal(Device& d, Texture& t, int level, int layer, bool srgb = false) {
    t.sync();
    return {t.gpu.get(), t.sub(level, layer), t.width(level), t.target == GL_TEXTURE_1D_ARRAY ? 1 : t.height(level), t.target == GL_TEXTURE_3D ? layer : 0, t.f,
            t.samples, t.draw_on(d, level, layer, srgb), t.depth_of(d, level, layer)};
}

}  // namespace

Targets drawn_on(Context& c, Device& d) {
    Targets t;
    if (!c.draw_to) {
        t.color[0] = c.window_draw == GL_NONE ? nullptr : c.surface->target.get(), t.count = 1, t.depth = c.surface->depth_view.get(), t.w = c.surface->width, t.h = c.surface->height;
        return t;
    }
    Framebuffer& f = *c.draw_to;
    t.w = f.w ? f.w : 16384, t.h = f.h ? f.h : 16384;
    auto size = [&](const Attachment& a) { t.w = std::min(t.w, a.t->width(a.level)), t.h = std::min(t.h, a.t->target == GL_TEXTURE_1D_ARRAY ? 1 : a.t->height(a.level)); };
    for (int i = 0; i < 8; ++i) {
        const Attachment* a = f.draw[i] == GL_NONE ? nullptr : at(f, f.draw[i]);
        if (!a || !a->t) continue;
        if (ID3D11RenderTargetView* v = a->t->draw_on(d, a->level, a->layer, c.enabled(GL_FRAMEBUFFER_SRGB))) t.color[i] = v, t.count = UINT(i) + 1, size(*a);
    }
    const Attachment& z = f.depth.t ? f.depth : f.stencil;
    if (z.t && (t.depth = z.t->depth_of(d, z.level, z.layer))) size(z);
    return t;
}

bool copy_to_texture(Context& c, Device& d, Texture& t, int level, int layer, int x, int y, int from_x, int from_y, int w, int h) {
    const Source s = t.f->depth() ? read_depth(c, d) : read_color(c, d);
    if (!s.resource) return false;
    if (t.target == GL_TEXTURE_1D_ARRAY) layer = y, y = 0;
    // Only what there is to read.
    const int left = std::max(0, -from_x), low = std::max(0, -from_y), right = std::min(w, s.w - from_x), high = std::min(h, s.h - from_y);
    if (left >= right || low >= high) return true;
    const int a[4] = {from_x + left, from_y + low, from_x + right, from_y + high}, b[4] = {x + left, y + low, x + right, y + high};
    return blit(d, s, goal(d, t, level, layer), a, b, nullptr, false);
}

bool read_back(Device& d, ID3D11Resource* from, UINT sub, int depth_at, const TextureFormat* f, int x, int y, int w, int h, int size_x, int size_y, Pixels as, u_char* to, size_t row) {
    D3D11_RESOURCE_DIMENSION kind;
    from->GetType(&kind);
    Com<ID3D11Resource> copy;
    D3D11_MAPPED_SUBRESOURCE m;
    if (kind == D3D11_RESOURCE_DIMENSION_TEXTURE1D) {
        const D3D11_TEXTURE1D_DESC t{UINT(size_x), 1, 1, f->resource, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
        if (FAILED(d.device->CreateTexture1D(&t, nullptr, reinterpret_cast<ID3D11Texture1D**>(copy.put())))) return false;
    } else if (kind == D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
        const D3D11_TEXTURE3D_DESC t{UINT(size_x), UINT(size_y), 1, 1, f->resource, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
        if (FAILED(d.device->CreateTexture3D(&t, nullptr, reinterpret_cast<ID3D11Texture3D**>(copy.put())))) return false;
    } else {
        const D3D11_TEXTURE2D_DESC t{UINT(size_x), UINT(size_y), 1, 1, f->resource, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
        if (FAILED(d.device->CreateTexture2D(&t, nullptr, reinterpret_cast<ID3D11Texture2D**>(copy.put())))) return false;
    }
    const D3D11_BOX all{0, 0, UINT(depth_at), UINT(size_x), UINT(size_y), UINT(depth_at) + 1};
    d.context->CopySubresourceRegion(copy.get(), 0, 0, 0, 0, from, sub, kind == D3D11_RESOURCE_DIMENSION_TEXTURE3D ? &all : nullptr);
    if (FAILED(d.context->Map(copy.get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    const Pixels own{f->format, f->type};
    const int bytes = pixel_bytes(own.format, own.type), step = pixel_bytes(as.format, as.type);
    const int left = std::max(0, -x), right = std::min(w, size_x - x);
    for (int j = std::max(0, -y); j < h && y + j < size_y && left < right; ++j)
        convert(own, static_cast<u_char*>(m.pData) + size_t(y + j) * m.RowPitch + size_t(x + left) * bytes, as, to + row * j + size_t(left) * step, right - left, GL_RGBA);
    d.context->Unmap(copy.get(), 0);
    return true;
}

void release_textures(Context& c, const std::shared_ptr<Texture>& t) {
    for (auto& f : {c.draw_to, c.read_from})
        if (f) {
            for (auto& a : f->color) if (a.t == t) a = {};
            if (f->depth.t == t) f->depth = {};
            if (f->stencil.t == t) f->stencil = {};
        }
}

namespace {

void APIENTRY ReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid* to) {
    NEED(c);
    if (w < 0 || h < 0) return c->fail(GL_INVALID_VALUE);
    const int bytes = pixel_bytes(format, type);
    if (!bytes) return c->fail(GL_INVALID_ENUM);
    size_t row, image;
    u_char* p = c->pixels(c->pack, GL_PIXEL_PACK_BUFFER, to, w, h, 1, bytes, &row, &image);
    if (!p || !w || !h) return;
    Device& d = *Device::get();
    Lock l(d);
    const bool depth = format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL || format == GL_STENCIL_INDEX;
    Source s = depth ? read_depth(*c, d) : read_color(*c, d);
    if (!s.resource) return c->fail(GL_INVALID_OPERATION);
    Com<ID3D11Texture2D> one;
    Com<ID3D11ShaderResourceView> view;
    if (s.samples > 1) {
        one = resolved(d, s, view);
        if (!one) return c->fail(GL_INVALID_OPERATION);
    }
    if (!read_back(d, s.resource, s.sub(), s.depth_at(), s.f, x, y, w, h, s.w, s.h, {format, type}, p, row)) c->fail(GL_OUT_OF_MEMORY);
}

void clear_color(Context& c, Device& d, const Targets& t, int i, const float v[4]) {
    const bool* m = c.color_mask[i];
    if (!t.color[i] || !m[0] || !m[1] || !m[2] || !m[3]) return;  // not yet: some of the parts only
    if (!c.enabled(GL_SCISSOR_TEST)) return d.context->ClearRenderTargetView(t.color[i], v);
    const D3D11_RECT r{std::max(c.scissor[0], 0), std::max(c.scissor[1], 0), std::min(c.scissor[0] + c.scissor[2], t.w), std::min(c.scissor[1] + c.scissor[3], t.h)};
    if (r.left >= r.right || r.top >= r.bottom) return;
    if (r.left == 0 && r.top == 0 && r.right == t.w && r.bottom == t.h) d.context->ClearRenderTargetView(t.color[i], v);
    else if (d.context1) d.context1->ClearView(t.color[i], v, &r, 1);
}
void clear_depth(Context& c, Device& d, const Targets& t, GLbitfield what, float depth, int stencil) {
    const UINT parts = (what & GL_DEPTH_BUFFER_BIT && c.depth_mask ? D3D11_CLEAR_DEPTH : 0) | (what & GL_STENCIL_BUFFER_BIT && c.stencil[0].write & 255 ? D3D11_CLEAR_STENCIL : 0);
    if (parts && t.depth) d.context->ClearDepthStencilView(t.depth, parts, std::clamp(depth, 0.f, 1.f), UINT8(stencil));
}
void APIENTRY Clear(GLbitfield what) {
    NEED(c);
    if (what & ~GLbitfield(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | GL_ACCUM_BUFFER_BIT)) return c->fail(GL_INVALID_VALUE);
    Device& d = *Device::get();
    Lock l(d);
    const Targets t = drawn_on(*c, d);
    if (what & GL_COLOR_BUFFER_BIT) for (UINT i = 0; i < t.count; ++i) clear_color(*c, d, t, int(i), c->clear_color);
    clear_depth(*c, d, t, what, c->clear_depth, c->clear_stencil);
}
template <typename T>
void clear_buffer(GLenum what, GLint i, const T* v) {
    NEED(c);
    Device& d = *Device::get();
    Lock l(d);
    const Targets t = drawn_on(*c, d);
    if (what == GL_COLOR) {
        if (i < 0 || i >= 8) return c->fail(GL_INVALID_VALUE);
        const float f[4] = {float(v[0]), float(v[1]), float(v[2]), float(v[3])};
        clear_color(*c, d, t, i, f);
    } else if (what == GL_DEPTH) clear_depth(*c, d, t, GL_DEPTH_BUFFER_BIT, float(v[0]), 0);
    else if (what == GL_STENCIL) clear_depth(*c, d, t, GL_STENCIL_BUFFER_BIT, 0, int(v[0]));
    else c->fail(GL_INVALID_ENUM);
}
void APIENTRY ClearBufferfv(GLenum w, GLint i, const GLfloat* v) { clear_buffer(w, i, v); }
void APIENTRY ClearBufferiv(GLenum w, GLint i, const GLint* v) { clear_buffer(w, i, v); }
void APIENTRY ClearBufferuiv(GLenum w, GLint i, const GLuint* v) { clear_buffer(w, i, v); }
void APIENTRY ClearBufferfi(GLenum, GLint, GLfloat z, GLint s) {
    NEED(c);
    Device& d = *Device::get();
    Lock l(d);
    clear_depth(*c, d, drawn_on(*c, d), GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT, z, s);
}

void APIENTRY BlitFramebuffer(GLint ax, GLint ay, GLint aX, GLint aY, GLint bx, GLint by, GLint bX, GLint bY, GLbitfield what, GLenum filter) {
    NEED(c);
    if (ax == aX || ay == aY || bx == bX || by == bY) return;
    Device& d = *Device::get();
    Lock l(d);
    const int a[4] = {ax, ay, aX, aY}, b[4] = {bx, by, bX, bY};
    const D3D11_RECT cut{std::max(c->scissor[0], 0), std::max(c->scissor[1], 0), c->scissor[0] + c->scissor[2], c->scissor[1] + c->scissor[3]};
    const D3D11_RECT* within = c->enabled(GL_SCISSOR_TEST) ? &cut : nullptr;
    const Targets t = drawn_on(*c, d);
    bool good = true;
    if (what & GL_COLOR_BUFFER_BIT) {
        const Source s = read_color(*c, d);
        for (UINT i = 0; i < t.count; ++i) {
            if (!t.color[i]) continue;
            Goal g{c->surface->color.get(), 0, t.w, t.h, 0, &window_color(), 1, t.color[i], nullptr};
            if (c->draw_to) {
                const Attachment& to = *at(*c->draw_to, c->draw_to->draw[i]);
                g = goal(d, *to.t, to.level, std::max(to.layer, 0), c->enabled(GL_FRAMEBUFFER_SRGB));
            }
            good &= blit(d, s, g, a, b, within, filter == GL_LINEAR);
        }
    }
    if (what & (GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT) && t.depth) {
        Goal g{c->surface->depth.get(), 0, t.w, t.h, 0, &window_depth(), 1, nullptr, t.depth};
        if (c->draw_to) {
            const Attachment& to = c->draw_to->depth.t ? c->draw_to->depth : c->draw_to->stencil;
            g = goal(d, *to.t, to.level, std::max(to.layer, 0));
        }
        good &= blit(d, read_depth(*c, d), g, a, b, within, false);
    }
    if (!good) c->fail(GL_INVALID_OPERATION);
}

// ---- framebuffer objects ---------------------------------------------------------------------

void APIENTRY GenFramebuffers(GLsizei n, GLuint* to) { NEED(c); for (GLsizei i = 0; i < n; ++i) c->framebuffers[to[i] = c->next_framebuffer++] = nullptr; }
void APIENTRY BindFramebuffer(GLenum target, GLuint n) {
    NEED(c);
    if (target != GL_FRAMEBUFFER && target != GL_DRAW_FRAMEBUFFER && target != GL_READ_FRAMEBUFFER) return c->fail(GL_INVALID_ENUM);
    std::shared_ptr<Framebuffer> f;
    if (n) {
        auto& at = c->framebuffers[n];
        if (!at) at = std::make_shared<Framebuffer>(), c->next_framebuffer = std::max(c->next_framebuffer, n + 1);
        f = at;
    }
    if (target != GL_READ_FRAMEBUFFER) c->draw_to = f, c->draw_name = n;
    if (target != GL_DRAW_FRAMEBUFFER) c->read_from = f, c->read_name = n;
}
void APIENTRY DeleteFramebuffers(GLsizei n, const GLuint* names) {
    NEED(c);
    for (GLsizei i = 0; i < n; ++i) {
        if (!names[i]) continue;
        if (c->draw_name == names[i]) c->draw_to.reset(), c->draw_name = 0;
        if (c->read_name == names[i]) c->read_from.reset(), c->read_name = 0;
        c->framebuffers.erase(names[i]);
    }
}
GLboolean APIENTRY IsFramebuffer(GLuint n) { NEED(c) 0; const auto f = c->framebuffers.find(n); return f != c->framebuffers.end() && f->second; }
Framebuffer* bound(Context& c, GLenum target) {
    Framebuffer* f = target == GL_READ_FRAMEBUFFER ? c.read_from.get() : c.draw_to.get();
    if (!f) c.fail(GL_INVALID_OPERATION);
    return f;
}
void attach(GLenum target, GLenum where, Attachment a) {
    NEED(c);
    Framebuffer* f = bound(*c, target);
    if (!f) return;
    Attachment* to = at(*f, where);
    if (!to) return c->fail(GL_INVALID_ENUM);
    *to = a;
    if (where == GL_DEPTH_STENCIL_ATTACHMENT) f->stencil = a;
}
void attach_texture(GLenum target, GLenum where, GLuint n, GLint level, int layer) {
    NEED(c);
    if (!n) return attach(target, where, {});
    const auto t = c->share->textures.find(n);
    if (t == c->share->textures.end() || !t->second) return c->fail(GL_INVALID_OPERATION);
    attach(target, where, {t->second, n, false, level, layer});
}
void APIENTRY FramebufferTexture2D(GLenum target, GLenum where, GLenum kind, GLuint n, GLint level) {
    attach_texture(target, where, n, level, kind >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && kind <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z ? int(kind - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0);
}
void APIENTRY FramebufferTexture1D(GLenum target, GLenum where, GLenum, GLuint n, GLint level) { attach_texture(target, where, n, level, 0); }
void APIENTRY FramebufferTexture3D(GLenum target, GLenum where, GLenum, GLuint n, GLint level, GLint layer) { attach_texture(target, where, n, level, layer); }
void APIENTRY FramebufferTextureLayer(GLenum target, GLenum where, GLuint n, GLint level, GLint layer) { attach_texture(target, where, n, level, layer); }
void APIENTRY FramebufferTexture(GLenum target, GLenum where, GLuint n, GLint level) {
    NEED(c);
    const auto t = c->share->textures.find(n);
    const bool many = n && t != c->share->textures.end() && t->second && (t->second->target == GL_TEXTURE_3D || t->second->layers() > 1);
    attach_texture(target, where, n, level, many ? -1 : 0);
}
GLenum APIENTRY CheckFramebufferStatus(GLenum target) {
    NEED(c) 0;
    Framebuffer* f = target == GL_READ_FRAMEBUFFER ? c->read_from.get() : c->draw_to.get();
    if (!f) return GL_FRAMEBUFFER_COMPLETE;
    bool some = false;
    int samples = 0;
    Attachment* all[10] = {&f->depth, &f->stencil};
    for (int i = 0; i < 8; ++i) all[i + 2] = &f->color[i];
    for (int i = 0; i < 10; ++i) {
        const Attachment& a = *all[i];
        if (!a.t) continue;
        if (!a.t->gpu || a.level >= a.t->levels) return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
        if (i < 2 ? !a.t->f->depth() : a.t->f->depth() || a.t->f->target == DXGI_FORMAT_UNKNOWN) return GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
        if (samples && samples != a.t->samples) return GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE;
        samples = a.t->samples, some = true;
    }
    if (f->depth.t && f->stencil.t && f->depth.t != f->stencil.t) return GL_FRAMEBUFFER_UNSUPPORTED;
    return some || (f->w && f->h) ? GL_FRAMEBUFFER_COMPLETE : GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT;
}
void APIENTRY GetFramebufferAttachmentParameteriv(GLenum target, GLenum where, GLenum what, GLint* to) {
    NEED(c);
    Framebuffer* f = target == GL_READ_FRAMEBUFFER ? c->read_from.get() : c->draw_to.get();
    const Attachment* a = f ? at(*f, where) : nullptr;
    if (f && !a) return c->fail(GL_INVALID_ENUM);
    const TextureFormat* k = !f ? where == GL_DEPTH || where == GL_STENCIL ? &window_depth() : &window_color() : a->t ? a->t->f : nullptr;
    const bool depth = k && k->depth();
    switch (what) {
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE: *to = !f ? GL_FRAMEBUFFER_DEFAULT : !a->t ? GL_NONE : a->renderbuffer ? GL_RENDERBUFFER : GL_TEXTURE; return;
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME: *to = a ? GLint(a->name) : 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL: *to = a ? a->level : 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER: *to = a ? std::max(a->layer, 0) : 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_CUBE_MAP_FACE: *to = a && a->t && a->t->target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + a->layer : 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_LAYERED: *to = a && a->layer < 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING: *to = k && k->target != k->view && !depth ? GL_SRGB : GL_LINEAR; return;
    case GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE: *to = k && k->whole() ? k->type == GL_UNSIGNED_BYTE || k->type == GL_UNSIGNED_SHORT || k->type == GL_UNSIGNED_INT ? GL_UNSIGNED_INT : GL_INT : k && (k->type == GL_FLOAT || k->type == GL_HALF_FLOAT) ? GL_FLOAT : GL_UNSIGNED_NORMALIZED; return;
    case GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE: case GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE: case GL_FRAMEBUFFER_ATTACHMENT_BLUE_SIZE: case GL_FRAMEBUFFER_ATTACHMENT_ALPHA_SIZE: *to = k && !depth ? 8 : 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE: *to = depth ? 24 : 0; return;
    case GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE: *to = k && k->base == GL_DEPTH_STENCIL ? 8 : 0; return;
    }
    c->fail(GL_INVALID_ENUM);
}

void APIENTRY GenRenderbuffers(GLsizei n, GLuint* to) { NEED(c); for (GLsizei i = 0; i < n; ++i) c->share->renderbuffers[to[i] = c->share->next++] = nullptr; }
std::shared_ptr<Texture> named_renderbuffer(Context& c, GLuint n) {
    if (!n) return nullptr;
    auto& t = c.share->renderbuffers[n];
    if (!t) t = std::make_shared<Texture>(), t->target = GL_RENDERBUFFER, c.share->next = std::max(c.share->next, n + 1);
    return t;
}
void APIENTRY BindRenderbuffer(GLenum, GLuint n) { NEED(c); c->renderbuffer = named_renderbuffer(*c, n), c->renderbuffer_name = n; }
void APIENTRY DeleteRenderbuffers(GLsizei n, const GLuint* names) {
    NEED(c);
    Lock l(*Device::get());
    for (GLsizei i = 0; i < n; ++i) {
        const auto r = c->share->renderbuffers.find(names[i]);
        if (r == c->share->renderbuffers.end()) continue;
        if (r->second) release_textures(*c, r->second);
        if (c->renderbuffer_name == names[i]) c->renderbuffer.reset(), c->renderbuffer_name = 0;
        c->share->renderbuffers.erase(r);
    }
}
GLboolean APIENTRY IsRenderbuffer(GLuint n) { NEED(c) 0; const auto r = c->share->renderbuffers.find(n); return r != c->share->renderbuffers.end() && r->second; }
void APIENTRY RenderbufferStorageMultisample(GLenum, GLsizei samples, GLenum internal, GLsizei w, GLsizei h) {
    NEED(c);
    const TextureFormat* f = texture_format(internal);
    if (!f || f->target == DXGI_FORMAT_UNKNOWN) return c->fail(GL_INVALID_ENUM);
    if (!c->renderbuffer) return c->fail(GL_INVALID_OPERATION);
    if (w < 0 || h < 0 || w > 16384 || h > 16384) return c->fail(GL_INVALID_VALUE);
    Device& d = *Device::get();
    Lock l(d);
    Texture& t = *c->renderbuffer;
    if (!w || !h) return t.gpu.reset(), void(t.levels = 0);
    const int many = samples > 1 ? 4 : 1;
    if (t.gpu && t.f == f && t.w == w && t.h == h && t.samples == many) return;
    if (!t.make(d, f, w, h, 1, 1, many)) return c->fail(GL_OUT_OF_MEMORY);
    t.present = 1;
}
void APIENTRY RenderbufferStorage(GLenum t, GLenum internal, GLsizei w, GLsizei h) { RenderbufferStorageMultisample(t, 0, internal, w, h); }
void APIENTRY FramebufferRenderbuffer(GLenum target, GLenum where, GLenum, GLuint n) { NEED(c); attach(target, where, n ? Attachment{named_renderbuffer(*c, n), n, true} : Attachment{}); }
void APIENTRY GetRenderbufferParameteriv(GLenum, GLenum what, GLint* to) {
    NEED(c);
    const Texture* t = c->renderbuffer.get();
    if (!t) return c->fail(GL_INVALID_OPERATION);
    switch (what) {
    case GL_RENDERBUFFER_WIDTH: *to = t->w; return;
    case GL_RENDERBUFFER_HEIGHT: *to = t->h; return;
    case GL_RENDERBUFFER_INTERNAL_FORMAT: *to = t->f ? GLint(t->f->internal) : GL_RGBA; return;
    case GL_RENDERBUFFER_SAMPLES: *to = t->samples > 1 ? t->samples : 0; return;
    case GL_RENDERBUFFER_RED_SIZE: case GL_RENDERBUFFER_GREEN_SIZE: case GL_RENDERBUFFER_BLUE_SIZE: case GL_RENDERBUFFER_ALPHA_SIZE: *to = t->f && !t->f->depth() ? 8 : 0; return;
    case GL_RENDERBUFFER_DEPTH_SIZE: *to = t->f && t->f->depth() ? 24 : 0; return;
    case GL_RENDERBUFFER_STENCIL_SIZE: *to = t->f && t->f->base == GL_DEPTH_STENCIL ? 8 : 0; return;
    }
    c->fail(GL_INVALID_ENUM);
}

void APIENTRY DrawBuffers(GLsizei n, const GLenum* to) {
    NEED(c);
    if (n < 0 || n > 8) return c->fail(GL_INVALID_VALUE);
    if (!c->draw_to) return void(c->window_draw = n ? to[0] : GL_NONE);
    for (int i = 0; i < 8; ++i) c->draw_to->draw[i] = i < n ? to[i] : GL_NONE;
}
void APIENTRY DrawBuffer(GLenum to) { DrawBuffers(1, &to); }
void APIENTRY ReadBuffer(GLenum from) { NEED(c); c->read_from ? c->read_from->read = from : c->window_read = from; }

}  // namespace

const Entry framebuffer_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
#define L(name) {"gl" #name, reinterpret_cast<PROC>(Listed<name>::f)}
#define E(name) F(name), {"gl" #name "EXT", reinterpret_cast<PROC>(name)}
    F(ReadPixels), L(Clear), F(ClearBufferfv), F(ClearBufferiv), F(ClearBufferuiv), F(ClearBufferfi), E(BlitFramebuffer), E(GenFramebuffers), E(BindFramebuffer), E(DeleteFramebuffers), E(IsFramebuffer),
    E(FramebufferTexture1D), E(FramebufferTexture2D), E(FramebufferTexture3D), F(FramebufferTextureLayer), F(FramebufferTexture), E(CheckFramebufferStatus), E(GetFramebufferAttachmentParameteriv),
    E(GenRenderbuffers), E(BindRenderbuffer), E(DeleteRenderbuffers), E(IsRenderbuffer), E(RenderbufferStorage), E(RenderbufferStorageMultisample), E(FramebufferRenderbuffer),
    E(GetRenderbufferParameteriv), F(DrawBuffers), L(DrawBuffer), L(ReadBuffer),
#undef E
#undef L
#undef F
    {}};

}  // namespace gl
