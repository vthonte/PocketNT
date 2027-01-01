// What came to OpenGL with 3.2 and 3.3, and points and lines of any width: drawn on a texture and read back.
#include <windows.h>

#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <string.h>

#define NEEDS(X) X(CREATESHADER, CreateShader) X(SHADERSOURCE, ShaderSource) X(COMPILESHADER, CompileShader) X(GETSHADERINFOLOG, GetShaderInfoLog) X(GETSHADERIV, GetShaderiv) \
    X(CREATEPROGRAM, CreateProgram) X(ATTACHSHADER, AttachShader) X(LINKPROGRAM, LinkProgram) X(GETPROGRAMIV, GetProgramiv) X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(USEPROGRAM, UseProgram) \
    X(GETUNIFORMLOCATION, GetUniformLocation) X(UNIFORM1I, Uniform1i) X(UNIFORM1F, Uniform1f) X(UNIFORM4F, Uniform4f) X(GENBUFFERS, GenBuffers) X(BINDBUFFER, BindBuffer) X(BUFFERDATA, BufferData) \
    X(GETBUFFERSUBDATA, GetBufferSubData) X(VERTEXATTRIBPOINTER, VertexAttribPointer) X(ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray) X(GENVERTEXARRAYS, GenVertexArrays) \
    X(BINDVERTEXARRAY, BindVertexArray) X(BINDBUFFERBASE, BindBufferBase) X(GENFRAMEBUFFERS, GenFramebuffers) X(BINDFRAMEBUFFER, BindFramebuffer) X(FRAMEBUFFERTEXTURE, FramebufferTexture) \
    X(FRAMEBUFFERTEXTURE2D, FramebufferTexture2D) X(FRAMEBUFFERTEXTURELAYER, FramebufferTextureLayer) X(DRAWBUFFERS, DrawBuffers) X(BINDFRAGDATALOCATION, BindFragDataLocation) \
    X(BINDFRAGDATALOCATIONINDEXED, BindFragDataLocationIndexed) X(GETFRAGDATALOCATION, GetFragDataLocation) X(TRANSFORMFEEDBACKVARYINGS, TransformFeedbackVaryings) \
    X(BEGINTRANSFORMFEEDBACK, BeginTransformFeedback) X(ENDTRANSFORMFEEDBACK, EndTransformFeedback) X(TEXIMAGE3D, TexImage3D) X(GENQUERIES, GenQueries) X(BEGINQUERY, BeginQuery) \
    X(ENDQUERY, EndQuery) X(GETQUERYOBJECTUIV, GetQueryObjectuiv) X(DISABLEI, Disablei) X(ENABLEI, Enablei) X(VERTEXATTRIBP3UI, VertexAttribP3ui) X(VERTEXATTRIB4NUBV, VertexAttrib4Nubv) \
    X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus) X(GENRENDERBUFFERS, GenRenderbuffers) X(BINDRENDERBUFFER, BindRenderbuffer) X(RENDERBUFFERSTORAGEMULTISAMPLE, RenderbufferStorageMultisample) \
    X(FRAMEBUFFERRENDERBUFFER, FramebufferRenderbuffer) X(BLITFRAMEBUFFER, BlitFramebuffer)
#define X(a, b) static PFNGL##a##PROC gl##b;
NEEDS(X)
#undef X

static void look(const char* what, int x, int y, GLenum from = GL_COLOR_ATTACHMENT0) {
    BYTE p[4] = {1, 2, 3, 4};
    glReadBuffer(from);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    printf("%s: %02x%02x%02x%02x\n", what, p[0], p[1], p[2], p[3]);
}
static void clear() { glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); }
static void well(const char* what) { printf("%s: %x\n", what, glGetError()); }

// Texts with their kind before them: v, g or f.
static GLuint begin(const char* const* texts) {
    const GLuint p = glCreateProgram();
    for (; *texts; ++texts) {
        const GLuint s = glCreateShader(**texts == 'v' ? GL_VERTEX_SHADER : **texts == 'g' ? GL_GEOMETRY_SHADER : GL_FRAGMENT_SHADER);
        const char* all[] = {"#version 330\n", *texts + 1};
        glShaderSource(s, 2, all, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        char log[2000];
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) glGetShaderInfoLog(s, sizeof log, nullptr, log), printf("shader: %s\n%s\n", *texts, log);
        glAttachShader(p, s);
    }
    return p;
}
static GLuint end(GLuint p) {
    GLint ok = 0;
    char log[2000];
    glLinkProgram(p);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) glGetProgramInfoLog(p, sizeof log, nullptr, log), printf("program: %s\n", log);
    glUseProgram(p);
    return p;
}
template <typename... T>
static GLuint program(T... t) { const char* const all[] = {t..., nullptr}; return end(begin(all)); }

