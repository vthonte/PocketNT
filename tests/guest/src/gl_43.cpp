// What came to OpenGL with 4.0 to 4.3: compute shaders, storage blocks, images, draws that the GPU describes itself, views of textures.
#include <windows.h>

#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <string.h>

#define NEEDS(X) X(CREATESHADER, CreateShader) X(SHADERSOURCE, ShaderSource) X(COMPILESHADER, CompileShader) X(GETSHADERINFOLOG, GetShaderInfoLog) X(GETSHADERIV, GetShaderiv) \
    X(CREATEPROGRAM, CreateProgram) X(ATTACHSHADER, AttachShader) X(LINKPROGRAM, LinkProgram) X(GETPROGRAMIV, GetProgramiv) X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(USEPROGRAM, UseProgram) \
    X(GETUNIFORMLOCATION, GetUniformLocation) X(UNIFORM1UI, Uniform1ui) X(UNIFORM1F, Uniform1f) X(PROGRAMUNIFORM4F, ProgramUniform4f) X(GENBUFFERS, GenBuffers) X(BINDBUFFER, BindBuffer) \
    X(BUFFERDATA, BufferData) X(BUFFERSUBDATA, BufferSubData) X(GETBUFFERSUBDATA, GetBufferSubData) X(MAPBUFFERRANGE, MapBufferRange) X(UNMAPBUFFER, UnmapBuffer) X(COPYBUFFERSUBDATA, CopyBufferSubData) \
    X(BINDBUFFERBASE, BindBufferBase) X(BINDBUFFERRANGE, BindBufferRange) X(GENVERTEXARRAYS, GenVertexArrays) X(BINDVERTEXARRAY, BindVertexArray) X(ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray) \
    X(DISABLEVERTEXATTRIBARRAY, DisableVertexAttribArray) X(GENFRAMEBUFFERS, GenFramebuffers) X(BINDFRAMEBUFFER, BindFramebuffer) X(FRAMEBUFFERTEXTURE2D, FramebufferTexture2D) \
    X(FRAMEBUFFERTEXTURE, FramebufferTexture) X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus) X(ACTIVETEXTURE, ActiveTexture) X(TEXSTORAGE2D, TexStorage2D) X(TEXSTORAGE3D, TexStorage3D) \
    X(TEXSUBIMAGE3D, TexSubImage3D) X(DRAWBUFFERS, DrawBuffers) X(DISPATCHCOMPUTE, DispatchCompute) X(DISPATCHCOMPUTEINDIRECT, DispatchComputeIndirect) X(MEMORYBARRIER, MemoryBarrier_) \
    X(BINDIMAGETEXTURE, BindImageTexture) X(DRAWARRAYSINDIRECT, DrawArraysIndirect) X(DRAWELEMENTSINDIRECT, DrawElementsIndirect) X(MULTIDRAWARRAYSINDIRECT, MultiDrawArraysIndirect) \
    X(MULTIDRAWELEMENTSINDIRECT, MultiDrawElementsIndirect) X(DRAWARRAYSINSTANCEDBASEINSTANCE, DrawArraysInstancedBaseInstance) X(TEXTUREVIEW, TextureView) X(COPYIMAGESUBDATA, CopyImageSubData) \
    X(CLEARBUFFERDATA, ClearBufferData) X(CLEARBUFFERSUBDATA, ClearBufferSubData) X(FRAMEBUFFERPARAMETERI, FramebufferParameteri) X(VIEWPORTINDEXEDF, ViewportIndexedf) X(BLENDFUNCI, BlendFunci) \
    X(BINDVERTEXBUFFER, BindVertexBuffer) X(VERTEXATTRIBFORMAT, VertexAttribFormat) X(VERTEXATTRIBBINDING, VertexAttribBinding) X(VERTEXBINDINGDIVISOR, VertexBindingDivisor) X(CLIPCONTROL, ClipControl) \
    X(GETPROGRAMINTERFACEIV, GetProgramInterfaceiv) X(GETPROGRAMRESOURCEINDEX, GetProgramResourceIndex) X(GETPROGRAMRESOURCEIV, GetProgramResourceiv) X(GETPROGRAMRESOURCENAME, GetProgramResourceName) \
    X(GETPROGRAMRESOURCELOCATION, GetProgramResourceLocation) X(SHADERSTORAGEBLOCKBINDING, ShaderStorageBlockBinding) X(GETINTEGERI_V, GetIntegeri_v) X(TEXBUFFER, TexBuffer)
#define X(a, b) static PFNGL##a##PROC gl##b;
NEEDS(X)
#undef X

static void look(const char* what, int x, int y, GLenum from = GL_COLOR_ATTACHMENT0) {
    BYTE p[4] = {1, 2, 3, 4};
    glReadBuffer(from);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    printf("%s: %02x%02x%02x%02x\n", what, p[0], p[1], p[2], p[3]);
}
static void clear() { glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT); }
static void well(const char* what) { printf("%s: %x\n", what, glGetError()); }

