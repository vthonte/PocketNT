// OpenGL's functions: state, clearing, reading back.
#include "gl.hpp"

#include <string.h>

#include <algorithm>
#include <utility>

namespace gl {
namespace {

void APIENTRY Enable(GLenum what) { NEED(c); if (!sets_unit(*c, what, 1)) c->on[what] = true; if (what == GL_SCISSOR_TEST) for (auto& p : c->ports) p.cuts = true; if (what == GL_BLEND) for (bool& b : c->no_blend) b = false; }
void APIENTRY Disable(GLenum what) { NEED(c); if (!sets_unit(*c, what, 0)) c->on[what] = false; if (what == GL_SCISSOR_TEST) for (auto& p : c->ports) p.cuts = false; }
GLboolean APIENTRY IsEnabled(GLenum what) { NEED(c) 0; return sets_unit(*c, what, -1) || c->enabled(what); }
GLenum APIENTRY GetError() { NEED(c) GL_INVALID_OPERATION; return std::exchange(c->error, GLenum(GL_NO_ERROR)); }

void APIENTRY ClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) {
    NEED(c);
    const float v[] = {r, g, b, a};
    for (int i = 0; i < 4; ++i) c->clear_color[i] = std::clamp(v[i], 0.f, 1.f);
}
void APIENTRY ClearDepth(GLclampd v) { NEED(c); c->clear_depth = float(std::clamp(v, 0., 1.)); }
void APIENTRY ClearStencil(GLint v) { NEED(c); c->clear_stencil = u_char(v); }
void APIENTRY ColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
    NEED(c);
    for (auto& m : c->color_mask) m[0] = r, m[1] = g, m[2] = b, m[3] = a;
}
void APIENTRY ColorMaski(GLuint i, GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
    NEED(c);
    if (i >= 8) return c->fail(GL_INVALID_VALUE);
    bool* m = c->color_mask[i];
    m[0] = r, m[1] = g, m[2] = b, m[3] = a;
}
void each(GLenum what, GLuint i, bool on) {
    NEED(c);
    if (what == GL_SCISSOR_TEST) return i < 16 ? void((c->ports[i].cuts = on, i ? void() : void(c->on[what] = on))) : c->fail(GL_INVALID_VALUE);
    if (what != GL_BLEND) return c->fail(GL_INVALID_ENUM);
    if (i >= 8) return c->fail(GL_INVALID_VALUE);
    if (!c->enabled(GL_BLEND)) for (bool& b : c->no_blend) b = true;
    c->on[GL_BLEND] = true, c->no_blend[i] = !on;
    c->on[GL_BLEND] = std::count(c->no_blend, c->no_blend + 8, false) != 0;
}
void APIENTRY Enablei(GLenum what, GLuint i) { each(what, i, true); }
void APIENTRY Disablei(GLenum what, GLuint i) { each(what, i, false); }
GLboolean APIENTRY IsEnabledi(GLenum what, GLuint i) { NEED(c) 0; return what == GL_BLEND ? i < 8 && c->enabled(GL_BLEND) && !c->no_blend[i] : IsEnabled(what); }
void APIENTRY DepthMask(GLboolean v) { NEED(c); c->depth_mask = v; }

void place(int* to, GLint x, GLint y, GLsizei w, GLsizei h) {
    NEED(c);
    if (w < 0 || h < 0) return c->fail(GL_INVALID_VALUE);
    to[0] = x, to[1] = y, to[2] = w, to[3] = h;
}
void APIENTRY Viewport(GLint x, GLint y, GLsizei w, GLsizei h) { NEED(c); place(c->viewport, x, y, w, h), c->many_ports = false; }
void APIENTRY Scissor(GLint x, GLint y, GLsizei w, GLsizei h) {
    NEED(c);
    place(c->scissor, x, y, w, h);
    for (auto& p : c->ports) std::copy(c->scissor, c->scissor + 4, p.cut);
}

void APIENTRY Flush() {
    NEED(c);
    Device& d = *Device::get();
    Lock l(d);
    if (!formats[c->format - 1].twice) c->surface->present(d);  // with one buffer this is when it shows
    d.context->Flush();
}
void APIENTRY Finish() {
    Flush();
    Lock l(*Device::get());
    Buffer::arrived(*Device::get());
}