static const char kAll[] = "vvoid main() { gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); }";
static GLuint texture(GLenum internal, int w, int h, const void* data = nullptr, GLenum format = GL_RGBA) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, GL_UNSIGNED_BYTE, data);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    return t;
}

static void geometry() {
    program("vin vec2 at; out Corner { vec3 color; } o; void main() { o.color = vec3(at * 0.5 + 0.5, 1.0); gl_Position = vec4(at, 0.0, 1.0); }",
            "glayout(points) in; layout(triangle_strip, max_vertices = 4) out;\n"
            "in Corner { vec3 color; } i[]; out vec3 color; uniform float size;\n"
            "void corner(float x, float y) { color = i[0].color; gl_Position = gl_in[0].gl_Position + vec4(x, y, 0.0, 0.0) * size; EmitVertex(); }\n"
            "void main() { corner(-1.0, -1.0); corner(1.0, -1.0); corner(-1.0, 1.0); corner(1.0, 1.0); EndPrimitive(); }",
            "fin vec3 color; out vec4 result; void main() { result = vec4(color, 1.0); }");
    GLint n = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &n);
    glUniform1f(glGetUniformLocation(GLuint(n), "size"), 0.25f);
    const float at[] = {-0.5f, 0.5f, 0.5f, -0.5f};
    glBufferData(GL_ARRAY_BUFFER, sizeof at, at, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    clear();
    glDrawArrays(GL_POINTS, 0, 2);
    look("a square made of a point", 16, 48), look("its corner", 9, 41), look("beside it", 6, 48), look("the other", 48, 16);
    glDrawArrays(GL_TRIANGLES, 0, 2);
    well("triangles do not go into it");
}

static void layers() {
    GLuint t, f;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D_ARRAY, t);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 8, 8, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t, 0);
    clear();
    program(kAll, "glayout(triangles) in; layout(triangle_strip, max_vertices = 9) out; flat out int layer;\n"
                  "void main() { for (int l = 0; l < 3; l++) { for (int k = 0; k < gl_in.length(); k++) { layer = l; gl_Layer = l; gl_Position = gl_in[k].gl_Position; EmitVertex(); } EndPrimitive(); } }",
            "fflat in int layer; out vec4 result; void main() { result = vec4(float(layer) * 0.5, 0.0, 1.0, 1.0); }");
    glViewport(0, 0, 8, 8);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    for (int l = 0; l < 3; ++l) {
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t, 0, l);
        char name[20];
        sprintf(name, "layer %d", l);
        look(name, 4, 4);
    }
    glViewport(0, 0, 64, 64);
}

static void captured() {
    const char* const texts[] = {"vin vec2 at; out vec2 twice; flat out int number; void main() { twice = at * 2.0; number = gl_VertexID + 7; gl_Position = vec4(at, 0.5, 1.0); }",
                                 "fout vec4 result; void main() { result = vec4(1.0); }", nullptr};
    const char* const names[] = {"twice", "gl_Position", "number"};
    const float at[] = {1, 2, 3, 4, 5, 6};
    glBufferData(GL_ARRAY_BUFFER, sizeof at, at, GL_STATIC_DRAW);
    GLuint b[3], q;
    glGenBuffers(3, b), glGenQueries(1, &q);
    for (int apart = 0; apart < 2; ++apart) {
        const GLuint p = begin(texts);
        glTransformFeedbackVaryings(p, 3, names, apart ? GL_SEPARATE_ATTRIBS : GL_INTERLEAVED_ATTRIBS);
        end(p);
        for (int i = 0; i < 3; ++i) {
            glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, i, b[i]);
            glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, 256, nullptr, GL_DYNAMIC_COPY);
        }
        glEnable(GL_RASTERIZER_DISCARD);
        glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, q);
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS, 0, 2), glDrawArrays(GL_POINTS, 2, 1);
        glEndTransformFeedback();
        glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
        glDisable(GL_RASTERIZER_DISCARD);
        GLuint written = 0;
        glGetQueryObjectuiv(q, GL_QUERY_RESULT, &written);
        printf("%s: %u\n", apart ? "apart" : "captured", written);
        union { float f[21]; int i[21]; } all;
        if (!apart) {
            glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, b[0]);
            glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, sizeof all, &all);
            for (int i = 0; i < 21; i += 7) printf("  %g %g, %g %g %g %g, %d\n", all.f[i], all.f[i + 1], all.f[i + 2], all.f[i + 3], all.f[i + 4], all.f[i + 5], all.i[i + 6]);
        } else {
            glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, b[2]);
            glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 12, &all);
            printf("  %d %d %d\n", all.i[0], all.i[1], all.i[2]);
        }
    }
    well("captures");
}