// Texts with their kind before them: v, g, f or c.
template <typename... T>
static GLuint program(T... t) {
    const char* const texts[] = {t...};
    const GLuint p = glCreateProgram();
    GLint ok = 0;
    char log[2000];
    for (const char* text : texts) {
        const GLuint s = glCreateShader(*text == 'v' ? GL_VERTEX_SHADER : *text == 'g' ? GL_GEOMETRY_SHADER : *text == 'c' ? GL_COMPUTE_SHADER : GL_FRAGMENT_SHADER);
        const char* all[] = {"#version 430\n#extension GL_ARB_shader_draw_parameters : enable\n", text + 1};
        glShaderSource(s, 2, all, nullptr);
        glCompileShader(s);
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) glGetShaderInfoLog(s, sizeof log, nullptr, log), printf("shader: %s\n%s\n", text, log);
        glAttachShader(p, s);
    }
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) glGetProgramInfoLog(p, sizeof log, nullptr, log), printf("program: %s\n", log);
    glUseProgram(p);
    return p;
}
static GLuint buffer(GLenum target, size_t size, const void* data = nullptr) {
    GLuint b;
    glGenBuffers(1, &b), glBindBuffer(target, b), glBufferData(target, GLsizeiptr(size), data, GL_DYNAMIC_DRAW);
    return b;
}
static GLuint storage(GLuint at, size_t size, const void* data = nullptr) {
    const GLuint b = buffer(GL_SHADER_STORAGE_BUFFER, size, data);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, at, b);
    return b;
}
static GLuint texture(GLenum internal, int w, int h, int levels = 1) {
    GLuint t;
    glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t), glTexStorage2D(GL_TEXTURE_2D, levels, internal, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return t;
}
static const char kAll[] = "vvoid main() { gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); }";
static const char kColor[] = "fin vec4 color; out vec4 result; void main() { result = color; }";

static void numbers() {
    // Everything has its place as std430 wants it.
    struct Item { float where[3]; float weight; unsigned kind; unsigned pad; float two[2]; };
    static_assert(sizeof(Item) == 32);
    struct { int n; int pad[3]; float m[3][4]; float thin[4]; Item items[3]; } in{};
    in.n = 3;
    for (int c = 0; c < 3; ++c) for (int r = 0; r < 3; ++r) in.m[c][r] = c == r ? float(c + 2) : 0;
    for (int i = 0; i < 4; ++i) in.thin[i] = float(i) + 0.5f;
    for (int i = 0; i < 3; ++i) in.items[i] = {{1, 2, 3}, float(i), unsigned(i * 7), 0, {float(i), -1}};
    storage(1, sizeof in, &in);
    const GLuint out = storage(2, 256);
    program("clayout(local_size_x = 1) in;\n"
            "struct Item { vec3 where; float weight; uint kind; vec2 two; };\n"
            "layout(std430, binding = 1) readonly buffer In { int n; mat3 m; float thin[4]; Item items[]; } from;\n"
            "layout(std430, binding = 2) buffer Out { vec4 a; uint length_; float b; Item last; float list[]; };\n"
            "void main() { a = vec4(0.0); for (int i = 0; i < from.items.length(); ++i) { Item one = from.items[i]; a.xyz += from.m * one.where * one.weight; a.w += float(one.kind); }\n"
            "  length_ = uint(from.items.length()); b = from.thin[from.n]; last = from.items[2]; last.two.y = 9.0; last.kind++;\n"
            "  for (int i = 0; i < 4; ++i) list[i] = from.thin[3 - i]; list[1] *= 2.0; }");
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier_(GL_BUFFER_UPDATE_BARRIER_BIT);
    struct { float a[4]; unsigned length; float b; float pad[2]; Item last; float list[4]; } r{};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, out), glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof r, &r);
    printf("storage: %g %g %g %g, %u, %g\n", r.a[0], r.a[1], r.a[2], r.a[3], r.length, r.b);
    printf("a structure: %g %g %g, %g, %u, %g %g, then %g %g %g %g\n", r.last.where[0], r.last.where[1], r.last.where[2], r.last.weight, r.last.kind, r.last.two[0], r.last.two[1], r.list[0], r.list[1], r.list[2], r.list[3]);
    // A part written from here, the rest as the GPU has left it.
    const float seven = 7;
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 4, 4, &seven);
    glDispatchCompute(1, 1, 1);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 4, 4, &seven);
    const float* p = static_cast<float*>(glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, 16, GL_MAP_READ_BIT));
    printf("mapped: %g %g %g %g\n", p[0], p[1], p[2], p[3]);
    glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    well("numbers");
}

