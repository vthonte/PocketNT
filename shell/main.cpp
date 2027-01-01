// PocketNT's shell: the desktop that shell32 provides, and a taskbar. The taskbar of Windows 11 is an
// app package that needs the whole app platform, and Explorer does not start as the shell without it.
#include "files.hpp"
#include "logon.hpp"
#include "native.hpp"
#include "startup.hpp"
#include "packages.hpp"
#include "programs.hpp"
#include "taskbar.hpp"
#include "viewer.hpp"
#include "wallpaper.hpp"

#include <objbase.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <string>
#include <vector>

// What shell32 asks of its host, as it calls it.
struct DeskTray : IUnknown {
    virtual UINT STDMETHODCALLTYPE AppBarGetState() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTrayWindow(HWND *window) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDesktopWindow(HWND window) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetVar(int var, DWORD value) = 0;
};

struct Tray final : DeskTray {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **out) override {
        *out = IsEqualIID(iid, IID_IUnknown) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    // Lives as long as the process.
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    UINT STDMETHODCALLTYPE AppBarGetState() override { return 0; }
    HRESULT STDMETHODCALLTYPE GetTrayWindow(HWND *window) override {
        *window = taskbar::window();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetDesktopWindow(HWND window) override {
        taskbar::set_desktop(window);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetVar(int, DWORD) override { return S_OK; }
};

// To the desktop window; lParam: the taskbar is ready.
static constexpr UINT kTaskbarReady = WM_USER + 75;

// Also to it: the parts in wParam may load now.
static constexpr UINT kStartParts = WM_USER + 92;
static constexpr WPARAM kIcons = 2;  // 1 is a wallpaper, which would need the desktop compositor

static Tray g_tray;

// A new profile's folders get their desktop.ini, with the name in the language of Windows and the icon.
static void set_up_folders() {
    HANDLE t = CreateThread(nullptr, 0, [](void *) -> DWORD {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        for (const KNOWNFOLDERID &id : {FOLDERID_Desktop, FOLDERID_Documents, FOLDERID_Downloads, FOLDERID_Pictures,
                                        FOLDERID_Music, FOLDERID_Videos}) {
            wchar_t *path = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) &&
                GetFileAttributesW((std::wstring(path) + L"\\desktop.ini").c_str()) == INVALID_FILE_ATTRIBUTES) {
                CoTaskMemFree(path);
                path = nullptr;
                SHGetKnownFolderPath(id, KF_FLAG_CREATE | KF_FLAG_INIT, nullptr, &path);
            }
            CoTaskMemFree(path);
        }
        CoUninitialize();
        return 0;
    }, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

// run PATH [PARAMETERS]: opens a file or starts a program from Android.
static int run(const wchar_t *path, const wchar_t *parameters = nullptr) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOASYNC;
    info.lpFile = path;
    info.lpParameters = parameters;
    std::wstring folder(path);
    folder.resize(std::min(folder.rfind(L'\\') + 1, folder.size()));
    info.lpDirectory = folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    BOOL ok = ShellExecuteExW(&info);
    CoUninitialize();
    return ok ? 0 : 1;
}

// user PATH: a program without an administrator's rights, as Windows starts everything until it is asked for more.
static int as_user(const wchar_t *path) {
    std::wstring folder(path);
    folder.resize(std::min(folder.rfind(L'\\') + 1, folder.size()));
    return programs::run_limited(path, L"", folder.c_str()) ? 0 : 1;
}

// start PATH: a program of the list in Android. The desktop starts it, as it does those chosen in Start: some need more than
// to be opened (programs::start). When Windows has just been started, the desktop is still to come.
static int start(const wchar_t *path) {
    COPYDATASTRUCT what{taskbar::kStartProgram, static_cast<DWORD>(wcslen(path) * sizeof(wchar_t)), const_cast<wchar_t *>(path)};
    for (int i = 0; i < 600; i++) {
        HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
        if (bar && SendMessageW(bar, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&what))) return 0;
        Sleep(100);
    }
    return run(path);
}

// show PATH: its folder, with it selected.
static int show(const wchar_t *path) {
    const std::wstring what = L"/select,\"" + std::wstring(path) + L"\"";
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, nullptr, L"explorer.exe", what.c_str(), nullptr, SW_SHOWNORMAL)) > 32 ? 0 : 1;
}