static void parts() {  // of pictures, and of a program
    const BYTE one[] = {0x40, 0x80, 0xC0, 0xFF};
    const GLint turned[] = {GL_ONE, GL_ZERO, GL_BLUE, GL_RED};
    GLuint t = texture(GL_RGBA8, 1, 1, one);
    const GLuint p = program(kAll, "funiform sampler2D t; out vec4 result; vec4 seen(sampler2D s) { return texture(s, vec2(0.5)); } void main() { result = seen(t); }");
    glUniform1i(glGetUniformLocation(p, "t"), 0);
    glBindTexture(GL_TEXTURE_2D, t);
    glDrawArrays(GL_TRIANGLES, 0, 3), look("a texture", 5, 5);
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, turned);
    glDrawArrays(GL_TRIANGLES, 0, 3), look("its parts turned", 5, 5);
    program(kAll, "fvec4 color(float x); out vec4 result; void main() { result = color(0.5); }", "funiform float add; vec4 color(float x) { return vec4(x + add, x, 0.0, 1.0); }");
    glDrawArrays(GL_TRIANGLES, 0, 3), look("a shader of two texts", 5, 5);
    program(kAll, "fvec3 n = vec3(0.0, 2.0, 0.0); out vec4 result; void half_of(float x, out float y) { if (x > 9.0) y = x; } void main() { vec3 n = normalize(n); float y = 1.0; half_of(1.0, y); result = vec4(n, 1.0); }");
    glDrawArrays(GL_TRIANGLES, 0, 3), look("a name that hides itself", 5, 5);
    const GLuint lit = program(kAll, "funiform struct { vec4 color; float much; } light[3]; uniform struct { vec4 color; } plain; out vec4 result; void main() { result = light[2].color * light[1].much + plain.color; }");
    glUniform4f(glGetUniformLocation(lit, "light[2].color"), 1, 0, 0, 1), glUniform1f(glGetUniformLocation(lit, "light[1].much"), 0.5f);
    glUniform4f(glGetUniformLocation(lit, "plain.color"), 0, 1, 0, 0.5f);
    glDrawArrays(GL_TRIANGLES, 0, 3), look("structures without a name", 5, 5);
    const SHORT half[] = {0x4000, -0x4000, 0x7FFF, 0x7FFF};
    glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16_SNORM, 1, 1, 0, GL_RGBA, GL_SHORT, half);
    const GLuint sign = program(kAll, "funiform sampler2D t; out vec4 result; void main() { vec4 v = texture(t, vec2(0.5)); result = vec4(v.x, -v.y, v.zw); }");
    glUniform1i(glGetUniformLocation(sign, "t"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3), look("a texture with signs", 5, 5);
    well("so far");
    GLuint deep;
    glGenTextures(1, &deep), glBindTexture(GL_TEXTURE_3D, deep);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_DEPTH_COMPONENT24, 4, 4, 4, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    well("depths in a 3D texture");
}

static void colors() {
    GLuint f;
    const GLuint a = texture(GL_RGBA8, 64, 64), b = texture(GL_RGBA8, 64, 64);
    const GLenum both[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, both[0], GL_TEXTURE_2D, a, 0), glFramebufferTexture2D(GL_FRAMEBUFFER, both[1], GL_TEXTURE_2D, b, 0);
    glDrawBuffers(2, both);
    const char* const texts[] = {kAll, "fout vec4 first; out vec4 second; void main() { first = vec4(0.0, 0.25, 0.0, 0.0); second = vec4(0.25, 0.0, 0.0, 0.0); }", nullptr};
    GLuint p = begin(texts);
    glBindFragDataLocation(p, 1, "first"), glBindFragDataLocation(p, 0, "second");
    end(p);
    printf("places: %d %d\n", glGetFragDataLocation(p, "first"), glGetFragDataLocation(p, "second"));
    glClearColor(0, 0, 1, 1), glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE), glDisablei(GL_BLEND, 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    look("added", 5, 5), look("not added", 5, 5, GL_COLOR_ATTACHMENT1);
    glDrawBuffers(1, both), glEnable(GL_BLEND);
    p = begin((const char* const[]){kAll, "fout vec4 color; out vec4 cover; void main() { color = vec4(1.0, 0.0, 0.0, 1.0); cover = vec4(0.25, 1.0, 0.4, 1.0); }", nullptr});
    glBindFragDataLocationIndexed(p, 0, 0, "color"), glBindFragDataLocationIndexed(p, 0, 1, "cover");
    end(p);
    glClearColor(1, 1, 1, 1), glClear(GL_COLOR_BUFFER_BIT);
    glBlendFunc(GL_SRC1_COLOR, GL_ONE_MINUS_SRC1_COLOR);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    look("with a second color", 5, 5);
    glDisable(GL_BLEND);
    well("colors");
}