const char* const extensions[] = {
    "GL_ARB_multitexture", "GL_ARB_texture_env_add", "GL_ARB_texture_env_combine", "GL_EXT_texture_env_combine", "GL_ARB_texture_env_dot3", "GL_ARB_texture_cube_map",
    "GL_ARB_shader_objects", "GL_ARB_vertex_shader", "GL_ARB_fragment_shader", "GL_ARB_shading_language_100", "GL_EXT_bgra", "GL_EXT_blend_minmax", "GL_EXT_blend_color", "GL_EXT_blend_func_separate",
    "GL_EXT_secondary_color", "GL_EXT_fog_coord", "GL_EXT_packed_depth_stencil", "GL_EXT_texture3D", "GL_EXT_texture_edge_clamp", "GL_EXT_stencil_wrap", "GL_ARB_vertex_buffer_object", "GL_ARB_vertex_array_object", "GL_ARB_framebuffer_object", "GL_EXT_framebuffer_object", "GL_EXT_framebuffer_blit", "GL_ARB_texture_non_power_of_two",
    "GL_ARB_texture_float", "GL_ARB_texture_rg", "GL_ARB_texture_storage", "GL_ARB_texture_rectangle", "GL_ARB_texture_buffer_object", "GL_ARB_depth_texture", "GL_ARB_depth_buffer_float",
    "GL_EXT_texture_compression_s3tc", "GL_ARB_texture_compression_rgtc", "GL_ARB_texture_compression_bptc", "GL_EXT_texture_filter_anisotropic", "GL_EXT_texture_sRGB", "GL_EXT_texture_array",
    "GL_ARB_framebuffer_sRGB", "GL_ARB_half_float_vertex", "GL_ARB_half_float_pixel", "GL_ARB_pixel_buffer_object", "GL_ARB_map_buffer_range", "GL_ARB_copy_buffer", "GL_ARB_uniform_buffer_object",
    "GL_ARB_draw_buffers", "GL_ARB_draw_instanced", "GL_ARB_instanced_arrays", "GL_ARB_draw_elements_base_vertex", "GL_ARB_sampler_objects", "GL_ARB_sync", "GL_ARB_occlusion_query", "GL_ARB_occlusion_query2",
    "GL_ARB_timer_query", "GL_ARB_blend_func_extended", "GL_ARB_texture_swizzle", "GL_EXT_texture_swizzle", "GL_ARB_texture_multisample", "GL_ARB_point_sprite", "GL_ARB_seamless_cube_map", "GL_ARB_explicit_attrib_location", "GL_ARB_explicit_uniform_location", "GL_ARB_compute_shader", "GL_ARB_shader_storage_buffer_object", "GL_ARB_shader_image_load_store", "GL_ARB_shader_image_size", "GL_ARB_shader_atomic_counters",
    "GL_ARB_shading_language_420pack", "GL_ARB_shading_language_packing", "GL_ARB_shader_bit_encoding", "GL_ARB_gpu_shader5", "GL_ARB_texture_gather", "GL_ARB_texture_query_levels", "GL_ARB_texture_query_lod", "GL_ARB_draw_indirect", "GL_ARB_multi_draw_indirect",
    "GL_ARB_base_instance", "GL_ARB_shader_draw_parameters", "GL_ARB_draw_buffers_blend", "GL_ARB_viewport_array", "GL_ARB_fragment_layer_viewport", "GL_ARB_clip_control", "GL_ARB_texture_view", "GL_ARB_stencil_texturing", "GL_ARB_texture_buffer_range",
    "GL_ARB_texture_storage_multisample", "GL_ARB_texture_cube_map_array", "GL_ARB_copy_image", "GL_ARB_clear_buffer_object", "GL_ARB_program_interface_query", "GL_ARB_vertex_attrib_binding", "GL_ARB_framebuffer_no_attachments", "GL_ARB_invalidate_subdata",
    "GL_ARB_ES2_compatibility", "GL_ARB_arrays_of_arrays", "GL_ARB_map_buffer_alignment", "GL_KHR_debug", "GL_ARB_vertex_type_2_10_10_10_rev", "GL_ARB_depth_clamp", "GL_EXT_texture_mirror_clamp",
    "GL_ARB_buffer_storage" /* the last: see below */};
// Lasting maps cost something, and are said to be there only where the newest was asked for.
int extension_count(const Context& c) { return int(sizeof extensions / sizeof *extensions) - (c.major > 3 ? 0 : 1); }

const GLubyte* APIENTRY GetString(GLenum what) {
    NEED(c) nullptr;
    static const std::string name = Device::get()->name + " (Direct3D 11)";
    static const std::string both[2] = {[&] { std::string s; for (int i = 0; i < int(sizeof extensions / sizeof *extensions) - 1; ++i) s += i ? " " : "", s += extensions[i]; return s; }(), both[0] + " " + extensions[sizeof extensions / sizeof *extensions - 1]};
    const std::string& all = both[c->major > 3];
    const char* s = nullptr;
    switch (what) {
    case GL_VENDOR: s = "PocketNT"; break;
    case GL_RENDERER: s = name.c_str(); break;
    case GL_VERSION: s = c->major > 3 ? "4.3.0 PocketNT" : "3.3.0 PocketNT"; break;
    case GL_SHADING_LANGUAGE_VERSION: s = c->major > 3 ? "4.30 PocketNT" : "3.30 PocketNT"; break;
    case GL_EXTENSIONS: if (c->core) c->fail(GL_INVALID_ENUM); else s = all.c_str(); break;
    default: c->fail(GL_INVALID_ENUM);
    }
    return reinterpret_cast<const GLubyte*>(s);
}

