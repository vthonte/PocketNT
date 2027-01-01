// Shaders, programs and their uniforms.
#include "gl.hpp"

#include <d3dcompiler.h>
#include <string.h>

#include <atomic>

namespace gl {
namespace {

using glsl::Base;

ShaderObject* shader(Context& c, GLuint n) {
    auto i = c.share->shaders.find(n);
    if (i == c.share->shaders.end()) return c.fail(GL_INVALID_VALUE), nullptr;
    return i->second.get();
}
Program* program(Context& c, GLuint n) {
    auto i = c.share->programs.find(n);
    if (i == c.share->programs.end()) return c.fail(GL_INVALID_VALUE), nullptr;
    return i->second.get();
}

GLuint APIENTRY CreateShader(GLenum type) {
    NEED(c) 0;
    if (type != GL_VERTEX_SHADER && type != GL_FRAGMENT_SHADER && type != GL_GEOMETRY_SHADER && type != GL_COMPUTE_SHADER) return say("[pntgl] shaders of kind %04x are not there yet", type), c->fail(GL_INVALID_ENUM), 0;
    auto s = std::make_shared<ShaderObject>();
    s->type = type;
    return c->share->shaders[c->share->next] = s, c->share->next++;
}
GLuint APIENTRY CreateProgram() { NEED(c) 0; return c->share->programs[c->share->next] = std::make_shared<Program>(), c->share->next++; }

void sweep(Context& c) {  // what is deleted and no longer used
    for (auto i = c.share->programs.begin(); i != c.share->programs.end();) i = i->second->deleted && i->second != c.program ? c.share->programs.erase(i) : std::next(i);
    for (auto i = c.share->shaders.begin(); i != c.share->shaders.end();) {
        bool used = !i->second->deleted;
        for (auto& [n, p] : c.share->programs) used = used || std::count(p->attached.begin(), p->attached.end(), i->first);
        i = used ? std::next(i) : c.share->shaders.erase(i);
    }
}
void APIENTRY DeleteShader(GLuint n) { NEED(c); if (!n) return; if (auto s = shader(*c, n)) s->deleted = true, sweep(*c); }
void APIENTRY DeleteProgram(GLuint n) { NEED(c); if (!n) return; if (auto p = program(*c, n)) p->deleted = true, sweep(*c); }
GLboolean APIENTRY IsShader(GLuint n) { NEED(c) 0; return c->share->shaders.count(n) != 0; }
GLboolean APIENTRY IsProgram(GLuint n) { NEED(c) 0; return c->share->programs.count(n) != 0; }

void APIENTRY ShaderSource(GLuint n, GLsizei count, const GLchar* const* text, const GLint* length) {
    NEED(c);
    ShaderObject* s = shader(*c, n);
    if (!s) return;
    s->source.clear();
    for (GLsizei i = 0; i < count; ++i) s->source += length && length[i] >= 0 ? std::string(text[i], length[i]) : std::string(text[i]);
}

bool preprocess(ShaderObject& s, int* version, std::string* to) {
    *version = 110;
    bool core = false, es = false;
    // The version comes before everything else but comments.
    for (size_t at = 0; (at = s.source.find('#', at)) != std::string::npos; ++at) {
        const size_t w = s.source.find_first_not_of(" \t", at + 1);
        if (w == std::string::npos || s.source.compare(w, 7, "version")) continue;
        *version = atoi(s.source.c_str() + w + 7);
        const std::string line = s.source.substr(at, s.source.find('\n', at) - at);
        es = line.find("es") != std::string::npos && *version >= 300;
        core = *version >= 150 && line.find("compatibility") == std::string::npos;
        break;
    }
    std::vector<std::pair<std::string, std::string>> macros = {{"__VERSION__", std::to_string(*version)}, {"__FILE__", "0"}, {core ? "GL_core_profile" : "GL_compatibility_profile", "1"}};
    if (es) macros.push_back({"GL_ES", "1"});
    // What a shader may ask for by the extension's name.
    for (const char* n : {"GL_ARB_uniform_buffer_object", "GL_ARB_shader_storage_buffer_object", "GL_ARB_compute_shader", "GL_ARB_shader_image_load_store", "GL_ARB_shading_language_420pack", "GL_ARB_shading_language_packing", "GL_ARB_gpu_shader5",
                          "GL_ARB_texture_gather", "GL_ARB_shader_draw_parameters", "GL_ARB_explicit_uniform_location", "GL_ARB_explicit_attrib_location", "GL_ARB_shader_bit_encoding", "GL_ARB_texture_query_levels", "GL_ARB_texture_query_lod",
                          "GL_ARB_texture_cube_map_array"})
        macros.push_back({n, "1"});
    return glsl::preprocess(s.source, macros, to, &s.log);
}
// For who works on this: what was not understood goes into files of the directory that POCKETNT_GL_FAILED names.
void keep(const std::string& text, const char* where = "POCKETNT_GL_FAILED") {
    char name[MAX_PATH + 24], dir[MAX_PATH];
    static std::atomic<int> number{0};
    if (const DWORD n = GetEnvironmentVariableA(where, dir, sizeof dir); !n || n >= sizeof dir) return;
    wsprintfA(name, "%s\\%lu-%d.txt", dir, GetCurrentProcessId(), ++number);
    const HANDLE f = CreateFileA(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD done;
    if (f != INVALID_HANDLE_VALUE) WriteFile(f, text.data(), DWORD(text.size()), &done, nullptr), CloseHandle(f);
}
void APIENTRY CompileShader(GLuint n) {
    NEED(c);
    ShaderObject* s = shader(*c, n);
    if (!s) return;
    int version;
    std::string text;
    s->log.clear(), s->compiled = false;
    if (!preprocess(*s, &version, &text)) return;
    s->parts = glsl::translate(s->type == GL_VERTEX_SHADER ? glsl::Stage::Vertex : s->type == GL_GEOMETRY_SHADER ? glsl::Stage::Geometry : s->type == GL_COMPUTE_SHADER ? glsl::Stage::Compute : glsl::Stage::Fragment, version, text);
    s->version = version, s->text = std::move(text);
    s->log = s->parts.error, s->compiled = s->log.empty();
    if (!s->compiled) say("[pntgl] a shader: %s", s->log.c_str()), keep(s->log + "\n" + s->text);
}
void text_of(const std::string& s, GLsizei room, GLsizei* length, GLchar* to) {
    const GLsizei n = room > 0 ? std::min<GLsizei>(room - 1, GLsizei(s.size())) : 0;
    if (room > 0) memcpy(to, s.data(), n), to[n] = 0;
    if (length) *length = n;
}
void APIENTRY GetShaderiv(GLuint n, GLenum what, GLint* to) {
    NEED(c);
    ShaderObject* s = shader(*c, n);
    if (!s) return;
    switch (what) {
    case GL_COMPILE_STATUS: *to = s->compiled; break;
    case GL_SHADER_TYPE: *to = s->type; break;
    case GL_DELETE_STATUS: *to = s->deleted; break;
    case GL_INFO_LOG_LENGTH: *to = s->log.empty() ? 0 : GLint(s->log.size()) + 1; break;
    case GL_SHADER_SOURCE_LENGTH: *to = s->source.empty() ? 0 : GLint(s->source.size()) + 1; break;
    default: c->fail(GL_INVALID_ENUM);
    }
}
void APIENTRY GetShaderInfoLog(GLuint n, GLsizei room, GLsizei* length, GLchar* to) { NEED(c); if (auto s = shader(*c, n)) text_of(s->log, room, length, to); }
void APIENTRY GetProgramInfoLog(GLuint n, GLsizei room, GLsizei* length, GLchar* to) { NEED(c); if (auto p = program(*c, n)) text_of(p->log, room, length, to); }
void APIENTRY GetShaderSource(GLuint n, GLsizei room, GLsizei* length, GLchar* to) { NEED(c); if (auto s = shader(*c, n)) text_of(s->source, room, length, to); }

void APIENTRY AttachShader(GLuint n, GLuint s) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p || !shader(*c, s)) return;
    if (std::count(p->attached.begin(), p->attached.end(), s)) return c->fail(GL_INVALID_OPERATION);
    p->attached.push_back(s);
}
void APIENTRY DetachShader(GLuint n, GLuint s) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    auto i = std::find(p->attached.begin(), p->attached.end(), s);
    if (i == p->attached.end()) return c->fail(GL_INVALID_OPERATION);
    p->attached.erase(i);
    sweep(*c);
}
void APIENTRY BindAttribLocation(GLuint n, GLuint i, const GLchar* name) { NEED(c); if (i >= 16) return c->fail(GL_INVALID_VALUE); if (auto p = program(*c, n)) p->wanted.attributes[name] = i; }
void APIENTRY BindFragDataLocationIndexed(GLuint n, GLuint i, GLuint index, const GLchar* name) { NEED(c); if (i >= 8 || index > 1) return c->fail(GL_INVALID_VALUE); if (auto p = program(*c, n)) p->wanted.outputs[name] = int(i | index << 8); }
void APIENTRY BindFragDataLocation(GLuint n, GLuint i, const GLchar* name) { BindFragDataLocationIndexed(n, i, 0, name); }
void APIENTRY TransformFeedbackVaryings(GLuint n, GLsizei count, const GLchar* const* names, GLenum mode) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (mode != GL_INTERLEAVED_ATTRIBS && mode != GL_SEPARATE_ATTRIBS) return c->fail(GL_INVALID_ENUM);
    if (count < 0 || (mode == GL_SEPARATE_ATTRIBS && count > 4)) return c->fail(GL_INVALID_VALUE);
    p->wanted.captured.assign(names, names + count), p->apart = mode == GL_SEPARATE_ATTRIBS;
}