// The desktop's own spacing of the icons is that for 96 DPI, whatever the DPI is. The list gets the right one, and
// each time the desktop sets it again.
static LRESULT CALLBACK spacing(HWND list, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    const LRESULT done = DefSubclassProc(list, msg, wp, lp);
    if (msg != LVM_SETICONSPACING && msg != LVM_SETIMAGELIST && msg != LVM_SETVIEW && msg != WM_SETTINGCHANGE && msg != WM_SETFONT)
        return done;
    const LRESULT now = DefSubclassProc(list, LVM_GETITEMSPACING, FALSE, 0);
    const int cx = std::max<int>(LOWORD(now), ui::px(75)), cy = std::max<int>(HIWORD(now), ui::px(98));
    if (cx != LOWORD(now) || cy != HIWORD(now)) DefSubclassProc(list, LVM_SETICONSPACING, 0, MAKELONG(cx, cy));
    return done;
}

static int icon_at(HWND list, POINT at) {
    LVHITTESTINFO hit{};
    hit.pt = at;
    return static_cast<int>(DefSubclassProc(list, LVM_HITTEST, 0, reinterpret_cast<LPARAM>(&hit)));
}

// The name of each, and where it is at 96 DPI. A key for the size of the screen below has them for that size.
static constexpr wchar_t kIconPlaces[] = L"Software\\PocketNT\\Icons";

static std::wstring places_here() {
    return std::wstring(kIconPlaces) + L"\\" + std::to_wstring(MulDiv(GetSystemMetrics(SM_CXSCREEN), 96, ui::px(96))) + L"x" +
           std::to_wstring(MulDiv(GetSystemMetrics(SM_CYSCREEN), 96, ui::px(96)));
}

static bool kept_place(const std::wstring &key, const std::wstring &name, LONG (&at)[2]) {
    DWORD size = sizeof at;
    return !RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name.c_str(), RRF_RT_REG_BINARY, nullptr, at, &size) && size == sizeof at;
}

// The user's own desktop and that of all users may have icons of the same name.
static std::vector<std::wstring> icon_names(HWND list) {
    std::vector<std::wstring> names;
    const int count = static_cast<int>(DefSubclassProc(list, LVM_GETITEMCOUNT, 0, 0));
    for (int i = 0; i < count; i++) {
        wchar_t text[260] = L"";
        LVITEMW item{};
        item.pszText = text;
        item.cchTextMax = 260;
        DefSubclassProc(list, LVM_GETITEMTEXTW, i, reinterpret_cast<LPARAM>(&item));
        std::wstring name = text;
        while (std::find(names.begin(), names.end(), name) != names.end()) name += L'\n';
        names.push_back(name);
    }
    return names;
}

static POINT icon_place(HWND list, int i) {
    POINT at{};
    DefSubclassProc(list, LVM_GETITEMPOSITION, i, reinterpret_cast<LPARAM>(&at));
    return at;
}

// Writes only what is another place. Icons that are not there keep theirs: they may still be loading.
static void keep_places(HWND list) {
    const std::vector<std::wstring> names = icon_names(list);
    for (const std::wstring &key : {std::wstring(kIconPlaces), places_here()})
        for (size_t i = 0; i < names.size(); i++) {
            const POINT at = icon_place(list, static_cast<int>(i));
            const LONG now[2] = {MulDiv(at.x, 96, ui::px(96)), MulDiv(at.y, 96, ui::px(96))};
            LONG kept[2];
            if (!kept_place(key, names[i], kept) || kept[0] != now[0] || kept[1] != now[1])
                RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), names[i].c_str(), REG_BINARY, now, sizeof now);
        }
}