GLuint name_of(Context& c, const std::shared_ptr<Buffer>& b) {
    if (b) for (auto& [n, x] : c.share->buffers) if (x == b) return n;
    return 0;
}
// Values of the state, as numbers. How many there are, or 0.
int value(Context& c, GLenum what, double* v) {
    auto four = [&](const auto* from) { return std::copy(from, from + 4, v), 4; };
    const Format& f = formats[c.format - 1];
    switch (what) {
    case GL_VIEWPORT: return four(c.viewport);
    case GL_SCISSOR_BOX: return four(c.scissor);
    case GL_COLOR_CLEAR_VALUE: return four(c.clear_color);
    case GL_COLOR_WRITEMASK: return four(c.color_mask[0]);
    case GL_DEPTH_CLEAR_VALUE: return *v = c.clear_depth, 1;
    case GL_STENCIL_CLEAR_VALUE: return *v = c.clear_stencil, 1;
    case GL_DEPTH_WRITEMASK: return *v = c.depth_mask, 1;
    case GL_MAJOR_VERSION: return *v = c.major, 1;
    case GL_MINOR_VERSION: return *v = c.minor, 1;
    case GL_MAX_COMPUTE_UNIFORM_BLOCKS: return *v = 12, 1;
    case GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS: return *v = 16, 1;
    case GL_MAX_COMPUTE_UNIFORM_COMPONENTS: return *v = 16384, 1;
    case GL_MAX_COMBINED_COMPUTE_UNIFORM_COMPONENTS: return *v = 16384 + 12 * 16384, 1;
    case GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS: return *v = 1024, 1;
    case GL_MAX_COMPUTE_SHARED_MEMORY_SIZE: return *v = 32768, 1;
    case GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS: case GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS: case GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS: case GL_MAX_GEOMETRY_SHADER_STORAGE_BLOCKS: return *v = 16, 1;
    case GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS: case GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS: case GL_MAX_PATCH_VERTICES: case GL_MAX_TESS_GEN_LEVEL: return *v = 0, 1;
    case GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS: case GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS: return *v = 36, 1;
    case GL_MAX_SHADER_STORAGE_BLOCK_SIZE: return *v = 1 << 27, 1;
    case GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT: case GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT: return *v = 256, 1;
    case GL_MAX_COMBINED_SHADER_OUTPUT_RESOURCES: return *v = 64, 1;
    case GL_MAX_IMAGE_UNITS: case GL_MAX_COMPUTE_IMAGE_UNIFORMS: case GL_MAX_FRAGMENT_IMAGE_UNIFORMS: case GL_MAX_VERTEX_IMAGE_UNIFORMS: case GL_MAX_COMBINED_IMAGE_UNIFORMS: return *v = 8, 1;
    case GL_MAX_GEOMETRY_IMAGE_UNIFORMS: case GL_MAX_TESS_CONTROL_IMAGE_UNIFORMS: case GL_MAX_TESS_EVALUATION_IMAGE_UNIFORMS: case GL_MAX_IMAGE_SAMPLES: return *v = 0, 1;
    case GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS: case GL_MAX_COMPUTE_ATOMIC_COUNTER_BUFFERS: case GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS: case GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS: return *v = 8, 1;
    case GL_MAX_COMPUTE_ATOMIC_COUNTERS: case GL_MAX_FRAGMENT_ATOMIC_COUNTERS: case GL_MAX_COMBINED_ATOMIC_COUNTERS: return *v = 1024, 1;
    case GL_MAX_ATOMIC_COUNTER_BUFFER_SIZE: return *v = 4096, 1;
    case GL_MAX_VIEWPORTS: return *v = 16, 1;
    case GL_VIEWPORT_BOUNDS_RANGE: return v[0] = -32768, v[1] = 32767, 2;
    case GL_VIEWPORT_SUBPIXEL_BITS: return *v = 8, 1;
    case GL_LAYER_PROVOKING_VERTEX: case GL_VIEWPORT_INDEX_PROVOKING_VERTEX: return *v = GL_LAST_VERTEX_CONVENTION, 1;
    case GL_MAX_UNIFORM_LOCATIONS: return *v = 1024, 1;
    case GL_MAX_VERTEX_ATTRIB_BINDINGS: return *v = 16, 1;
    case GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET: return *v = 2047, 1;
    case GL_MAX_FRAMEBUFFER_WIDTH: case GL_MAX_FRAMEBUFFER_HEIGHT: return *v = 16384, 1;
    case GL_MAX_FRAMEBUFFER_LAYERS: return *v = 2048, 1;
    case GL_MAX_FRAMEBUFFER_SAMPLES: return *v = 4, 1;
    case GL_MAX_ELEMENT_INDEX: return *v = 4294967295., 1;
    case GL_MAX_VERTEX_UNIFORM_VECTORS: case GL_MAX_FRAGMENT_UNIFORM_VECTORS: return *v = 4096, 1;
    case GL_MAX_VARYING_VECTORS: return *v = 16, 1;
    case GL_MIN_PROGRAM_TEXTURE_GATHER_OFFSET: return *v = -8, 1;
    case GL_MAX_PROGRAM_TEXTURE_GATHER_OFFSET: return *v = 7, 1;
    case GL_MAX_GEOMETRY_SHADER_INVOCATIONS: return *v = 32, 1;
    case GL_MAX_VERTEX_STREAMS: return *v = 1, 1;
    case GL_MIN_FRAGMENT_INTERPOLATION_OFFSET: return *v = -0.5, 1;
    case GL_MAX_FRAGMENT_INTERPOLATION_OFFSET: return *v = 0.4375, 1;
    case GL_MAX_DEBUG_MESSAGE_LENGTH: return *v = 1024, 1;
    case GL_MAX_DEBUG_LOGGED_MESSAGES: case GL_MAX_DEBUG_GROUP_STACK_DEPTH: return *v = 64, 1;
    case GL_MAX_LABEL_LENGTH: return *v = 256, 1;
    case GL_DEBUG_LOGGED_MESSAGES: return *v = 0, 1;
    case GL_DEBUG_GROUP_STACK_DEPTH: return *v = 1, 1;
    case GL_CLIP_ORIGIN: return *v = c.upper_left ? GL_UPPER_LEFT : GL_LOWER_LEFT, 1;
    case GL_CLIP_DEPTH_MODE: return *v = c.zero_to_one ? GL_ZERO_TO_ONE : GL_NEGATIVE_ONE_TO_ONE, 1;
    case GL_SHADER_COMPILER: return *v = 1, 1;
    case GL_NUM_SHADING_LANGUAGE_VERSIONS: return *v = 0, 1;
    case GL_SHADER_STORAGE_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_SHADER_STORAGE_BUFFER]), 1;
    case GL_DRAW_INDIRECT_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_DRAW_INDIRECT_BUFFER]), 1;
    case GL_DISPATCH_INDIRECT_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_DISPATCH_INDIRECT_BUFFER]), 1;
    case GL_MAX_GEOMETRY_TEXTURE_IMAGE_UNITS: return *v = 16, 1;
    case GL_MAX_GEOMETRY_UNIFORM_BLOCKS: return *v = 12, 1;
    case GL_MAX_GEOMETRY_UNIFORM_COMPONENTS: return *v = 16384, 1;
    case GL_MAX_GEOMETRY_INPUT_COMPONENTS: return *v = 64, 1;
    case GL_MAX_GEOMETRY_OUTPUT_COMPONENTS: return *v = 128, 1;
    case GL_MAX_GEOMETRY_OUTPUT_VERTICES: return *v = 256, 1;
    case GL_MAX_GEOMETRY_TOTAL_OUTPUT_COMPONENTS: return *v = 1024, 1;
    case GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS: return *v = 64, 1;
    case GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS: case GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS: return *v = 4, 1;
    case GL_MAX_DUAL_SOURCE_DRAW_BUFFERS: case GL_MAX_SAMPLE_MASK_WORDS: return *v = 1, 1;
    case GL_MAX_CLIP_DISTANCES: return *v = 8, 1;
    case GL_MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS: case GL_MAX_COMBINED_GEOMETRY_UNIFORM_COMPONENTS: case GL_MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS: return *v = 16384 + 12 * 16384, 1;
    case GL_MIN_PROGRAM_TEXEL_OFFSET: return *v = -8, 1;
    case GL_MAX_PROGRAM_TEXEL_OFFSET: return *v = 7, 1;
    case GL_TRANSFORM_FEEDBACK_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_TRANSFORM_FEEDBACK_BUFFER]), 1;
    case GL_POINT_FADE_THRESHOLD_SIZE: return *v = 1, 1;
    case GL_POINT_SPRITE_COORD_ORIGIN: return *v = GL_UPPER_LEFT, 1;
    case GL_PRIMITIVE_RESTART_INDEX: return *v = c.restart, 1;
    case GL_NUM_EXTENSIONS: return *v = extension_count(c), 1;
    case GL_CURRENT_PROGRAM: return *v = c.program_name, 1;
    case GL_VERTEX_ARRAY_BINDING: return *v = c.array_name, 1;
    case GL_MAX_VERTEX_ATTRIBS: case GL_MAX_TEXTURE_IMAGE_UNITS: case GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS: return *v = 16, 1;
    case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: return *v = 32, 1;
    case GL_MAX_UNIFORM_BLOCK_SIZE: return *v = 65536, 1;
    case GL_MAX_UNIFORM_BUFFER_BINDINGS: return *v = 36, 1;
    case GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT: return *v = 256, 1;
    case GL_DOUBLEBUFFER: return *v = f.twice, 1;
    case GL_RED_BITS: case GL_GREEN_BITS: case GL_BLUE_BITS: case GL_ALPHA_BITS: return *v = 8, 1;
    case GL_DEPTH_BITS: return *v = f.depth, 1;
    case GL_STENCIL_BITS: return *v = f.stencil, 1;
    case GL_MAX_TEXTURE_SIZE: return *v = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, 1;
    case GL_MAX_VIEWPORT_DIMS: return v[0] = v[1] = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION, 2;