static void groups() {
    unsigned many[256];
    for (int i = 0; i < 256; ++i) many[i] = i;
    storage(0, sizeof many, many);
    const unsigned zero[8] = {0, 0, ~0u};
    const GLuint sums = storage(1, sizeof zero, zero);
    program("clayout(local_size_x = 8, local_size_y = 2) in;\n"
            "layout(std430, binding = 0) buffer Many { uint many[]; };\n"
            "layout(std430, binding = 1) buffer Sums { uint sum; uint most; uint least; int below; uint groups[3]; uint old; };\n"
            "shared uint part[16]; shared uint together;\n"
            "void main() { if (gl_LocalInvocationIndex == 0u) together = 0u; barrier();\n"
            "  part[gl_LocalInvocationIndex] = many[gl_GlobalInvocationID.x + gl_GlobalInvocationID.y * gl_NumWorkGroups.x * gl_WorkGroupSize.x]; barrier();\n"
            "  atomicAdd(together, part[15u - gl_LocalInvocationIndex]); memoryBarrierShared(); barrier();\n"
            "  if (gl_LocalInvocationIndex == 0u) { atomicAdd(sum, together); atomicMax(most, together); atomicMin(least, together); groups = uint[3](gl_NumWorkGroups.x, gl_NumWorkGroups.y, gl_NumWorkGroups.z); }\n"
            "  atomicAdd(below, -1); if (gl_GlobalInvocationID == uvec3(0)) old = atomicCompSwap(many[3], 3u, 1000u); }");
    glDispatchCompute(4, 4, 1);
    unsigned r[8];
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, sums), glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof r, r);
    printf("groups: %u, %u, %u, %d, %u %u %u, %u\n", r[0], r[1], r[2], int(r[3]), r[4], r[5], r[6], r[7]);
    // How many groups there are is written by the GPU.
    const GLuint how = storage(2, 16);
    program("clayout(local_size_x = 1) in; layout(std430, binding = 2) writeonly buffer How { uint n[3]; }; void main() { n[0] = 5u; n[1] = 2u; n[2] = 1u; }");
    glDispatchCompute(1, 1, 1);
    glBindBuffer(GL_DISPATCH_INDIRECT_BUFFER, how);
    program("clayout(local_size_x = 1) in; layout(std430, binding = 1) buffer Sums { uint sum; uint all; }; void main() { atomicAdd(sum, 1u); all = gl_NumWorkGroups.x * 10u + gl_NumWorkGroups.y; }");
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, sums);
    glClearBufferData(GL_SHADER_STORAGE_BUFFER, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);
    glDispatchComputeIndirect(0);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof r, r);
    printf("indirect groups: %u, %u, %u\n", r[0], r[1], r[2]);
    // Barriers in loops and branches that depend on what a buffer says, cases that go on in the next, structures chosen as a whole.
    const unsigned rounds[] = {3, 0};
    storage(3, sizeof rounds, rounds);
    program("clayout(local_size_x = 16) in; layout(std430, binding = 3) buffer Rounds { uint rounds; uint result; }; shared uint v[2][gl_WorkGroupSize.x];\n"
            "struct One { float a[4]; }; struct Two { float a[4]; }; float sum(One x) { return x.a[0] + x.a[3]; } float sum(Two x) { return 100.0; }\n"
            "#define NOTHING() barrier()\n#define JOIN(a, b) a##b\n"
            "uint kind(uint k) { uint r = 0u; switch (k) { case 0u: r += 1u; case 1u: r += 10u; break; case 2u: case 3u: { r += 100u; } default: r += 1000u; } return r; }\n"
            "void main() { uint me = gl_LocalInvocationID.x; v[0][me] = me;\n"
            "  for (uint i = 0u; i < rounds; ++i) { NOTHING(); v[1][me] = v[0][(me + 1u) % 16u]; barrier(); v[0][me] = v[1][me]; }\n"
            "  One x, y; for (int i = 0; i < 4; ++i) { x.a[i] = float(i); y.a[i] = 7.0; } x.a[int(me) & 3] += 1.0; One z = me == 99u ? y : x; barrier();\n"
            "  if (me == 4u) result = v[0][JOIN(m, e)] + uint(sum(z)) * 100u + (kind(0u) + kind(1u) + kind(2u) + kind(9u)) * 1000u; }");
    glDispatchCompute(1, 1, 1);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof rounds, r);
    printf("barriers and cases: %u\n", r[1]);
    program("clayout(local_size_x = 16) in; layout(std430, binding = 3) buffer Rounds { uint rounds; uint result; }; void main() { result = rounds + 7u; }");  // all of them the same
    glDispatchCompute(1, 1, 1);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof rounds, r);
    printf("written by all: %u\n", r[1]);
    // One buffer read as one block and written as another: points made of other points, each by its own list of numbers and weights.
    constexpr int kFrom = 200, kMade = 3000, kEach = 5;
    static float points[(kFrom + kMade) * 3], weights[kMade * kEach];
    static int sizes[kMade], offsets[kMade], indices[kMade * kEach];
    for (int i = 0; i < kMade; ++i) {
        sizes[i] = 1 + i % kEach, offsets[i] = i * kEach;
        for (int k = 0; k < kEach; ++k) indices[i * kEach + k] = (i * 7 + k * 31) % kFrom, weights[i * kEach + k] = float(k + 1);
    }
    const GLuint all = storage(0, sizeof points, nullptr);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, all);
    for (int i = 0; i < kFrom * 3; ++i) points[i] = float(i % 97);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, all), glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, kFrom * 12, points);
    storage(2, sizeof sizes, sizes), storage(3, sizeof offsets, offsets), storage(4, sizeof indices, indices), storage(5, sizeof weights, weights);
    const GLuint by = program("clayout(local_size_x = 64) in; uniform int from = 0; uniform int to; uniform int first = 0; uniform int last;\n"
            "layout(std430, binding = 0) readonly buffer From { float from_points[]; }; layout(std430, binding = 1) writeonly buffer To { float to_points[]; };\n"
            "layout(std430, binding = 2) readonly buffer Sizes { int sizes[]; }; layout(std430, binding = 3) readonly buffer Offsets { int offsets[]; };\n"
            "layout(std430, binding = 4) readonly buffer Indices { int indices[]; }; layout(std430, binding = 5) readonly buffer Weights { float weights[]; };\n"
            "struct Vertex { float data[3]; };\n"
            "void clear(out Vertex v) { for (int i = 0; i < 3; ++i) v.data[i] = 0; }\n"
            "Vertex read(int at) { Vertex v; int n = from + at * 3; for (int i = 0; i < 3; ++i) v.data[i] = from_points[n + i]; return v; }\n"
            "void write(int at, Vertex v) { int n = to + at * 3; for (int i = 0; i < 3; ++i) to_points[n + i] = v.data[i]; }\n"
            "void add(inout Vertex v, const Vertex w, float by) { for (int i = 0; i < 3; ++i) v.data[i] += by * w.data[i]; }\n"
            "void main() { int now = int(gl_GlobalInvocationID.x) + first; if (now >= last) return; Vertex sum; clear(sum); int at = offsets[now], n = sizes[now];\n"
            "  for (int i = 0; i < n; ++i) { int k = at + i; add(sum, read(indices[k]), weights[k]); } write(now, sum); }");
    auto number = [&](const char* name, int v) { reinterpret_cast<PFNGLUNIFORM1IPROC>(wglGetProcAddress("glUniform1i"))(glGetUniformLocation(by, name), v); };
    number("to", kFrom * 3), number("last", kMade);
    glDispatchCompute((kMade + 63) / 64, 1, 1);
    static float made[(kFrom + kMade) * 3];
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, all), glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof made, made);
    int wrong = 0, first_wrong = -1;
    for (int i = 0; i < kMade * 3; ++i) {
        float want = 0;
        for (int k = 0; k < sizes[i / 3]; ++k) want += weights[i / 3 * kEach + k] * points[indices[i / 3 * kEach + k] * 3 + i % 3];
        if (made[kFrom * 3 + i] != want && !wrong++) first_wrong = i;
    }
    printf("one buffer, two blocks: %d wrong, first %d\n", wrong, first_wrong);
    // What is only done on a condition: one side of ?:, and the right sides of && and ||.
    const unsigned asked[] = {3, 0, 0, 0, 0, 0};
    storage(3, sizeof asked, asked);
    program("clayout(local_size_x = 1) in; layout(std430, binding = 3) buffer Asked { uint n; uint r[5]; }; int seed = 0;\n"
            "int half_of(float m, inout float u) { if (u >= m) { u -= m; return 1; } return 0; } int other(float m, inout float u) { u += 100.0 * m; return 7; }\n"
            "int next() { return ++seed; } bool at(inout int i) { i += 10; return true; } int given(out int a) { a = 5; return 1; }\n"
            "void main() { bool no = n == 99u; float u = 0.875; int q = 0; float m = 0.5;\n"
            "  for (int i = 0; i < 3; ++i, m *= 0.5) q = q * 10 + (no ? other(m, u) : half_of(m, u)); r[0] = uint(q) * 1000u + uint(u * 100.0);\n"
            "  int a = no ? next() : 4; a += !no ? next() : next(); r[1] = uint(a * 10 + seed);\n"
            "  int i = 1; bool x = no && at(i), y = !no || at(i), z = !no && (no || at(i)); r[2] = uint(i) + (x ? 1000u : 0u) + (y ? 2000u : 0u) + (z ? 4000u : 0u);\n"
            "  int k = 2, l = 3; int v = no ? k++ : (l += 4); if (no && ++k > 0) v = 0; r[3] = uint(k * 100 + l * 10 + v);\n"
            "  int o = 8; int w = no ? given(o) : (no ? given(o) : 2); r[4] = uint(o * 10 + w); }");
    glDispatchCompute(1, 1, 1);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof asked, r);
    printf("on a condition: %u %u %u %u %u\n", r[1], r[2], r[3], r[4], r[5]);
    // Buffers that stay mapped: one that the program writes, one that the GPU does.
    auto lasting = [&](GLuint at, GLbitfield how) {
        GLuint b;
        glGenBuffers(1, &b), glBindBufferBase(GL_SHADER_STORAGE_BUFFER, at, b);
        reinterpret_cast<PFNGLBUFFERSTORAGEPROC>(wglGetProcAddress("glBufferStorage"))(GL_SHADER_STORAGE_BUFFER, 4096, nullptr, how | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
        return static_cast<volatile unsigned*>(glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, 4096, how | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT));
    };
    volatile unsigned *into = lasting(6, GL_MAP_WRITE_BIT), *out_of = lasting(7, GL_MAP_READ_BIT);
    program("clayout(local_size_x = 1) in; layout(std430, binding = 6) readonly buffer In { uint v[1024]; }; layout(std430, binding = 7) writeonly buffer Out { uint w[1024]; };\n"
            "void main() { uint i = gl_GlobalInvocationID.x; w[i] = v[i] + v[1023] + 1u; }");
    unsigned got[3] = {};
    for (unsigned k = 0; k < 3; ++k) {
        into[5] = 10 * k, into[1023] = 100 * k;
        glDispatchCompute(8, 1, 1);
        const GLsync s = reinterpret_cast<PFNGLFENCESYNCPROC>(wglGetProcAddress("glFenceSync"))(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        while (reinterpret_cast<PFNGLCLIENTWAITSYNCPROC>(wglGetProcAddress("glClientWaitSync"))(s, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000) == GL_TIMEOUT_EXPIRED) {}
        got[k] = out_of[5];
    }
    printf("lasting maps: %u %u %u, %x\n", got[0], got[1], got[2], glGetError());
    well("groups");
}

