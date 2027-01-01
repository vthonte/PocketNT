// Takes handles out of programs that are just ending, as Task Manager and Windows' error reports do. Each either gets what it asked
// for or an error; and the session goes on.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

static HANDLE g_child;
static HANDLE g_theirs[3];
static volatile LONG g_stop, g_got, g_odd;

static DWORD WINAPI take(void*) {
    while (!g_stop) {
        for (HANDLE theirs : g_theirs) {
            HANDLE mine = nullptr;
            if (!DuplicateHandle(g_child, theirs, GetCurrentProcess(), &mine, 0, FALSE, DUPLICATE_SAME_ACCESS)) continue;
            InterlockedIncrement(&g_got);
            if (WaitForSingleObject(mine, 0) == WAIT_FAILED) InterlockedIncrement(&g_odd);
            CloseHandle(mine);
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1) {  // the one that ends: says what it has, and is gone
        HANDLE h[3] = {CreateEventA(nullptr, TRUE, TRUE, nullptr), CreateMutexA(nullptr, FALSE, nullptr), nullptr};
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h[2], 0, FALSE, DUPLICATE_SAME_ACCESS);
        DWORD n;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), h, sizeof h, &n, nullptr);
        Sleep(20);
        return 0;
    }
    char self[MAX_PATH + 8];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    std::strcat(self, " x");
    int ended = 0;
    for (int i = 0; i < 12; ++i) {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE out, in;
        CreatePipe(&out, &in, &sa, 0);
        SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOA si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = in;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessA(nullptr, self, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return printf("no child: %lu\n", GetLastError()), 1;
        CloseHandle(in);
        DWORD n = 0;
        if (!ReadFile(out, g_theirs, sizeof g_theirs, &n, nullptr) || n != sizeof g_theirs) return printf("it said nothing\n"), 1;
        g_child = pi.hProcess;
        g_stop = 0;
        HANDLE t[4];
        for (HANDLE& x : t) x = CreateThread(nullptr, 0, take, nullptr, 0, nullptr);
        ended += WaitForSingleObject(pi.hProcess, 20000) == WAIT_OBJECT_0;
        Sleep(5);
        g_stop = 1;
        WaitForMultipleObjects(4, t, TRUE, 20000);
        for (HANDLE x : t) CloseHandle(x);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(out);
    }
    printf("%d of 12 ended\n", ended);
    printf("handles taken: %s, useless: %ld\n", g_got > 20 ? "many" : "few", g_odd);
    // What the session has is as it was.
    HANDLE e = CreateEventA(nullptr, FALSE, FALSE, "dying-after");
    HANDLE again = OpenEventA(EVENT_ALL_ACCESS, FALSE, "dying-after");
    SetEvent(again);
    printf("a named event: %s\n", WaitForSingleObject(e, 1000) == WAIT_OBJECT_0 ? "works" : "does not work");
    return 0;
}