// Those without a place of their own stay where the shell has put them, or go to the first free one if another icon is there now.
static void put_back(HWND list) {
    RECT all;
    GetClientRect(list, &all);
    RECT work;  // the list goes on under the taskbar, and a place kept on another display may be there
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) {
        MapWindowPoints(nullptr, list, reinterpret_cast<POINT *>(&work), 2);
        all.right = std::min(all.right, work.right), all.bottom = std::min(all.bottom, work.bottom);
    }
    const LRESULT spacing = DefSubclassProc(list, LVM_GETITEMSPACING, FALSE, 0);
    const int cx = std::max<int>(LOWORD(spacing), 1), cy = std::max<int>(HIWORD(spacing), 1);
    const std::vector<std::wstring> names = icon_names(list);
    std::vector<POINT> taken;
    auto fits = [&](POINT p) {
        return p.x >= 0 && p.y >= 0 && p.x < all.right - ui::px(48) && p.y < all.bottom - ui::px(96) &&
               std::none_of(taken.begin(), taken.end(), [&](POINT t) { return std::abs(t.x - p.x) < cx / 2 && std::abs(t.y - p.y) < cy / 2; });
    };
    auto put = [&](int i, POINT at) {
        taken.push_back(at);
        const POINT now = icon_place(list, i);
        if (at.x != now.x || at.y != now.y) DefSubclassProc(list, LVM_SETITEMPOSITION32, i, reinterpret_cast<LPARAM>(&at));
    };
    std::vector<int> others;
    // On its grid the list puts none where another one still is, so there is no grid meanwhile.
    const LRESULT grid = DefSubclassProc(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_SNAPTOGRID, 0) & LVS_EX_SNAPTOGRID;
    for (int i = 0; i < static_cast<int>(names.size()); i++) {
        LONG kept[2];
        const bool known = kept_place(places_here(), names[i], kept) || kept_place(kIconPlaces, names[i], kept);
        const POINT at = known ? POINT{ui::px(kept[0]), ui::px(kept[1])} : POINT{};
        if (known && fits(at)) put(i, at);
        else others.push_back(i);
    }
    for (int i : others) {
        POINT at = icon_place(list, i);
        const int left = at.x % cx, top = at.y % cy;
        for (int x = left; !fits(at) && x < all.right; x += cx)
            for (int y = top; !fits(at) && y < all.bottom; y += cy)
                if (fits({x, y})) at = {x, y};
        put(i, at);
    }
    DefSubclassProc(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_SNAPTOGRID, grid);
}

static constexpr UINT_PTR kLook = 0x504E55;
static ULONGLONG g_loaded_by;  // the icons come one after the other, on a busy phone with pauses

// Some time after the list was painted, once nothing changes any more: icons go back to their places as they come and when the screen gets
// another size. Later on, where they are is kept, whoever has moved them.
static void look_at_icons(HWND list) {
    static int last, done;
    static std::wstring last_screen, done_screen;
    const int count = static_cast<int>(DefSubclassProc(list, LVM_GETITEMCOUNT, 0, 0));
    const std::wstring screen = places_here();
    const bool loading = GetTickCount64() < g_loaded_by;
    if (count != last || screen != last_screen) {
        last = count;
        last_screen = screen;
    } else if (screen != done_screen || (loading && count != done)) {
        put_back(list);
        done = count;
        done_screen = screen;
    } else if (!loading) {
        KillTimer(list, kLook);
        keep_places(list);
    }
}

// With Refresh the shell arranges all icons, unless it knows that the user has placed them. It knows once one was dragged, but forgets it when the
// desktop ends without being told that Windows ends: Start does not tell it, and Android may end everything at any time. The shell switches the
// arranging on and off within one message, and the icons go back before it looks where they are. When the user sorts them the list is empty then, and
// Auto arrange stays on.
static void stay(HWND list, UINT msg, const STYLESTRUCT &style) {
    static std::vector<POINT> before;
    static LONG when;
    if (msg == WM_STYLECHANGING && style.styleNew & ~style.styleOld & LVS_AUTOARRANGE) {
        before.clear();
        when = GetMessageTime();
        const int count = static_cast<int>(DefSubclassProc(list, LVM_GETITEMCOUNT, 0, 0));
        for (int i = 0; i < count; i++) before.push_back(icon_place(list, i));
    } else if (msg == WM_STYLECHANGED && style.styleOld & ~style.styleNew & LVS_AUTOARRANGE) {
        const std::vector<POINT> places = std::move(before);
        before.clear();
        if (places.empty() || GetMessageTime() != when) return;
        const LRESULT grid = DefSubclassProc(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_SNAPTOGRID, 0) & LVS_EX_SNAPTOGRID;  // as in put_back
        for (size_t i = 0; i < places.size(); i++) DefSubclassProc(list, LVM_SETITEMPOSITION32, i, reinterpret_cast<LPARAM>(&places[i]));
        DefSubclassProc(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_SNAPTOGRID, grid);
    }
}