static void wide() {
    const GLuint p = program("vin vec2 at; void main() { gl_PointSize = 21.0; gl_Position = vec4(at, 0.0, 1.0); }", "fout vec4 result; uniform int kind; void main() { result = kind == 0 ? vec4(1.0) : vec4(step(0.5, gl_PointCoord), 0.0, 1.0); }");
    const float at[] = {0, 0, -1, 0, 1, 0};
    glBufferData(GL_ARRAY_BUFFER, sizeof at, at, GL_STATIC_DRAW);
    clear(), glDrawArrays(GL_POINTS, 0, 1);
    look("a point of one pixel", 38, 32);
    glPointSize(9), glDrawArrays(GL_POINTS, 0, 1);
    look("of nine", 35, 32), look("no more", 38, 32);
    glEnable(GL_PROGRAM_POINT_SIZE), glUniform1i(glGetUniformLocation(p, "kind"), 1), glEnable(GL_CULL_FACE);
    glDrawArrays(GL_POINTS, 0, 1);
    look("the shader's size, below on the right", 40, 24), look("above on the left", 24, 40);
    glDisable(GL_PROGRAM_POINT_SIZE), glUniform1i(glGetUniformLocation(p, "kind"), 0);
    clear(), glLineWidth(6), glDrawArrays(GL_LINES, 1, 2);
    look("a line of six", 32, 34), look("its other side", 10, 30), look("beside it", 32, 37);
    glLineWidth(1), glPointSize(1), glDisable(GL_CULL_FACE);
    // A plane that cuts what is on its other side.
    program("vout float gl_ClipDistance[1]; void main() { gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); gl_ClipDistance[0] = gl_Position.x; }",
            "fout vec4 result; void main() { result = vec4(0.0, 1.0, 0.0, 1.0); }");
    clear(), glDrawArrays(GL_TRIANGLES, 0, 3), look("not cut", 10, 32);
    clear(), glEnable(GL_CLIP_DISTANCE0), glDrawArrays(GL_TRIANGLES, 0, 3), look("cut", 10, 32), look("the rest", 50, 32);
    glDisable(GL_CLIP_DISTANCE0);
}

static void depths() {  // of several samples, copied to one
    GLuint r, f[2], t;
    glGenRenderbuffers(1, &r), glGenFramebuffers(2, f), glGenTextures(1, &t);
    glBindRenderbuffer(GL_RENDERBUFFER, r);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, 16, 16);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 16, 16, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, f[1]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, f[0]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r);
    glClearDepth(0.25), glClear(GL_DEPTH_BUFFER_BIT), glClearDepth(1);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f[1]);
    glBlitFramebuffer(0, 0, 16, 16, 0, 0, 16, 16, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, f[1]);
    float z = -1;
    glReadPixels(8, 8, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
    printf("depth: %.2f\n", z);
    well("depths");
}