void ready(Program* p);
bool link_compute(Program& p, const glsl::Shader& s) {
    Device& d = *Device::get();
    p.l = glsl::link_compute(s);
    if (!p.l.error.empty()) return p.log = p.l.error, false;
    Lock l(d);
    for (auto& s : p.shaders) s = {};
    p.compute.reset(), p.code.reset(), p.layouts.clear(), p.log.clear(), p.constants.reset(), p.block_buffers.clear();
    p.compute_turned.reset();
    if (!compute_of(d, p, false)) return false;
    if (p.l.uniform_bytes) {
        const D3D11_BUFFER_DESC b{UINT(p.l.uniform_bytes), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        if (FAILED(d.device->CreateBuffer(&b, nullptr, p.constants.put()))) return p.log = "ERROR: too many uniforms\n", false;
    }
    ready(&p);
    return true;
}
bool link(Program& p, const glsl::Shader* v, const glsl::Shader* g, const glsl::Shader* f) {
    static const glsl::Shader nothing = glsl::translate(glsl::Stage::Fragment, 110, "void main() { gl_FragColor = vec4(0.0); }");
    if (!v) return p.log = "ERROR: there is no vertex shader\n", false;
    Device& d = *Device::get();
    p.no_gradients = false, p.apart_now = p.apart;
    p.l = glsl::link(*v, g, f ? *f : nothing, p.wanted);
    if (!p.l.error.empty()) return p.log = p.l.error, false;
    Lock l(d);
    for (auto& s : p.shaders) s = {};
    for (auto& w : p.wide) w.reset();
    p.code.reset(), p.layouts.clear(), p.log.clear(), p.compute.reset();
    p.asks_draw = p.l.vertex.find("indirect.Load") != std::string::npos;
    if (!shaders_of(d, p, false)) return say("[pntgl] a program: %s", p.log.c_str()), false;
    p.constants.reset(), p.block_buffers.clear();
    if (p.l.uniform_bytes) {
        const D3D11_BUFFER_DESC b{UINT(p.l.uniform_bytes), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        if (FAILED(d.device->CreateBuffer(&b, nullptr, p.constants.put()))) return p.log = "ERROR: too many uniforms\n", false;
    }
    ready(&p);
    return true;
}

// Values of a uniform in the buffer, as OpenGL has them in memory.
template <typename T>
void put(Program& p, const glsl::Leaf& f, int element, int count, const T* from, bool turned) {
    for (int e = 0; e < count && element + e < f.count; ++e)
        for (int col = 0; col < f.type.cols; ++col)
            for (int row = 0; row < f.type.rows; ++row) {
                const T v = turned ? from[row * f.type.cols + col] : from[col * f.type.rows + row];
                u_char* to = p.uniforms.data() + f.offset + (element + e) * f.stride + col * 16 + row * 4;
                if (f.type.base == Base::Float) {
                    const float x = float(v);
                    if (memcmp(to, &x, 4)) memcpy(to, &x, 4), p.dirty = true;
                } else {
                    const int x = f.type.base == Base::Bool ? v != T(0) : int(v);
                    if (memcmp(to, &x, 4)) memcpy(to, &x, 4), p.dirty = true;
                }
                if (row == f.type.rows - 1 && col == f.type.cols - 1) from += f.type.size();
            }
}

void APIENTRY LinkProgram(GLuint n) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const GLenum kinds[] = {GL_VERTEX_SHADER, GL_GEOMETRY_SHADER, GL_FRAGMENT_SHADER, GL_COMPUTE_SHADER};
    const glsl::Shader* parts[4] = {};
    glsl::Shader joined[4];
    p->linked = false, p->log.clear();
    for (int k = 0; k < 4; ++k) {
        std::vector<const ShaderObject*> all;
        for (GLuint a : p->attached) if (const ShaderObject* s = c->share->shaders[a].get(); s && s->type == kinds[k]) all.push_back(s);
        if (all.empty()) continue;
        parts[k] = &all[0]->parts;
        if (all.size() == 1) continue;
        // Several of one kind are one text.
        std::string text;
        int version = 0;
        for (auto* s : all) text += s->text + "\n", version = std::max(version, s->version);
        joined[k] = glsl::translate(glsl::Stage(k), version, text), parts[k] = &joined[k];
        if (!joined[k].error.empty()) p->log = joined[k].error;
    }
    if (p->log.empty()) p->linked = parts[3] ? link_compute(*p, *parts[3]) : link(*p, parts[0], parts[1], parts[2]);
    if (!p->linked) say("[pntgl] a program is not linked: %s", p->log.c_str()), keep(p->log + "\n" + p->l.vertex + "\n//----\n" + p->l.geometry + "\n//----\n" + p->l.fragment + p->l.compute);
}

void ready(Program* p) {
    p->uniforms.assign(p->l.uniform_bytes, 0);
    p->units.assign(16, 0);
    p->block_binding.assign(p->l.blocks.size(), 0);
    p->block_buffers.clear(), p->block_buffers.resize(p->l.blocks.size());
    for (size_t i = 0; i < p->l.blocks.size(); ++i) p->block_binding[i] = std::clamp(p->l.blocks[i].said, 0, 35);
    p->buffer_binding.clear(), p->image_units.clear();
    for (auto& b : p->l.buffers) p->buffer_binding.push_back(std::clamp(b.said, 0, 35));
    p->locations.clear(), p->leaf_at.clear(), p->sampler_at.clear(), p->image_at.clear();
    // Those with a place of their own first; the others find room between them.
    std::vector<bool> taken;
    auto count_of = [](const glsl::Type& t) { return t.dims.empty() ? 1 : t.dims[0]; };
    auto take = [&](int at, int n) {
        if (taken.size() < size_t(at + n)) taken.resize(at + n), p->locations.resize(at + n);
        std::fill_n(taken.begin() + at, n, true);
        return at;
    };
    auto shown = [](const glsl::Leaf& f) { return f.block < 0 && f.name.compare(0, 3, "gl_") != 0; };
    auto own = [](int said) { return said >= 0 && said < 4096; };
    for (auto& f : p->l.leaves) if (shown(f) && own(f.said)) take(f.said, f.count);
    for (auto* all : {&p->l.samplers, &p->l.images}) for (auto& s : *all) if (own(s.said)) take(s.said, count_of(s.type));
    size_t looked = 0;
    auto place = [&](int said, int n) {
        if (own(said)) return said;
        while (looked < taken.size() && taken[looked]) ++looked;
        for (size_t at = looked;; ++at) {
            int k = 0;
            while (k < n && (at + k >= taken.size() || !taken[at + k])) ++k;
            if (k == n) return take(int(at), n);
        }
    };
    for (size_t i = 0; i < p->l.leaves.size(); ++i) {
        const glsl::Leaf& f = p->l.leaves[i];
        p->leaf_at.push_back(shown(f) ? place(f.said, f.count) : -1);
        if (p->leaf_at.back() < 0) continue;
        for (int e = 0; e < f.count; ++e) p->locations[p->leaf_at.back() + e] = {int(i), -1, e};
        for (const glsl::Place& u : p->l.uniforms)
            if (u.name == f.name && u.value.size() >= size_t(f.type.size())) put(*p, f, 0, int(u.value.size()) / f.type.size(), u.value.data(), false);
            else if (u.name == f.name && u.value.size() == 1) {  // vec3(1), mat4(1)
                double all[16];
                for (int k = 0; k < 16; ++k) all[k] = f.type.cols == 1 || k % (f.type.rows + 1) == 0 ? u.value[0] : 0;
                put(*p, f, 0, 1, all, false);
            }
    }
    for (size_t i = 0; i < p->l.samplers.size(); ++i) {
        const auto& t = p->l.samplers[i].type;
        p->sampler_at.push_back(place(p->l.samplers[i].said, count_of(t)));
        for (int e = 0; e < count_of(t); ++e) {
            p->locations[p->sampler_at.back() + e] = {-1, int(i), e};
            if (p->l.samplers[i].binding >= 0 && p->l.samplers[i].location + e < 16) p->units[p->l.samplers[i].location + e] = p->l.samplers[i].binding + e;
        }
    }
    for (size_t i = 0; i < p->l.images.size(); ++i) {
        const glsl::Variable& v = p->l.images[i];
        p->image_at.push_back(place(v.said, count_of(v.type)));
        for (int e = 0; e < count_of(v.type); ++e) p->locations[p->image_at.back() + e] = {-1, -1, e, int(p->image_units.size())}, p->image_units.push_back(std::max(v.binding, 0) + e);
    }
    static const char* const names[] = {"gl_ModelViewMatrix", "gl_ProjectionMatrix", "gl_ModelViewProjectionMatrix", "gl_ModelViewMatrixInverse", "gl_ProjectionMatrixInverse", "gl_ModelViewProjectionMatrixInverse",
        "gl_ModelViewMatrixTranspose", "gl_ProjectionMatrixTranspose", "gl_ModelViewProjectionMatrixTranspose", "gl_ModelViewMatrixInverseTranspose", "gl_NormalMatrix", "gl_TextureMatrix",
        "old_scene", "old_ambient", "old_diffuse", "old_specular", "old_position", "old_spot", "old_fade", "old_m_ambient", "old_m_diffuse", "old_m_specular", "old_m_emission", "old_fog_color", "old_fog", "old_alpha",
        "old_env", "old_object", "old_eye", "old_clip"};
    p->old.clear(), p->old_from = nullptr;
    for (size_t i = 0; i < p->l.leaves.size(); ++i)
        for (size_t k = 0; k < sizeof names / sizeof *names; ++k) if (p->l.leaves[i].name == names[k]) p->old.push_back({int(i), int(k)});
    p->dirty = true;
}
void APIENTRY ValidateProgram(GLuint) {}
void APIENTRY UseProgram(GLuint n) {
    NEED(c);
    if (n) {
        Program* p = program(*c, n);
        if (!p) return;
        if (!p->linked) return c->fail(GL_INVALID_OPERATION);
        c->program = c->share->programs[n];
    } else c->program.reset();
    c->program_name = n;
    sweep(*c);
}

GLenum type_of(const glsl::Type& t) {
    if (t.base == Base::Sampler) {
        static const struct { const char* n; GLenum t; } all[] = {
            {"sampler1D", 0x8B5D}, {"sampler2D", 0x8B5E}, {"sampler3D", 0x8B5F}, {"samplerCube", 0x8B60}, {"sampler1DShadow", 0x8B61}, {"sampler2DShadow", 0x8B62}, {"sampler2DRect", 0x8B63},
            {"sampler2DRectShadow", 0x8B64}, {"sampler1DArray", 0x8DC0}, {"sampler2DArray", 0x8DC1}, {"samplerBuffer", 0x8DC2}, {"sampler2DArrayShadow", 0x8DC4}, {"samplerCubeShadow", 0x8DC5},
            {"isampler2D", 0x8DCA}, {"isampler3D", 0x8DCB}, {"isamplerBuffer", 0x8DD0}, {"usampler2D", 0x8DD2}, {"usampler3D", 0x8DD3}, {"usamplerBuffer", 0x8DD8}, {"sampler2DMS", 0x9108}};
        for (auto& a : all) if (t.sampler == a.n) return a.t;
        return 0x8B5E;
    }
    if (t.cols > 1) {
        static const GLenum m[3][3] = {{0x8B5A, 0x8B65, 0x8B66}, {0x8B67, 0x8B5B, 0x8B68}, {0x8B69, 0x8B6A, 0x8B5C}};
        return m[t.cols - 2][t.rows - 2];
    }
    static const GLenum f[] = {GL_FLOAT, 0x8B50, 0x8B51, 0x8B52}, i[] = {GL_INT, 0x8B53, 0x8B54, 0x8B55}, u[] = {GL_UNSIGNED_INT, 0x8DC6, 0x8DC7, 0x8DC8}, b[] = {0x8B56, 0x8B57, 0x8B58, 0x8B59};
    return (t.base == Base::Int ? i : t.base == Base::Uint ? u : t.base == Base::Bool ? b : f)[t.rows - 1];
}
// The uniforms as the program counts them: the leaves, then the pictures.
struct Active { std::string name; GLenum type; int count; const glsl::Leaf* leaf; };
std::vector<Active> active(const Program& p) {
    std::vector<Active> all;
    for (auto& f : p.l.leaves) all.push_back({f.name + (f.array ? "[0]" : ""), type_of(f.type), f.count, &f});
    for (auto& s : p.l.samplers) all.push_back({s.name + (s.type.dims.empty() ? "" : "[0]"), type_of(s.type), s.type.dims.empty() ? 1 : s.type.dims[0], nullptr});
    for (auto& s : p.l.images) all.push_back({s.name + (s.type.dims.empty() ? "" : "[0]"), GL_IMAGE_2D, s.type.dims.empty() ? 1 : s.type.dims[0], nullptr});
    return all;
}
void APIENTRY GetProgramiv(GLuint n, GLenum what, GLint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    size_t longest = 0;
    switch (what) {
    case GL_LINK_STATUS: case GL_VALIDATE_STATUS: *to = p->linked; break;
    case GL_DELETE_STATUS: *to = p->deleted; break;
    case GL_INFO_LOG_LENGTH: *to = p->log.empty() ? 0 : GLint(p->log.size()) + 1; break;
    case GL_ATTACHED_SHADERS: *to = GLint(p->attached.size()); break;
    case GL_ACTIVE_UNIFORMS: *to = GLint(active(*p).size()); break;
    case GL_ACTIVE_UNIFORM_MAX_LENGTH: for (auto& a : active(*p)) longest = std::max(longest, a.name.size() + 1); *to = GLint(longest); break;
    case GL_ACTIVE_ATTRIBUTES: *to = GLint(p->l.attributes.size()); break;
    case GL_ACTIVE_ATTRIBUTE_MAX_LENGTH: for (auto& a : p->l.attributes) longest = std::max(longest, a.name.size() + 1); *to = GLint(longest); break;
    case GL_TRANSFORM_FEEDBACK_VARYINGS: *to = GLint(p->l.captured.size()); break;
    case GL_TRANSFORM_FEEDBACK_VARYING_MAX_LENGTH: for (auto& a : p->l.captured) longest = std::max(longest, a.name.size() + 1); *to = GLint(longest); break;
    case GL_TRANSFORM_FEEDBACK_BUFFER_MODE: *to = p->apart ? GL_SEPARATE_ATTRIBS : GL_INTERLEAVED_ATTRIBS; break;
    case GL_GEOMETRY_VERTICES_OUT: case GL_GEOMETRY_INPUT_TYPE: case GL_GEOMETRY_OUTPUT_TYPE: {
        const ShaderObject* g = nullptr;
        for (GLuint a : p->attached) if (auto s = c->share->shaders[a]; s && s->type == GL_GEOMETRY_SHADER) g = s.get();
        if (!g || !p->linked) return c->fail(GL_INVALID_OPERATION);
        const std::string& k = what == GL_GEOMETRY_INPUT_TYPE ? g->parts.from : g->parts.to;
        *to = what == GL_GEOMETRY_VERTICES_OUT ? g->parts.most : k == "points" ? GL_POINTS : k == "lines" ? GL_LINES : k == "lines_adjacency" ? GL_LINES_ADJACENCY : k == "triangles" ? GL_TRIANGLES :
              k == "triangles_adjacency" ? GL_TRIANGLES_ADJACENCY : k == "line_strip" ? GL_LINE_STRIP : GL_TRIANGLE_STRIP;
        break;
    }
    case GL_COMPUTE_WORK_GROUP_SIZE: if (!p->compute) return c->fail(GL_INVALID_OPERATION); std::copy(p->l.group, p->l.group + 3, to); break;
    case GL_PROGRAM_SEPARABLE: case GL_PROGRAM_BINARY_LENGTH: case GL_PROGRAM_BINARY_RETRIEVABLE_HINT: *to = 0; break;
    case GL_ACTIVE_ATOMIC_COUNTER_BUFFERS: *to = GLint(std::count_if(p->l.buffers.begin(), p->l.buffers.end(), [](auto& b) { return b.counters; })); break;
    case GL_ACTIVE_UNIFORM_BLOCKS: *to = GLint(p->l.blocks.size()); break;
    case GL_ACTIVE_UNIFORM_BLOCK_MAX_NAME_LENGTH: for (auto& b : p->l.blocks) longest = std::max(longest, b.name.size() + 1); *to = GLint(longest); break;
    default: c->fail(GL_INVALID_ENUM);
    }
}
void APIENTRY GetActiveUniform(GLuint n, GLuint i, GLsizei room, GLsizei* length, GLint* size, GLenum* type, GLchar* name) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = active(*p);
    if (i >= all.size()) return c->fail(GL_INVALID_VALUE);
    text_of(all[i].name, room, length, name), *size = all[i].count, *type = all[i].type;
}
void APIENTRY GetActiveAttrib(GLuint n, GLuint i, GLsizei room, GLsizei* length, GLint* size, GLenum* type, GLchar* name) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (i >= p->l.attributes.size()) return c->fail(GL_INVALID_VALUE);
    glsl::Type t = p->l.attributes[i].type;
    *size = t.dims.empty() ? 1 : t.dims[0], t.dims.clear(), *type = type_of(t);
    text_of(p->l.attributes[i].name, room, length, name);
}
GLint APIENTRY GetAttribLocation(GLuint n, const GLchar* name) {
    NEED(c) -1;
    Program* p = program(*c, n);
    if (!p) return -1;
    if (!p->linked) return c->fail(GL_INVALID_OPERATION), -1;
    for (auto& a : p->l.attributes) if (a.name == name && a.name.compare(0, 3, "gl_")) return a.location;
    return -1;
}
GLint APIENTRY GetFragDataLocation(GLuint n, const GLchar* name) {
    NEED(c) -1;
    if (Program* p = program(*c, n)) for (auto& o : p->l.outputs) if (o.name == name) return o.location;
    return -1;
}
GLint APIENTRY GetUniformLocation(GLuint n, const GLchar* name) {
    NEED(c) -1;
    Program* p = program(*c, n);
    if (!p) return -1;
    if (!p->linked) return c->fail(GL_INVALID_OPERATION), -1;
    std::string s = name;
    int element = 0;
    auto look = [&](const std::string& s) {
        for (size_t i = 0; i < p->l.leaves.size(); ++i) if (p->l.leaves[i].name == s && p->leaf_at[i] >= 0 && element < p->l.leaves[i].count) return p->leaf_at[i] + element;
        for (size_t i = 0; i < p->l.samplers.size(); ++i) {
            const auto& t = p->l.samplers[i].type;
            if (p->l.samplers[i].name == s && element < (t.dims.empty() ? 1 : t.dims[0])) return p->sampler_at[i] + element;
        }
        for (size_t i = 0; i < p->l.images.size(); ++i) {
            const auto& t = p->l.images[i].type;
            if (p->l.images[i].name == s && element < (t.dims.empty() ? 1 : t.dims[0])) return p->image_at[i] + element;
        }
        return -1;
    };
    if (const int at = look(s); at >= 0) return at;
    if (s.size() < 4 || s.back() != ']') return -1;
    const size_t b = s.rfind('[');
    element = atoi(s.c_str() + b + 1);
    return look(s.substr(0, b));
}