// Icons go where they are dragged, and are there again the next time. The whole drag happens within the message that the button is down. What is dropped on the
// desktop itself the shell leaves where it was, so those that are selected are moved here; the list puts them on its grid.
static LRESULT CALLBACK dragging(HWND list, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_TIMER && wp == kLook) {
        look_at_icons(list);
        return 0;
    }
    if (msg == WM_PAINT && GetTickCount64() >= g_loaded_by) SetTimer(list, kLook, 1000, nullptr);
    if ((msg == WM_STYLECHANGING || msg == WM_STYLECHANGED) && static_cast<int>(wp) == GWL_STYLE) {
        const LRESULT done = DefSubclassProc(list, msg, wp, lp);
        stay(list, msg, *reinterpret_cast<const STYLESTRUCT *>(lp));
        return done;
    }
    // On a tablet the desktop was seen with names alone: the list had lost its pictures. It gets those back that it had.
    if (msg == WM_PAINT) {
        static IUnknown *pictures;
        auto *now = reinterpret_cast<IUnknown *>(DefSubclassProc(list, LVM_GETIMAGELIST, LVSIL_NORMAL, 0));
        if (now && now != pictures) {
            now->AddRef();
            if (pictures) pictures->Release();
            pictures = now;
        } else if (!now && pictures) {
            PostMessageW(list, LVM_SETIMAGELIST, LVSIL_NORMAL, reinterpret_cast<LPARAM>(pictures));
        }
    }
    if (msg != WM_LBUTTONDOWN) return DefSubclassProc(list, msg, wp, lp);
    const POINT from{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
    const int item = icon_at(list, from);
    POINT before{}, after{}, to{};
    if (item >= 0) before = icon_place(list, item);
    GetAsyncKeyState(VK_ESCAPE);  // from now on
    const LRESULT done = DefSubclassProc(list, msg, wp, lp);
    if (item < 0 || !IsWindow(list) || GetAsyncKeyState(VK_ESCAPE) || !GetCursorPos(&to) || WindowFromPoint(to) != list) return done;
    ScreenToClient(list, &to);
    const int dx = to.x - from.x, dy = to.y - from.y;
    if (std::abs(dx) < GetSystemMetrics(SM_CXDRAG) * 2 && std::abs(dy) < GetSystemMetrics(SM_CYDRAG) * 2) return done;
    after = icon_place(list, item);
    const int under = icon_at(list, to);
    if (after.x != before.x || after.y != before.y) {  // the shell has moved it
        keep_places(list);
        return done;
    }
    if (under >= 0 && under != item) return done;  // given to another icon
    if (GetWindowLongW(list, GWL_STYLE) & LVS_AUTOARRANGE) return done;
    for (int i = -1; (i = static_cast<int>(DefSubclassProc(list, LVM_GETNEXTITEM, i, LVNI_SELECTED))) >= 0;) {
        POINT at = icon_place(list, i);
        at.x += dx, at.y += dy;
        DefSubclassProc(list, LVM_SETITEMPOSITION32, i, reinterpret_cast<LPARAM>(&at));
    }
    keep_places(list);
    return done;
}

