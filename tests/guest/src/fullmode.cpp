// A window that fills the screen stays there when the screen gets another size, whatever the taskbar and the margins take of it.
#include <windows.h>
#include <initializer_list>
#include <stdio.h>

static void settle() {
    MSG m;
    for (int i = 0; i < 20; ++i, Sleep(10))
        while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
}

static void tell(const char* what, HWND w) {
    settle();
    RECT r, k;
    GetWindowRect(w, &r);
    POINT o{};
    ClientToScreen(w, &o);
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &k, 0);
    printf("%s: client at %ld,%ld; in the work area: %s\n", what, o.x, o.y, r.left >= k.left && r.right <= k.right && r.bottom <= k.bottom ? "yes" : "no");
}

static void mode(int cx, int cy) {
    DEVMODEA d{};
    d.dmSize = sizeof d;
    d.dmPelsWidth = cx, d.dmPelsHeight = cy, d.dmBitsPerPel = 32;
    d.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    printf("%dx%d: %ld\n", cx, cy, ChangeDisplaySettingsExA(nullptr, cx ? &d : nullptr, nullptr, cx ? CDS_FULLSCREEN : 0, nullptr));
}

int main() {
    WNDCLASSA k{};
    k.lpfnWndProc = DefWindowProcA, k.lpszClassName = "fullmode";
    RegisterClassA(&k);
    const int cx = GetSystemMetrics(SM_CXSCREEN), cy = GetSystemMetrics(SM_CYSCREEN);
    RECT before, work{50, 0, cx - 50, cy - 60};
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &before, 0);
    printf("margins: %d\n", SystemParametersInfoA(SPI_SETWORKAREA, 0, &work, 0));
    for (DWORD style : {DWORD(WS_POPUP | WS_MINIMIZEBOX), DWORD(WS_CAPTION | WS_SYSMENU)}) {
        HWND w = CreateWindowA("fullmode", "fullmode", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 500, 400, nullptr, nullptr, nullptr, nullptr);
        settle();
        SetWindowLongA(w, GWL_STYLE, style | WS_VISIBLE);
        mode(800, 600);
        RECT r{0, 0, 800, 600};
        AdjustWindowRect(&r, style, FALSE);
        SetWindowPos(w, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOCOPYBITS | SWP_FRAMECHANGED);
        tell(style & WS_CAPTION ? "with a caption" : "without", w);
        mode(0, 0);
        settle();
        DestroyWindow(w);
    }
    // One that only is too far down comes back to where it can be reached.
    HWND w = CreateWindowA("fullmode", "fullmode", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 700, 300, 500, 400, nullptr, nullptr, nullptr, nullptr);
    mode(800, 600);
    tell("an ordinary one", w);
    mode(0, 0);
    SystemParametersInfoA(SPI_SETWORKAREA, 0, &before, 0);
}