static void images(GLuint f) {
    const GLuint colors = texture(GL_RGBA8, 16, 16), counts = texture(GL_R32UI, 16, 16), wide = texture(GL_RGBA16F, 16, 16);
    glBindImageTexture(0, colors, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glBindImageTexture(1, counts, 0, GL_FALSE, 0, GL_READ_WRITE, GL_R32UI);
    glBindImageTexture(2, wide, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA16F);
    program("clayout(local_size_x = 4, local_size_y = 4) in;\n"
            "layout(rgba8, binding = 0) writeonly uniform image2D colors; layout(r32ui, binding = 1) uniform uimage2D counts; layout(rgba16f, binding = 2) uniform image2D wide;\n"
            "void main() { ivec2 at = ivec2(gl_GlobalInvocationID.xy); imageStore(colors, at, vec4(vec2(at) / 15.0, 1.0, 1.0)); imageAtomicAdd(counts, ivec2(3, 4), 1u);\n"
            "  imageStore(wide, at, vec4(float(at.x), float(at.y), float(imageSize(wide).x), 0.5)); }");
    glDispatchCompute(4, 4, 1);
    program("clayout(local_size_x = 4, local_size_y = 4) in; layout(rgba16f, binding = 2) uniform image2D wide;\n"
            "void main() { ivec2 at = ivec2(gl_GlobalInvocationID.xy); vec4 v = imageLoad(wide, at); memoryBarrierImage(); imageStore(wide, at, v * 2.0); }");
    glDispatchCompute(4, 4, 1);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colors, 0);
    look("an image", 15, 3);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, counts, 0);
    unsigned n = 0;
    glReadPixels(3, 4, 1, 1, GL_RED_INTEGER, GL_UNSIGNED_INT, &n);
    printf("counted: %u\n", n);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, wide, 0);
    float v[4] = {};
    glReadPixels(5, 6, 1, 1, GL_RGBA, GL_FLOAT, v);
    printf("read and written: %g %g %g %g\n", v[0], v[1], v[2], v[3]);
    // Values of a buffer as an image, and layers.
    const GLuint b = storage(0, 64);
    GLuint t, layers;
    glGenTextures(1, &t), glBindTexture(GL_TEXTURE_BUFFER, t), glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA8, b);
    glGenTextures(1, &layers), glBindTexture(GL_TEXTURE_2D_ARRAY, layers), glTexStorage3D(GL_TEXTURE_2D_ARRAY, 2, GL_RGBA8, 8, 8, 3);
    glBindImageTexture(0, t, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8), glBindImageTexture(1, layers, 1, GL_TRUE, 0, GL_WRITE_ONLY, GL_RGBA8);
    program("clayout(local_size_x = 4) in; layout(rgba8, binding = 0) writeonly uniform imageBuffer list; layout(rgba8, binding = 1) writeonly uniform image2DArray layers;\n"
            "void main() { int i = int(gl_GlobalInvocationID.x); imageStore(list, i, vec4(1.0, 0.0, float(i) / 15.0, 1.0)); imageStore(layers, ivec3(i & 3, i >> 2, 2), vec4(0.0, float(i) / 15.0, 0.0, 1.0)); }");
    glDispatchCompute(4, 1, 1);
    BYTE p[64];
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 64, p);
    printf("a buffer as an image: %02x%02x%02x%02x\n", p[20], p[21], p[22], p[23]);
    BYTE all[4 * 4 * 3][4];
    glGetTexImage(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA, GL_UNSIGNED_BYTE, all);
    printf("a layer: %02x%02x%02x%02x\n", all[32 + 7][0], all[32 + 7][1], all[32 + 7][2], all[32 + 7][3]);
    well("images");
}

