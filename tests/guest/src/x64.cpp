// What is different for x64 programs, which run with the translator that comes with Windows: exceptions and their registers,
// code made at run time, other threads' registers, functions the kernel calls, and children of the other kind. Always built for x64.
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <immintrin.h>
#include <stdlib.h>
#include <intrin.h>
#include <cstdint>
#include <cstdio>
#include <cstring>

static bool in_program(uint64_t at) { return at - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) < 0x100000; }

// Numbers among the code that would be reads and writes of counters in ARM64 code, which the kernel replaces in that (linux.hpp).
// A packed program has such ones by chance.
extern "C" const volatile unsigned like_arm64[3];
__asm__(".text\n.balign 16\n.globl like_arm64\nlike_arm64: .long 0xD53B9D01, 0xD51B9C02, 0xD53BE003\n");

static LONG CALLBACK handler(EXCEPTION_POINTERS *e) {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    CONTEXT &c = *e->ContextRecord;
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        printf("read of 8: address %llx, in the program %d\n", (unsigned long long)e->ExceptionRecord->ExceptionInformation[1], in_program(c.Rip));
        c.Rip += 2, c.Rax = 1234;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == EXCEPTION_BREAKPOINT) {
        printf("breakpoint: in the program %d\n", in_program(c.Rip));
        c.Rip += 1;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == 0xE1234567) return EXCEPTION_CONTINUE_EXECUTION;
    return EXCEPTION_CONTINUE_SEARCH;
}

struct Said {
    const char *what;
    ~Said() { printf("unwound: %s\n", what); }
};
static __attribute__((noinline)) void throws(int depth) {
    Said s{depth ? "outer" : "inner"};
    if (depth) throws(depth - 1);
    else throw 42;
}

static volatile bool g_stop;
static volatile LONG64 g_count;
static DWORD WINAPI turns(void *) {
    while (!g_stop) g_count = g_count + 1;
    return 3;
}
static BOOL CALLBACK monitor(HMONITOR, HDC, LPRECT r, LPARAM p) {
    *reinterpret_cast<int *>(p) += r->right > r->left;
    return TRUE;
}

static DWORD WINAPI nothing(void *) { return 0; }
static size_t committed() {
    size_t sum = 0;
    MEMORY_BASIC_INFORMATION m;
    for (char *at = nullptr; VirtualQuery(at, &m, sizeof m); at = static_cast<char *>(m.BaseAddress) + m.RegionSize)
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE) sum += m.RegionSize;
    return sum;
}

// A function may leave values in xmm6 to xmm15 while it calls others, also when one of them throws and another catches.
__attribute__((noinline)) static void throw_one(int i) {
    if (i) throw i;
}
__attribute__((noinline)) static void catches(int i) {
    try {
        throw_one(i);
    } catch (int) {
    }
}
static int compare(const void *, const void *) { throw 1; }
static void kept() {
    register __m128i a asm("xmm6") = _mm_set1_epi8(0x66), b asm("xmm7") = _mm_set1_epi8(0x77), c asm("xmm15") = _mm_set1_epi8(0x15);
    asm volatile("" : "+x"(a), "+x"(b), "+x"(c));
    catches(1);
    asm volatile("" : "+x"(a), "+x"(b), "+x"(c));
    const long long x = _mm_cvtsi128_si64(a), y = _mm_cvtsi128_si64(_mm_unpackhi_epi64(b, b)), z = _mm_cvtsi128_si64(c);
    int v[4] = {3, 2, 1, 0};
    a = _mm_set1_epi8(0x44), b = _mm_set1_epi8(0x55);
    asm volatile("" : "+x"(a), "+x"(b), "+x"(c));
    try {
        qsort(v, 4, sizeof *v, compare);
    } catch (int) {
    }
    asm volatile("" : "+x"(a), "+x"(b), "+x"(c));
    printf("kept while others throw: %llx %llx %llx, through Windows' code %llx %llx\n", x, y, z, _mm_cvtsi128_si64(a), _mm_cvtsi128_si64(b));
}