template <typename T>
void set(Program* p, GLint at, GLsizei count, int size, const T* v, bool matrix = false, bool turned = false) {
    NEED(c);
    if (at == -1) return;
    if (!p || at < 0 || size_t(at) >= p->locations.size()) return c->fail(GL_INVALID_OPERATION);
    const auto& l = p->locations[at];
    if (l.sampler >= 0) {
        const int first = p->l.samplers[l.sampler].location + l.element;
        for (int i = 0; i < count && first + i < 16; ++i) p->units[first + i] = int(v[i]);
        return;
    }
    if (l.image >= 0) {
        for (size_t i = 0; i < size_t(count) && l.image + i < p->image_units.size(); ++i) p->image_units[l.image + i] = int(v[i]);
        return;
    }
    if (l.leaf < 0) return c->fail(GL_INVALID_OPERATION);
    const glsl::Leaf& f = p->l.leaves[l.leaf];
    if (f.type.size() != size || (f.type.cols > 1) != matrix) return c->fail(GL_INVALID_OPERATION);
    put(*p, f, l.element, count, v, turned);
}
Program* used() { Context* c = current(); return c ? c->program.get() : nullptr; }

#define UNIFORMS(T, s)                                                                                                            \
    void APIENTRY Uniform1##s(GLint l, T a) { set(used(), l, 1, 1, &a); }                                                         \
    void APIENTRY Uniform2##s(GLint l, T a, T b) { const T v[] = {a, b}; set(used(), l, 1, 2, v); }                               \
    void APIENTRY Uniform3##s(GLint l, T a, T b, T c) { const T v[] = {a, b, c}; set(used(), l, 1, 3, v); }                       \
    void APIENTRY Uniform4##s(GLint l, T a, T b, T c, T d) { const T v[] = {a, b, c, d}; set(used(), l, 1, 4, v); }               \
    void APIENTRY Uniform1##s##v(GLint l, GLsizei n, const T* v) { set(used(), l, n, 1, v); }                                     \
    void APIENTRY Uniform2##s##v(GLint l, GLsizei n, const T* v) { set(used(), l, n, 2, v); }                                     \
    void APIENTRY Uniform3##s##v(GLint l, GLsizei n, const T* v) { set(used(), l, n, 3, v); }                                     \
    void APIENTRY Uniform4##s##v(GLint l, GLsizei n, const T* v) { set(used(), l, n, 4, v); }
