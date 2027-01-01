// OpenGL as programs reach it, through Windows' opengl32.dll: a pixel format, a context, pictures that are read back.
#include <windows.h>

#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>
#include <stdio.h>

static void look(const char* what, int x, int y) {
    BYTE p[4] = {1, 2, 3, 4};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    printf("%s: %02x%02x%02x%02x\n", what, p[0], p[1], p[2], p[3]);
}

// The same for what a filter mixes, where one step in 255 is the driver's affair.
static void look_near(const char* what, int x, int y, int r, int g, int b) {
    BYTE p[4] = {1, 2, 3, 4};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    if (abs(p[0] - r) <= 1 && abs(p[1] - g) <= 1 && abs(p[2] - b) <= 1) p[0] = r, p[1] = g, p[2] = b;
    printf("%s: %02x%02x%02x%02x\n", what, p[0], p[1], p[2], p[3]);
}

// What the window shows, as another program would see it.
static void shown(HWND w, const char* what, int x, int y) {
    HDC dc = GetDC(w);
    printf("%s: %06lx\n", what, GetPixel(dc, x, y));
    ReleaseDC(w, dc);
}

#define NEEDS(X) X(CREATESHADER, CreateShader) X(SHADERSOURCE, ShaderSource) X(COMPILESHADER, CompileShader) X(GETSHADERINFOLOG, GetShaderInfoLog) \
    X(GETSHADERIV, GetShaderiv) X(CREATEPROGRAM, CreateProgram) X(ATTACHSHADER, AttachShader) X(LINKPROGRAM, LinkProgram) X(GETPROGRAMIV, GetProgramiv) \
    X(GETPROGRAMINFOLOG, GetProgramInfoLog) X(USEPROGRAM, UseProgram) X(GETUNIFORMLOCATION, GetUniformLocation) X(UNIFORM4FV, Uniform4fv) X(UNIFORMMATRIX4FV, UniformMatrix4fv) \
    X(GENBUFFERS, GenBuffers) X(BINDBUFFER, BindBuffer) X(BUFFERDATA, BufferData) X(VERTEXATTRIBPOINTER, VertexAttribPointer) X(ENABLEVERTEXATTRIBARRAY, EnableVertexAttribArray) \
    X(GENVERTEXARRAYS, GenVertexArrays) X(BINDVERTEXARRAY, BindVertexArray) X(VERTEXATTRIBDIVISOR, VertexAttribDivisor) X(DRAWARRAYSINSTANCED, DrawArraysInstanced) \
    X(GETUNIFORMBLOCKINDEX, GetUniformBlockIndex) X(UNIFORMBLOCKBINDING, UniformBlockBinding) X(BINDBUFFERBASE, BindBufferBase) X(GETATTRIBLOCATION, GetAttribLocation) \
    X(DRAWELEMENTSBASEVERTEX, DrawElementsBaseVertex)
#define X(a, b) PFNGL##a##PROC gl##b;
NEEDS(X)
#undef X

static GLuint program(const char* v, const char* f) {
    GLuint p = glCreateProgram();
    char log[2000];
    for (int i = 0; i < 2; ++i) {
        GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        glShaderSource(s, 1, i ? &f : &v, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) glGetShaderInfoLog(s, sizeof log, nullptr, log), printf("shader %d: %s\n", i, log);
        glAttachShader(p, s);
    }
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) glGetProgramInfoLog(p, sizeof log, nullptr, log), printf("program: %s\n", log);
    return p;
}

