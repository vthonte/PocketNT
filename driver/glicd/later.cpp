// What came with OpenGL 4: images, views, clearing and copying without a way through memory, and small things.
#include "gl.hpp"

#include <string.h>

namespace gl {
namespace {

void APIENTRY MemoryBarrier_(GLbitfield) {}  // Direct3D keeps the order of draws and dispatches by itself
void APIENTRY BindImageTexture(GLuint unit, GLuint n, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format) {
    NEED(c);
    const TextureFormat* f = texture_format(format);
    if (unit >= 8 || level < 0 || layer < 0 || !f) return c->fail(GL_INVALID_VALUE);
    if (!n) return void(c->images[unit] = {});
    const auto t = c->share->textures.find(n);
    if (t == c->share->textures.end() || !t->second) return c->fail(GL_INVALID_VALUE);
    c->images[unit] = {t->second, n, level, layered ? -1 : layer, access, f};
}
void APIENTRY TextureView(GLuint n, GLenum target, GLuint from, GLenum internal, GLuint level, GLuint levels, GLuint layer, GLuint layers) {
    NEED(c);
    const auto o = c->share->textures.find(from);
    const TextureFormat* f = texture_format(internal);
    if (!f || target_slot(target) < 0) return c->fail(GL_INVALID_ENUM);
    if (!n || o == c->share->textures.end() || !o->second) return c->fail(GL_INVALID_VALUE);
    Texture& a = *o->second;
    if (!a.fixed && a.samples == 1) return c->fail(GL_INVALID_OPERATION);
    if (int(level) >= a.levels || (a.target != GL_TEXTURE_3D && int(layer) >= a.layers())) return c->fail(GL_INVALID_VALUE);
    Device& d = *Device::get();
    Lock l(d);
    auto& to = c->share->textures[n];
    if (to && to->gpu) return c->fail(GL_INVALID_OPERATION);
    if (!to) to = std::make_shared<Texture>(), c->share->next = std::max(c->share->next, n + 1);
    Texture& t = *to;
    t.target = target;
    const auto whole = a.origin ? a.origin : o->second;
    if (f != whole->f && f->resource != whole->f->resource && !whole->remake(d, false, true)) return c->fail(GL_OUT_OF_MEMORY);
    t.origin = whole, t.f = f, t.samples = a.samples, t.fixed = true;
    t.from_level = a.from_level + int(level), t.from_layer = a.target == GL_TEXTURE_3D ? 0 : a.from_layer + int(layer);
    t.levels = int(std::min<GLuint>(levels, a.levels - level));
    const int count = a.target == GL_TEXTURE_3D ? 1 : int(std::min<GLuint>(layers, a.layers() - layer));
    t.w = a.width(int(level)), t.h = a.target == GL_TEXTURE_1D_ARRAY ? 1 : a.height(int(level)), t.d = 1;
    if (target == GL_TEXTURE_3D) t.d = a.depth(int(level));
    else if (target == GL_TEXTURE_1D_ARRAY) t.h = count;
    else if (target == GL_TEXTURE_2D_ARRAY || target == GL_TEXTURE_CUBE_MAP_ARRAY || target == GL_TEXTURE_2D_MULTISAMPLE_ARRAY) t.d = count;
    t.present = t.levels >= 32 ? ~0u : (1u << t.levels) - 1;
    t.sync();
}
void APIENTRY TexBufferRange(GLenum target, GLenum internal, GLuint n, GLintptr at, GLsizeiptr size) {
    NEED(c);
    const TextureFormat* f = texture_format(internal);
    if (target != GL_TEXTURE_BUFFER || !f) return c->fail(GL_INVALID_ENUM);
    if (at < 0 || size < 0) return c->fail(GL_INVALID_VALUE);
    auto& t = c->units[c->unit].t[target_slot(target)];
    if (!t) return c->fail(GL_INVALID_OPERATION);
    Lock l(*Device::get());
    const auto b = c->share->buffers.find(n);
    t->f = f, t->buffer = b == c->share->buffers.end() ? nullptr : b->second, t->views.clear(), t->seen = nullptr, t->buffer_at = size_t(at), t->buffer_size = size_t(size);
}
void APIENTRY TexStorage2DMultisample(GLenum t, GLsizei samples, GLenum f, GLsizei w, GLsizei h, GLboolean fixed) { reinterpret_cast<PFNGLTEXIMAGE2DMULTISAMPLEPROC>(find("glTexImage2DMultisample"))(t, samples, f, w, h, fixed); }
void APIENTRY TexStorage3DMultisample(GLenum t, GLsizei samples, GLenum f, GLsizei w, GLsizei h, GLsizei d, GLboolean fixed) { reinterpret_cast<PFNGLTEXIMAGE3DMULTISAMPLEPROC>(find("glTexImage3DMultisample"))(t, samples, f, w, h, d, fixed); }

// Part of a picture to another one, as it is.
void APIENTRY CopyImageSubData(GLuint a, GLenum a_target, GLint a_level, GLint ax, GLint ay, GLint az, GLuint b, GLenum b_target, GLint b_level, GLint bx, GLint by, GLint bz, GLsizei w, GLsizei h, GLsizei n) {
    NEED(c);
    auto look = [&](GLuint name, GLenum target) {
        auto& all = target == GL_RENDERBUFFER ? c->share->renderbuffers : c->share->textures;
        const auto t = all.find(name);
        return t == all.end() ? nullptr : t->second;
    };
    const auto x = look(a, a_target), y = look(b, b_target);
    if (!x || !y) return c->fail(GL_INVALID_VALUE);
    Device& d = *Device::get();
    Lock l(d);
    x->sync(), y->sync();
    if (!x->gpu || !y->gpu || a_level >= x->levels || b_level >= y->levels || x->samples != y->samples) return c->fail(GL_INVALID_OPERATION);
    if (x->f->resource != y->f->resource && !(x->remake(d, false, true) && y->remake(d, false, true))) return c->fail(GL_INVALID_OPERATION);
    ID3D11RenderTargetView* none = nullptr;
    d.context->OMSetRenderTargets(1, &none, nullptr);
    const bool deep = x->target == GL_TEXTURE_3D, deep_to = y->target == GL_TEXTURE_3D, all = x->f->depth() || x->samples > 1;
    for (int k = 0; k < n; ++k) {
        const D3D11_BOX part{UINT(ax), UINT(ay), deep ? UINT(az + k) : 0, UINT(ax + w), UINT(ay + h), deep ? UINT(az + k) + 1 : 1};
        d.context->CopySubresourceRegion(y->gpu.get(), y->sub(b_level, deep_to ? 0 : bz + k), all ? 0 : UINT(bx), all ? 0 : UINT(by), deep_to ? UINT(bz + k) : 0, x->gpu.get(), x->sub(a_level, deep ? 0 : az + k), all ? nullptr : &part);
    }
}

void APIENTRY ClearBufferSubData(GLenum target, GLenum internal, GLintptr at, GLsizeiptr size, GLenum format, GLenum type, const void* from) {
    NEED(c);
    Buffer* b = target == GL_ELEMENT_ARRAY_BUFFER ? c->array->elements.get() : c->bound[target].get();
    const TextureFormat* f = texture_format(internal);
    if (!b) return c->fail(GL_INVALID_OPERATION);
    if (!f || !f->format) return c->fail(GL_INVALID_ENUM);
    const int bytes = pixel_bytes(f->format, f->type);
    if (at < 0 || size < 0 || size_t(at + size) > b->data.size() || at % bytes || size % bytes) return c->fail(GL_INVALID_VALUE);
    if (!size) return;
    u_char one[16] = {};
    if (from) convert({format, type}, static_cast<const u_char*>(from), {f->format, f->type}, one, 1, GL_RGBA);
    Device& d = *Device::get();
    Lock l(d);
    u_int word;
    memcpy(&word, one, 4);
    for (int i = bytes; i < 4; i += bytes) memcpy(reinterpret_cast<u_char*>(&word) + i, one, bytes);
    bool same = true;
    for (int i = 4; i < bytes; i += 4) same = same && !memcmp(one, one + i, 4);
    if (b->storage && same && at % 16 == 0 && size % 4 == 0)
        if (ID3D11View* v = b->part(d, size_t(at), size_t(size), DXGI_FORMAT_UNKNOWN, 4, true)) {
            const UINT four[4] = {word, word, word, word};
            return d.context->ClearUnorderedAccessViewUint(static_cast<ID3D11UnorderedAccessView*>(v), four), void(b->newer = true);
        }
    for (GLsizeiptr i = 0; i < size; i += bytes) memcpy(b->data.data() + at + i, one, bytes);
    b->touch(size_t(at), size_t(at + size)), b->given(d);
}
void APIENTRY ClearBufferData(GLenum target, GLenum internal, GLenum format, GLenum type, const void* from) {
    NEED(c);
    const Buffer* b = target == GL_ELEMENT_ARRAY_BUFFER ? c->array->elements.get() : c->bound[target].get();
    if (!b) return c->fail(GL_INVALID_OPERATION);
    ClearBufferSubData(target, internal, 0, GLsizeiptr(b->data.size()), format, type, from);
}
void APIENTRY InvalidateTexSubImage(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei) {}
void APIENTRY InvalidateTexImage(GLuint, GLint) {}
void APIENTRY InvalidateBufferSubData(GLuint, GLintptr, GLsizeiptr) {}
void APIENTRY InvalidateBufferData(GLuint) {}
void APIENTRY InvalidateFramebuffer(GLenum, GLsizei, const GLenum*) {}
void APIENTRY InvalidateSubFramebuffer(GLenum, GLsizei, const GLenum*, GLint, GLint, GLsizei, GLsizei) {}
void APIENTRY FramebufferParameteri(GLenum target, GLenum what, GLint v) {
    NEED(c);
    Framebuffer* f = target == GL_READ_FRAMEBUFFER ? c->read_from.get() : c->draw_to.get();
    if (!f) return c->fail(GL_INVALID_OPERATION);
    if (v < 0) return c->fail(GL_INVALID_VALUE);
    switch (what) {
    case GL_FRAMEBUFFER_DEFAULT_WIDTH: f->w = v; return;
    case GL_FRAMEBUFFER_DEFAULT_HEIGHT: f->h = v; return;
    case GL_FRAMEBUFFER_DEFAULT_LAYERS: f->layers = v; return;
    case GL_FRAMEBUFFER_DEFAULT_SAMPLES: f->samples = v; return;
    case GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS: return;
    }
    c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetFramebufferParameteriv(GLenum target, GLenum what, GLint* to) {
    NEED(c);
    const Framebuffer* f = target == GL_READ_FRAMEBUFFER ? c->read_from.get() : c->draw_to.get();
    if (!f) return c->fail(GL_INVALID_OPERATION);
    *to = what == GL_FRAMEBUFFER_DEFAULT_WIDTH ? f->w : what == GL_FRAMEBUFFER_DEFAULT_HEIGHT ? f->h : what == GL_FRAMEBUFFER_DEFAULT_LAYERS ? f->layers : what == GL_FRAMEBUFFER_DEFAULT_SAMPLES ? f->samples : 0;
}
void APIENTRY GetInternalformativ(GLenum target, GLenum internal, GLenum what, GLsizei n, GLint* to) {
    NEED(c);
    if (n <= 0) return;
    const TextureFormat* f = texture_format(internal);
    const bool drawn = f && f->target != DXGI_FORMAT_UNKNOWN;
    GLint v = 0;
    switch (what) {
    case GL_NUM_SAMPLE_COUNTS: v = drawn && !f->whole(); break;
    case GL_SAMPLES: if (!drawn || f->whole()) return; v = 4; break;
    case GL_INTERNALFORMAT_SUPPORTED: v = f != nullptr; break;
    case GL_INTERNALFORMAT_PREFERRED: v = f ? GLint(f->internal) : 0; break;
    case GL_TEXTURE_IMAGE_FORMAT: case GL_GET_TEXTURE_IMAGE_FORMAT: case GL_READ_PIXELS_FORMAT: v = f ? GLint(f->format) : 0; break;
    case GL_TEXTURE_IMAGE_TYPE: case GL_GET_TEXTURE_IMAGE_TYPE: case GL_READ_PIXELS_TYPE: v = f ? GLint(f->type) : 0; break;
    case GL_MAX_WIDTH: case GL_MAX_HEIGHT: v = 16384; break;
    case GL_MAX_DEPTH: case GL_MAX_LAYERS: v = 2048; break;
    case GL_FRAMEBUFFER_RENDERABLE: v = drawn ? GL_FULL_SUPPORT : GL_NONE; break;
    case GL_FRAMEBUFFER_BLEND: v = drawn && !f->whole() && !f->depth() ? GL_FULL_SUPPORT : GL_NONE; break;
    case GL_VERTEX_TEXTURE: case GL_GEOMETRY_TEXTURE: case GL_FRAGMENT_TEXTURE: case GL_COMPUTE_TEXTURE: v = f ? GL_FULL_SUPPORT : GL_NONE; break;
    case GL_SHADER_IMAGE_LOAD: case GL_SHADER_IMAGE_STORE: v = drawn && !f->depth() ? GL_FULL_SUPPORT : GL_NONE; break;
    case GL_TEXTURE_COMPRESSED: v = f && f->block; break;
    default: (void)target;
    }
    *to = v;
}

// ---- several viewports, and blending for each picture ----------------------------------------------

Context::Port* port(GLuint i) {
    NEED(c) nullptr;
    if (i >= 16) return c->fail(GL_INVALID_VALUE), nullptr;
    if (!c->many_ports) {
        for (auto& p : c->ports) {
            for (int k = 0; k < 4; ++k) p.at[k] = float(c->viewport[k]), p.cut[k] = c->scissor[k];
            p.range[0] = c->depth_range[0], p.range[1] = c->depth_range[1], p.cuts = c->enabled(GL_SCISSOR_TEST);
        }
        c->many_ports = true;
    }
    return &c->ports[i];
}
void APIENTRY ViewportIndexedf(GLuint i, GLfloat x, GLfloat y, GLfloat w, GLfloat h) {
    NEED(c);
    Context::Port* p = port(i);
    if (!p) return;
    p->at[0] = x, p->at[1] = y, p->at[2] = w, p->at[3] = h;
    if (!i) for (int k = 0; k < 4; ++k) c->viewport[k] = int(p->at[k]);
}
void APIENTRY ViewportIndexedfv(GLuint i, const GLfloat* v) { ViewportIndexedf(i, v[0], v[1], v[2], v[3]); }
void APIENTRY ViewportArrayv(GLuint first, GLsizei n, const GLfloat* v) { for (GLsizei i = 0; i < n; ++i) ViewportIndexedfv(first + i, v + i * 4); }
void APIENTRY ScissorIndexed(GLuint i, GLint x, GLint y, GLsizei w, GLsizei h) {
    NEED(c);
    Context::Port* p = port(i);
    if (!p) return;
    p->cut[0] = x, p->cut[1] = y, p->cut[2] = w, p->cut[3] = h;
    if (!i) std::copy(p->cut, p->cut + 4, c->scissor);
}
void APIENTRY ScissorIndexedv(GLuint i, const GLint* v) { ScissorIndexed(i, v[0], v[1], v[2], v[3]); }
void APIENTRY ScissorArrayv(GLuint first, GLsizei n, const GLint* v) { for (GLsizei i = 0; i < n; ++i) ScissorIndexedv(first + i, v + i * 4); }
void APIENTRY DepthRangeIndexed(GLuint i, GLdouble a, GLdouble b) { if (Context::Port* p = port(i)) p->range[0] = std::clamp(a, 0., 1.), p->range[1] = std::clamp(b, 0., 1.); }
void APIENTRY DepthRangeArrayv(GLuint first, GLsizei n, const GLdouble* v) { for (GLsizei i = 0; i < n; ++i) DepthRangeIndexed(first + i, v[i * 2], v[i * 2 + 1]); }
void APIENTRY GetFloati_v(GLenum what, GLuint i, GLfloat* to) {
    NEED(c);
    if (what == GL_VIEWPORT && i < 16) for (int k = 0; k < 4; ++k) to[k] = c->many_ports ? c->ports[i].at[k] : float(c->viewport[k]);
    else c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetDoublei_v(GLenum what, GLuint i, GLdouble* to) {
    NEED(c);
    if (what == GL_DEPTH_RANGE && i < 16) for (int k = 0; k < 2; ++k) to[k] = c->many_ports ? c->ports[i].range[k] : c->depth_range[k];
    else c->fail(GL_INVALID_ENUM);
}
void APIENTRY BlendFuncSeparatei(GLuint i, GLenum s, GLenum d, GLenum sa, GLenum da) {
    NEED(c);
    if (i >= 8) return c->fail(GL_INVALID_VALUE);
    c->blends[i].src = s, c->blends[i].dst = d, c->blends[i].src_alpha = sa, c->blends[i].dst_alpha = da, c->blends_apart = true;
}
void APIENTRY BlendFunci(GLuint i, GLenum s, GLenum d) { BlendFuncSeparatei(i, s, d, s, d); }
void APIENTRY BlendEquationSeparatei(GLuint i, GLenum a, GLenum b) { NEED(c); if (i >= 8) return c->fail(GL_INVALID_VALUE); c->blends[i].op = a, c->blends[i].op_alpha = b, c->blends_apart = true; }
void APIENTRY BlendEquationi(GLuint i, GLenum a) { BlendEquationSeparatei(i, a, a); }
void APIENTRY ClipControl(GLenum origin, GLenum depth) {
    NEED(c);
    if ((origin != GL_LOWER_LEFT && origin != GL_UPPER_LEFT) || (depth != GL_NEGATIVE_ONE_TO_ONE && depth != GL_ZERO_TO_ONE)) return c->fail(GL_INVALID_ENUM);
    c->upper_left = origin == GL_UPPER_LEFT, c->zero_to_one = depth == GL_ZERO_TO_ONE;
}
void APIENTRY MinSampleShading(GLfloat) {}
void APIENTRY PatchParameteri(GLenum, GLint) { NEED(c); c->fail(GL_INVALID_ENUM); }

// ---- vertices: how they look and where they are, apart ----------------------------------------------

void place(VertexArray& v, int i) {
    Attribute& a = v.a[i];
    if (a.from < 0) return;
    const VertexArray::From& f = v.from[a.from];
    a.buffer = f.buffer, a.pointer = reinterpret_cast<const u_char*>(f.offset + a.offset), a.stride = f.stride, a.divisor = f.divisor;
}
void places(VertexArray& v, int from) { for (int i = 0; i < 16; ++i) if (v.a[i].from == from) place(v, i); }
void APIENTRY BindVertexBuffer(GLuint i, GLuint n, GLintptr at, GLsizei stride) {
    NEED(c);
    if (i >= 16 || at < 0 || stride < 0) return c->fail(GL_INVALID_VALUE);
    auto& f = c->array->from[i];
    f.buffer.reset();
    if (n) {
        auto& b = c->share->buffers[n];
        if (!b) b = std::make_shared<Buffer>(), c->share->next = std::max(c->share->next, n + 1);
        f.buffer = b;
    }
    f.offset = size_t(at), f.stride = stride, places(*c->array, int(i));
}
void looks(GLuint i, GLint size, GLenum type, bool normalized, bool integer, GLuint offset) {
    NEED(c);
    if (i >= 16 || offset > 2047) return c->fail(GL_INVALID_VALUE);
    Attribute& a = c->array->a[i];
    a.size = size, a.type = type, a.normalized = normalized, a.integer = integer, a.offset = offset;
    if (a.from < 0) a.from = int(i);
    place(*c->array, int(i));
}
void APIENTRY VertexAttribFormat(GLuint i, GLint size, GLenum type, GLboolean normalized, GLuint offset) { looks(i, size, type, normalized, false, offset); }
void APIENTRY VertexAttribIFormat(GLuint i, GLint size, GLenum type, GLuint offset) { looks(i, size, type, false, true, offset); }
void APIENTRY VertexAttribBinding(GLuint i, GLuint from) { NEED(c); if (i >= 16 || from >= 16) return c->fail(GL_INVALID_VALUE); c->array->a[i].from = int(from), place(*c->array, int(i)); }
void APIENTRY VertexBindingDivisor(GLuint i, GLuint divisor) { NEED(c); if (i >= 16) return c->fail(GL_INVALID_VALUE); c->array->from[i].divisor = divisor, places(*c->array, int(i)); }

// ---- what programs tell about themselves, and want to be told -----------------------------------------

void APIENTRY DebugMessageCallback(GLDEBUGPROC f, const void* user) { NEED(c); c->debug = f, c->debug_user = user; }
void APIENTRY DebugMessageControl(GLenum, GLenum, GLenum, GLsizei, const GLuint*, GLboolean) {}
void APIENTRY DebugMessageInsert(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei n, const GLchar* text) {
    NEED(c);
    if (c->debug && c->enabled(GL_DEBUG_OUTPUT)) c->debug(source, type, id, severity, n < 0 ? GLsizei(strlen(text)) : n, text, c->debug_user);
}
GLuint APIENTRY GetDebugMessageLog(GLuint, GLsizei, GLenum*, GLenum*, GLuint*, GLenum*, GLsizei*, GLchar*) { return 0; }
void APIENTRY PushDebugGroup(GLenum, GLuint, GLsizei, const GLchar*) {}
void APIENTRY PopDebugGroup() {}
void APIENTRY ObjectLabel(GLenum, GLuint, GLsizei, const GLchar*) {}
void APIENTRY ObjectPtrLabel(const void*, GLsizei, const GLchar*) {}
void APIENTRY GetObjectLabel(GLenum, GLuint, GLsizei room, GLsizei* n, GLchar* to) { if (n) *n = 0; if (to && room > 0) *to = 0; }
void APIENTRY GetObjectPtrLabel(const void*, GLsizei room, GLsizei* n, GLchar* to) { if (n) *n = 0; if (to && room > 0) *to = 0; }

}  // namespace

const Entry later_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
    {"glMemoryBarrier", reinterpret_cast<PROC>(MemoryBarrier_)}, {"glMemoryBarrierByRegion", reinterpret_cast<PROC>(MemoryBarrier_)},
    F(BindImageTexture), F(TextureView), F(TexBufferRange), F(TexStorage2DMultisample), F(TexStorage3DMultisample), F(CopyImageSubData), F(ClearBufferSubData), F(ClearBufferData), F(InvalidateTexSubImage), F(InvalidateTexImage),
    F(InvalidateBufferSubData), F(InvalidateBufferData), F(InvalidateFramebuffer), F(InvalidateSubFramebuffer), F(FramebufferParameteri), F(GetFramebufferParameteriv), F(GetInternalformativ), F(ViewportIndexedf),
    F(ViewportIndexedfv), F(ViewportArrayv), F(ScissorIndexed), F(ScissorIndexedv), F(ScissorArrayv), F(DepthRangeIndexed), F(DepthRangeArrayv), F(GetFloati_v), F(GetDoublei_v), F(BlendFunci), F(BlendFuncSeparatei),
    F(BlendEquationi), F(BlendEquationSeparatei), F(ClipControl), F(MinSampleShading), F(PatchParameteri), F(BindVertexBuffer), F(VertexAttribFormat), F(VertexAttribIFormat), F(VertexAttribBinding), F(VertexBindingDivisor),
    F(DebugMessageCallback), F(DebugMessageControl), F(DebugMessageInsert), F(GetDebugMessageLog), F(PushDebugGroup), F(PopDebugGroup), F(ObjectLabel), F(ObjectPtrLabel), F(GetObjectLabel), F(GetObjectPtrLabel),
#undef F
    {}};

}  // namespace gl
