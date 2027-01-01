// A frame that changed is painted, and what is in it only where the client area became another one or the program asks for it. LibreOffice
// sets a theme for each control that it paints in dark colors, and a theme brings a new frame: it painted without end.
#include <windows.h>

#include <cstdio>

static int paints, frames;
static bool all;

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCPAINT) ++frames;
    if (m == WM_PAINT) ++paints;
    if (m == WM_NCCALCSIZE && wp && all) return DefWindowProcW(w, m, wp, lp), WVR_REDRAW;
    return DefWindowProcW(w, m, wp, lp);
}

static void look(const char* what) {
    MSG m;
    for (int i = 0; i < 10; ++i, Sleep(10))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    printf("%s: frame %s, inside %s\n", what, frames ? "painted" : "not painted", paints ? "painted" : "not painted");
    paints = frames = 0;
}

int main() {
    WNDCLASSW c{};
    c.lpfnWndProc = proc, c.lpszClassName = L"reframe", c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&c);
    HWND top = CreateWindowW(L"reframe", L"reframe", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE, 50, 50, 400, 300, nullptr, nullptr, nullptr, nullptr);
    look("shown");
    constexpr UINT kSame = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED;
    SetWindowPos(top, nullptr, 0, 0, 0, 0, kSame);
    look("a new frame");
    all = true;
    SetWindowPos(top, nullptr, 0, 0, 0, 0, kSame);
    all = false;
    look("a new frame, and all is to be painted");
    SetWindowLongW(top, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN | WS_VISIBLE);
    SetWindowPos(top, nullptr, 0, 0, 0, 0, kSame);
    look("no frame any more");
    HRGN r = CreateRectRgn(0, 0, 100, 100);
    SetWindowRgn(top, r, TRUE);
    look("another shape");
}