static void CALLBACK space_icons(HWND progman, UINT, UINT_PTR timer, DWORD) {
    HWND view = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND list = view ? FindWindowExW(view, nullptr, L"SysListView32", nullptr) : nullptr;
    if (!list) return;
    KillTimer(progman, timer);
    SetWindowSubclass(list, dragging, 2, 0);
    g_loaded_by = GetTickCount64() + 15000;
    SetTimer(list, kLook, 400, nullptr);
    if (ui::px(96) == 96) return;
    SetWindowSubclass(list, spacing, 1, 0);
    SendMessageW(list, WM_SETTINGCHANGE, 0, 0);
    SendMessageW(list, LVM_ARRANGE, LVA_DEFAULT, 0);
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR line, int) {
    if (!wcscmp(line, L"logon")) return log_user_on();
    if (!wcscmp(line, L"present")) return present_user();
    if (!wcscmp(line, L"native")) return native::run(true);
    if (!wcscmp(line, L"programs")) return programs::list_for_android();
    if (!wcscmp(line, L"end") || !wcscmp(line, L"restart")) return WaitForSingleObject(ui::end_session(*line == L'r'), INFINITE) == WAIT_OBJECT_0 ? 0 : 1;
    int count = 0;
    wchar_t **args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (args && count == 4 && !wcscmp(args[1], L"android")) return ui::to_android(args[2], args[3]) ? 0 : 1;  // open|share PATH
    if (args && count == 3 && !wcscmp(args[1], L"pin")) return programs::pin(args[2]);
    if (args && (count == 3 || count == 4) && !wcscmp(args[1], L"run")) return run(args[2], count == 4 ? args[3] : nullptr);
    if (args && count == 3 && !wcscmp(args[1], L"start")) return start(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"user")) return as_user(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"show")) return show(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"open")) return files::open(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"with")) return files::open_with(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"unpack")) return files::unpack(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"mount")) return files::mount(args[2]);  // a disc image
    if (args && count >= 3 && !wcscmp(args[1], L"msi")) return packages::install(args[2]);  // msi PATH, and what msiexec.exe takes
    if (args && count == 3 && !wcscmp(args[1], L"view")) return viewer::run(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"background")) return files::background(args[2]);
    if (args && count == 3 && !wcscmp(args[1], L"settings")) return files::settings(args[2]);
    // One shell per session: a second one's desktop would lie on top of all windows. Held until this process ends.
    CreateMutexW(nullptr, TRUE, L"Local\\PocketNT.Shell");
    const bool first = GetLastError() != ERROR_ALREADY_EXISTS;
    // edge PIXELS [dark|light]: how much of the left and the right is lost to the round corners of the screen, and the colours.
    if (args && (count == 3 || count == 4) && !wcscmp(args[1], L"edge")) {
        int edge = std::max(0, _wtoi(args[2]));
        if (count == 4) ui::keep_theme(args[3]);
        // One that starts at this moment has no taskbar yet.
        for (int i = 0; !first && i < 100 && !FindWindowW(L"Shell_TrayWnd", nullptr); ++i) Sleep(100);
        if (HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr)) {
            SendMessageW(bar, taskbar::look_message(), edge, 0);
            return 0;
        }
        taskbar::set_edge(edge);
    }
    if (!first || GetShellWindow()) return 1;
    SetProcessDPIAware();
    if (FAILED(OleInitialize(nullptr))) return 2;

    // Where Explorer keeps the icons of the notification area. Installers made with Squirrel look into it, and fail without it.
    HKEY icons = nullptr;
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\TrayNotify", 0,
                         nullptr, 0, KEY_READ, nullptr, &icons, nullptr))
        RegCloseKey(icons);

    using CreateDesktop = HANDLE(WINAPI *)(DeskTray *);
    using DesktopMessageLoop = BOOL(WINAPI *)(HANDLE);
    HMODULE shell = LoadLibraryW(L"shell32.dll");
    auto create = reinterpret_cast<CreateDesktop>(reinterpret_cast<void *>(GetProcAddress(shell, MAKEINTRESOURCEA(200))));
    auto loop = reinterpret_cast<DesktopMessageLoop>(reinterpret_cast<void *>(GetProcAddress(shell, MAKEINTRESOURCEA(201))));
    wallpaper::paint();
    if (!create || !loop || !taskbar::start()) return 3;
    HANDLE desktop = create(&g_tray);
    if (!desktop) return 4;
    // The desktop stays hidden until the taskbar says that it is there.
    if (HWND progman = taskbar::desktop()) {
        PostMessageW(progman, kStartParts, kIcons, 0);
        // A program that was started as soon as the taskbar was there keeps the keyboard.
        DWORD front = 0;
        if (HWND w = GetForegroundWindow()) GetWindowThreadProcessId(w, &front);
        ShowWindow(progman, front && front != GetCurrentProcessId() ? SW_SHOWNA : SW_SHOW);
        PostMessageW(progman, kTaskbarReady, 0, 1);
        SetTimer(progman, 0x504E54, 50, space_icons);
    }
    set_up_folders();
    native::start();
    startup::start();
    loop(desktop);
    OleUninitialize();
    return 0;
}
