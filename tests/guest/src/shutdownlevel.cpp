// The level and the flags with which Windows ends a process: what every process begins with, what can be set, and a child begins anew.
#include <windows.h>
#include <cstdio>
static void show(const char* when) {
    DWORD level = 1, flags = 1;
    const BOOL ok = GetProcessShutdownParameters(&level, &flags);
    printf("%s: %d, level %lx, flags %lx\n", when, ok, level, flags);
    fflush(stdout);
}
int main(int argc, char** argv) {
    if (argc > 1) return show("a child"), 0;
    show("at first");
    static const DWORD all[][2] = {{0x100, SHUTDOWN_NORETRY}, {0x3FF, 0}, {0, 0}, {0x123, 2}, {0x150, 1}};
    for (auto& a : all) {
        SetLastError(0);
        const BOOL ok = SetProcessShutdownParameters(a[0], a[1]);
        printf("set %lx, %lx: %d, error %lu\n", a[0], a[1], ok, GetLastError());
        show("  now");
    }
    char self[MAX_PATH + 10];
    GetModuleFileNameA(0, self, MAX_PATH);
    strcat(self, " x");
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(0, self, 0, 0, TRUE, 0, 0, 0, &si, &pi)) return printf("no child, error %lu\n", GetLastError());
    WaitForSingleObject(pi.hProcess, INFINITE);
}