static void indirect() {
    // Four quarters: each draw has its place from its number, or from the first instance or vertex.
    const char* const kPlace = "vflat out vec4 c; out vec4 color; uniform int by;\n"
                               "void main() { vec2 at = vec2(gl_VertexID & 1, (gl_VertexID >> 1) & 1); int n = by == 0 ? gl_DrawIDARB : by == 1 ? gl_BaseInstanceARB + gl_InstanceID : (gl_VertexID >> 2);\n"
                               "  gl_Position = vec4(at + vec2(n & 1, n >> 1) - 1.0, 0.0, 1.0); color = vec4(float(n + 1) / 4.0, float(gl_BaseInstanceARB) / 4.0, float(gl_BaseVertexARB) / 16.0, 1.0); c = color; }";
    struct Arrays { unsigned count, instances, first, instance; } a[4];
    struct Elements { unsigned count, instances, first; int base; unsigned instance; } e[4];
    for (unsigned i = 0; i < 4; ++i) a[i] = {4, 1, i * 4, i}, e[i] = {4, 1, 4, int(i) * 4 - 4, 3 - i};
    const GLuint p = program(kPlace, kColor);
    const GLint by = glGetUniformLocation(p, "by");
    auto four = [&](const char* what) { printf("%s\n", what), look("  0", 8, 8), look("  1", 40, 8), look("  2", 8, 40), look("  3", 40, 40), clear(); };
    auto uniform = [&](int v) { reinterpret_cast<PFNGLUNIFORM1IPROC>(wglGetProcAddress("glUniform1i"))(by, v); };
    const GLuint known = buffer(GL_DRAW_INDIRECT_BUFFER, sizeof a, a);
    uniform(0), glMultiDrawArraysIndirect(GL_TRIANGLE_STRIP, nullptr, 4, 0), four("arrays, known here");
    unsigned short list[8] = {0, 0, 0, 0, 4, 5, 6, 7};
    buffer(GL_ELEMENT_ARRAY_BUFFER, sizeof list, list);
    // The same, written by the GPU.
    storage(0, sizeof a + sizeof e);
    storage(1, sizeof a, a), storage(2, sizeof e, e);
    program("clayout(local_size_x = 1) in; layout(std430, binding = 0) buffer To { uint to[]; }; layout(std430, binding = 1) buffer A { uint a[16]; }; layout(std430, binding = 2) buffer E { uint e[20]; };\n"
            "void main() { for (int i = 0; i < 16; ++i) to[i] = a[i]; for (int i = 0; i < 20; ++i) to[16 + i] = e[i]; }");
    glDispatchCompute(1, 1, 1);
    GLint there = 0;
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, 0, &there);
    glUseProgram(p), glBindBuffer(GL_DRAW_INDIRECT_BUFFER, GLuint(there));
    uniform(0), glMultiDrawArraysIndirect(GL_TRIANGLE_STRIP, nullptr, 4, 0), four("arrays, known there, by number");
    uniform(1), glMultiDrawArraysIndirect(GL_TRIANGLE_STRIP, nullptr, 4, 16), four("by instance");
    uniform(2), glMultiDrawArraysIndirect(GL_TRIANGLE_STRIP, nullptr, 4, 16), four("by vertex");
    uniform(1), glMultiDrawElementsIndirect(GL_TRIANGLE_STRIP, GL_UNSIGNED_SHORT, (void*)64, 4, 20), four("elements, by instance");
    uniform(2), glMultiDrawElementsIndirect(GL_TRIANGLE_STRIP, GL_UNSIGNED_SHORT, (void*)64, 4, 20), four("elements, by vertex");
    uniform(2), glDrawArraysIndirect(GL_TRIANGLE_FAN, (void*)16), look("a fan", 40, 8), clear();
    (void)known;
    well("indirect");
}