UNIFORMS(GLfloat, f)
UNIFORMS(GLint, i)
UNIFORMS(GLuint, ui)
#define MATRIX(name, size) void APIENTRY UniformMatrix##name##fv(GLint l, GLsizei n, GLboolean t, const GLfloat* v) { set(used(), l, n, size, v, true, t); }
MATRIX(2, 4) MATRIX(3, 9) MATRIX(4, 16) MATRIX(2x3, 6) MATRIX(3x2, 6) MATRIX(2x4, 8) MATRIX(4x2, 8) MATRIX(3x4, 12) MATRIX(4x3, 12)
// The same for a program that is named.
Program* named(GLuint n) { Context* c = current(); return c ? program(*c, n) : nullptr; }
#define PROGRAM_UNIFORMS(T, s)                                                                                                        \
    void APIENTRY ProgramUniform1##s(GLuint n, GLint l, T a) { set(named(n), l, 1, 1, &a); }                                      \
    void APIENTRY ProgramUniform2##s(GLuint n, GLint l, T a, T b) { const T v[] = {a, b}; set(named(n), l, 1, 2, v); }            \
    void APIENTRY ProgramUniform3##s(GLuint n, GLint l, T a, T b, T c) { const T v[] = {a, b, c}; set(named(n), l, 1, 3, v); }    \
    void APIENTRY ProgramUniform4##s(GLuint n, GLint l, T a, T b, T c, T d) { const T v[] = {a, b, c, d}; set(named(n), l, 1, 4, v); } \
    void APIENTRY ProgramUniform1##s##v(GLuint p, GLint l, GLsizei n, const T* v) { set(named(p), l, n, 1, v); }                  \
    void APIENTRY ProgramUniform2##s##v(GLuint p, GLint l, GLsizei n, const T* v) { set(named(p), l, n, 2, v); }                  \
    void APIENTRY ProgramUniform3##s##v(GLuint p, GLint l, GLsizei n, const T* v) { set(named(p), l, n, 3, v); }                  \
    void APIENTRY ProgramUniform4##s##v(GLuint p, GLint l, GLsizei n, const T* v) { set(named(p), l, n, 4, v); }
