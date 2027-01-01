// The menu bar of a program with a dark look: Windows tells it to paint the ground and each item, with two messages that are in no header.
#include <windows.h>
#include <dwmapi.h>

#include <cstdio>

struct Bar { HMENU menu; HDC dc; DWORD flags; };
struct Item { DRAWITEMSTRUCT what; Bar bar; int position; DWORD sizes[8], widths[4], widest; };
static_assert(sizeof(Item) == (sizeof(void *) == 4 ? 116 : 144));

static bool g_paints, g_leaves;
static int g_bars, g_items;
static wchar_t g_text[100];
static RECT g_bar, g_first;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == 0x91 && ++g_bars && g_paints) {
        auto *b = reinterpret_cast<Bar *>(l);
        MENUBARINFO info{sizeof info};
        RECT r;
        GetMenuBarInfo(h, OBJID_MENU, 0, &info);
        GetWindowRect(h, &r);
        g_bar = info.rcBar;
        OffsetRect(&g_bar, -r.left, -r.top);
        HBRUSH dark = CreateSolidBrush(RGB(0x20, 0x21, 0x22));
        RECT part = g_bar;
        if (g_leaves) part.right -= 60;  // where it has buttons of its own
        FillRect(b->dc, &part, dark);
        DeleteObject(dark);
        return 0;
    }
    if (m == 0x92 && ++g_items && g_paints) {
        auto *i = reinterpret_cast<Item *>(l);
        wchar_t s[20];
        GetMenuStringW(i->bar.menu, i->position, s, 20, MF_BYPOSITION);
        if (g_items <= 2) wcscat(g_text, s);
        if (!i->position) g_first = i->what.rcItem;
        HBRUSH ground = CreateSolidBrush(i->what.itemState & ODS_SELECTED ? RGB(0x50, 0x51, 0x52) : RGB(0x30, 0x31, 0x32));
        FillRect(i->bar.dc, &i->what.rcItem, ground);
        DeleteObject(ground);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void pump() {
    MSG m;
    for (int i = 0; i < 20; ++i, Sleep(10))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

static void look(const char *what, HWND w, int from_right = 5) {
    HDC dc = GetWindowDC(w);
    MENUBARINFO info{sizeof info};
    RECT r, first{};
    GetMenuBarInfo(w, OBJID_MENU, 0, &info);
    GetMenuItemRect(w, GetMenu(w), 0, &first);
    GetWindowRect(w, &r);
    const COLORREF ground = GetPixel(dc, info.rcBar.right - r.left - from_right, info.rcBar.top - r.top + 5), item = GetPixel(dc, first.left - r.left + 2, first.top - r.top + 2);
    ReleaseDC(w, dc);
    printf("%s: asked %d, items %d, ground %06lx, item %06lx\n", what, g_bars > 0, g_items > 1, ground, item);
    g_bars = g_items = 0;
}

int main() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.lpszClassName = L"darkbar";
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassW(&wc);
    HMENU menu = CreateMenu(), sub = CreatePopupMenu();
    AppendMenuW(sub, 0, 1, L"One");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), L"&File");
    AppendMenuW(menu, 0, 2, L"&Edit");
    HWND w = CreateWindowW(L"darkbar", L"dark", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 400, 300, nullptr, menu, nullptr, nullptr);
    pump();
    look("a light window", w);
    BOOL dark = TRUE;
    g_paints = true;
    DwmSetWindowAttribute(w, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    pump();
    look("dark, and it paints", w);
    printf("%ls, the first item is in the bar %d\n", g_text, g_first.left >= g_bar.left && g_first.top >= g_bar.top && g_first.bottom <= g_bar.bottom && g_first.right > g_first.left);
    HiliteMenuItem(w, menu, 0, MF_BYPOSITION | MF_HILITE);
    look("an item is lit", w);
    HiliteMenuItem(w, menu, 0, MF_BYPOSITION | MF_UNHILITE);
    SendMessageW(w, WM_NCACTIVATE, FALSE, 0);
    look("not active", w);
    DrawMenuBar(w);
    pump();
    look("drawn again", w);
    g_leaves = true;
    DrawMenuBar(w);
    pump();
    look("all but a part", w, 70);
    HDC dc = GetWindowDC(w);
    int left = 0;
    for (int x = g_bar.right - 60; x < g_bar.right; ++x) left += GetPixel(dc, x, g_bar.top) != GetPixel(dc, x, g_bar.top + 1);
    ReleaseDC(w, dc);
    printf("points left over in that part: %d\n", left);
    g_leaves = false;
    g_paints = false;
    DrawMenuBar(w);
    pump();
    look("it paints no more", w);
    dark = FALSE;
    DwmSetWindowAttribute(w, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    pump();
    g_bars = g_items = 0;
    DrawMenuBar(w);
    pump();
    look("light again", w);
    MENUINFO info{sizeof info};
    info.fMask = MIM_BACKGROUND;
    info.hbrBack = CreateSolidBrush(RGB(0x11, 0x22, 0x33));
    SetMenuInfo(menu, &info);
    DrawMenuBar(w);
    pump();
    look("a brush of its own", w);
}