// Four threads at once in new code with accesses that are not aligned: the kernel changes such code while they run it.
static HANDLE g_go;
static DWORD WINAPI together(void *code) {
    alignas(16) uint8_t mine[16];
    DWORD wrong = 0;
    WaitForSingleObject(g_go, INFINITE);
    for (uint64_t k = 1; k < 400; k++) wrong += reinterpret_cast<uint64_t (*)(void *, uint64_t)>(code)(mine + 1, k) != k * 16;
    return wrong;
}
static void unaligned_together() {
    DWORD wrong = 0;
    g_go = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    for (int n = 0; n < 150; n++) {
        auto *code = static_cast<uint8_t *>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)), *p = code;
        *p++ = 0x31, *p++ = 0xC0;  // xor eax, eax
        const uint8_t step[] = {0x48, 0x89, 0x11, 0x48, 0x03, 0x01};  // mov [rcx], rdx; add rax, [rcx]
        for (int i = 0; i < 16; i++, p += sizeof step) memcpy(p, step, sizeof step);
        *p = 0xC3;
        ResetEvent(g_go);
        HANDLE t[4];
        for (HANDLE &h : t) h = CreateThread(nullptr, 0, together, code, 0, nullptr);
        SetEvent(g_go);
        WaitForMultipleObjects(4, t, TRUE, INFINITE);
        for (HANDLE h : t) {
            DWORD one = 1;
            GetExitCodeThread(h, &one);
            wrong += one;
            CloseHandle(h);
        }
        VirtualFree(code, 0, MEM_RELEASE);
    }
    printf("unaligned, four threads at once: %lu wrong\n", wrong);
}

// An access that is unaligned again and again, and then a fault behind it: whoever handles it hears of the right instruction.
static uint8_t *g_fault;
static int g_told;
static LONG CALLBACK fault_told(EXCEPTION_POINTERS *e) {
    if (!g_fault || e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    g_told += e->ExceptionRecord->ExceptionAddress == g_fault && e->ContextRecord->Rip == reinterpret_cast<uint64_t>(g_fault);
    e->ContextRecord->Rip = reinterpret_cast<uint64_t>(g_fault) + 3;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void fault_behind() {
    auto *code = static_cast<uint8_t *>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    const uint8_t text[] = {0x48, 0x89, 0x51, 0x05, 0x48, 0x8B, 0x41, 0x05,  // mov [rcx+5], rdx; mov rax, [rcx+5]
                            0x4D, 0x8B, 0x08, 0xC3};                         // mov r9, [r8]; ret
    memcpy(code, text, sizeof text);
    void *h = AddVectoredExceptionHandler(1, fault_told);
    alignas(16) uint8_t mine[32] = {};
    uint64_t wrong = 0;
    auto *run = reinterpret_cast<uint64_t (*)(void *, uint64_t, void *)>(code);
    for (int round = 0; round < 3; round++) {
        for (uint64_t k = 1; k < 500; k++) wrong += run(mine + 4, k, mine) != k;
        g_fault = code + 8;
        wrong += run(mine + 4, 7, reinterpret_cast<void *>(0x4000)) != 7;
        g_fault = nullptr;
    }
    RemoveVectoredExceptionHandler(h);
    printf("a fault behind unaligned accesses: %d of 3 at its place, %d wrong\n", g_told, int(wrong));
}

// Such an access that then writes to code which has run: the program's next steps are the new code's.
static void code_changed() {
    auto *code = static_cast<uint8_t *>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)), *other = code + 4096;
    const uint8_t text[] = {0x48, 0x89, 0x11, 0x48, 0x89, 0xD0, 0xC3};  // mov [rcx], rdx; mov rax, rdx; ret
    memcpy(code, text, sizeof text);
    auto *store = reinterpret_cast<uint64_t (*)(void *, uint64_t)>(code);
    alignas(16) uint8_t mine[32];
    int right = 0;
    for (int round = 0; round < 20; round++) {
        for (uint64_t k = 0; k < 100; k++) store(mine + 9, k);
        // mov eax, round + 1; ret, over 16 bytes' end
        store(other + 9, 0x9090C300000000B8ull | uint64_t(round + 1) << 8);
        right += reinterpret_cast<int (*)()>(other + 9)() == round + 1;
    }
    printf("code changed by unaligned accesses: %d of 20\n", right);
}

