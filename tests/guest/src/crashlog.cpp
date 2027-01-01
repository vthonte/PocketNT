// Ends in the ways that programs end by mistake. The test then looks at what the kernel has written down about each (POCKETNT_CRASHES).
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

static volatile int* volatile g_nowhere = reinterpret_cast<int*>(0x1230);

__declspec(noinline) static int deeper(int n) {
    volatile char room[4000];
    room[n % 4000] = static_cast<char>(n);
    return deeper(n + 1) + room[(n + 1) % 4000];
}

// What Microsoft's compiler makes of `throw std::runtime_error("the kettle is empty")`. Addresses are from the program's beginning in
// 64-bit programs.
#ifdef _WIN64
#define AT(p) static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(p) - reinterpret_cast<ULONG_PTR>(GetModuleHandleA(nullptr)))
#else
#define AT(p) reinterpret_cast<DWORD>(p)
#endif
static struct { void* table; void* spare; char name[32]; } g_types[] = {{nullptr, nullptr, ".?AVruntime_error@std@@"}, {nullptr, nullptr, ".?AVexception@std@@"}};
static DWORD g_catchable[2][7], g_list[3], g_info[4];
static void throw_it() {
    static const void* object[2] = {nullptr, "the kettle is empty"};
    g_list[0] = 2;
    for (int i = 0; i < 2; ++i) g_catchable[i][1] = AT(&g_types[i]), g_list[1 + i] = AT(g_catchable[i]);
    g_info[3] = AT(g_list);
    const ULONG_PTR args[4] = {0x19930520, reinterpret_cast<ULONG_PTR>(object), reinterpret_cast<ULONG_PTR>(g_info), reinterpret_cast<ULONG_PTR>(GetModuleHandleA(nullptr))};
    RaiseException(0xE06D7363, EXCEPTION_NONCONTINUABLE, sizeof(void*) == 8 ? 4 : 3, args);
}

static LONG WINAPI seen_it(EXCEPTION_POINTERS*) {
    SetEvent(OpenEventA(EVENT_MODIFY_STATE, FALSE, "crashlog"));
    Sleep(5000);  // another program ends this one, as a crash reporter does
    return EXCEPTION_CONTINUE_SEARCH;
}

// What is to be there about each of them. Nothing of its command line but the program.
static const struct { const char *way, *said, *more; } kWays[] = {
    {"write", "access violation c0000005, write at 1230 in crashlog.exe+", "crashlog.exe"},
    {"call", "access violation c0000005", " at 4560 in "},
    {"thrown", "C++ exception e06d7363 .?AVruntime_error@std@@: \"the kettle is empty\"", "crashlog.exe"},
    {"fastfail", "fast fail c0000409", "crashlog.exe"},
    {"overflow", "stack overflow c00000fd", "crashlog.exe"},
    {"handled", nullptr, nullptr},
    {"ended", "was ended by crashlog.exe with access violation c0000005", "its last exception: access violation c0000005, write at 1230"},
    {"itself", "ended itself, status a DLL could not start c0000142", "crashlog.exe"},
    {"heap", "the heap is damaged c0000374", "crashlog.exe"},
};

// What has been added to the file since the last time.
static char g_new[16384];
static void read_new() {
    static LONG at = 0;
    DWORD n = 0;
    HANDLE f = CreateFileA("C:\\t\\crashes.txt", GENERIC_READ, 7, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        SetFilePointer(f, at, nullptr, FILE_BEGIN);
        ReadFile(f, g_new, sizeof g_new - 1, &n, nullptr);
        CloseHandle(f);
    }
    g_new[n] = 0, at += n;
}

static int way(const char* w) {
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    if (!strcmp(w, "write")) *g_nowhere = 1;
    if (!strcmp(w, "call")) reinterpret_cast<void (*)()>(0x4560)();
    if (!strcmp(w, "thrown")) throw_it();
    if (!strcmp(w, "fastfail")) __fastfail(3);
    if (!strcmp(w, "overflow")) return deeper(0);
    if (!strcmp(w, "itself")) TerminateProcess(GetCurrentProcess(), 0xC0000142);
    if (!strcmp(w, "heap")) RaiseException(0xC0000374, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    if (!strcmp(w, "ended") || !strcmp(w, "handled")) {
        AddVectoredExceptionHandler(1, seen_it);
        *g_nowhere = 2;
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1) return way(argv[1]);
    char self[MAX_PATH];
    GetModuleFileNameA(nullptr, self, sizeof self);
    HANDLE seen = CreateEventA(nullptr, FALSE, FALSE, "crashlog");
    read_new();
    for (const auto& k : kWays) {
        const char* w = k.way;
        char line[MAX_PATH + 40];
        snprintf(line, sizeof line, "\"%s\" %s secret", self, w);
        STARTUPINFOA si{sizeof si};
        PROCESS_INFORMATION pi{};
        if (!CreateProcessA(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return printf("not started\n"), 1;
        if (!strcmp(w, "ended") || !strcmp(w, "handled")) {
            WaitForSingleObject(seen, 10000);
            TerminateProcess(pi.hProcess, !strcmp(w, "ended") ? 0xC0000005 : 1);  // the second one is no mistake to those who look from outside
        }
        WaitForSingleObject(pi.hProcess, 20000);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        read_new();
        int lines = 0;
        for (const char* p = g_new; (p = strstr(p, "9.9.9: ")); ++p) ++lines;
        const bool right = k.said ? lines == 1 && strstr(g_new, k.said) && strstr(strstr(g_new, k.said), k.more) && !strstr(g_new, "secret") : !g_new[0];
        printf("%s: %08lx, %s\n", w, code, right ? "written down" : "WRONG:");
        if (!right) printf("%s", g_new);
        fflush(stdout);
    }
}