PROGRAM_UNIFORMS(GLfloat, f)
PROGRAM_UNIFORMS(GLint, i)
PROGRAM_UNIFORMS(GLuint, ui)
#define PROGRAM_MATRIX(name, size) void APIENTRY ProgramUniformMatrix##name##fv(GLuint p, GLint l, GLsizei n, GLboolean t, const GLfloat* v) { set(named(p), l, n, size, v, true, t); }
PROGRAM_MATRIX(2, 4) PROGRAM_MATRIX(3, 9) PROGRAM_MATRIX(4, 16) PROGRAM_MATRIX(2x3, 6) PROGRAM_MATRIX(3x2, 6) PROGRAM_MATRIX(2x4, 8) PROGRAM_MATRIX(4x2, 8) PROGRAM_MATRIX(3x4, 12) PROGRAM_MATRIX(4x3, 12)

template <typename T>
void get(GLuint n, GLint at, T* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (at < 0 || size_t(at) >= p->locations.size()) return c->fail(GL_INVALID_OPERATION);
    const auto& l = p->locations[at];
    if (l.sampler >= 0) return void(*to = T(p->units[p->l.samplers[l.sampler].location + l.element]));
    if (l.image >= 0) return void(*to = T(p->image_units[l.image]));
    if (l.leaf < 0) return c->fail(GL_INVALID_OPERATION);
    const glsl::Leaf& f = p->l.leaves[l.leaf];
    for (int col = 0; col < f.type.cols; ++col)
        for (int row = 0; row < f.type.rows; ++row) {
            const u_char* from = p->uniforms.data() + f.offset + l.element * f.stride + col * 16 + row * 4;
            if (f.type.base == Base::Float) { float x; memcpy(&x, from, 4), *to++ = T(x); }
            else { int x; memcpy(&x, from, 4), *to++ = T(x); }
        }
}
void APIENTRY GetUniformfv(GLuint n, GLint at, GLfloat* to) { get(n, at, to); }
void APIENTRY GetUniformiv(GLuint n, GLint at, GLint* to) { get(n, at, to); }

GLuint APIENTRY GetUniformBlockIndex(GLuint n, const GLchar* name) {
    NEED(c) GL_INVALID_INDEX;
    if (Program* p = program(*c, n))
        for (size_t i = 0; i < p->l.blocks.size(); ++i) if (p->l.blocks[i].name == name) return GLuint(i);
    return GL_INVALID_INDEX;
}
void APIENTRY UniformBlockBinding(GLuint n, GLuint i, GLuint binding) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (i >= p->block_binding.size() || binding >= 36) return c->fail(GL_INVALID_VALUE);
    p->block_binding[i] = binding;
}
void APIENTRY GetActiveUniformBlockName(GLuint n, GLuint i, GLsizei room, GLsizei* length, GLchar* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (i >= p->l.blocks.size()) return c->fail(GL_INVALID_VALUE);
    text_of(p->l.blocks[i].name, room, length, to);
}
void APIENTRY GetActiveUniformBlockiv(GLuint n, GLuint i, GLenum what, GLint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (i >= p->l.blocks.size()) return c->fail(GL_INVALID_VALUE);
    std::vector<GLint> inside;
    for (size_t k = 0; k < p->l.leaves.size(); ++k) if (p->l.leaves[k].block == int(i)) inside.push_back(GLint(k));
    switch (what) {
    case GL_UNIFORM_BLOCK_BINDING: *to = p->block_binding[i]; break;
    case GL_UNIFORM_BLOCK_DATA_SIZE: *to = p->l.blocks[i].size; break;
    case GL_UNIFORM_BLOCK_NAME_LENGTH: *to = GLint(p->l.blocks[i].name.size()) + 1; break;
    case GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS: *to = GLint(inside.size()); break;
    case GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES: std::copy(inside.begin(), inside.end(), to); break;
    case GL_UNIFORM_BLOCK_REFERENCED_BY_VERTEX_SHADER: case GL_UNIFORM_BLOCK_REFERENCED_BY_FRAGMENT_SHADER: *to = 1; break;
    case GL_UNIFORM_BLOCK_REFERENCED_BY_GEOMETRY_SHADER: *to = !p->l.geometry.empty(); break;
    case GL_UNIFORM_BLOCK_REFERENCED_BY_COMPUTE_SHADER: *to = bool(p->compute); break;
    default: c->fail(GL_INVALID_ENUM);
    }
}
void APIENTRY GetUniformIndices(GLuint n, GLsizei count, const GLchar* const* names, GLuint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = active(*p);
    for (GLsizei i = 0; i < count; ++i) {
        to[i] = GL_INVALID_INDEX;
        for (size_t k = 0; k < all.size(); ++k) if (all[k].name == names[i] || all[k].name == std::string(names[i]) + "[0]") to[i] = GLuint(k);
    }
}
void APIENTRY GetActiveUniformsiv(GLuint n, GLsizei count, const GLuint* which, GLenum what, GLint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = active(*p);
    for (GLsizei i = 0; i < count; ++i) {
        if (which[i] >= all.size()) return c->fail(GL_INVALID_VALUE);
        const Active& a = all[which[i]];
        const bool in_block = a.leaf && a.leaf->block >= 0;
        switch (what) {
        case GL_UNIFORM_TYPE: to[i] = a.type; break;
        case GL_UNIFORM_SIZE: to[i] = a.count; break;
        case GL_UNIFORM_NAME_LENGTH: to[i] = GLint(a.name.size()) + 1; break;
        case GL_UNIFORM_BLOCK_INDEX: to[i] = in_block ? a.leaf->block : -1; break;
        case GL_UNIFORM_OFFSET: to[i] = in_block ? a.leaf->offset : -1; break;
        case GL_UNIFORM_ARRAY_STRIDE: to[i] = in_block ? a.leaf->array ? a.leaf->stride : 0 : -1; break;
        case GL_UNIFORM_MATRIX_STRIDE: to[i] = in_block ? a.leaf->type.cols > 1 ? 16 : 0 : -1; break;
        case GL_UNIFORM_IS_ROW_MAJOR: to[i] = in_block && a.leaf->row_major; break;
        default: return c->fail(GL_INVALID_ENUM);
        }
    }
}