// ARM64EC drivers calling back into an x64 COM object on another thread, and x64 calling functions from
// their tables with mixed integer and float arguments (including a fifth argument on x64's stack).
struct AudioDone final : IActivateAudioInterfaceCompletionHandler {
    HANDLE event;
    ULONG refs = 1;
    DWORD rate = 0;
    WORD channels = 0, bits = 0;
    explicit AudioDone(HANDLE e) : event(e) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(id, __uuidof(IUnknown)) || IsEqualIID(id, __uuidof(IActivateAudioInterfaceCompletionHandler))) {
            *out = static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *op) override {
        HRESULT hr = E_FAIL;
        IUnknown *unk = nullptr;
        IAudioClient *client = nullptr;
        WAVEFORMATEX *fmt = nullptr;
        if (SUCCEEDED(op->GetActivateResult(&hr, &unk)) && SUCCEEDED(hr) && unk &&
            SUCCEEDED(unk->QueryInterface(__uuidof(IAudioClient), reinterpret_cast<void **>(&client))) &&
            SUCCEEDED(client->GetMixFormat(&fmt)) && fmt) {
            rate = fmt->nSamplesPerSec;
            channels = fmt->nChannels;
            bits = fmt->wBitsPerSample;
            CoTaskMemFree(fmt);
        }
        if (client) client->Release();
        if (unk) unk->Release();
        SetEvent(event);
        return S_OK;
    }
};

static void arm64ec_audio() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE mm = LoadLibraryW(L"MMDevAPI.dll");
    using ActivateFn = HRESULT(WINAPI *)(LPCWSTR, REFIID, PROPVARIANT *, IActivateAudioInterfaceCompletionHandler *,
                                         IActivateAudioInterfaceAsyncOperation **);
    auto *activate = mm ? reinterpret_cast<ActivateFn>(GetProcAddress(mm, "ActivateAudioInterfaceAsync")) : nullptr;
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    auto *done = new AudioDone(event);
    IActivateAudioInterfaceAsyncOperation *op = nullptr;
    HRESULT hr = activate ? activate(L"{e6327cad-dcec-4949-ae8a-991e976a79d2}", __uuidof(IAudioClient), nullptr, done, &op) : E_FAIL;
    DWORD waited = SUCCEEDED(hr) ? WaitForSingleObject(event, 5000) : WAIT_FAILED;
    printf("audio callback: %lu Hz, %u channels, %u bits, waited %lu\n", done->rate, done->channels, done->bits, waited);
    if (op) op->Release();
    done->Release();
    CloseHandle(event);
    CoUninitialize();
}