// Triangles with shaders, in a window of 300 x 150.
static void shaders() {
#define X(a, b) if (!(gl##b = (PFNGL##a##PROC)wglGetProcAddress("gl" #b))) return void(printf("no gl%s\n", #b));
    NEEDS(X)
#undef X
    const GLuint p = program(
        "#version 150\n"
        "#define SCALE 1.0\n"
        "in vec2 at; in vec4 color; in vec2 moved;\n"
        "uniform mat4 turn;\n"
        "layout(std140) uniform Scene { float dim; vec3 add; } scene;\n"
        "out vec4 c;\n"
        "void main() { c = color * scene.dim + vec4(scene.add, 0); gl_Position = turn * vec4(at * SCALE + moved, 0.0, 1.0); }\n",
        "#version 150\n"
        "in vec4 c; uniform vec4 tint[2]; out vec4 result;\n"
        "void main() { result = c * tint[1]; if (gl_FragCoord.x < 10.0) discard; }\n");
    GLuint array, b[4];
    glGenVertexArrays(1, &array);
    glBindVertexArray(array);
    glGenBuffers(4, b);
    // The left half, from the lowest row to the top; the two triangles have GL's order for the front.
    const struct { float x, y; BYTE c[4]; } v[] = {{-1, -1, {255, 0, 0, 255}}, {0, -1, {255, 0, 0, 255}}, {0, 1, {0, 0, 255, 255}}, {-1, 1, {0, 0, 255, 255}}};
    const WORD e[] = {0, 1, 2, 0, 2, 3};
    const float moved[] = {0, 0, 1, 0};
    const float scene[8] = {0.5f, 0, 0, 0, 0, 0.25f, 0, 0};
    glBindBuffer(GL_ARRAY_BUFFER, b[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    const GLint at = glGetAttribLocation(p, "at"), color = glGetAttribLocation(p, "color"), move = glGetAttribLocation(p, "moved");
    glVertexAttribPointer(at, 2, GL_FLOAT, GL_FALSE, sizeof *v, nullptr);
    glVertexAttribPointer(color, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof *v, (void*)8);
    glEnableVertexAttribArray(at), glEnableVertexAttribArray(color);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof e, e, GL_STATIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, b[2]);
    glBufferData(GL_UNIFORM_BUFFER, sizeof scene, scene, GL_DYNAMIC_DRAW);
    glUniformBlockBinding(p, glGetUniformBlockIndex(p, "Scene"), 3);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, b[2]);
    glUseProgram(p);
    const float one[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, tint[4] = {1, 1, 1, 1};
    glUniformMatrix4fv(glGetUniformLocation(p, "turn"), 1, GL_FALSE, one);
    glUniform4fv(glGetUniformLocation(p, "tint[1]"), 1, tint);
    glViewport(0, 0, 300, 150);  // it does not follow the window by itself
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_CULL_FACE);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    printf("drawn: %x\n", glGetError());
    look("the lowest row, red and a little green", 100, 0);
    look("the highest, blue", 100, 149);
    look("discarded", 5, 75);
    look("the right half", 200, 75);
    glFrontFace(GL_CW);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    look("the back is not drawn", 100, 0);
    glFrontFace(GL_CCW);
    // Twice, the second one moved to the right; from arrays, as a fan.
    glBindBuffer(GL_ARRAY_BUFFER, b[3]);
    glBufferData(GL_ARRAY_BUFFER, sizeof moved, moved, GL_STATIC_DRAW);
    glVertexAttribPointer(move, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(move), glVertexAttribDivisor(move, 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    glClearColor(0, 0.5f, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArraysInstanced(GL_TRIANGLE_FAN, 0, 4, 2);
    printf("instances: %x\n", glGetError());
    look("left", 100, 0);
    look("right, added to green", 250, 0);
    glDisable(GL_BLEND), glDisable(GL_CULL_FACE);
}

#define MORE(X) X(ACTIVETEXTURE, ActiveTexture) X(GENERATEMIPMAP, GenerateMipmap) X(GENFRAMEBUFFERS, GenFramebuffers) X(BINDFRAMEBUFFER, BindFramebuffer) \
    X(FRAMEBUFFERTEXTURE2D, FramebufferTexture2D) X(CHECKFRAMEBUFFERSTATUS, CheckFramebufferStatus) X(BLITFRAMEBUFFER, BlitFramebuffer) X(GENRENDERBUFFERS, GenRenderbuffers) \
    X(BINDRENDERBUFFER, BindRenderbuffer) X(RENDERBUFFERSTORAGE, RenderbufferStorage) X(RENDERBUFFERSTORAGEMULTISAMPLE, RenderbufferStorageMultisample) \
    X(FRAMEBUFFERRENDERBUFFER, FramebufferRenderbuffer) X(UNIFORM1I, Uniform1i) X(TEXBUFFER, TexBuffer) X(TEXIMAGE3D, TexImage3D) X(GENQUERIES, GenQueries) X(BEGINQUERY, BeginQuery) \
    X(ENDQUERY, EndQuery) X(GETQUERYOBJECTUIV, GetQueryObjectuiv) X(FENCESYNC, FenceSync) X(CLIENTWAITSYNC, ClientWaitSync) X(DRAWBUFFERS, DrawBuffers) X(BINDFRAGDATALOCATION, BindFragDataLocation)
#define X(a, b) PFNGL##a##PROC gl##b;
MORE(X)
#undef X

static const char kOver[] = "#version 150\nout vec2 at; void main() { at = vec2((gl_VertexID & 1) * 2, gl_VertexID & 2); gl_Position = vec4(at * 2.0 - 1.0, 0.25, 1.0); }\n";

// Draws over everything with a program that looks at unit 0.
static void over(GLuint p) {
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "t"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void textures() {
#define X(a, b) if (!(gl##b = (PFNGL##a##PROC)wglGetProcAddress("gl" #b))) return void(printf("no gl%s\n", #b));
    MORE(X)
#undef X
    const GLuint plain = program(kOver, "#version 150\nuniform sampler2D t; in vec2 at; out vec4 c; void main() { c = texture(t, at); }\n");
    const GLuint small = program(kOver, "#version 150\nuniform sampler2D t; in vec2 at; out vec4 c; void main() { c = textureLod(t, at, 1.0); }\n");
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // Two by two: the first row is the lowest. Three bytes each, so that rows have a gap of two.
    const BYTE four[] = {255, 0, 0, 0, 255, 0, 9, 9, 0, 0, 255, 255, 255, 255, 9, 9};
    GLuint t[6];
    glGenTextures(6, t);
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, four);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    over(plain);
    printf("texture: %x\n", glGetError());
    look("below left, red", 10, 10), look("below right, green", 290, 10), look("above left, blue", 10, 140), look("above right, white", 290, 140);
    const BYTE one[] = {10, 20, 30, 40};
    glTexSubImage2D(GL_TEXTURE_2D, 0, 1, 1, 1, 1, GL_BGRA_EXT, GL_UNSIGNED_BYTE, one);
    over(plain);
    look("a part, turned round", 290, 140);
    glGenerateMipmap(GL_TEXTURE_2D);
    over(small);
    look("without a filter for levels, red", 10, 10);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    over(small);
    look_near("the smaller level", 10, 10, 71, 69, 66);
    GLint w = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &w);
    BYTE back[16] = {};
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, back);
    printf("level 1: %d, read back: %02x%02x%02x%02x %02x%02x%02x%02x, error %x\n", w, back[0], back[1], back[2], back[3], back[12], back[13], back[14], back[15], glGetError());

    // Other kinds of numbers.
    const float real[] = {0.5f, 2, 0, 1};
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 1, 1, 0, GL_RGBA, GL_FLOAT, real);
    over(program(kOver, "#version 150\nuniform sampler2D t; in vec2 at; out vec4 c; void main() { c = texture(t, at) * vec4(1, 0.25, 1, 1); }\n"));
    look("floats of 16 bits", 10, 10);
    const WORD packed[] = {0xF800, 0x07E0};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 1, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, packed);
    over(plain);
    look("5, 6 and 5 bits", 290, 10);
    const UINT whole[] = {7, 300};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32UI, 2, 1, 0, GL_RED_INTEGER, GL_UNSIGNED_INT, whole);
    over(program(kOver, "#version 150\nuniform usampler2D t; in vec2 at; out vec4 c; void main() { c = texelFetch(t, ivec2(1, 0), 0).r == 300u ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1); }\n"));
    look("whole numbers", 10, 10);
    const BYTE layers[] = {255, 0, 0, 255, 0, 0, 255, 255};
    glBindTexture(GL_TEXTURE_2D_ARRAY, t[2]);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, 1, 1, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, layers);
    over(program(kOver, "#version 150\nuniform sampler2DArray t; in vec2 at; out vec4 c; void main() { c = texture(t, vec3(at, 1)); }\n"));
    look("the second layer", 10, 10);
    GLuint b;
    glGenBuffers(1, &b);
    glBindBuffer(GL_TEXTURE_BUFFER, b);
    glBufferData(GL_TEXTURE_BUFFER, sizeof layers, layers, GL_STATIC_DRAW);
    glBindTexture(GL_TEXTURE_BUFFER, t[3]);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA8, b);
    over(program(kOver, "#version 150\nuniform samplerBuffer t; in vec2 at; out vec4 c; void main() { c = texelFetch(t, 0); }\n"));
    look("from a buffer", 10, 10);
    printf("kinds: %x\n", glGetError());

    // Drawing on textures: two at once, with depth; then their picture on the window.
    GLuint f[2], r[2];
    glGenFramebuffers(2, f), glGenRenderbuffers(2, r);
    glBindFramebuffer(GL_FRAMEBUFFER, f[0]);
    printf("empty: %x", glCheckFramebufferStatus(GL_FRAMEBUFFER));
    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, t[4 + i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, t[4 + i], 0);
    }
    glBindRenderbuffer(GL_RENDERBUFFER, r[0]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 64, 32);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, r[0]);
    const GLenum both[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, both);
    printf(", with pictures: %x\n", glCheckFramebufferStatus(GL_FRAMEBUFFER));
    glViewport(0, 0, 64, 32);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    GLuint q;
    glGenQueries(1, &q);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    over(program(kOver, "#version 150\nin vec2 at; out vec4 c[2]; void main() { if (at.y > 0.5) discard; c[0] = vec4(1, 0, 0, 1); c[1] = vec4(0, 1, 0, 1); }\n"));
    glEndQuery(GL_SAMPLES_PASSED);
    GLuint n = 0;
    glGetQueryObjectuiv(q, GL_QUERY_RESULT, &n);
    printf("drawn: %u\n", n);
    look("the first, below", 5, 5), look("above", 5, 30);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    look("the second, below", 5, 5);
    float z[2] = {};
    glReadPixels(5, 5, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, z), glReadPixels(5, 30, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, z + 1);
    printf("depths: %.3f %.3f\n", z[0], z[1]);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, 64, 32, 0, 0, 300, 150, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    look("copied larger, below", 200, 20), look("above", 200, 140);
    // Several samples for each pixel.
    glBindFramebuffer(GL_FRAMEBUFFER, f[1]);
    glBindRenderbuffer(GL_RENDERBUFFER, r[1]);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, 300, 150);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, r[1]);
    glViewport(0, 0, 300, 150);
    glClearColor(1, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, 300, 150, 0, 0, 300, 150, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    look("from four samples", 200, 20);
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, 16, 16, 0);
    glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
    over(plain);
    look("copied to a texture", 200, 20);
    const GLenum e = glClientWaitSync(glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0), GL_SYNC_FLUSH_COMMANDS_BIT, 5000000000);
    printf("waited: %d, error: %x\n", e == GL_ALREADY_SIGNALED || e == GL_CONDITION_SATISFIED, glGetError());
}