static void drawn() {
    // Vertices from a storage block, and what fragments write.
    const float at[] = {-1, -1, 3, -1, -1, 3};
    storage(3, sizeof at, at);
    const unsigned none[4] = {};
    const GLuint seen = storage(4, sizeof none, none);
    const GLuint counter = buffer(GL_ATOMIC_COUNTER_BUFFER, 16, none);
    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, counter);
    program("vlayout(std430, binding = 3) readonly buffer At { vec2 at[]; }; out vec4 color; void main() { gl_Position = vec4(at[gl_VertexID], 0.0, 1.0); color = vec4(1.0, 0.5, 0.0, 1.0); }",
            "flayout(early_fragment_tests) in; layout(std430, binding = 4) buffer Seen { uint n; uint highest; }; layout(binding = 0, offset = 4) uniform atomic_uint counter;\n"
            "in vec4 color; out vec4 result; void main() { atomicAdd(n, 1u); atomicMax(highest, uint(gl_FragCoord.x) * 100u + uint(gl_FragCoord.y)); atomicCounterIncrement(counter); result = color; }");
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned r[4];
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, seen), glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, r);
    printf("fragments: %u, up to %u\n", r[0], r[1]);
    glGetBufferSubData(GL_ATOMIC_COUNTER_BUFFER, 0, 16, r);
    printf("counter: %u %u\n", r[0], r[1]);
    look("from a storage block", 32, 32);
    // A framebuffer with nothing on it.
    GLuint f, before = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, reinterpret_cast<GLint*>(&before));
    glGenFramebuffers(1, &f), glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, 32), glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_HEIGHT, 32);
    printf("without pictures: %d\n", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glClearBufferData(GL_SHADER_STORAGE_BUFFER, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, nullptr);
    glViewport(0, 0, 32, 32), glDrawArrays(GL_TRIANGLES, 0, 3);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 16, r);
    printf("fragments: %u, up to %u\n", r[0], r[1]);
    glBindFramebuffer(GL_FRAMEBUFFER, before), glViewport(0, 0, 64, 64);
    well("drawn");
}

static void views(GLuint f) {
    GLuint layers, one, other;
    BYTE some[3][4][4][4];
    for (int l = 0; l < 3; ++l) for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) some[l][y][x][0] = BYTE(l * 64), some[l][y][x][1] = BYTE(x * 16), some[l][y][x][2] = BYTE(y * 16), some[l][y][x][3] = 255;
    glGenTextures(1, &layers), glBindTexture(GL_TEXTURE_2D_ARRAY, layers), glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 4, 4, 3);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 0, 4, 4, 3, GL_RGBA, GL_UNSIGNED_BYTE, some);
    glGenTextures(1, &one), glTextureView(one, GL_TEXTURE_2D, layers, GL_RGBA8, 0, 1, 2, 1);
    glGenTextures(1, &other), glTextureView(other, GL_TEXTURE_2D, layers, GL_R32UI, 0, 1, 1, 1);
    program(kAll, "funiform sampler2D one; uniform usampler2D other; out vec4 result; void main() { uint v = texelFetch(other, ivec2(3, 2), 0).r; vec4 c = texelFetch(one, ivec2(1, 3), 0);\n"
                  "  result = vec4(c.rgb, v == 0xFF203040u ? 1.0 : 0.0); }");
    GLint p = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &p);
    reinterpret_cast<PFNGLUNIFORM1IPROC>(wglGetProcAddress("glUniform1i"))(glGetUniformLocation(GLuint(p), "other"), 1);
    glActiveTexture(GL_TEXTURE1), glBindTexture(GL_TEXTURE_2D, other), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, one), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    look("views", 5, 5);
    // What is written through the view is in the texture.
    glBindImageTexture(0, other, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32UI);
    program("clayout(local_size_x = 1) in; layout(r32ui, binding = 0) writeonly uniform uimage2D to; void main() { imageStore(to, ivec2(0, 0), uvec4(0xFF112233u)); }");
    glDispatchCompute(1, 1, 1);
    glBindTexture(GL_TEXTURE_2D_ARRAY, layers), glGetTexImage(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA, GL_UNSIGNED_BYTE, some);
    printf("through a view: %02x%02x%02x%02x, beside it: %02x\n", some[1][0][0][0], some[1][0][0][1], some[1][0][0][2], some[1][0][0][3], some[1][0][1][1]);
    const GLuint copy = texture(GL_RGBA8, 8, 8);
    glCopyImageSubData(layers, GL_TEXTURE_2D_ARRAY, 0, 1, 1, 2, copy, GL_TEXTURE_2D, 0, 4, 4, 0, 2, 2, 1);
    GLuint before = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, reinterpret_cast<GLint*>(&before));
    glBindFramebuffer(GL_FRAMEBUFFER, f), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, copy, 0);
    look("a copy", 5, 5);
    // The stencil as a texture.
    const GLuint deep = texture(GL_DEPTH24_STENCIL8, 8, 8);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, deep, 0);
    glClearStencil(77), glClear(GL_STENCIL_BUFFER_BIT);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, before);
    glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_STENCIL_INDEX);
    program(kAll, "funiform usampler2D stencil; out vec4 result; void main() { result = vec4(float(texelFetch(stencil, ivec2(2, 2), 0).r) / 255.0, 0.0, 0.0, 1.0); }");
    glDrawArrays(GL_TRIANGLES, 0, 3);
    look("stencil", 5, 5);
    well("views");
}

