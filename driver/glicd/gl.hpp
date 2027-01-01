// pntgl.dll, the OpenGL driver that Windows' opengl32.dll loads for what comes after OpenGL 1.1. It draws with Direct3D 11,
// so that windows, textures and the way to the screen are those of all other programs, with the phone's GPU or without.
//
// Rows are kept as OpenGL has them, the lowest first, in the pictures of windows as in textures: vertex shaders turn y
// around, and only the way to the window turns it back.
#pragma once
#include <windows.h>

#include <GL/gl.h>
#include <GL/glext.h>
#include <d3d11_1.h>

#include "glsl.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gl {

void say(const char* f, ...);

template <typename T>
class Com {  // holds one reference
public:
    Com() = default;
    Com(const Com& o) : p_(o.p_) { if (p_) p_->AddRef(); }
    Com(Com&& o) : p_(o.p_) { o.p_ = nullptr; }
    ~Com() { reset(); }
    Com& operator=(Com o) { std::swap(p_, o.p_); return *this; }
    void reset() { if (p_) p_->Release(); p_ = nullptr; }
    T** put() { reset(); return &p_; }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_; }

private:
    T* p_ = nullptr;
};

// Direct3D's side, one for the process. Whoever uses it holds the lock.
struct Device {
    CRITICAL_SECTION lock;
    Com<ID3D11Device> device;
    Com<ID3D11DeviceContext> context;
    Com<ID3D11DeviceContext1> context1;  // null: before 11.1
    Com<IDXGIFactory> factory;
    std::string name;                    // of the GPU
    const void* last = nullptr;          // the context whose state is set
    bool driver_constants_bound = false;
    Com<ID3D11VertexShader> over_all;    // a triangle over everything
    Com<ID3D11PixelShader> turned;       // the picture upside down
    Com<ID3D11PixelShader> part, part_of_depth, part_of_many;  // from another place of another picture
    static Device* get();                // null: there is no Direct3D
};

struct Lock {
    Device& d;
    explicit Lock(Device& d) : d(d) { EnterCriticalSection(&d.lock); }
    ~Lock() { LeaveCriticalSection(&d.lock); }
};

struct Format {
    bool twice;         // two buffers
    u_char depth, stencil;
};
extern const Format formats[];
extern const int format_count;

// What a window has for OpenGL, with whatever context is used on it.
struct Surface {
    HWND window = nullptr;
    int format = 0, width = 0, height = 0, interval = 1;
    Com<IDXGISwapChain> chain;
    Com<ID3D11Texture2D> color, depth;
    Com<ID3D11RenderTargetView> back_target, target;
    Com<ID3D11ShaderResourceView> view;
    Com<ID3D11DepthStencilView> depth_view;
    Com<ID3D11ShaderResourceView> depth_seen;
    bool fit(Device& d);      // to the window
    void present(Device& d);
};
std::shared_ptr<Surface> surface_of(HWND window, bool make);