static void arm64ec_gl() {
    WNDCLASSW wc{};
    wc.style = CS_OWNDC, wc.lpfnWndProc = DefWindowProcW, wc.lpszClassName = L"x64gl";
    RegisterClassW(&wc);
    HWND w = CreateWindowW(L"x64gl", L"x64gl", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    HDC dc = GetDC(w);
    PIXELFORMATDESCRIPTOR pfd{sizeof pfd, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    HGLRC base = wglCreateContext(dc);
    if (!base || !wglMakeCurrent(dc, base)) {
        printf("OpenGL context failed: %lu\n", GetLastError());
        return;
    }
    using CreateAttribs = HGLRC(WINAPI *)(HDC, HGLRC, const int *);
    auto *create_attribs = reinterpret_cast<CreateAttribs>(wglGetProcAddress("wglCreateContextAttribsARB"));
    const int attribs[] = {0x2091, 3, 0x2092, 3, 0x9126, 1, 0};
    HGLRC gl = create_attribs ? create_attribs(dc, nullptr, attribs) : nullptr;
    if (!gl || !wglMakeCurrent(dc, gl)) {
        printf("OpenGL 3.3 context failed: %lu\n", GetLastError());
        return;
    }
    wglDeleteContext(base);

    auto *gen_fbo = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(wglGetProcAddress("glGenFramebuffers"));
    auto *bind_fbo = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(wglGetProcAddress("glBindFramebuffer"));
    auto *fbo_tex = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(wglGetProcAddress("glFramebufferTexture2D"));
    auto *gen_vao = reinterpret_cast<PFNGLGENVERTEXARRAYSPROC>(wglGetProcAddress("glGenVertexArrays"));
    auto *bind_vao = reinterpret_cast<PFNGLBINDVERTEXARRAYPROC>(wglGetProcAddress("glBindVertexArray"));
    auto *create_shader = reinterpret_cast<PFNGLCREATESHADERPROC>(wglGetProcAddress("glCreateShader"));
    auto *shader_source = reinterpret_cast<PFNGLSHADERSOURCEPROC>(wglGetProcAddress("glShaderSource"));
    auto *compile_shader = reinterpret_cast<PFNGLCOMPILESHADERPROC>(wglGetProcAddress("glCompileShader"));
    auto *create_prog = reinterpret_cast<PFNGLCREATEPROGRAMPROC>(wglGetProcAddress("glCreateProgram"));
    auto *attach_shader = reinterpret_cast<PFNGLATTACHSHADERPROC>(wglGetProcAddress("glAttachShader"));
    auto *link_prog = reinterpret_cast<PFNGLLINKPROGRAMPROC>(wglGetProcAddress("glLinkProgram"));
    auto *use_prog = reinterpret_cast<PFNGLUSEPROGRAMPROC>(wglGetProcAddress("glUseProgram"));
    auto *uniform_loc = reinterpret_cast<PFNGLGETUNIFORMLOCATIONPROC>(wglGetProcAddress("glGetUniformLocation"));
    auto *uniform4f = reinterpret_cast<PFNGLUNIFORM4FPROC>(wglGetProcAddress("glUniform4f"));

    GLuint tex = 0, fbo = 0, vao = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gen_fbo(1, &fbo);
    bind_fbo(GL_FRAMEBUFFER, fbo);
    fbo_tex(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glViewport(0, 0, 16, 16);

    glClearColor(0.8f, 0.2f, 0.4f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    BYTE cleared[4] = {};
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, cleared);

    const char *vs_src = "#version 330\nvoid main() { gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); }";
    const char *fs_src = "#version 330\nuniform vec4 u; out vec4 c; void main() { c = u; }";
    GLuint vs = create_shader(GL_VERTEX_SHADER), fs = create_shader(GL_FRAGMENT_SHADER), prog = create_prog();
    shader_source(vs, 1, &vs_src, nullptr), compile_shader(vs);
    shader_source(fs, 1, &fs_src, nullptr), compile_shader(fs);
    attach_shader(prog, vs), attach_shader(prog, fs), link_prog(prog), use_prog(prog);
    uniform4f(uniform_loc(prog, "u"), 0.2f, 0.4f, 0.6f, 0.8f);
    gen_vao(1, &vao), bind_vao(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    BYTE drawn[4] = {};
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, drawn);
    GLenum err = glGetError();
    printf("OpenGL from x64: clear %02x%02x%02x%02x, uniform %02x%02x%02x%02x, err %x\n",
           cleared[0], cleared[1], cleared[2], cleared[3], drawn[0], drawn[1], drawn[2], drawn[3], err);
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(gl);
    ReleaseDC(w, dc);
    DestroyWindow(w);
}

int main(int count, char **) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    int id[4];
    __cpuid(id, 1);
    USHORT machine = 1, native = 1;
    IsWow64Process2(GetCurrentProcess(), &machine, &native);
    printf("sse4.2 %d, process %x on %x, %s\n", id[2] >> 20 & 1, machine, native, getenv("PROCESSOR_ARCHITECTURE"));
    if (count > 1) return 5;
    SYSTEM_INFO info{}, real{};
    GetSystemInfo(&info);
    GetNativeSystemInfo(&real);
    printf("processor %d, native %d\n", info.wProcessorArchitecture, real.wProcessorArchitecture);

    AddVectoredExceptionHandler(1, handler);
    RaiseException(0xE1234567, 0, 0, nullptr);
    printf("raised, and went on\n");
    uint64_t rax = 0;
    __asm__ volatile("movl $8, %%ecx; .byte 0x8b, 0x01; movq %%rax, %0" : "=r"(rax)::"rax", "rcx");  // mov eax, [rcx]
    printf("went on with %llu\n", (unsigned long long)rax);
    __asm__ volatile("int3");
    try {
        throws(1);
    } catch (int n) {
        printf("caught %d\n", n);
    }

    auto *code = static_cast<uint8_t *>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    const uint8_t twice[] = {0x8D, 0x04, 0x4A, 0xC3};  // lea eax, [rdx + rcx * 2]; ret
    memcpy(code, twice, sizeof twice);
    auto *made = reinterpret_cast<int (*)(int, int)>(code);
    printf("made code: %d\n", made(20, 2));
    code[2] = 0x8A;  // rcx * 4
    FlushInstructionCache(GetCurrentProcess(), code, 4);
    printf("changed code: %d\n", made(20, 2));

    // Code that has run often is translated once more, by a thread of the translator. It may still change, as when a JavaScript engine
    // moves an object: tests and jumps, then mov rax, imm64; ret.
    int old = 0;
    for (int n = 0; n < 6; n++) {
        auto *room = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x100000, MEM_RESERVE, PAGE_NOACCESS)) + 0x40000;
        VirtualAlloc(room, 0x40000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        const uint8_t step[] = {0x48, 0x85, 0xE4, 0x74, 0x05, 0xB8, 1, 0, 0, 0};
        uint8_t *p = room + 0x40;
        for (int i = 0; i < 9; i++, p += sizeof step) memcpy(p, step, sizeof step);
        *p++ = 0x48, *p++ = 0xB8;
        auto *value = reinterpret_cast<volatile uint64_t *>(p);
        p[8] = 0xC3;
        auto *hot = reinterpret_cast<uint64_t (*)()>(room + 0x40);
        *value = 1;
        for (uint64_t v = 2; v < 12; v++) {
            for (int k = 0; k < 20000; k++) hot();
            *value = v * 0x123456789;
            old += hot() != v * 0x123456789;
        }
    }
    printf("hot code that changed: %d old results\n", old);

    // The same without telling anybody, by what the kernel and Windows' own code write; and data beside code that runs meanwhile.
    auto *page = static_cast<uint8_t *>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    auto *number = reinterpret_cast<int (*)()>(page);
    uint8_t is[] = {0xB8, 0, 0, 0, 0, 0xC3};  // mov eax, imm32; ret
    wchar_t file[MAX_PATH];
    GetTempPathW(MAX_PATH, file);
    lstrcatW(file, L"x64code.bin");
    HANDLE f = CreateFileW(file, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    old = 0;
    DWORD done;
    for (int n = 1; n <= 60; n++) {
        is[1] = static_cast<uint8_t>(n);
        if (n % 3 == 0) {
            SetFilePointer(f, 0, nullptr, FILE_BEGIN);
            WriteFile(f, is, sizeof is, &done, nullptr);
            SetFilePointer(f, 0, nullptr, FILE_BEGIN);
            ReadFile(f, page, sizeof is, &done, nullptr);
        } else if (n % 3 == 1) {
            RtlMoveMemory(page, is, sizeof is);
        } else {
            WriteProcessMemory(GetCurrentProcess(), page, is, sizeof is, nullptr);
        }
        old += number() != n;
    }
    CloseHandle(f);
    const ULONGLONG t0 = GetTickCount64();
    unsigned sum = 0;
    for (int n = 0; n < 20000; n++) {
        reinterpret_cast<volatile int *>(page)[512 + n % 512] = n;
        sum += number();
    }
    const ULONGLONG took = GetTickCount64() - t0;
    printf("code that was replaced: %d old results; data beside code: %u, %s\n", old, sum, took < 4000 ? "fast enough" : "slow");
    if (getenv("X64TIME")) printf("%llu ms\n", took);

    kept();

    // Libraries that take each other's place: their code is at the same address, and what it reads is not.
    int answers[4] = {};
    bool same = true;
    HMODULE first = nullptr;
    for (int i = 0; i < 4; i++) {
        HMODULE m = LoadLibraryW(i % 2 ? L"C:\\t\\x64b.dll" : L"C:\\t\\x64a.dll");
        if (!m) { printf("no library, error %lu\n", GetLastError()); break; }
        if (!first) first = m;
        same &= m == first;
        auto *f = reinterpret_cast<int (*)(int)>(GetProcAddress(m, "answer"));
        for (int k = 0; k < 1000; k++) answers[i] = f(5);
        FreeLibrary(m);
    }
    printf("libraries at one place %d: %d %d %d %d\n", same, answers[0], answers[1], answers[2], answers[3]);

    // Values at addresses that are not aligned, across two cache lines too.
    alignas(64) static uint8_t bytes[128];
    bool right = true;
    for (int at = 0; at < 100; at++) {
        *reinterpret_cast<volatile uint64_t *>(bytes + at) = 0x1122334455667788ull + at;
        right &= *reinterpret_cast<volatile uint64_t *>(bytes + at) == 0x1122334455667788ull + at;
        auto *v = reinterpret_cast<LONG64 *>(bytes + at);
        _InterlockedIncrement64(v);
        right &= *v == 0x1122334455667789ll + at;
        right &= _InterlockedCompareExchange64(v, 15, 1) == 0x1122334455667789ll + at && *v == 0x1122334455667789ll + at;
        right &= _InterlockedCompareExchange64(v, 15, 0x1122334455667789ll + at) == 0x1122334455667789ll + at && *v == 15;
        right &= _InterlockedExchangeAdd(reinterpret_cast<LONG *>(v), -5) == 15 && *v == 10;
        bool zero, sign;  // the flags are those of the result
        __asm__ volatile("lock andq $5, %0" : "+m"(*v), "=@ccz"(zero));
        right &= zero && *v == 0;
        __asm__ volatile("lock orq $-16, %0" : "+m"(*v), "=@ccz"(zero), "=@ccs"(sign));
        right &= !zero && sign && *v == -16;
        __asm__ volatile("lock xorw $-16, %0" : "+m"(*reinterpret_cast<short *>(v)), "=@ccz"(zero));
        right &= zero && *v == -65536;
        right &= _InterlockedExchange64(v, 77) == -65536 && *v == 77;
        if (!right) { printf("wrong at %d\n", at); break; }
    }
    printf("unaligned: %d\n", right);
    unaligned_together();
    fault_behind();
    code_changed();

    HANDLE t = CreateThread(nullptr, 0, turns, nullptr, 0, nullptr);
    while (!g_count) Sleep(1);
    int inside = 0;
    for (int i = 0; i < 20; i++) {
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        SuspendThread(t);
        if (GetThreadContext(t, &c) && in_program(c.Rip)) inside++;
        else fprintf(stderr, "rip %llx, last error %lu\n", (unsigned long long)c.Rip, GetLastError());
        ResumeThread(t);
    }
    g_stop = true;
    printf("registers of a running thread: %d of 20 in the program, ended %lu\n", inside, WaitForSingleObject(t, 5000));

    // Each thread has memory for the translator too, which has to go with it.
    const size_t before = committed();
    for (int i = 0; i < 400; i++) {
        HANDLE n = CreateThread(nullptr, 0, nothing, nullptr, 0, nullptr);
        WaitForSingleObject(n, 5000);
        CloseHandle(n);
    }
    Sleep(200);
    const size_t after = committed();
    printf("400 threads leave less than 16 MB: %d\n", after < before + (16 << 20));

    printf("numbers like ARM64's instructions: %d\n", like_arm64[0] == 0xD53B9D01 && like_arm64[1] == 0xD51B9C02 && like_arm64[2] == 0xD53BE003);

    int monitors = 0;
    EnumDisplayMonitors(nullptr, nullptr, monitor, reinterpret_cast<LPARAM>(&monitors));
    printf("called back: %d\n", monitors);
    arm64ec_audio();
    arm64ec_gl();
    return 0;
}