#define STORE(name, field) case GL_PACK_##name: return *v = c.pack.field, 1; case GL_UNPACK_##name: return *v = c.unpack.field, 1;
    STORE(ALIGNMENT, alignment) STORE(ROW_LENGTH, row) STORE(IMAGE_HEIGHT, height) STORE(SKIP_PIXELS, skip_pixels) STORE(SKIP_ROWS, skip_rows) STORE(SKIP_IMAGES, skip_images)
#undef STORE
    case GL_ACTIVE_TEXTURE: return *v = GL_TEXTURE0 + c.unit, 1;
    case GL_SAMPLER_BINDING: return *v = c.units[c.unit].sampler_name, 1;
    case GL_DRAW_FRAMEBUFFER_BINDING: return *v = c.draw_name, 1;
    case GL_READ_FRAMEBUFFER_BINDING: return *v = c.read_name, 1;
    case GL_RENDERBUFFER_BINDING: return *v = c.renderbuffer_name, 1;
    case GL_ARRAY_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_ARRAY_BUFFER]), 1;
    case GL_ELEMENT_ARRAY_BUFFER_BINDING: return *v = name_of(c, c.array->elements), 1;
    case GL_UNIFORM_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_UNIFORM_BUFFER]), 1;
    case GL_PIXEL_PACK_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_PIXEL_PACK_BUFFER]), 1;
    case GL_PIXEL_UNPACK_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_PIXEL_UNPACK_BUFFER]), 1;
    case GL_COPY_READ_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_COPY_READ_BUFFER]), 1;
    case GL_COPY_WRITE_BUFFER_BINDING: return *v = name_of(c, c.bound[GL_COPY_WRITE_BUFFER]), 1;
    case GL_DRAW_BUFFER: return *v = c.draw_to ? c.draw_to->draw[0] : c.window_draw, 1;
    case GL_READ_BUFFER: return *v = c.read_from ? c.read_from->read : c.window_read, 1;
    case GL_MAX_3D_TEXTURE_SIZE: case GL_MAX_ARRAY_TEXTURE_LAYERS: return *v = 2048, 1;
    case GL_MAX_CUBE_MAP_TEXTURE_SIZE: case GL_MAX_RECTANGLE_TEXTURE_SIZE: case GL_MAX_RENDERBUFFER_SIZE: return *v = 16384, 1;
    case GL_MAX_TEXTURE_BUFFER_SIZE: return *v = 1 << 27, 1;
    case GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT: return *v = 16, 1;
    case GL_MAX_TEXTURE_LOD_BIAS: return *v = 15, 1;
    case GL_MAX_SAMPLES: case GL_MAX_COLOR_TEXTURE_SAMPLES: case GL_MAX_DEPTH_TEXTURE_SAMPLES: return *v = 4, 1;
    case GL_MAX_INTEGER_SAMPLES: return *v = 1, 1;
    case GL_MAX_DRAW_BUFFERS: case GL_MAX_COLOR_ATTACHMENTS: return *v = 8, 1;
    case GL_MAX_VERTEX_UNIFORM_BLOCKS: case GL_MAX_FRAGMENT_UNIFORM_BLOCKS: return *v = 12, 1;
    case GL_MAX_COMBINED_UNIFORM_BLOCKS: return *v = 36, 1;
    case GL_MAX_VERTEX_UNIFORM_COMPONENTS: case GL_MAX_FRAGMENT_UNIFORM_COMPONENTS: return *v = 16384, 1;
    case GL_MAX_VERTEX_OUTPUT_COMPONENTS: case GL_MAX_FRAGMENT_INPUT_COMPONENTS: case GL_MAX_VARYING_COMPONENTS: return *v = 64, 1;
    case GL_MAX_ELEMENTS_VERTICES: case GL_MAX_ELEMENTS_INDICES: return *v = 1 << 20, 1;
    case GL_NUM_COMPRESSED_TEXTURE_FORMATS: return *v = 0, 1;
    case GL_NUM_SHADER_BINARY_FORMATS: case GL_NUM_PROGRAM_BINARY_FORMATS: return *v = 0, 1;
    case GL_CONTEXT_FLAGS: return *v = 0, 1;
    case GL_CONTEXT_PROFILE_MASK: return *v = c.core ? GL_CONTEXT_CORE_PROFILE_BIT : GL_CONTEXT_COMPATIBILITY_PROFILE_BIT, 1;
    case GL_SAMPLES: case GL_SAMPLE_BUFFERS: case GL_SUBPIXEL_BITS: return *v = what == GL_SUBPIXEL_BITS ? 8 : 0, 1;
    case GL_STEREO: return *v = 0, 1;
    case GL_BLEND_SRC_RGB: case GL_BLEND_SRC: return *v = c.blend_src, 1;
    case GL_BLEND_DST_RGB: case GL_BLEND_DST: return *v = c.blend_dst, 1;
    case GL_BLEND_SRC_ALPHA: return *v = c.blend_src_alpha, 1;
    case GL_BLEND_DST_ALPHA: return *v = c.blend_dst_alpha, 1;
    case GL_BLEND_EQUATION_RGB: return *v = c.blend_op, 1;
    case GL_BLEND_EQUATION_ALPHA: return *v = c.blend_op_alpha, 1;
    case GL_BLEND_COLOR: return four(c.blend_color);
    case GL_DEPTH_FUNC: return *v = c.depth_func, 1;
    case GL_DEPTH_RANGE: return v[0] = c.depth_range[0], v[1] = c.depth_range[1], 2;
    case GL_CULL_FACE_MODE: return *v = c.cull, 1;
    case GL_FRONT_FACE: return *v = c.front, 1;
    case GL_POLYGON_MODE: return v[0] = v[1] = c.polygon, 2;
    case GL_POLYGON_OFFSET_FACTOR: return *v = c.offset_factor, 1;
    case GL_POLYGON_OFFSET_UNITS: return *v = c.offset_units, 1;
    case GL_LINE_WIDTH: return *v = c.line_width, 1;
    case GL_POINT_SIZE: return *v = c.point_size, 1;
    case GL_LINE_WIDTH_GRANULARITY: case GL_POINT_SIZE_GRANULARITY: return *v = 1, 1;
    case GL_ALIASED_LINE_WIDTH_RANGE: case GL_SMOOTH_LINE_WIDTH_RANGE: case GL_ALIASED_POINT_SIZE_RANGE: case GL_SMOOTH_POINT_SIZE_RANGE: return v[0] = 1, v[1] = what == GL_ALIASED_LINE_WIDTH_RANGE || what == GL_SMOOTH_LINE_WIDTH_RANGE ? 16 : 256, 2;
