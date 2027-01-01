// A window whose picture comes from UpdateLayeredWindow, as the launchers of games have: Windows shows that picture, and nothing of
// what is painted into the window or its children. One with SetLayeredWindowAttributes is painted as any other.
#include <windows.h>
#include <cstdio>

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(w, &r);
        return FillRect(reinterpret_cast<HDC>(wp), &r, GetSysColorBrush(COLOR_BTNFACE)), 1;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static void pump() {
    for (int i = 0; i < 20; ++i, Sleep(10))
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
}

static void see(const char* what, int x, int y) {
    pump();
    HDC s = GetDC(nullptr);
    printf("%s: %06lx %06lx\n", what, GetPixel(s, x + 25, y + 50), GetPixel(s, x + 75, y + 50));
    ReleaseDC(nullptr, s);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WNDCLASSW k{};
    k.lpfnWndProc = proc;
    k.lpszClassName = L"layered";
    RegisterClassW(&k);
    k.lpfnWndProc = DefWindowProcW;
    k.hbrBackground = CreateSolidBrush(RGB(10, 20, 30));
    k.lpszClassName = L"behind";
    RegisterClassW(&k);
    CreateWindowExW(WS_EX_TOPMOST, L"behind", L"", WS_POPUP | WS_VISIBLE, 0, 0, 500, 300, nullptr, nullptr, nullptr, nullptr);
    pump();

    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED, L"layered", L"", WS_POPUP | WS_VISIBLE, 50, 50, 100, 100, nullptr, nullptr, nullptr, nullptr);
    CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_WHITERECT, 0, 0, 100, 100, w, nullptr, nullptr, nullptr);
    // The left half is red, the right one is not there.
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof bi.bmiHeader, 100, -100, 1, 32};
    DWORD* bits;
    HDC dc = CreateCompatibleDC(nullptr);
    SelectObject(dc, CreateDIBSection(dc, &bi, 0, reinterpret_cast<void**>(&bits), nullptr, 0));
    for (int i = 0; i < 100 * 100; ++i) bits[i] = i % 100 < 50 ? 0xFFFF0000 : 0;
    POINT at{50, 50}, from{};
    SIZE size{100, 100};
    BLENDFUNCTION f{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC early = GetDC(w);
    printf("given: %d\n", UpdateLayeredWindow(w, nullptr, &at, &size, dc, &from, 0, &f, ULW_ALPHA));
    see("as given", 50, 50);
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    see("painted", 50, 50);
    RECT all{0, 0, 100, 100};
    FillRect(early, &all, GetSysColorBrush(COLOR_BTNFACE));
    see("painted by an early DC", 50, 50);
    at.x = 250;
    printf("moved: %d\n", UpdateLayeredWindow(w, nullptr, &at, nullptr, nullptr, nullptr, 0, nullptr, 0));
    see("moved", 250, 50);

    SetWindowLongW(w, GWL_EXSTYLE, GetWindowLongW(w, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    SetWindowLongW(w, GWL_EXSTYLE, GetWindowLongW(w, GWL_EXSTYLE) | WS_EX_LAYERED);
    SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA);
    ShowWindow(GetWindow(w, GW_CHILD), SW_HIDE);
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    see("with attributes, painted", 250, 50);
    // Nothing is painted from here on.
    SetLayeredWindowAttributes(w, 0, 0, LWA_ALPHA);
    see("faded out", 250, 50);
    SetWindowLongW(w, GWL_EXSTYLE, GetWindowLongW(w, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    see("not layered any more", 250, 50);
}