// OpenGL 4.3's one way to ask for all that a program has.
struct Resource { std::string name; int binding = -1, location = -1, count = 1, size = 0, offset = -1, block = -1, stride = 0, index = -1, matrix = 0; GLenum type = 0; bool row_major = false; std::vector<int> inside; };
std::vector<Resource> resources(const Program& p, GLenum what) {
    std::vector<Resource> all;
    if (!p.linked) return all;
    auto count = [](const glsl::Type& t) { return t.dims.empty() ? 1 : t.dims[0]; };
    auto plain = [](glsl::Type t) { t.dims.clear(); return type_of(t); };
    if (what == GL_UNIFORM) {
        const auto a = active(p);
        for (size_t i = 0; i < a.size(); ++i) {
            Resource r;
            r.name = a[i].name, r.type = a[i].type, r.count = a[i].count;
            const size_t n = p.l.leaves.size(), m = p.l.samplers.size();
            r.location = i < n ? p.leaf_at[i] : i < n + m ? p.sampler_at[i - n] : p.image_at[i - n - m];
            if (a[i].leaf && a[i].leaf->block >= 0) r.block = a[i].leaf->block, r.offset = a[i].leaf->offset, r.stride = a[i].leaf->array ? a[i].leaf->stride : 0, r.matrix = a[i].leaf->type.cols > 1 ? 16 : 0, r.row_major = a[i].leaf->row_major;
            all.push_back(r);
        }
    } else if (what == GL_UNIFORM_BLOCK) {
        for (size_t i = 0; i < p.l.blocks.size(); ++i) {
            Resource r;
            r.name = p.l.blocks[i].name, r.binding = p.block_binding[i], r.size = p.l.blocks[i].size;
            for (size_t k = 0; k < p.l.leaves.size(); ++k) if (p.l.leaves[k].block == int(i)) r.inside.push_back(int(k));
            all.push_back(r);
        }
    } else if (what == GL_SHADER_STORAGE_BLOCK || what == GL_ATOMIC_COUNTER_BUFFER || what == GL_BUFFER_VARIABLE) {
        int variables = 0, blocks = 0;
        for (size_t i = 0; i < p.l.buffers.size(); ++i) {
            const glsl::Block& b = p.l.buffers[i];
            if (b.counters != (what == GL_ATOMIC_COUNTER_BUFFER)) continue;
            Resource r;
            r.name = b.counters ? "" : b.name, r.binding = p.buffer_binding[i], r.size = b.size;
            for (const glsl::Member& m : b.members) {
                r.inside.push_back(variables++);
                if (what != GL_BUFFER_VARIABLE) continue;
                Resource v;
                v.name = (b.instance.empty() ? "" : b.name + ".") + m.name + (m.type.dims.empty() ? "" : "[0]"), v.type = m.type.base == Base::Struct ? 0 : plain(m.type), v.count = count(m.type), v.offset = m.offset, v.block = blocks, v.row_major = m.row_major;
                all.push_back(v);
            }
            ++blocks;
            if (what != GL_BUFFER_VARIABLE) all.push_back(r);
        }
    } else if (what == GL_PROGRAM_INPUT || what == GL_PROGRAM_OUTPUT) {
        for (auto& v : what == GL_PROGRAM_INPUT ? p.l.attributes : p.l.outputs) {
            Resource r;
            r.name = v.name + (v.type.dims.empty() ? "" : "[0]"), r.type = plain(v.type), r.count = count(v.type), r.location = v.location, r.index = what == GL_PROGRAM_OUTPUT ? v.index : -1;
            all.push_back(r);
        }
    } else if (what == GL_TRANSFORM_FEEDBACK_VARYING) {
        for (auto& v : p.l.captured) {
            Resource r;
            r.name = v.name, r.type = plain(v.type), r.count = count(v.type);
            all.push_back(r);
        }
    }
    return all;
}
void APIENTRY GetProgramInterfaceiv(GLuint n, GLenum which, GLenum what, GLint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = resources(*p, which);
    size_t most = 0;
    if (what == GL_ACTIVE_RESOURCES) most = all.size();
    else if (what == GL_MAX_NAME_LENGTH) for (auto& r : all) most = std::max(most, r.name.size() + 1);
    else if (what == GL_MAX_NUM_ACTIVE_VARIABLES) for (auto& r : all) most = std::max(most, r.inside.size());
    else return c->fail(GL_INVALID_ENUM);
    *to = GLint(most);
}
GLuint APIENTRY GetProgramResourceIndex(GLuint n, GLenum which, const GLchar* name) {
    NEED(c) GL_INVALID_INDEX;
    Program* p = program(*c, n);
    if (!p) return GL_INVALID_INDEX;
    const auto all = resources(*p, which);
    for (size_t i = 0; i < all.size(); ++i) if (all[i].name == name || all[i].name == std::string(name) + "[0]") return GLuint(i);
    return GL_INVALID_INDEX;
}
void APIENTRY GetProgramResourceName(GLuint n, GLenum which, GLuint i, GLsizei room, GLsizei* length, GLchar* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = resources(*p, which);
    if (i >= all.size()) return c->fail(GL_INVALID_VALUE);
    text_of(all[i].name, room, length, to);
}
void APIENTRY GetProgramResourceiv(GLuint n, GLenum which, GLuint i, GLsizei count, const GLenum* what, GLsizei room, GLsizei* length, GLint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = resources(*p, which);
    if (i >= all.size()) return c->fail(GL_INVALID_VALUE);
    const Resource& r = all[i];
    std::vector<GLint> v;
    for (GLsizei k = 0; k < count; ++k) switch (what[k]) {
        case GL_NAME_LENGTH: v.push_back(GLint(r.name.size()) + 1); break;
        case GL_TYPE: v.push_back(GLint(r.type)); break;
        case GL_ARRAY_SIZE: v.push_back(r.count); break;
        case GL_OFFSET: v.push_back(r.offset); break;
        case GL_BLOCK_INDEX: v.push_back(r.block); break;
        case GL_ARRAY_STRIDE: case GL_TOP_LEVEL_ARRAY_STRIDE: v.push_back(r.stride); break;
        case GL_TOP_LEVEL_ARRAY_SIZE: v.push_back(1); break;
        case GL_MATRIX_STRIDE: v.push_back(r.matrix); break;
        case GL_IS_ROW_MAJOR: v.push_back(r.row_major); break;
        case GL_ATOMIC_COUNTER_BUFFER_INDEX: v.push_back(-1); break;
        case GL_BUFFER_BINDING: v.push_back(r.binding); break;
        case GL_BUFFER_DATA_SIZE: v.push_back(r.size); break;
        case GL_NUM_ACTIVE_VARIABLES: v.push_back(GLint(r.inside.size())); break;
        case GL_ACTIVE_VARIABLES: v.insert(v.end(), r.inside.begin(), r.inside.end()); break;
        case GL_REFERENCED_BY_VERTEX_SHADER: case GL_REFERENCED_BY_FRAGMENT_SHADER: v.push_back(!p->compute); break;
        case GL_REFERENCED_BY_GEOMETRY_SHADER: v.push_back(!p->l.geometry.empty()); break;
        case GL_REFERENCED_BY_COMPUTE_SHADER: v.push_back(bool(p->compute)); break;
        case GL_REFERENCED_BY_TESS_CONTROL_SHADER: case GL_REFERENCED_BY_TESS_EVALUATION_SHADER: case GL_IS_PER_PATCH: v.push_back(0); break;
        case GL_LOCATION: v.push_back(r.location); break;
        case GL_LOCATION_INDEX: v.push_back(r.index); break;
        default: return c->fail(GL_INVALID_ENUM);
        }
    const GLsizei all_of = std::min(room, GLsizei(v.size()));
    std::copy(v.begin(), v.begin() + all_of, to);
    if (length) *length = all_of;
}
GLint APIENTRY GetProgramResourceLocation(GLuint n, GLenum which, const GLchar* name) {
    if (which == GL_UNIFORM) return GetUniformLocation(n, name);
    if (which == GL_PROGRAM_INPUT) return GetAttribLocation(n, name);
    return which == GL_PROGRAM_OUTPUT ? GetFragDataLocation(n, name) : -1;
}
GLint APIENTRY GetProgramResourceLocationIndex(GLuint n, GLenum, const GLchar* name) {
    NEED(c) -1;
    if (Program* p = program(*c, n)) for (auto& o : p->l.outputs) if (o.name == name) return o.index;
    return -1;
}
void APIENTRY ShaderStorageBlockBinding(GLuint n, GLuint i, GLuint binding) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (binding >= 36) return c->fail(GL_INVALID_VALUE);
    for (size_t k = 0; k < p->l.buffers.size(); ++k)
        if (!p->l.buffers[k].counters && !i--) return void(p->buffer_binding[k] = int(binding));
    c->fail(GL_INVALID_VALUE);
}
void APIENTRY ProgramParameteri(GLuint, GLenum, GLint) {}
void APIENTRY GetProgramBinary(GLuint, GLsizei, GLsizei* length, GLenum*, void*) { NEED(c); if (length) *length = 0; c->fail(GL_INVALID_OPERATION); }
void APIENTRY ProgramBinary(GLuint, GLenum, const void*, GLsizei) { NEED(c); c->fail(GL_INVALID_ENUM); }
void APIENTRY ReleaseShaderCompiler() {}
void APIENTRY GetShaderPrecisionFormat(GLenum, GLenum type, GLint* range, GLint* precision) {
    const bool whole = type >= GL_LOW_INT;
    range[0] = whole ? 31 : 127, range[1] = whole ? 30 : 127, *precision = whole ? 0 : 23;
}