#define SIDE(name, i) case GL_STENCIL_##name##FUNC: return *v = c.stencil[i].func, 1; case GL_STENCIL_##name##REF: return *v = c.stencil[i].ref, 1; \
    case GL_STENCIL_##name##VALUE_MASK: return *v = c.stencil[i].mask, 1; case GL_STENCIL_##name##WRITEMASK: return *v = c.stencil[i].write, 1; \
    case GL_STENCIL_##name##FAIL: return *v = c.stencil[i].fail, 1; case GL_STENCIL_##name##PASS_DEPTH_FAIL: return *v = c.stencil[i].depth_fail, 1; \
    case GL_STENCIL_##name##PASS_DEPTH_PASS: return *v = c.stencil[i].pass, 1;
    SIDE(, 0) SIDE(BACK_, 1)
#undef SIDE
    }
    static const struct { GLenum what; int slot; } textures[] = {{GL_TEXTURE_BINDING_1D, 0}, {GL_TEXTURE_BINDING_2D, 1}, {GL_TEXTURE_BINDING_3D, 2}, {GL_TEXTURE_BINDING_CUBE_MAP, 3}, {GL_TEXTURE_BINDING_1D_ARRAY, 4},
        {GL_TEXTURE_BINDING_2D_ARRAY, 5}, {GL_TEXTURE_BINDING_RECTANGLE, 6}, {GL_TEXTURE_BINDING_BUFFER, 7}, {GL_TEXTURE_BINDING_2D_MULTISAMPLE, 8}, {GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY, 9}};
    for (auto& t : textures) if (t.what == what) return *v = c.units[c.unit].name[t.slot], 1;
    if (const int n = old_value(c, what, v)) return n;
    if (auto i = c.on.find(what); i != c.on.end()) return *v = i->second, 1;
    say("[pntgl] glGet: %04x is not known", what);
    return c.fail(GL_INVALID_ENUM), 0;
}
template <typename T>
void get(GLenum what, T* to) {
    NEED(c);
    double v[16];
    const int n = value(*c, what, v);
    for (int i = 0; i < n; ++i) to[i] = T(v[i]);
}
void APIENTRY GetIntegerv(GLenum what, GLint* to) { get(what, to); }
void APIENTRY GetFloatv(GLenum what, GLfloat* to) { get(what, to); }
void APIENTRY GetDoublev(GLenum what, GLdouble* to) { get(what, to); }
void APIENTRY GetBooleanv(GLenum what, GLboolean* to) {
    NEED(c);
    double v[16];
    const int n = value(*c, what, v);
    for (int i = 0; i < n; ++i) to[i] = v[i] != 0;
}

