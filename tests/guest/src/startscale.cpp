// Start is open and the display gets another scale, as the app's settings do it. Start closes, for its places are those of the old scale, and a menu that
// was opened in it closes too. When only the size of the screen changes it stays. Waits for the desktop.
#include <windows.h>
#include <cstdio>

template <typename F> static bool wait(int seconds, F so) {
    for (int i = 0; i < seconds * 10 && !so(); ++i) Sleep(100);
    return so();
}

static HWND start() { return FindWindowW(L"PntStart", nullptr); }
static bool open() { return IsWindowVisible(start()); }
static bool menu() { return IsWindowVisible(FindWindowW(L"#32768", nullptr)); }

static bool desktop() {
    HWND view = FindWindowExW(FindWindowW(L"Progman", nullptr), nullptr, L"SHELLDLL_DefView", nullptr);
    return FindWindowExW(view, nullptr, L"SysListView32", nullptr) && FindWindowW(L"Shell_TrayWnd", nullptr) && start();
}

static int width_of_taskbar() {
    RECT r{};
    GetWindowRect(FindWindowW(L"Shell_TrayWnd", nullptr), &r);
    return r.right - r.left;
}

static void press_windows_key() {
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
    wait(10, open);
}

static void display(const char *to) {
    FILE *f = fopen("C:\\t\\startscale.in", "ab");
    if (!f) return;
    fprintf(f, "%s\n", to);
    fclose(f);
}

static void look(const char *when) { printf("%s: Start is %s, a menu %s\n", when, open() ? "open" : "closed", menu() ? "open" : "closed"); }

int main() {
    SetProcessDPIAware();
    if (!wait(60, desktop)) return printf("no desktop\n"), 1;
    Sleep(3000);
    press_windows_key();
    look("at first");
    display("z 1200 800");
    if (!wait(20, [] { return width_of_taskbar() == 1200; })) return printf("the taskbar did not hear of the change\n"), 1;
    look("another size");
    display("z 1200 800 192");
    wait(20, [] { return !open(); });
    look("another scale");
    press_windows_key();
    look("opened again");
    RECT r;
    GetWindowRect(start(), &r);
    SetCursorPos(r.left + 140, r.top + 290);  // the first of the pinned programs
    for (int i = 0; i < 10 && !menu(); ++i) {  // Start may still look for the programs
        mouse_event(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, 0);
        mouse_event(MOUSEEVENTF_RIGHTUP, 0, 0, 0, 0);
        wait(1, menu);
    }
    look("its menu");
    display("z 1200 800 96");
    wait(20, [] { return !open() && !menu(); });
    look("another scale");
}