// Before OpenGL 2 shaders and programs were objects of one kind.
void APIENTRY DeleteObjectARB(GLuint n) { NEED(c); c->share->programs.count(n) ? DeleteProgram(n) : DeleteShader(n); }
void APIENTRY GetInfoLogARB(GLuint n, GLsizei room, GLsizei* length, GLchar* to) { NEED(c); c->share->programs.count(n) ? GetProgramInfoLog(n, room, length, to) : GetShaderInfoLog(n, room, length, to); }
void APIENTRY GetObjectParameterivARB(GLuint n, GLenum what, GLint* to) {
    NEED(c);
    const bool p = c->share->programs.count(n) != 0;
    if (what == 0x8B4E) return void(*to = p ? 0x8B40 : 0x8B48);  // OBJECT_TYPE
    p ? GetProgramiv(n, what, to) : GetShaderiv(n, what, to);
}

GLint APIENTRY GetFragDataIndex(GLuint n, const GLchar* name) {
    NEED(c) -1;
    if (Program* p = program(*c, n)) for (auto& o : p->l.outputs) if (o.name == name) return o.index;
    return -1;
}
void APIENTRY GetUniformuiv(GLuint n, GLint at, GLuint* to) { get(n, at, to); }
void APIENTRY GetAttachedShaders(GLuint n, GLsizei room, GLsizei* count, GLuint* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const GLsizei all = std::min(room, GLsizei(p->attached.size()));
    std::copy(p->attached.begin(), p->attached.begin() + all, to);
    if (count) *count = all;
}
void APIENTRY GetActiveUniformName(GLuint n, GLuint i, GLsizei room, GLsizei* length, GLchar* to) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    const auto all = active(*p);
    if (i >= all.size()) return c->fail(GL_INVALID_VALUE);
    text_of(all[i].name, room, length, to);
}
void APIENTRY GetTransformFeedbackVarying(GLuint n, GLuint i, GLsizei room, GLsizei* length, GLsizei* size, GLenum* type, GLchar* name) {
    NEED(c);
    Program* p = program(*c, n);
    if (!p) return;
    if (i >= p->l.captured.size()) return c->fail(GL_INVALID_VALUE);
    glsl::Type t = p->l.captured[i].type;
    *size = t.dims.empty() ? 1 : t.dims[0], t.dims.clear(), *type = type_of(t);
    text_of(p->l.captured[i].name, room, length, name);
}

}  // namespace

// ---- Direct3D's shaders of a program -----------------------------------------------------------