void APIENTRY BlendFuncSeparate(GLenum s, GLenum d, GLenum sa, GLenum da) { NEED(c); c->blend_src = s, c->blend_dst = d, c->blend_src_alpha = sa, c->blend_dst_alpha = da; for (auto& b : c->blends) b.src = s, b.dst = d, b.src_alpha = sa, b.dst_alpha = da; }
void APIENTRY BlendFunc(GLenum s, GLenum d) { BlendFuncSeparate(s, d, s, d); }
void APIENTRY BlendEquationSeparate(GLenum a, GLenum b) { NEED(c); c->blend_op = a, c->blend_op_alpha = b; for (auto& e : c->blends) e.op = a, e.op_alpha = b; }
void APIENTRY BlendEquation(GLenum a) { BlendEquationSeparate(a, a); }
void APIENTRY BlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { NEED(c); c->blend_color[0] = r, c->blend_color[1] = g, c->blend_color[2] = b, c->blend_color[3] = a; }
void APIENTRY DepthFunc(GLenum f) { NEED(c); c->depth_func = f; }
void APIENTRY DepthRange(GLclampd a, GLclampd b) { NEED(c); c->depth_range[0] = std::clamp(a, 0., 1.), c->depth_range[1] = std::clamp(b, 0., 1.); }
void APIENTRY DepthRangef(GLfloat a, GLfloat b) { DepthRange(a, b); }
void APIENTRY ClearDepthf(GLfloat v) { ClearDepth(v); }
template <typename F>
void sides(GLenum side, F f) {
    NEED(c);
    if (side != GL_FRONT && side != GL_BACK && side != GL_FRONT_AND_BACK) return c->fail(GL_INVALID_ENUM);
    if (side != GL_BACK) f(c->stencil[0]);
    if (side != GL_FRONT) f(c->stencil[1]);
}
void APIENTRY StencilFuncSeparate(GLenum side, GLenum f, GLint ref, GLuint mask) { sides(side, [&](auto& s) { s.func = f, s.ref = ref, s.mask = mask; }); }
void APIENTRY StencilFunc(GLenum f, GLint ref, GLuint mask) { StencilFuncSeparate(GL_FRONT_AND_BACK, f, ref, mask); }
void APIENTRY StencilOpSeparate(GLenum side, GLenum a, GLenum b, GLenum d) { sides(side, [&](auto& s) { s.fail = a, s.depth_fail = b, s.pass = d; }); }
void APIENTRY StencilOp(GLenum a, GLenum b, GLenum d) { StencilOpSeparate(GL_FRONT_AND_BACK, a, b, d); }
void APIENTRY StencilMaskSeparate(GLenum side, GLuint m) { sides(side, [&](auto& s) { s.write = m; }); }
void APIENTRY StencilMask(GLuint m) { StencilMaskSeparate(GL_FRONT_AND_BACK, m); }
void APIENTRY CullFace(GLenum v) { NEED(c); c->cull = v; }
void APIENTRY FrontFace(GLenum v) { NEED(c); c->front = v; }
void APIENTRY PolygonMode(GLenum, GLenum v) { NEED(c); c->polygon = v; }
void APIENTRY PolygonOffset(GLfloat f, GLfloat u) { NEED(c); c->offset_factor = f, c->offset_units = u; }
void APIENTRY LineWidth(GLfloat v) { NEED(c); v > 0 ? void(c->line_width = std::min(v, 16.f)) : c->fail(GL_INVALID_VALUE); }
void APIENTRY PointSize(GLfloat v) { NEED(c); v > 0 ? void(c->point_size = std::min(v, 256.f)) : c->fail(GL_INVALID_VALUE); }
void APIENTRY Hint(GLenum, GLenum) {}
void APIENTRY PrimitiveRestartIndex(GLuint v) { NEED(c); c->restart = v; }
const GLubyte* APIENTRY GetStringi(GLenum what, GLuint i) {
    NEED(c) nullptr;
    if (what != GL_EXTENSIONS || i >= GLuint(extension_count(*c))) return c->fail(what == GL_EXTENSIONS ? GL_INVALID_VALUE : GL_INVALID_ENUM), nullptr;
    return reinterpret_cast<const GLubyte*>(extensions[i]);
}
void APIENTRY GetInteger64v(GLenum what, GLint64* to) { get(what, to); }
void APIENTRY GetIntegeri_v(GLenum what, GLuint i, GLint* to) {
    NEED(c);
    if (what == GL_UNIFORM_BUFFER_BINDING && i < 36) *to = GLint(name_of(*c, c->uniform_ranges[i].buffer));
    else if (what == GL_UNIFORM_BUFFER_START && i < 36) *to = GLint(c->uniform_ranges[i].offset);
    else if (what == GL_UNIFORM_BUFFER_SIZE && i < 36) *to = GLint(c->uniform_ranges[i].size);
    else if (what == GL_TRANSFORM_FEEDBACK_BUFFER_BINDING && i < 4) *to = GLint(name_of(*c, c->feedback_ranges[i].buffer));
    else if (what == GL_TRANSFORM_FEEDBACK_BUFFER_START && i < 4) *to = GLint(c->feedback_ranges[i].offset);
    else if (what == GL_TRANSFORM_FEEDBACK_BUFFER_SIZE && i < 4) *to = GLint(c->feedback_ranges[i].size);
    else if (what == GL_SHADER_STORAGE_BUFFER_BINDING && i < 36) *to = GLint(name_of(*c, c->storage_ranges[i].buffer));
    else if (what == GL_SHADER_STORAGE_BUFFER_START && i < 36) *to = GLint(c->storage_ranges[i].offset);
    else if (what == GL_SHADER_STORAGE_BUFFER_SIZE && i < 36) *to = GLint(c->storage_ranges[i].size);
    else if (what == GL_ATOMIC_COUNTER_BUFFER_BINDING && i < 8) *to = GLint(name_of(*c, c->counter_ranges[i].buffer));
    else if (what == GL_MAX_COMPUTE_WORK_GROUP_COUNT && i < 3) *to = 65535;
    else if (what == GL_MAX_COMPUTE_WORK_GROUP_SIZE && i < 3) *to = i < 2 ? 1024 : 64;
    else if (what == GL_IMAGE_BINDING_NAME && i < 8) *to = GLint(c->images[i].name);
    else if (what == GL_IMAGE_BINDING_LEVEL && i < 8) *to = c->images[i].level;
    else if (what == GL_IMAGE_BINDING_LAYERED && i < 8) *to = c->images[i].layer < 0;
    else if (what == GL_IMAGE_BINDING_LAYER && i < 8) *to = std::max(c->images[i].layer, 0);
    else if (what == GL_IMAGE_BINDING_ACCESS && i < 8) *to = GLint(c->images[i].access);
    else if (what == GL_IMAGE_BINDING_FORMAT && i < 8) *to = c->images[i].f ? GLint(c->images[i].f->internal) : GL_R8;
    else if ((what == GL_VIEWPORT || what == GL_SCISSOR_BOX) && i < 16) for (int k = 0; k < 4; ++k) to[k] = what == GL_VIEWPORT ? c->many_ports ? GLint(c->ports[i].at[k]) : c->viewport[k] : c->many_ports ? c->ports[i].cut[k] : c->scissor[k];
    else c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetInteger64i_v(GLenum what, GLuint i, GLint64* to) { GLint v = 0; GetIntegeri_v(what, i, &v), *to = v; }
void APIENTRY SampleMaski(GLuint i, GLbitfield v) { NEED(c); i ? c->fail(GL_INVALID_VALUE) : void(c->sample_mask = v); }
void APIENTRY GetMultisamplefv(GLenum, GLuint i, GLfloat* to) {  // Direct3D's places for four samples
    static const float at[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    NEED(c);
    if (i >= 4) return c->fail(GL_INVALID_VALUE);
    to[0] = at[i][0], to[1] = at[i][1];
}
void APIENTRY GetBooleani_v(GLenum what, GLuint i, GLboolean* to) { NEED(c); if (what == GL_COLOR_WRITEMASK && i < 8) for (int k = 0; k < 4; ++k) to[k] = c->color_mask[i][k]; else c->fail(GL_INVALID_ENUM); }
void APIENTRY ProvokingVertex(GLenum) {}
void APIENTRY ClampColor(GLenum, GLenum) {}
void APIENTRY SampleCoverage(GLfloat, GLboolean) {}
void APIENTRY PointParameteri(GLenum, GLint) {}
void APIENTRY PointParameterf(GLenum, GLfloat) {}
void APIENTRY PointParameteriv(GLenum, const GLint*) {}
void APIENTRY PointParameterfv(GLenum, const GLfloat*) {}

void APIENTRY PixelStorei(GLenum what, GLint v) {
    NEED(c);
    if (v < 0) return c->fail(GL_INVALID_VALUE);
    switch (what) {
    case GL_PACK_ALIGNMENT: case GL_UNPACK_ALIGNMENT:
        if (v != 1 && v != 2 && v != 4 && v != 8) return c->fail(GL_INVALID_VALUE);
        (what == GL_PACK_ALIGNMENT ? c->pack : c->unpack).alignment = v;
        return;
#define STORE(name, field) case GL_PACK_##name: c->pack.field = v; return; case GL_UNPACK_##name: c->unpack.field = v; return;
    STORE(ROW_LENGTH, row) STORE(IMAGE_HEIGHT, height) STORE(SKIP_PIXELS, skip_pixels) STORE(SKIP_ROWS, skip_rows) STORE(SKIP_IMAGES, skip_images)
#undef STORE
    case GL_PACK_SWAP_BYTES: case GL_UNPACK_SWAP_BYTES: case GL_PACK_LSB_FIRST: case GL_UNPACK_LSB_FIRST:
        if (v) say("[pntgl] bytes in another order are not there yet");
        return;
    }
    c->fail(GL_INVALID_ENUM);
}
void APIENTRY PixelStoref(GLenum what, GLfloat v) { PixelStorei(what, GLint(v)); }

}  // namespace

const Entry state_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
#define L(name) {"gl" #name, reinterpret_cast<PROC>(Listed<name>::f)}
    L(Enable), L(Disable), F(IsEnabled), F(GetError), L(ClearColor), L(ClearDepth), L(ClearStencil), L(ColorMask), L(DepthMask),
    L(Viewport), L(Scissor), F(Flush), F(Finish), F(GetString), F(GetIntegerv), F(GetFloatv), F(GetDoublev), F(GetBooleanv),
    F(PixelStorei), F(PixelStoref), F(ColorMaski), F(Enablei), F(Disablei), F(IsEnabledi), F(GetInteger64v), F(GetIntegeri_v), F(GetBooleani_v), F(ProvokingVertex), F(ClampColor),
    F(SampleCoverage), F(PointParameteri), F(PointParameterf), F(PointParameteriv), F(PointParameterfv), F(GetInteger64i_v), F(SampleMaski), F(GetMultisamplefv), L(BlendFunc), L(BlendFuncSeparate), L(BlendEquation), L(BlendEquationSeparate), L(BlendColor), L(DepthFunc), L(DepthRange),
    F(DepthRangef), F(ClearDepthf), L(StencilFunc), L(StencilFuncSeparate), L(StencilOp), L(StencilOpSeparate), L(StencilMask), L(StencilMaskSeparate), L(CullFace), L(FrontFace),
    L(PolygonMode), L(PolygonOffset), L(LineWidth), L(PointSize), L(Hint), F(PrimitiveRestartIndex), F(GetStringi),
#undef L
#undef F
    {}};

PROC find(const char* name) {
    static const std::map<std::string, PROC> all = [] {
        std::map<std::string, PROC> m;
        for (const Entry* e : {state_functions, object_functions, program_functions, draw_functions, texture_functions, framebuffer_functions, query_functions, old_functions, later_functions})
            for (; e->name; ++e) m[e->name] = e->f;
        return m;
    }();
    std::string s = name;
    if (auto i = all.find(s); i != all.end()) return i->second;
    // What became OpenGL's own had these endings before.
    if (s.size() > 5 && (s.compare(s.size() - 3, 3, "ARB") == 0 || s.compare(s.size() - 3, 3, "EXT") == 0))
        if (auto i = all.find(s.substr(0, s.size() - 3)); i != all.end()) return i->second;
    return nullptr;
}

}  // namespace gl
