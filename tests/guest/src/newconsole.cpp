// A console that a program makes later, and a program that it starts there without a word about handles: what that one writes is in the
// console. Dev-C++ starts what it has compiled like this, with a 32-bit program between.
#include <windows.h>

#include <cstdio>
#include <initializer_list>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    freopen("C:\\t\\newconsole.txt", "w", stdout);
    for (DWORD k : {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) SetStdHandle(k, nullptr);  // as if started from the desktop
    printf("console: %d\n", AllocConsole());
    DWORD mode = 0;
    printf("output is it: %d\n", GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &mode));
    ShowWindow(GetConsoleWindow(), SW_HIDE);
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    char line[] = "cmd.exe /d /c echo from the child";
    printf("started: %d\n", CreateProcessA(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi));
    printf("ended: %lu\n", WaitForSingleObject(pi.hProcess, 20000));
    HANDLE screen = GetStdHandle(STD_OUTPUT_HANDLE);
    char text[15] = "";
    DWORD n = 0;
    ReadConsoleOutputCharacterA(screen, text, 14, {0, 0}, &n);
    printf("on the screen: %s\n", text);
}