struct Buffer {
    std::vector<u_char> data;             // always here too: indices are looked at, and all may be asked for again
    GLenum usage = GL_STATIC_DRAW;
    size_t dirty_from = 0, dirty_to = 0;  // not yet on the GPU
    GLbitfield mapped = 0;                // how; 0: not
    size_t map_at = 0, map_size = 0;
    Com<ID3D11Buffer> gpu;
    bool storage = false;                 // made so that shaders can write to it
    bool newer = false;                   // the GPU has written what is not here yet; then nothing is dirty
    std::map<std::pair<ULONGLONG, ULONGLONG>, Com<ID3D11View>> views;  // of parts, for shaders: place and size, kind
    void touch(size_t from, size_t to) {
        if (dirty_from == dirty_to) dirty_from = from, dirty_to = to;
        else dirty_from = std::min(dirty_from, from), dirty_to = std::max(dirty_to, to);
    }
    ID3D11Buffer* on_gpu(Device& d, bool for_storage = false);
    void here(Device& d);                 // before anybody looks at `data`
    void given(Device& d);                // after something was put into `data`
    void lose() { gpu.reset(), views.clear(), twin.reset(), twin_view.reset(), storage = newer = false; }
    // A part as bytes, or with a format as values: to be read (ID3D11ShaderResourceView) or written.
    ID3D11View* part(Device& d, size_t at, size_t size, DXGI_FORMAT f, int bytes, bool write);
    // The part as it is now, for a shader that reads it here while it writes to the same buffer there: Direct3D has a buffer for one of both.
    ID3D11View* as_it_was(Device& d, size_t at, size_t size);
    // GL_ARB_buffer_storage: mapped while it is used. The program's pointer is into `data`, so what it has written there is looked for when
    // the buffer is used (against `sent`), and what the GPU has written comes when the program has waited for the GPU.
    GLbitfield flags = 0;                 // of glBufferStorage
    bool fixed = false;                   // was made with it
    std::vector<u_char> sent;
    void look();
    void stays(bool on);                  // mapped for as long as it likes
    static void arrived(Device& d);
    ~Buffer() { if (mapped & 0x40) stays(false); }
    Com<ID3D11Buffer> twin;
    Com<ID3D11ShaderResourceView> twin_view;
    size_t twin_size = 0;
};

struct ShaderObject {
    GLenum type;
    std::string source, log;
    bool compiled = false, deleted = false;
    int version = 110;
    std::string text;                     // what the preprocessor has left
    glsl::Shader parts;
};
struct Program {
    std::vector<GLuint> attached;
    glsl::Wishes wanted;                  // glBindAttribLocation and others
    bool apart = false, apart_now = false;  // what is captured goes to a buffer each; as it was linked
    bool linked = false, deleted = false;
    std::string log;
    glsl::Linked l;
    struct Location { int leaf = -1, sampler = -1, element = 0, image = -1; };
    std::vector<Location> locations;
    std::vector<int> leaf_at, sampler_at, image_at; // the first location of each
    std::vector<u_char> uniforms;
    std::vector<int> units;               // of each register for pictures
    std::vector<int> block_binding, buffer_binding, image_units;  // image_units: of each image, arrays one after the other
    Com<ID3D11ComputeShader> compute, compute_turned;  // the second one turns textures' parts
    bool asks_draw = false;               // for the numbers of the draw
    bool dirty = true;
    struct Shaders { Com<ID3D11VertexShader> vertex; Com<ID3D11GeometryShader> geometry, capture; Com<ID3D11PixelShader> fragment; Com<ID3DBlob> last; } shaders[2];  // the second ones turn textures' parts
    Com<ID3D11GeometryShader> wide[2];    // for points and lines
    bool no_gradients = false;
    Com<ID3D11Buffer> constants;
    struct BlockBuffer { Com<ID3D11Buffer> gpu; std::vector<u_char> bytes; };
    std::vector<BlockBuffer> block_buffers;
    Com<ID3DBlob> code;                   // of the vertex shader, for the layouts
    struct LayoutKey {
        u_char n = 0, at[16] = {};
        u_short format[16] = {};
        UINT divisor[16] = {};
        bool operator==(const LayoutKey&) const = default;
    };
    std::vector<std::pair<LayoutKey, Com<ID3D11InputLayout>>> layouts;
    std::vector<std::pair<int, int>> old;  // leaves with OpenGL's own values, and which
    u_int old_seen = 0;
    const void* old_from = nullptr;
    bool flat = false;                    // the last corner's color for all
};

struct Attribute {
    bool on = false, integer = false, normalized = false;
    int size = 4, stride = 0;
    GLenum type = GL_FLOAT;
    GLuint divisor = 0;
    const u_char* pointer = nullptr;      // in the buffer, or without one in memory
    std::shared_ptr<Buffer> buffer;
    int from = -1;                        // which of the array's buffers, when it was given apart from them
    GLuint offset = 0;
};
struct VertexArray {
    Attribute a[16];
    struct From { std::shared_ptr<Buffer> buffer; size_t offset = 0; int stride = 16; GLuint divisor = 0; } from[16];
    std::shared_ptr<Buffer> elements;
};

