// The display gets another scale, as the app's settings do it. The taskbar is higher then, and is drawn in all of its new height as soon as it has it:
// its lower part was empty until the wallpaper was loaded. Waits for the desktop.
#include <windows.h>
#include <cstdio>
#include <initializer_list>

template <typename F> static bool wait(int ms, F so) {
    for (const ULONGLONG until = GetTickCount64() + ms; !so() && GetTickCount64() < until;) Sleep(1);
    return so();
}

static HWND bar() { return FindWindowW(L"Shell_TrayWnd", nullptr); }

static int height() {
    RECT r{};
    GetWindowRect(bar(), &r);
    return r.bottom - r.top;
}

static bool desktop() {
    HWND view = FindWindowExW(FindWindowW(L"Progman", nullptr), nullptr, L"SHELLDLL_DefView", nullptr);
    return FindWindowExW(view, nullptr, L"SysListView32", nullptr) && bar();
}

static HDC picture;
static DWORD *pixels;

// The screen where the taskbar has no buttons, all at once.
static void look(int rows) {
    HDC screen = GetDC(nullptr);
    BitBlt(picture, 0, 0, 1, rows, screen, 800, 800 - rows, SRCCOPY);
    GdiFlush();
    ReleaseDC(nullptr, screen);
}

// How many of its rows are not as its ground is. The first one is its border.
static int empty(int rows, DWORD ground) {
    look(rows);
    int n = 0;
    for (int y = 1; y < rows; ++y) n += (pixels[y] & 0xFFFFFF) != ground;
    return n;
}

int main() {
    SetProcessDPIAware();
    if (!wait(60000, desktop)) return printf("no desktop\n"), 1;
    Sleep(3000);
    BITMAPINFO info{{sizeof(BITMAPINFOHEADER), 1, -200, 1, 32}};
    picture = CreateCompatibleDC(nullptr);
    SelectObject(picture, CreateDIBSection(picture, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0));
    look(height());
    const DWORD ground = pixels[height() / 2] & 0xFFFFFF;
    printf("at first: %d high, %d rows empty\n", height(), empty(height(), ground));
    for (int dpi : {192, 96, 192, 96}) {
        const int before = height();
        FILE *f = fopen("C:\\t\\bar.in", "ab");
        if (!f) return printf("no file\n"), 1;
        fprintf(f, "z 1280 800 %d\n", dpi);
        fclose(f);
        if (!wait(20000, [&] { return height() != before; })) return printf("the taskbar did not hear of the change\n"), 1;
        const int rows = height(), n = empty(rows, ground);
        printf("%d%%: %d high, %d rows empty\n", dpi * 100 / 96, rows, n);
        Sleep(2000);
    }
}
