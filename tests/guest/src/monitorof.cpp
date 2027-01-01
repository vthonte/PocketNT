// Where a window's menus may go: the monitor as the window sees it, and its points on the screen (#1120: Explorer's ribbon had
// its menus in the corner of the screen).
#include <windows.h>
#include <initializer_list>
#include <stdio.h>
typedef BOOL(WINAPI* Point)(HWND, POINT*);
typedef BOOL(WINAPI* Owner)(HWND, HMONITOR, BOOL, RECT*);
int main() {
    HMODULE user = GetModuleHandleA("user32.dll");
    const HWND w = CreateWindowExA(0, "STATIC", "", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 50, 300, 200, nullptr, nullptr, nullptr, nullptr);
    for (const char* name : {"LogicalToPhysicalPointForPerMonitorDPI", "PhysicalToLogicalPointForPerMonitorDPI", "LogicalToPhysicalPoint", "PhysicalToLogicalPoint"}) {
        POINT p{123, 77};
        const auto f = (Point)GetProcAddress(user, name);
        const BOOL done = f && f(w, &p);
        printf("%s: %d, %ld %ld\n", name, done, p.x, p.y);
    }
    const HMONITOR m = MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST);
    MONITORINFO i{sizeof i};
    GetMonitorInfoA(m, &i);
    const auto owner = (Owner)GetProcAddress(user, MAKEINTRESOURCEA(2559));
    for (BOOL work : {FALSE, TRUE}) {
        RECT r{};
        const BOOL done = owner && owner(w, m, work, &r);
        printf("%s: %d, %s\n", work ? "without the taskbar" : "the whole monitor", done, EqualRect(&r, work ? &i.rcWork : &i.rcMonitor) && !IsRectEmpty(&r) ? "right" : "wrong");
    }
}