// ---- pictures ---------------------------------------------------------------------------------

struct Context;
constexpr GLenum DEPTH_LOW = 1;  // a type of our own: Direct3D's 24 bits of depth, the lower ones, and 8 of stencil
struct Pixels { GLenum format, type; };
struct TextureFormat {
    GLenum internal, base;           // base: what OpenGL says is in it
    DXGI_FORMAT resource, view, target;
    GLenum format, type;             // as pixels in memory
    int block;                       // bytes for 4 x 4 pixels, 0: not compressed
    bool depth() const { return base == GL_DEPTH_COMPONENT || base == GL_DEPTH_STENCIL; }
    bool whole() const { return (base >= GL_RED_INTEGER && base <= GL_BGRA_INTEGER) || base == GL_RG_INTEGER; }
};
const TextureFormat* texture_format(GLenum internal, GLenum type = 0);  // null: not known
int pixel_bytes(GLenum format, GLenum type);                            // 0: they do not go together
void convert(Pixels a, const u_char* from, Pixels b, u_char* to, int n, GLenum base);
float half(u_short h);

constexpr GLenum kStraight[4] = {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
struct Sampling {
    GLenum min = GL_NEAREST_MIPMAP_LINEAR, mag = GL_LINEAR, wrap[3] = {GL_REPEAT, GL_REPEAT, GL_REPEAT}, compare_mode = GL_NONE, compare = GL_LEQUAL;
    float min_lod = -1000, max_lod = 1000, bias = 0, anisotropy = 1, border[4] = {};
};
struct Texture {                     // or a renderbuffer
    GLenum target = 0;
    const TextureFormat* f = nullptr;
    int w = 0, h = 0, d = 0;         // of level 0; for arrays the last one has the layers
    int levels = 0, samples = 1;     // that there is room for
    u_int present = 0;               // levels that have been given
    int base = 0, max = 1000;
    bool fixed = false;              // glTexStorage
    bool written = false, recast = false;  // shaders can write to it; views can have another format
    bool stencil = false;            // the stencil is looked at, not the depth
    std::shared_ptr<Texture> origin; // glTextureView: whose pictures they are, and from which on
    int from_level = 0, from_layer = 0;
    GLenum swizzle[4] = {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
    Sampling s;
    Com<ID3D11Resource> gpu;
    std::shared_ptr<Buffer> buffer;  // GL_TEXTURE_BUFFER: what is looked at
    size_t buffer_at = 0, buffer_size = 0;  // 0: all
    ID3D11Buffer* seen = nullptr;    // the view is of this one
    std::map<ULONGLONG, Com<ID3D11ShaderResourceView>> views;
    std::map<ULONGLONG, Com<ID3D11RenderTargetView>> targets;
    std::map<ULONGLONG, Com<ID3D11DepthStencilView>> depths;
    std::map<ULONGLONG, Com<ID3D11View>> images;

    int width(int l) const { return std::max(1, w >> l); }
    int height(int l) const { return target == GL_TEXTURE_1D_ARRAY ? h : std::max(1, h >> l); }
    int depth(int l) const { return target == GL_TEXTURE_3D ? std::max(1, d >> l) : d; }
    int layers() const { return target == GL_TEXTURE_CUBE_MAP ? 6 : target == GL_TEXTURE_1D_ARRAY ? h : target == GL_TEXTURE_3D ? 1 : d; }
    int all_levels() const;
    bool make(Device& d, const TextureFormat* f, int w, int h, int depth, int levels, int samples = 1);
    void sync();                     // with the origin
    UINT sub(int level, int layer) const { const int stride = origin ? origin->levels : levels; return UINT(target == GL_TEXTURE_3D ? from_level + level : from_level + level + (from_layer + layer) * stride); }
    bool remake(Device& d, bool write, bool other_formats);                     // with the same pictures
    ID3D11View* image(Device& d, int level, int layer, const TextureFormat* as, bool write);  // for a shader's image
    ID3D11ShaderResourceView* view(Device& d);                                  // for shaders
    ID3D11ShaderResourceView* view(Device& d, int level, int layer);            // of one picture, as 2D
    ID3D11RenderTargetView* draw_on(Device& d, int level, int layer, bool srgb);  // layer -1: all
    ID3D11DepthStencilView* depth_of(Device& d, int level, int layer);
};
constexpr int kTargets = 11;
int target_slot(GLenum target);      // -1: none
GLenum target_of(const std::string& sampler);
struct Unit { std::shared_ptr<Texture> t[kTargets]; std::shared_ptr<Sampling> sampler; GLuint name[kTargets] = {}, sampler_name = 0; };
ID3D11SamplerState* sampler(Device& d, const Sampling& s, bool compares, bool rectangle);
void release_textures(Context& c, const std::shared_ptr<Texture>& t);

struct Attachment { std::shared_ptr<Texture> t; GLuint name = 0; bool renderbuffer = false; int level = 0, layer = 0; };
struct Framebuffer {
    Attachment color[8], depth, stencil;
    GLenum draw[8] = {GL_COLOR_ATTACHMENT0}, read = GL_COLOR_ATTACHMENT0;
    int w = 0, h = 0, layers = 0, samples = 0;  // without attachments
};
struct Targets { ID3D11RenderTargetView* color[8] = {}; UINT count = 0; ID3D11DepthStencilView* depth = nullptr; int w = 0, h = 0; };
Targets drawn_on(Context& c, Device& d);
// A part of what is read from, to a part of a texture; from what glReadBuffer says or the depth.
bool copy_to_texture(Context& c, Device& d, Texture& t, int level, int layer, int x, int y, int from_x, int from_y, int w, int h);
// The pictures of a level or framebuffer, in the program's layout.
bool read_back(Device& d, ID3D11Resource* from, UINT sub, int depth_at, const TextureFormat* f, int x, int y, int w, int h, int size_x, int size_y, Pixels as, u_char* to, size_t row);

struct Query { GLenum target = 0; Com<ID3D11Query> first, last, clock; bool active = false, done = false; ULONGLONG value = 0; };

// ---- OpenGL before shaders ----------------------------------------------------------------------

struct Matrix { float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; };  // columns
Matrix operator*(const Matrix& a, const Matrix& b);

// A vertex's values have thirteen places, and most vertices only use the first four.
enum Place { kVertex, kNormal, kColor, kTexture, kSecond, kFogAt, kTexture1, kPlaces = kTexture1 + 7 };
constexpr int kNarrow = 4;
struct Mesh {                         // what came between glBegin and glEnd
    GLenum mode = 0;
    int count = 0;
    u_int touched = 0;                // places that were given; the others have the current value
    bool wide = false;                // all places, not only the first four
    std::vector<float> data;
    float last[kPlaces][4];
    std::shared_ptr<VertexArray> array;  // made when it is drawn first
};
struct List {
    std::vector<std::function<void()>> commands;
    std::shared_ptr<Mesh> open;       // the last command, if more of the same can be added
};
struct Light { float ambient[4] = {0, 0, 0, 1}, diffuse[4] = {}, specular[4] = {}, position[4] = {0, 0, 1, 0}, direction[3] = {0, 0, -1}, exponent = 0, cutoff = 180, fade[3] = {1, 0, 0}; };
struct Material { float ambient[4] = {0.2f, 0.2f, 0.2f, 1}, diffuse[4] = {0.8f, 0.8f, 0.8f, 1}, specular[4] = {0, 0, 0, 1}, emission[4] = {0, 0, 0, 1}, shininess = 0; };
struct OldUnit {
    std::map<GLenum, bool> on;        // pictures and made coordinates
    GLenum mode = GL_MODULATE, combine[2] = {GL_MODULATE, GL_MODULATE}, source[2][3], operand[2][3];
    float color[4] = {}, scale[2] = {1, 1};
    struct Gen { GLenum mode = GL_EYE_LINEAR; float object[4] = {}, eye[4] = {}; } gen[4];
    OldUnit() {
        for (int k = 0; k < 2; ++k) source[k][0] = GL_TEXTURE, source[k][1] = GL_PREVIOUS, source[k][2] = GL_CONSTANT, operand[k][0] = operand[k][1] = k ? GL_SRC_ALPHA : GL_SRC_COLOR, operand[k][2] = GL_SRC_ALPHA;
        gen[0].object[0] = gen[0].eye[0] = gen[1].object[1] = gen[1].eye[1] = 1;
    }
};
struct OldState {                     // what glPushAttrib can keep
    GLenum matrix_mode = GL_MODELVIEW, shade = GL_SMOOTH;
    Light lights[8];
    Material material[2];
    float scene[4] = {0.2f, 0.2f, 0.2f, 1};
    bool local_viewer = false, two_sides = false, separate = false;
    GLenum color_face = GL_FRONT_AND_BACK, color_mode = GL_AMBIENT_AND_DIFFUSE;
    GLenum fog_mode = GL_EXP, fog_from = GL_FRAGMENT_DEPTH;
    float fog_density = 1, fog_start = 0, fog_end = 1, fog_color[4] = {};
    GLenum alpha = GL_ALWAYS;
    float alpha_ref = 0;
    OldUnit units[8];
    float clip[6][4] = {};
    GLuint list_base = 0;
    struct Raster { bool good = true; float at[3] = {}, color[4] = {1, 1, 1, 1}, texture[4] = {0, 0, 0, 1}; } raster;
    float zoom[2] = {1, 1}, scale[4] = {1, 1, 1, 1}, bias[4] = {}, clear_accum[4] = {};
    float grid[2][2] = {{0, 1}, {0, 1}};
    int steps[2] = {1, 1};
};
struct Old : OldState {
    u_int changes = 1;                // of anything that uniforms are made of
    std::vector<Matrix> modelview{1}, projection{1}, texture[8];
    int client_unit = 0;
    std::shared_ptr<Mesh> building;   // between glBegin and glEnd
    float now[kPlaces][4];
    std::shared_ptr<List> list;       // being made
    GLuint list_name = 0;
    bool also_run = false;
    int depth = 0;                    // of lists in lists
    std::vector<std::function<void()>> pushed, pushed_client;
    GLenum render = GL_RENDER;
    GLuint* select = nullptr;
    GLsizei select_room = 0;
    std::vector<GLuint> names, hits;  // hits: as glSelectBuffer wants them
    int hit_count = 0;
    bool hit = false;
    float nearest = 1, farthest = 0;
    struct Map { int order[2] = {1, 1}, size = 4; float from[2] = {}, to[2] = {1, 1}; std::vector<float> points; };
    std::map<GLenum, Map> maps;
    Old() { for (auto& t : texture) t.resize(1); lights[0].diffuse[0] = lights[0].diffuse[1] = lights[0].diffuse[2] = lights[0].diffuse[3] = 1; std::copy(lights[0].diffuse, lights[0].diffuse + 4, lights[0].specular); }
};
struct Draw {
    GLenum mode;
    int first = 0, count = 0, base = 0, instances = 1;
    const void* at = nullptr;         // indices
    GLenum type = 0;                  // of the indices; 0: none
    u_int instance = 0;               // the first one
    int number = 0;                   // among the draws of one call
    Buffer* args = nullptr;           // the GPU knows how many of what, from here on
    size_t args_at = 0;
    const std::vector<Draw>* rest = nullptr;  // more of the same kind
};
void draw(const Draw& w);
void dispatch(UINT x, UINT y, UINT z, Buffer* args, size_t at);
void old_uniforms(Context& c, Program& p);                 // what a program asks for by OpenGL's own names
std::shared_ptr<Program> old_program(Context& c);          // for the state there is; the lock is held
void old_select(Context& c, const Draw& w);
std::shared_ptr<Program> build(const std::string& vertex, const std::string& fragment);
void put(Program& p, const glsl::Leaf& f, int count, const float* v);
int old_value(Context& c, GLenum what, double* v);         // how many numbers, 0: not one of these
void convert(const Attribute& a, const u_char* p, void* to);
void unpack(GLenum type, bool normalized, u_int v, float* to);  // the four of 2_10_10_10
int bytes_of(const Attribute& a);
bool sets_unit(Context& c, GLenum what, int on);           // glEnable of what each unit has; on -1: asks

struct Share {  // what contexts can have together
    GLuint next = 1;
    std::map<GLuint, std::shared_ptr<Buffer>> buffers;
    std::map<GLuint, std::shared_ptr<ShaderObject>> shaders;
    std::map<GLuint, std::shared_ptr<Program>> programs;
    std::map<GLuint, std::shared_ptr<Texture>> textures, renderbuffers;
    std::map<GLuint, std::shared_ptr<Sampling>> samplers;
    std::map<GLuint, std::shared_ptr<List>> lists;
};

struct Range { std::shared_ptr<Buffer> buffer; size_t offset = 0, size = 0; };
struct Feedback {                     // what comes out of the vertices is kept
    bool on = false, begun = false;
    GLenum mode = 0;
    std::shared_ptr<Program> program;
    Com<ID3D11Buffer> to[4];
};
enum Widen { kPoints, kLines, kNothing };
ID3D11ComputeShader* compute_of(Device& d, Program& p, bool swizzled);
Program::Shaders* shaders_of(Device& d, Program& p, bool swizzled);       // null: they cannot be made
ID3D11GeometryShader* widening(Device& d, Program& p, Widen what);
ID3D11GeometryShader* capturing(Device& d, Program& p, bool swizzled);
bool begin_capture(Context& c, Device& d);                                // before a draw; the lock is held

struct Context {
    int format = 0;
    int major = 3, minor = 3;             // what it says it is: more only for whoever has asked for it
    bool core = false;
    HDC dc = nullptr;
    std::shared_ptr<Surface> surface;
    GLenum error = GL_NO_ERROR;

    float clear_color[4] = {}, clear_depth = 1;
    u_char clear_stencil = 0;
    bool color_mask[8][4], depth_mask = true;
    int viewport[4] = {}, scissor[4] = {};
    bool placed = false;  // viewport and scissor have their first size
    std::map<GLenum, bool> on;
    struct Store { int alignment = 4, row = 0, height = 0, skip_pixels = 0, skip_rows = 0, skip_images = 0; } pack, unpack;
    // The first pixel in the program's memory or the bound buffer; row and image: bytes to the next. Null: nothing there, or not enough.
    u_char* pixels(const Store& s, GLenum buffer, const void* at, int w, int h, int d, int bytes, size_t* row, size_t* image);

    std::shared_ptr<Share> share = std::make_shared<Share>();
    std::map<GLenum, std::shared_ptr<Buffer>> bound;  // but for the vertex array's own
    std::map<GLuint, std::shared_ptr<VertexArray>> arrays;
    std::shared_ptr<VertexArray> no_array = std::make_shared<VertexArray>(), array = no_array;
    GLuint array_name = 0, next_array = 1;
    std::shared_ptr<Program> program;
    GLuint program_name = 0;
    union Value { float f[4]; int i[4]; } attribute[16];  // where no array is on
    Range uniform_ranges[36], feedback_ranges[4], storage_ranges[36], counter_ranges[8];
    struct Image { std::shared_ptr<Texture> t; GLuint name = 0; int level = 0, layer = -1; GLenum access = GL_READ_ONLY; const TextureFormat* f = nullptr; } images[8];
    struct Port { float at[4]; int cut[4]; double range[2]; bool cuts; } ports[16] = {};
    bool many_ports = false;                                      // more than the first one matter
    struct Blend { GLenum src, dst, src_alpha, dst_alpha, op, op_alpha; } blends[8];
    bool blends_apart = false;
    bool upper_left = false, zero_to_one = false;                 // glClipControl
    GLDEBUGPROC debug = nullptr;
    const void* debug_user = nullptr;
    Feedback feedback;
    GLbitfield sample_mask = ~0u;
    float point_size = 1, line_width = 1;
    bool no_blend[8] = {};                                        // glDisablei

    Unit units[32];
    int unit = 0;
    Old old;
    struct { int w = 0, h = 0, d = 0; const TextureFormat* f = nullptr; } proxy;
    std::map<GLuint, std::shared_ptr<Framebuffer>> framebuffers;  // null: a name only
    std::shared_ptr<Framebuffer> draw_to, read_from;              // null: the window
    GLuint draw_name = 0, read_name = 0, renderbuffer_name = 0, next_framebuffer = 1;
    std::shared_ptr<Texture> renderbuffer;
    GLenum window_draw = GL_BACK, window_read = GL_BACK;
    std::map<GLuint, std::shared_ptr<Query>> queries;
    std::map<GLenum, GLuint> asking;
    GLuint next_query = 1;

    GLenum blend_src = GL_ONE, blend_dst = GL_ZERO, blend_src_alpha = GL_ONE, blend_dst_alpha = GL_ZERO, blend_op = GL_FUNC_ADD, blend_op_alpha = GL_FUNC_ADD;
    float blend_color[4] = {};
    GLenum depth_func = GL_LESS;
    double depth_range[2] = {0, 1};
    struct Stencil { GLenum func = GL_ALWAYS, fail = GL_KEEP, depth_fail = GL_KEEP, pass = GL_KEEP; GLint ref = 0; GLuint mask = ~0u, write = ~0u; } stencil[2];
    GLenum cull = GL_BACK, front = GL_CCW, polygon = GL_FILL;
    float offset_factor = 0, offset_units = 0;
    GLuint restart = ~0u;

    Context() { std::fill_n(blends, 8, Blend{GL_ONE, GL_ZERO, GL_ONE, GL_ZERO, GL_FUNC_ADD, GL_FUNC_ADD}); on[GL_DITHER] = on[GL_MULTISAMPLE] = true; std::fill_n(&color_mask[0][0], 32, true); for (auto& v : attribute) v = {{0, 0, 0, 1}}; attribute[2] = {{0, 0, 1, 1}}, attribute[3] = {{1, 1, 1, 1}}; }
    void fail(GLenum e) { if (error == GL_NO_ERROR) error = e; }
    bool enabled(GLenum what) const { auto i = on.find(what); return i != on.end() && i->second; }
};
Context* current();

struct Entry { const char* name; PROC f; };
extern const Entry state_functions[], object_functions[], program_functions[], draw_functions[], texture_functions[], framebuffer_functions[], query_functions[], old_functions[], later_functions[];
PROC find(const char* name);  // a function that is there: "glClear"

void compile(Com<ID3DBlob>& made, const std::string& text, const char* entry, const char* kind, std::string* errors);
// Inside each file only: as ARM64EC, clang names the bridge from x64 of a function that returns an object like that of one that returns a pointer,
// the linker keeps one of them, and x64 programs then lost the first argument of glMapBufferRange.
static inline Com<ID3DBlob> compile(const std::string& text, const char* entry, const char* kind, std::string* errors) {
    Com<ID3DBlob> made;
    compile(made, text, entry, kind, errors);
    return made;
}
void forget(Device& d);       // other things have been set in Direct3D's context
// A function whose call goes into a display list while one is made.
template <auto F> struct Listed;
template <typename... A, void(APIENTRY* F)(A...)>
struct Listed<F> {
    static void APIENTRY f(A... a) {
        Context* const c = current();
        if (!c) return;
        if (c->old.list) {
            c->old.list->commands.push_back([=] { F(a...); }), c->old.list->open.reset();
            if (!c->old.also_run) return;
        }
        F(a...);
    }
};
#define NEED(c) Context* const c = current(); if (!c) return

}  // namespace gl