ID3D11ComputeShader* compute_of(Device& d, Program& p, bool swizzled) {
    auto& s = swizzled ? p.compute_turned : p.compute;
    if (s) return s.get();
    std::string errors;
    const std::string first = swizzled ? "#define SWIZZLED\n" : "";
    Com<ID3DBlob> code = compile(first + p.l.compute, "main", "cs_5_0", &errors);
    keep(p.l.compute, "POCKETNT_GL_COMPUTE");
    // Barriers where the compiler does not see that all of a group come to them: OpenGL leaves that to the program.
    // The same for places that several write to.
    std::string with;
    for (const auto& [number, word] : {std::pair{"X3663", "#define OWN_BARRIER\n"}, {"X3694", "#define ANY_WRITER\n"}, {"X3663", "#define OWN_BARRIER\n"}})
        if (!code && errors.find(number) != std::string::npos && with.find(word) == std::string::npos) with += word, errors.clear(), code = compile(first + with + p.l.compute, "main", "cs_5_0", &errors);
    if (!code) return p.log = errors, nullptr;
    if (FAILED(d.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, s.put()))) return p.log = "ERROR: Direct3D does not take the shader\n", nullptr;
    return s.get();
}
Program::Shaders* shaders_of(Device& d, Program& p, bool swizzled) {
    Program::Shaders& s = p.shaders[swizzled];
    if (s.fragment) return &s;
    const std::string first = swizzled ? "#define SWIZZLED\n" : "";
    std::string errors;
    const Com<ID3DBlob> v = compile(first + p.l.vertex, "main", "vs_5_0", &errors);
    const Com<ID3DBlob> g = v && !p.l.geometry.empty() ? compile(first + p.l.geometry, "main", "gs_5_0", &errors) : Com<ID3DBlob>();
    if (!v || (!g && !p.l.geometry.empty())) return p.log = errors, nullptr;
    for (bool derivatives = true;;) {
        const std::string all = first + (p.no_gradients ? "#define NO_GRADIENTS\n" : "") + (derivatives ? "" : "#define NO_DERIVATIVES\n");
        const Com<ID3DBlob> f = compile(all + p.l.fragment, "main", "ps_5_0", &errors);
        if (f) {
            if (FAILED(d.device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, s.vertex.put())) ||
                (g && FAILED(d.device->CreateGeometryShader(g->GetBufferPointer(), g->GetBufferSize(), nullptr, s.geometry.put()))) ||
                FAILED(d.device->CreatePixelShader(f->GetBufferPointer(), f->GetBufferSize(), nullptr, s.fragment.put())))
                return s = {}, p.log = "ERROR: Direct3D does not take the shaders\n", nullptr;
            s.last = g ? g : v;
            if (!p.code) p.code = v;
            return &s;
        }
        // How much something differs from the next pixel, where it was read from an image that is also written: Direct3D does not say.
        if (derivatives && errors.find("X3662") != std::string::npos) { derivatives = false; continue; }
        if (p.no_gradients || errors.find("gradient") == std::string::npos) return p.log = errors, nullptr;
        p.no_gradients = true;
    }
}
ID3D11GeometryShader* widening(Device& d, Program& p, Widen what) {
    if (!p.wide[what]) {
        std::string errors;
        const Com<ID3DBlob> g = compile(what == kPoints ? p.l.points : p.l.lines, "main", "gs_5_0", &errors);
        if (!g || FAILED(d.device->CreateGeometryShader(g->GetBufferPointer(), g->GetBufferSize(), nullptr, p.wide[what].put()))) return say("[pntgl] no wide points or lines: %s", errors.c_str()), nullptr;
    }
    return p.wide[what].get();
}
ID3D11GeometryShader* capturing(Device& d, Program& p, bool swizzled) {
    Program::Shaders& s = p.shaders[swizzled];
    if (s.capture || !s.last) return s.capture.get();
    std::vector<D3D11_SO_DECLARATION_ENTRY> e;
    UINT strides[4] = {}, n = 0;
    for (auto& k : p.l.captured) {
        const UINT slot = p.apart_now ? n++ : 0;
        for (int r = 0; r < k.registers; ++r) e.push_back({0, k.semantic.c_str(), UINT(r), 0, BYTE(k.components), BYTE(slot)});
        strides[slot] += UINT(k.registers * k.components * 4);
    }
    const HRESULT r = d.device->CreateGeometryShaderWithStreamOutput(s.last->GetBufferPointer(), s.last->GetBufferSize(), e.data(), UINT(e.size()), strides, p.apart_now ? n : 1, 0, nullptr, s.capture.put());
    if (FAILED(r)) say("[pntgl] vertices cannot be captured: %08lx", r);
    return s.capture.get();
}

std::shared_ptr<Program> build(const std::string& vertex, const std::string& fragment) {
    ShaderObject v, f;
    v.type = GL_VERTEX_SHADER, f.type = GL_FRAGMENT_SHADER;
    v.parts = glsl::translate(glsl::Stage::Vertex, 150, vertex), f.parts = glsl::translate(glsl::Stage::Fragment, 150, fragment);
    auto p = std::make_shared<Program>();
    if (!v.parts.error.empty() || !f.parts.error.empty()) return say("[pntgl] a shader of our own: %s%s", v.parts.error.c_str(), f.parts.error.c_str()), nullptr;
    if (!(p->linked = link(*p, &v.parts, nullptr, &f.parts))) return say("[pntgl] a program of our own: %s", p->log.c_str()), nullptr;
    return p;
}
void put(Program& p, const glsl::Leaf& f, int count, const float* v) { put(p, f, 0, count, v, false); }

const Entry program_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
#define EACH(s) F(Uniform1##s), F(Uniform2##s), F(Uniform3##s), F(Uniform4##s), F(Uniform1##s##v), F(Uniform2##s##v), F(Uniform3##s##v), F(Uniform4##s##v)
    F(CreateShader), F(CreateProgram), F(DeleteShader), F(DeleteProgram), F(IsShader), F(IsProgram), F(ShaderSource), F(CompileShader), F(GetShaderiv), F(GetShaderInfoLog),
    F(GetProgramInfoLog), F(GetShaderSource), F(AttachShader), F(DetachShader), F(BindAttribLocation), F(BindFragDataLocation), F(LinkProgram), F(ValidateProgram), {"glUseProgram", reinterpret_cast<PROC>(Listed<UseProgram>::f)},
    F(GetProgramiv), F(GetActiveUniform), F(GetActiveAttrib), F(GetAttribLocation), F(GetFragDataLocation), F(GetUniformLocation), EACH(f), EACH(i), EACH(ui), F(UniformMatrix2fv),
    F(UniformMatrix3fv), F(UniformMatrix4fv), F(UniformMatrix2x3fv), F(UniformMatrix3x2fv), F(UniformMatrix2x4fv), F(UniformMatrix4x2fv), F(UniformMatrix3x4fv), F(UniformMatrix4x3fv),
    F(GetUniformfv), F(GetUniformiv), F(GetUniformuiv), F(GetAttachedShaders), F(GetActiveUniformName), F(TransformFeedbackVaryings), F(GetTransformFeedbackVarying), F(BindFragDataLocationIndexed), F(GetFragDataIndex), F(GetUniformBlockIndex), F(UniformBlockBinding), F(GetActiveUniformBlockName), F(GetActiveUniformBlockiv), F(GetUniformIndices), F(GetActiveUniformsiv),
#undef EACH
#define EACH(s) F(ProgramUniform1##s), F(ProgramUniform2##s), F(ProgramUniform3##s), F(ProgramUniform4##s), F(ProgramUniform1##s##v), F(ProgramUniform2##s##v), F(ProgramUniform3##s##v), F(ProgramUniform4##s##v)
    EACH(f), EACH(i), EACH(ui), F(ProgramUniformMatrix2fv), F(ProgramUniformMatrix3fv), F(ProgramUniformMatrix4fv), F(ProgramUniformMatrix2x3fv), F(ProgramUniformMatrix3x2fv), F(ProgramUniformMatrix2x4fv), F(ProgramUniformMatrix4x2fv),
    F(ProgramUniformMatrix3x4fv), F(ProgramUniformMatrix4x3fv), F(GetProgramInterfaceiv), F(GetProgramResourceIndex), F(GetProgramResourceName), F(GetProgramResourceiv), F(GetProgramResourceLocation), F(GetProgramResourceLocationIndex),
    F(ShaderStorageBlockBinding), F(ProgramParameteri), F(GetProgramBinary), F(ProgramBinary), F(ReleaseShaderCompiler), F(GetShaderPrecisionFormat),
#undef EACH
    F(DeleteObjectARB), F(GetInfoLogARB), F(GetObjectParameterivARB), {"glCreateShaderObjectARB", reinterpret_cast<PROC>(CreateShader)}, {"glCreateProgramObjectARB", reinterpret_cast<PROC>(CreateProgram)},
    {"glAttachObjectARB", reinterpret_cast<PROC>(AttachShader)}, {"glDetachObjectARB", reinterpret_cast<PROC>(DetachShader)}, {"glUseProgramObjectARB", reinterpret_cast<PROC>(Listed<UseProgram>::f)},
#undef F
    {}};

}  // namespace gl