// Matrices of every size made from matrices of every size.
static void matrices() {
    static char text[20000];
    char* t = text + sprintf(text, "fout vec4 c; uniform float one; void main() { c = vec4(0.0, 1.0, 0.0, 1.0); int at = 0;\n");
    for (int from = 0; from < 9; ++from) {
        const int fc = from / 3 + 2, fr = from % 3 + 2;
        t += sprintf(t, "mat%dx%d m%d; for (int i = 0; i < %d; ++i) for (int k = 0; k < %d; ++k) m%d[i][k] = one * float(10 * i + k + 5);\n", fc, fr, from, fc, fr, from);
        for (int to = 0; to < 9; ++to) {
            const int c = to / 3 + 2, r = to % 3 + 2;
            t += sprintf(t, "{ mat%dx%d x = mat%dx%d(m%d); for (int i = 0; i < %d; ++i) for (int k = 0; k < %d; ++k) if (x[i][k] != (i < %d && k < %d ? float(10 * i + k + 5) : i == k ? 1.0 : 0.0)) c = vec4(1.0, %d.0 / 255.0, %d.0 / 255.0, 1.0); }\n",
                         c, r, c, r, from, c, r, fc, fr, from, to);
        }
    }
    strcpy(t, "}");
    const GLuint p = program(kAll, text);
    glUniform1f(glGetUniformLocation(p, "one"), 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    look("matrices of matrices", 10, 10);
}

// What Blender's shaders do and Direct3D does not take as it is.
static void unusual() {
    const auto active = (PFNGLACTIVETEXTUREPROC)wglGetProcAddress("glActiveTexture");
    const BYTE four[] = {10, 0, 0, 0, 20, 0, 0, 0, 30, 0, 0, 0, 40, 0, 0, 0};
    GLuint whole, rows;
    glGenTextures(1, &rows);
    active(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_1D_ARRAY, rows);
    glTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_RGBA8, 5, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_1D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    active(GL_TEXTURE0);
    glGenTextures(1, &whole);
    glBindTexture(GL_TEXTURE_2D, whole);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 2, 2, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, four);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    const GLuint p = program(kAll,
        "funiform usampler2D whole; uniform sampler1DArray rows; uniform int one; out vec4 result;\n"
        "struct Huge { vec4 much[524287]; };\n"  // said, and not used
        "bool has(uint a, uint b) { return (a & b) != 0u; } bool has(int a, int b) { return (a & b) != 0; }\n"
        "void main() { vec3 v = vec3(0.0); v[one] = 0.5; v[one] += 0.5; mat2 m = mat2(0.0); m[one] = vec2(1.0, 0.0);\n"
        "ivec2 size = textureSize(rows, 0); uint there = texture(whole, vec2(0.75, 0.75)).r;\n"
        "result = vec4(there == 40u && size == ivec2(5, 3) ? 1.0 : 0.0, v.y, has(there, 8u) && has(one, 1) ? 1.0 : 0.0, m[1].x); }");
    glUniform1i(glGetUniformLocation(p, "whole"), 0);
    glUniform1i(glGetUniformLocation(p, "rows"), 1);
    glUniform1i(glGetUniformLocation(p, "one"), 1);
    clear();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    look("unusual shaders", 4, 4);
}

int main() {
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
#define X(a, b) if (!(gl##b = (PFNGL##a##PROC)wglGetProcAddress("gl" #b))) return printf("no gl%s\n", #b), 1;
    NEEDS(X)
#undef X
    using Numbers = BOOL(WINAPI*)(HDC, int, int, UINT, const int*, int*);
    const auto numbers = reinterpret_cast<Numbers>(wglGetProcAddress("wglGetPixelFormatAttribivARB"));
    const int how_many = 0x2000;  // WGL_NUMBER_PIXEL_FORMATS_ARB
    int formats = 0;
    const bool told = numbers && numbers(dc, 0, 0, 1, &how_many, &formats);
    printf("formats: %d, some, and no more than Windows lists with its own: %d\n", told, formats > 0 && formats <= DescribePixelFormat(dc, 1, 0, nullptr));
    int asked = 0, usable = 0;
    const int opengl = 0x2010;  // WGL_SUPPORT_OPENGL_ARB
    const int listed = DescribePixelFormat(dc, 1, 0, nullptr);
    for (int i = 1, yes; i <= listed; ++i) asked += numbers && numbers(dc, i, 0, 1, &opengl, &yes), usable += yes == 1;
    printf("each of them can be asked about: %d, those of the driver are usable: %d, and one more is an error: %d\n", asked == listed, usable == formats,
           numbers && !numbers(dc, listed + 1, 0, 1, &opengl, &asked));
    GLuint array, buffer, f;
    glGenVertexArrays(1, &array), glBindVertexArray(array), glGenBuffers(1, &buffer), glBindBuffer(GL_ARRAY_BUFFER, buffer), glEnableVertexAttribArray(0);
    glGenFramebuffers(1, &f);
    auto fresh = [&] {
        glBindFramebuffer(GL_FRAMEBUFFER, f);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture(GL_RGBA8, 64, 64), 0);
        glViewport(0, 0, 64, 64);
        clear();
    };
    fresh(), geometry(), layers();
    fresh(), captured(), parts(), colors();
    fresh(), wide(), depths();
    fresh(), matrices();
    fresh(), unusual();
    printf("done: %x\n", glGetError());
}