static void state() {
    // Places and colors in one buffer, described apart from it; two instances.
    struct { float at[2]; BYTE color[4]; } v[4] = {{{-1, -1}, {255, 0, 0, 255}}, {{0, -1}, {255, 0, 0, 255}}, {{-1, 0}, {255, 0, 0, 255}}, {{0, 0}, {255, 0, 0, 255}}};
    const float moved[4] = {5, 5, 0, 1};
    const GLuint b = buffer(GL_ARRAY_BUFFER, sizeof v, v), m = buffer(GL_ARRAY_BUFFER, sizeof moved, moved);
    program("vlayout(location = 0) in vec2 at; layout(location = 1) in vec4 c; layout(location = 2) in vec2 moved; out vec4 color; void main() { gl_Position = vec4(at + moved, 0.0, 1.0); color = c; }", kColor);
    glBindVertexBuffer(3, b, 0, sizeof v[0]), glBindVertexBuffer(4, m, 0, 8), glVertexBindingDivisor(4, 1);
    glVertexAttribFormat(0, 2, GL_FLOAT, GL_FALSE, 0), glVertexAttribFormat(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 8), glVertexAttribFormat(2, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexAttribBinding(0, 3), glVertexAttribBinding(1, 3), glVertexAttribBinding(2, 4);
    for (GLuint i = 0; i < 3; ++i) glEnableVertexAttribArray(i);
    clear(), glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, 1, 1);
    for (GLuint i = 0; i < 3; ++i) glDisableVertexAttribArray(i);
    look("the second instance", 16, 48), look("not here", 16, 16);
    // Turned over, with depths from 0 to 1.
    GLint p = 0;
    program("vout vec4 color; void main() { gl_Position = vec4(gl_VertexID & 1, gl_VertexID >> 1, 0.0, 1.0); color = vec4(1.0); }", kColor);
    glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE), clear(), glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    look("turned over", 48, 16), look("not here", 48, 48);
    glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    // Two viewports, chosen by a geometry shader that runs twice.
    program(kAll, "glayout(triangles, invocations = 2) in; layout(triangle_strip, max_vertices = 3) out; out vec4 color;\n"
                  "void main() { for (int i = 0; i < 3; ++i) { gl_ViewportIndex = gl_InvocationID; color = gl_InvocationID == 0 ? vec4(0.0, 1.0, 0.0, 1.0) : vec4(0.0, 0.0, 1.0, 1.0); gl_Position = gl_in[i].gl_Position; EmitVertex(); } EndPrimitive(); }", kColor);
    glViewportIndexedf(0, 0, 0, 32, 64), glViewportIndexedf(1, 32, 0, 32, 64), clear(), glDrawArrays(GL_TRIANGLES, 0, 3);
    BYTE one[4], two[4];
    glReadPixels(10, 30, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, one), glReadPixels(50, 30, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, two);
    // Mali's GPUs up to the G78 have one viewport only: there both are drawn on the first, one after the other.
    printf("viewports: %d\n", (one[1] == 255 && !one[2] && two[2] == 255 && !two[1]) || (one[2] == 255 && !two[2]));
    glViewport(0, 0, 64, 64);
    // Each picture is mixed in its own way.
    const GLuint second = texture(GL_RGBA8, 64, 64);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, second, 0);
    const GLenum both[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, both), glClearColor(0.25f, 0.25f, 0.25f, 1), glClear(GL_COLOR_BUFFER_BIT);
    program(kAll, "flayout(location = 0) out vec4 a; layout(location = 1) out vec4 b; layout(location = 5) uniform vec4 c; void main() { a = c; b = c; }");
    glGetIntegerv(GL_CURRENT_PROGRAM, &p);
    glProgramUniform4f(GLuint(p), 5, 0.5f, 0, 0, 1);
    glEnable(GL_BLEND), glBlendFunci(0, GL_ONE, GL_ONE), glBlendFunci(1, GL_ONE, GL_ZERO), glDrawArrays(GL_TRIANGLES, 0, 3), glDisable(GL_BLEND);
    look("added", 5, 5), look("put", 5, 5, GL_COLOR_ATTACHMENT1);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0), glDrawBuffers(1, both);
    printf("location: %d\n", glGetUniformLocation(GLuint(p), "c"));
    well("state");
}

