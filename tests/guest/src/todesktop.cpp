// A child that SetParent moves to the desktop stays behind the topmost windows, and so do the windows that come to the front after it.
#include <windows.h>
#include <stdio.h>

static HWND g_all[4];  // the bar is topmost, the others are not

static void list(const char *what) {
    static const char *names[] = {"bar", "program", "child", "new"};
    printf("%s:", what);
    for (HWND h = GetTopWindow(0); h; h = GetWindow(h, GW_HWNDNEXT))
        for (int i = 0; i < 4; ++i)
            if (h == g_all[i]) printf(" [%s]", names[i]);
    printf("\n");
}

static HWND make(DWORD style, DWORD ex, HWND parent) { return CreateWindowExW(ex, L"STATIC", L"", style, 0, 0, 100, 100, parent, 0, 0, 0); }

int main() {
    g_all[0] = make(WS_POPUP | WS_VISIBLE, WS_EX_TOPMOST, 0);
    g_all[1] = make(WS_POPUP | WS_VISIBLE, 0, 0);
    list("at first");
    SetParent(g_all[2] = make(WS_CHILD, 0, g_all[1]), 0);
    list("a hidden child to the desktop");
    g_all[3] = make(WS_POPUP | WS_VISIBLE, 0, 0);
    list("a new window");
    SetForegroundWindow(g_all[1]);
    list("the program to the front");
    DestroyWindow(g_all[2]);
    SetWindowPos(g_all[3], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    list("without the child, the new window to the front");
}