// Contexts of a version, with what others have.
static void versions(HDC dc, HGLRC old) {
    auto make = (PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");
    if (!make) return void(printf("no wglCreateContextAttribsARB\n"));
    const int core[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 2, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
    const int high[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 9, 0};
    GLuint t = 0;
    glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t);
    HGLRC r = make(dc, old, core);
    printf("core: %d, current: %d, shares: %d", r != nullptr, wglMakeCurrent(dc, r), glIsTexture(t));
    GLint n = 0, mask = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n), glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &mask);
    printf(", extensions: %d, profile: %d, error: %x\n", n > 0, mask, glGetError());
    wglMakeCurrent(dc, old);
    wglDeleteContext(r);
    printf("version 9: %d\n", make(dc, nullptr, high) != nullptr);
}

// The buffer in the program's memory, with all four arguments: x64 programs once lost the first.
static void mapped() {
    const auto map = (PFNGLMAPBUFFERRANGEPROC)wglGetProcAddress("glMapBufferRange");
    const auto unmap = (PFNGLUNMAPBUFFERPROC)wglGetProcAddress("glUnmapBuffer");
    const auto read = (PFNGLGETBUFFERSUBDATAPROC)wglGetProcAddress("glGetBufferSubData");
    GLuint b;
    glGenBuffers(1, &b);
    glBindBuffer(GL_ARRAY_BUFFER, b);
    static const char text[4096] = "0123456789";
    glBufferData(GL_ARRAY_BUFFER, sizeof text, text, GL_DYNAMIC_DRAW);
    BYTE* p = (BYTE*)map(GL_ARRAY_BUFFER, 4, 8, GL_MAP_WRITE_BIT | GL_MAP_READ_BIT);
    char now[11] = {};
    if ((size_t)p > 0x10000) printf("mapped: %.3s", p), p[1] = '!';
    const int gone = unmap(GL_ARRAY_BUFFER);
    read(GL_ARRAY_BUFFER, 0, 10, now);
    printf(", unmapped: %d, now %s", gone, now);
    p = (BYTE*)map(GL_ARRAY_BUFFER, 4090, 8, GL_MAP_READ_BIT);
    printf(", too far: %d, error: %x\n", p != nullptr, glGetError());
}
int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WNDCLASSW c{};
    c.lpfnWndProc = DefWindowProcW, c.lpszClassName = L"gl", c.style = CS_OWNDC, c.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&c);
    HWND w = CreateWindowExW(0, L"gl", L"gl", WS_POPUP | WS_VISIBLE, 20, 20, 200, 100, nullptr, nullptr, c.hInstance, nullptr);
    HDC dc = GetDC(w);
    PIXELFORMATDESCRIPTOR p{sizeof p, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32}, q{};
    p.cDepthBits = 24, p.cStencilBits = 8;
    const int f = ChoosePixelFormat(dc, &p);
    DescribePixelFormat(dc, f, sizeof q, &q);
    printf("format: %d bits, depth %d, stencil %d, %s, %s\n", q.cColorBits, q.cDepthBits, q.cStencilBits, q.dwFlags & PFD_DOUBLEBUFFER ? "two buffers" : "one",
           q.dwFlags & PFD_GENERIC_FORMAT ? "Windows' own" : "a driver's");
    printf("set: %d, get: %d\n", SetPixelFormat(dc, f, &q), GetPixelFormat(dc) == f);
    HGLRC r = wglCreateContext(dc);
    printf("context: %d, current: %d\n", r != nullptr, wglMakeCurrent(dc, r));
    printf("vendor: %s\n", glGetString(GL_VENDOR));
    auto extensions = (PFNWGLGETEXTENSIONSSTRINGARBPROC)wglGetProcAddress("wglGetExtensionsStringARB");
    printf("wgl extensions: %s\n", extensions ? extensions(dc) : "none");

    GLint v[4] = {};
    glGetIntegerv(GL_VIEWPORT, v);
    printf("viewport: %d %d %d %d\n", v[0], v[1], v[2], v[3]);
    glClearColor(1, 0.5f, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    look("cleared", 0, 0);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 200, 40);  // the lowest 40 rows
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    look("below", 100, 39);
    look("above", 100, 40);
    look("outside", 200, 0);
    printf("swap: %d\n", SwapBuffers(dc));
    shown(w, "window, at the top", 100, 59);
    shown(w, "window, below", 100, 60);
    glScissor(0, 0, -1, 4);
    const GLenum first = glGetError();
    printf("error: %x, then %x\n", first, glGetError());

    SetWindowPos(w, nullptr, 0, 0, 300, 150, SWP_NOMOVE | SWP_NOZORDER);
    SwapBuffers(dc);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    look("larger", 299, 149);
    SwapBuffers(dc);
    shown(w, "window, larger", 299, 0);
    shaders();
    mapped();
    textures();
    versions(dc, r);
    wglMakeCurrent(nullptr, nullptr);
    printf("deleted: %d\n", wglDeleteContext(r));
}