static void functions() {
    const GLuint t = texture(GL_RGBA8, 4, 4, 3);
    BYTE some[16][4];
    for (int i = 0; i < 16; ++i) some[i][0] = BYTE(i), some[i][1] = BYTE(i * 2), some[i][2] = 0, some[i][3] = 255;
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, some);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    (void)t;
    const GLuint out = storage(0, 256);
    const GLuint p = program("clayout(local_size_x = 1) in; layout(binding = 0) uniform sampler2D look; layout(std430, binding = 0) buffer Out { int n[]; } o;\n"
        "layout(std140, binding = 1) uniform Known { vec4 v; } known; layout(std430, binding = 6) readonly buffer More { mat2 m; vec3 v; } more;\n"
        "int at = 0; void put(int v) { o.n[at++] = v; } void put(uint v) { put(int(v)); } void put(float v) { put(int(round(v * 1000.0))); }\n"
        "void change(inout int v, out int w) { w = v * 2; v += 1; }\n"
        "void main() { vec4 g = textureGather(look, vec2(0.5), 1) * 255.0; put(g.x); put(g.y); put(g.z); put(g.w);\n"
        "  put(textureQueryLevels(look)); put(bitfieldExtract(0xABCD, 4, 8)); put(bitfieldExtract(-16, 2, 6)); put(bitfieldInsert(0u, 0xFFu, 4, 4)); put(bitCount(0xFF)); put(findMSB(256)); put(findLSB(48)); put(bitfieldReverse(1u) >> 31);\n"
        "  put(packUnorm4x8(vec4(1.0, 0.0, 1.0, 0.0))); put(unpackHalf2x16(packHalf2x16(vec2(1.5, -2.0))).y); uint carry; put(uaddCarry(0xFFFFFFFFu, 2u, carry)); put(carry); uint high, low; umulExtended(0x10000u, 0x30000u, high, low); put(high);\n"
        "  int e; put(frexp(8.0, e)); put(e); change(o.n[40], o.n[41]); put(o.n[40] + o.n[41]); int k = 3; while (k-- > 0) at++; put(fma(2.0, 3.0, 4.0)); const int list[] = int[](5, 6, 7); put(list[2]); put(more.m[1].x + more.v.z + known.v.y); }");
    const float known[4] = {0, 0.5f, 0, 0}, more[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    glBindBufferBase(GL_UNIFORM_BUFFER, 1, buffer(GL_UNIFORM_BUFFER, sizeof known, known)), storage(6, sizeof more, more);
    int n[64] = {};
    n[40] = 10;
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, out), glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof n, n, GL_DYNAMIC_COPY);
    glDispatchCompute(1, 1, 1);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof n, n);
    printf("functions:");
    for (int i = 0; i < 27; ++i) printf(" %d", n[i]);
    printf("\n");
    // What the program tells about itself.
    GLint blocks = 0, longest = 0, binding[2] = {}, size[3] = {};
    char name[32] = "";
    glGetProgramInterfaceiv(p, GL_SHADER_STORAGE_BLOCK, GL_ACTIVE_RESOURCES, &blocks), glGetProgramInterfaceiv(p, GL_SHADER_STORAGE_BLOCK, GL_MAX_NAME_LENGTH, &longest);
    const GLuint i = glGetProgramResourceIndex(p, GL_SHADER_STORAGE_BLOCK, "More");
    const GLenum what[] = {GL_BUFFER_BINDING, GL_BUFFER_DATA_SIZE};
    glGetProgramResourceiv(p, GL_SHADER_STORAGE_BLOCK, i, 2, what, 2, nullptr, binding), glGetProgramResourceName(p, GL_SHADER_STORAGE_BLOCK, i, sizeof name, nullptr, name);
    glGetProgramiv(p, GL_COMPUTE_WORK_GROUP_SIZE, size);
    printf("blocks: %d, %d, %s at %d with %d, group %d\n", blocks, longest, name, binding[0], binding[1], size[0] * size[1] * size[2]);
    glShaderStorageBlockBinding(p, i, 9), glGetProgramResourceiv(p, GL_SHADER_STORAGE_BLOCK, i, 1, what, 1, nullptr, binding);
    printf("then at %d\n", binding[0]);
    well("functions");
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WNDCLASSW c{};
    c.style = CS_OWNDC, c.lpfnWndProc = DefWindowProcW, c.lpszClassName = L"gl";
    RegisterClassW(&c);
    HWND w = CreateWindowW(L"gl", L"gl", WS_POPUP | WS_VISIBLE, 0, 0, 100, 100, nullptr, nullptr, nullptr, nullptr);
    HDC dc = GetDC(w);
    PIXELFORMATDESCRIPTOR d{sizeof d, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    d.cDepthBits = 24;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &d), &d);
    HGLRC gl = wglCreateContext(dc);
    if (!wglMakeCurrent(dc, gl)) return printf("no OpenGL: %lu\n", GetLastError()), 1;
    printf("without a wish: %.3s\n", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    const int wish[] = {0x2091, 4, 0x2092, 3, 0x9126, 1, 0};
    const auto make = reinterpret_cast<HGLRC(WINAPI*)(HDC, HGLRC, const int*)>(wglGetProcAddress("wglCreateContextAttribsARB"));
    gl = make(dc, nullptr, wish);
    if (!gl || !wglMakeCurrent(dc, gl)) return printf("no OpenGL 4.3: %lu\n", GetLastError()), 1;
    printf("with one: %.3s, %.4s\n", reinterpret_cast<const char*>(glGetString(GL_VERSION)), reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION)));
#define X(a, b) if (!(gl##b = (PFNGL##a##PROC)wglGetProcAddress(!strcmp(#b, "MemoryBarrier_") ? "glMemoryBarrier" : "gl" #b))) return printf("no gl%s\n", #b), 1;
    NEEDS(X)
#undef X
    GLuint array, f, g;
    glGenVertexArrays(1, &array), glBindVertexArray(array), glGenFramebuffers(1, &f), glGenFramebuffers(1, &g);
    numbers(), groups(), images(g);
    glBindFramebuffer(GL_FRAMEBUFFER, f), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture(GL_RGBA8, 64, 64), 0);
    glViewport(0, 0, 64, 64), clear();
    indirect(), drawn(), views(g), state(), functions();
    printf("done: %x\n", glGetError());
}
