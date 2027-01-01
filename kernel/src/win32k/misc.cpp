// Small services: DPI, desktops, accelerators, cursors, and GDI queries user32 makes in passing.
#include <algorithm>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

#include "../nt/devices.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "refresh.hpp"
#include "window.hpp"
#include "../boot.hpp"
#include "../hostgpu.hpp"
#include "gpu.hpp"

namespace pn::win32k {

NTSYS(NtUserGetDpiForCurrentProcess) { return system_dpi(); }

// NtUserGetDpiForMonitor(hmonitor, type, *dpiX, *dpiY)
NTSYS(NtUserGetDpiForMonitor) {
    if (c.arg(2)) *gp<u32>(c.arg(2)) = system_dpi();
    if (c.arg(3)) *gp<u32>(c.arg(3)) = system_dpi();
    return 1;
}

// NtGdiGetCurrentDpiInfo(hmonitor, info): shcore reads the scale of the monitor from it, in percent
NTSYS(NtGdiGetCurrentDpiInfo) {
    if (!c.arg(1)) return 0;
    std::memset(gp<void>(c.arg(1)), 0, 12);
    *gp<u32>(c.arg(1) + 8) = system_dpi() * 100 / 96;
    return 1;
}

// NtUserGetCurrentDpiInfoForWindow(hwnd, info): same 12-byte DPI info structure as NtGdiGetCurrentDpiInfo.
NTSYS(NtUserGetCurrentDpiInfoForWindow) {
    if (!window(c.arg(0)) || !c.arg(1)) return 0;
    std::memset(gp<void>(c.arg(1)), 0, 12);
    *gp<u32>(c.arg(1) + 8) = system_dpi() * 100 / 96;
    return 1;
}

NTSYS(NtUserRemoteConnectState) { return 0; }

// One desktop and one window station that show anything. A program may make others, to keep what it starts there apart
// (browsers do): they have a name and a handle, and what runs there has no windows to show.
constexpr u64 kDesktopHandle = 0x7FF0, kWinStaHandle = 0x7FF4, kMadeHandles = 0x7E00;
constexpr size_t kMaxMade = 64;
struct Place {
    std::u16string name;
    bool station = false, open = false;
};
static std::mutex g_places_mutex;
static std::vector<Place> g_places;
static std::atomic<u64> g_station{kWinStaHandle};
static thread_local u64 t_desktop = kDesktopHandle;

static u64 make_place(std::u16string name, bool station) {
    std::lock_guard lk(g_places_mutex);
    size_t i = 0;
    while (i < g_places.size() && g_places[i].open) ++i;
    if (i == kMaxMade) return 0;
    if (i == g_places.size()) g_places.emplace_back();
    g_places[i] = {std::move(name), station, true};
    return kMadeHandles + i * 4;
}
static bool place_of(u64 h, Place& p) {
    if (h == kDesktopHandle || h == kWinStaHandle) {
        p = {h == kWinStaHandle ? u"WinSta0" : u"Default", h == kWinStaHandle, true};
        return true;
    }
    std::lock_guard lk(g_places_mutex);
    const u64 i = (h - kMadeHandles) / 4;
    if (h < kMadeHandles || h % 4 || i >= g_places.size() || !g_places[i].open) return false;
    p = g_places[i];
    return true;
}
static u64 close_place(u64 h, bool station) {
    Place p;
    if (!place_of(h, p) || p.station != station) return 0;
    std::lock_guard lk(g_places_mutex);
    if (h < kMadeHandles + kMaxMade * 4) g_places[(h - kMadeHandles) / 4].open = false;
    return 1;
}
static std::u16string last_name(u64 attributes) {  // of an OBJECT_ATTRIBUTES
    std::u16string name = attributes && *gp<u64>(attributes + 16) ? read_ustr(*gp<u64>(attributes + 16)) : std::u16string();
    return name.substr(name.rfind(u'\\') + 1);
}

bool desktop_or_station(u64 handle) {
    Place p;
    return place_of(handle, p);
}
NTSYS(NtUserGetThreadDesktop) { return t_desktop; }
NTSYS(NtUserGetProcessWindowStation) { return g_station; }
NTSYS(NtUserSetProcessWindowStation) {
    Place p;
    if (!place_of(c.arg(0), p) || !p.station) return 0;
    g_station = c.arg(0);
    return 1;
}
NTSYS(NtUserSetThreadDesktop) {
    Place p;
    if (!place_of(c.arg(0), p) || p.station) return 0;
    t_desktop = c.arg(0);
    return 1;
}
// NtUserCreateWindowStation(OBJECT_ATTRIBUTES*, access, ...), NtUserCreateDesktopEx(OBJECT_ATTRIBUTES*, device, mode, flags, access, heap)
NTSYS(NtUserCreateWindowStation) {
    std::u16string name = last_name(c.arg(0));
    return make_place(name.empty() ? u"Service-0x0-3e7$" : name, true);
}
NTSYS(NtUserCreateDesktopEx) { return make_place(last_name(c.arg(0)), false); }
NTSYS(NtUserOpenWindowStation) { return kWinStaHandle; }
NTSYS(NtUserCloseWindowStation) { return close_place(c.arg(0), true); }
NTSYS(NtUserOpenDesktop) { return kDesktopHandle; }
NTSYS(NtUserOpenInputDesktop) { return kDesktopHandle; }  // the one the person sees
NTSYS(NtUserCloseDesktop) { return close_place(c.arg(0), false); }
// Windows shows a ghost in place of one that no longer answers. There are none here.
NTSYS(NtUserHungWindowFromGhostWindow) { return 0; }
NTSYS(NtUserGhostWindowFromHungWindow) { return 0; }
NTSYS(NtUserDisableProcessWindowsGhosting) { return 1; }  // so this has always been done

// NtUserBuildNameList(hwinsta, size, NAMELIST* {bytes, count, names, each with its end}, *bytes needed):
// the desktops of a window station, or with none, the window stations
NTSYS(NtUserBuildNameList) {
    const std::u16string name = c.arg(0) ? u"Default" : u"WinSta0";
    u32 need = 8 + static_cast<u32>(name.size() + 1) * 2 + 2;
    if (c.arg(3)) *gp<u32>(c.arg(3)) = need;
    if (c.arg32(1) < need || !c.arg(2)) return st::BUFFER_TOO_SMALL;
    u64 p = c.arg(2);
    std::memset(gp<void>(p), 0, need);
    gp<u32>(p)[0] = need;
    gp<u32>(p)[1] = 1;
    std::memcpy(gp<void>(p + 8), name.data(), name.size() * 2);
    return st::SUCCESS;
}

// NtUserGetObjectInformation(h, index, buffer, length, *needed): UOI_FLAGS 1, UOI_NAME 2, UOI_TYPE 3, UOI_IO 6.
// Programs ask with no room first, and go by the error: WebRTC's screen capture ends the program if it is another one.
NTSYS(NtUserGetObjectInformation) {
    const u64 h = c.arg(0), buf = c.arg(2), needed = c.arg(4);
    const u32 index = c.arg32(1), len = c.arg32(3);
    Place place;
    if (!place_of(h, place)) return 0;
    const auto fail = [&](u32 error) { return set_last_error(c, error), 0; };
    const auto answer = [&](const void* what, size_t bytes) -> u64 {
        if (len >= bytes && !buf) return fail(998);  // ERROR_NOACCESS
        if (needed) *gp<u32>(needed) = static_cast<u32>(bytes);
        if (len < bytes) return fail(122);  // ERROR_INSUFFICIENT_BUFFER
        std::memcpy(gp<void>(buf), what, bytes);
        return 1;
    };
    const auto text = [&](const std::u16string& v) { return answer(v.c_str(), (v.size() + 1) * 2); };
    const auto refuse = [&](u32 error) {
        if (needed) *gp<u32>(needed) = 0;
        return fail(error);
    };
    switch (index) {
        case 1: {  // USEROBJECTFLAGS {fInherit, fReserved, dwFlags: WSF_VISIBLE or DF_ALLOWOTHERACCOUNTHOOK}
            const u32 flags[3] = {0, 0, h == kDesktopHandle || h == kWinStaHandle};
            return answer(flags, sizeof flags);
        }
        case 2: return text(place.name);
        case 3: return text(place.station ? u"WindowStation" : u"Desktop");
        case 4: case 5: PN_INFO("[win32k] GetUserObjectInformation %u is not supported", index); return 0;  // UOI_USER_SID, UOI_HEAPSIZE
        case 6: {  // whether it is the desktop that gets the person's input
            if (place.station) return refuse(1);  // ERROR_INVALID_FUNCTION
            const u32 input = h == kDesktopHandle;
            return answer(&input, sizeof input);
        }
    }
    return refuse(87);  // ERROR_INVALID_PARAMETER
}

// NtUserGetProcessUIContextInformation(hprocess, PROCESS_UICONTEXT_INFORMATION*)
NTSYS(NtUserGetProcessUIContextInformation) {
    if (c.arg(1)) std::memset(gp<void>(c.arg(1)), 0, 8);
    return 1;
}

// ---- accelerators -------------------------------------------------------------------------

namespace {
struct Accel {
    u16 virt, key, cmd;
};
struct AccelTable {
    u32 pid = 0;
    svector<Accel> v;
};
struct Accels {
    smap<u64, AccelTable> all;
};
smap<u64, AccelTable>& accels() { return shared_state<Accels>(SLOT_ACCELS).all; }
}  // namespace

void accels_gone(u32 pid) {
    for (auto it = accels().begin(); it != accels().end();) {
        if (it->second.pid != pid) {
            ++it;
            continue;
        }
        if (u64 obj = handle_object(it->first, TYPE_ACCELTABLE)) heap_free(obj);
        handle_free(it->first);
        it = accels().erase(it);
    }
}

// NtUserCreateAcceleratorTable(ACCEL*, count): ACCEL {u8 fVirt; u16 key; u16 cmd} (6 bytes)
NTSYS(NtUserCreateAcceleratorTable) {
    u64 p = c.arg(0);
    u32 n = c.arg32(1);
    if (!p || !n || n > 4096) return 0;
    std::vector<Accel> v(n);
    for (u32 i = 0; i < n; ++i) {
        v[i].virt = *gp<u8>(p + 6 * i);
        v[i].key = *gp<u16>(p + 6 * i + 2);
        v[i].cmd = *gp<u16>(p + 6 * i + 4);
    }
    u64 obj = heap_alloc(0x10);
    u64 h = handle_alloc(TYPE_ACCELTABLE, obj, w32(c).tid);
    *gp<u64>(obj) = h;
    accels()[h] = AccelTable{current_pid(), svector<Accel>(v.begin(), v.end())};
    return h;
}

// NtUserCopyAcceleratorTable(haccel, ACCEL*, count) -> entries
NTSYS(NtUserCopyAcceleratorTable) {
    auto it = accels().find(c.arg(0));
    if (it == accels().end()) return 0;
    u64 p = c.arg(1);
    u32 n = c.arg32(2);
    if (!p) return it->second.v.size();
    u32 k = std::min<u32>(n, static_cast<u32>(it->second.v.size()));
    for (u32 i = 0; i < k; ++i) {
        *gp<u8>(p + 6 * i) = static_cast<u8>(it->second.v[i].virt);
        *gp<u8>(p + 6 * i + 1) = 0;
        *gp<u16>(p + 6 * i + 2) = it->second.v[i].key;
        *gp<u16>(p + 6 * i + 4) = it->second.v[i].cmd;
    }
    return k;
}

NTSYS(NtUserDestroyAcceleratorTable) {
    if (!accels().erase(c.arg(0))) return 0;
    if (u64 obj = handle_object(c.arg(0), TYPE_ACCELTABLE)) heap_free(obj);
    handle_free(c.arg(0));
    return 1;
}

// NtUserTranslateAccelerator(hwnd, haccel, MSG*): WM_KEYDOWN / WM_SYSKEYDOWN with the
// modifiers held -> WM_COMMAND (HIWORD 1).
NTSYS(NtUserTranslateAccelerator) {
    Window* w = window(c.arg(0));
    u64 m = c.arg(2);
    if (!w || !m) return 0;
    u32 msg = *gp<u32>(m + 8);
    if (msg != 0x100 && msg != 0x104 && msg != 0x102 && msg != 0x106) return 0;
    u64 key = *gp<u64>(m + 0x10);
    u32 mods = key_modifiers(queue_of(w32(c).tid).keys);
    auto it = accels().find(c.arg(1));
    if (it == accels().end()) return 0;
    for (const Accel& a : it->second.v) {
        bool virt = a.virt & 1;
        if (virt != (msg == 0x100 || msg == 0x104)) continue;
        if (a.key != (key & 0xFFFF)) continue;
        if (virt) {
            u32 want = (a.virt & 0x1C) >> 2;  // FSHIFT 4, FCONTROL 8, FALT 0x10 -> 1, 2, 4
            if (want != mods) continue;
        }
        // Alt and a menu's letter come here too when the key matches; menus are told first.
        if (enabled(w)) {
            bool sys = (a.cmd & 0xF000) == 0xF000 && a.cmd >= 0xF000;
            send_message(c, w, sys ? 0x112 : 0x111 /*WM_COMMAND*/, sys ? a.cmd : (1ull << 16) | a.cmd, 0);
        }
        return 1;
    }
    return 0;
}

// ---- GDI queries --------------------------------------------------------------------------

// NtGdiGetDCforBitmap(hbm) -> the DC it is selected into
NTSYS(NtGdiGetDCforBitmap) {
    auto b = gdi_get_as<Bitmap>(c.arg(0), GDI_BITMAP);
    return b ? b->selected_into : 0;
}

NTSYS(NtGdiQueryFontAssocInfo) { return 0; }
NTSYS(NtGdiGetEntry) { return 0; }

// NtUserTransformRect / NtUserTransformPoint(p, from-context, to-context, ...): coordinates
// between DPI contexts. Everything runs at one DPI, so nothing changes.
NTSYS(NtUserTransformRect) { return 1; }
NTSYS(NtUserTransformPoint) { return 1; }

// NtUserGetGuiResources(hProcess, uiFlags) -> handle count
NTSYS(NtUserGetGuiResources) {
    const u32 what = c.arg32(1);
    return (what == 0 || what == 2) && c.arg(0) == ~u64{0} ? gdi_count() : 0;  // GR_GDIOBJECTS, and its peak: of the caller
}

// Get/SetProcessDefaultLayout: how windows without a parent or owner are laid out, LAYOUT_RTL 1
u32 g_default_layout = 0;
NTSYS(NtUserGetProcessDefaultLayout) {
    if (!c.arg(0)) return 0;
    *gp<u32>(c.arg(0)) = g_default_layout;
    return 1;
}
NTSYS(NtUserSetProcessDefaultLayout) {
    g_default_layout = c.arg32(0);
    return 1;
}

// Keep standard WM_MOUSE* messages instead of promoting mouse input to WM_POINTER*.
NTSYS(NtUserEnableMouseInPointer) { return 0; }
// Single DPI per session, so child DPI change messages are accepted as a no-op.
NTSYS(NtUserEnableChildWindowDpiMessage) { return 1; }

// NtGdiRectVisible(hdc, RECT*)
NTSYS(NtGdiRectVisible) {
    auto d = dc_get(c.arg(0));
    if (!d || !c.arg(1)) return 0;
    Rect r = on_surface(*d, *gp<Rect>(c.arg(1)));
    return intersect_with(d->clips, r).empty() ? 0 : 1;
}

// NtGdiGetNearestColor(hdc, color)
NTSYS(NtGdiGetNearestColor) { return c.arg32(1) & 0xFFFFFF; }


// NtGdiGetCharWidthInfo(hdc, CHWIDTHINFO*)
NTSYS(NtGdiGetCharWidthInfo) {
    if (c.arg(1)) std::memset(gp<void>(c.arg(1)), 0, 16);
    return 1;
}

// NtUserFillWindow(hwndParent, hwnd, hdc, hbrush)
NTSYS(NtUserFillWindow) {
    Window* w = window(c.arg(1));
    if (!w || !dc_get(c.arg(2))) return 0;
    u64 hbr = c.arg(3);
    if (hbr <= 6) {  // a CTLCOLOR_* type: the parent picks the brush (WM_CTLCOLORMSGBOX + type)
        Window* parent = window(c.arg(0));
        u32 msg = 0x132 + static_cast<u32>(hbr);
        hbr = parent ? send_message(c, parent, msg, c.arg(2), w->hwnd) : 0;
        if (!hbr) hbr = 6;  // COLOR_WINDOW + 1
    }
    auto d = dc_get(c.arg(2));
    if (!d) return 0;
    Rect r = dc_bounds(*d);
    if (hbr <= 31) fill(*d, r, to_pixel(sys_color(static_cast<int>(hbr) - 1)));
    else fill_brush(*d, r, hbr);
    return 1;
}


// ---- window properties --------------------------------------------------------------------

// NtUserSetProp(hwnd, atom, data)
NTSYS(NtUserSetProp) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    w->props[static_cast<u16>(c.arg(1))] = c.arg(2);
    return 1;
}

// NtUserSetProp2(hwnd, UNICODE_STRING* name, data)
NTSYS(NtUserSetProp2) {
    Window* w = window(c.arg(0));
    u64 us = c.arg(1);
    if (!w || !us || !*gp<u64>(us + 8)) return 0;
    std::u16string name(gp<char16_t>(*gp<u64>(us + 8)), *gp<u16>(us) / 2);
    u16 atom = 0;
    if (!nt_success(atom_add(global_atoms(), name, atom))) return 0;
    w->props[atom] = c.arg(2);
    return 1;
}

// NtUserGetProp(hwnd, atom)
NTSYS(NtUserGetProp) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    auto it = w->props.find(static_cast<u16>(c.arg(1)));
    return it == w->props.end() ? 0 : it->second;
}

// NtUserGetProp2(hwnd, UNICODE_STRING* name)
NTSYS(NtUserGetProp2) {
    Window* w = window(c.arg(0));
    u64 us = c.arg(1);
    if (!w || !us || !*gp<u64>(us + 8)) return 0;
    std::u16string name(gp<char16_t>(*gp<u64>(us + 8)), *gp<u16>(us) / 2);
    u16 atom = 0;
    if (!nt_success(atom_find(global_atoms(), name, atom))) return 0;
    auto it = w->props.find(atom);
    return it == w->props.end() ? 0 : it->second;
}

// NtUserBuildPropList(hwnd, count, {data, atom}[], ULONG* there): EnumProps
NTSYS(NtUserBuildPropList) {
    Window* w = window(c.arg(0));
    if (!w) return st::INVALID_HANDLE;
    const u32 there = static_cast<u32>(w->props.size());
    if (c.arg(3)) *gp<u32>(c.arg(3)) = there;
    if (c.arg32(1) < there) return st::BUFFER_TOO_SMALL;
    struct Item { u64 data; u16 atom, pad[3]; };
    Item* to = gp<Item>(c.arg(2));
    for (const auto& [atom, data] : w->props) *to++ = {data, atom, {}};
    return st::SUCCESS;
}

// NtUserRemoveProp(hwnd, atom) -> the data
NTSYS(NtUserRemoveProp) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    auto it = w->props.find(static_cast<u16>(c.arg(1)));
    if (it == w->props.end()) return 0;
    u64 v = it->second;
    w->props.erase(it);
    return v;
}

// NtUserIsTopLevelWindow(hwnd)
NTSYS(NtUserIsTopLevelWindow) {
    Window* w = window(c.arg(0));
    return w && w->parent() == desktop() ? 1 : 0;
}

// ---- windows seen from outside ------------------------------------------------------------

// NtUserBuildHwndList(hdesk, hwnd, children, ?, tid, max, HWND* list, u32* needed): the list
// ends with HWND 1, which is counted.
NTSYS(NtUserBuildHwndList) {
    std::vector<u64> v;
    Window* w = window(c.arg(1));
    u32 tid = c.arg32(4);
    if (c.arg32(2) && w) each_descendant(w, [&](Window* k) { if (!k->destroying) v.push_back(k->hwnd); });
    else
        for (Window* k = w ? w : desktop()->first_child(); k; k = k->next())
            if (!k->destroying && !k->server_proc && (!tid || k->tid == tid)) v.push_back(k->hwnd);
    v.push_back(1);
    if (c.arg(7)) *gp<u32>(c.arg(7)) = static_cast<u32>(v.size());
    if (c.arg32(5) < v.size()) return st::BUFFER_TOO_SMALL;
    std::memcpy(gp<void>(c.arg(6)), v.data(), v.size() * 8);
    return st::SUCCESS;
}

// NtUserFindWindowEx(parent, after, UNICODE_STRING* class, UNICODE_STRING* title, type)
NTSYS(NtUserFindWindowEx) {
    Name k = read_name(c.arg(2));
    bool any_class = !c.arg(2) || (!k.atom && k.text.empty()), any_title = !c.arg(3) || !*gp<u64>(c.arg(3) + 8);
    std::u16string title;
    if (!any_title) title.assign(gp<char16_t>(*gp<u64>(c.arg(3) + 8)), *gp<u16>(c.arg(3)) / 2);
    Window* p = c.arg(0) == static_cast<u64>(-3) ? message_root() : c.arg(0) ? window(c.arg(0)) : desktop();
    if (!p) return 0;
    Window* after = window(c.arg(1));
    for (Window* w = after ? after->next() : p->first_child(); w; w = w->next()) {
        if (w->destroying || (w->server_proc && any_class)) continue;
        if (!any_class && (k.atom ? w->cls->atom != k.atom : upcase(str(w->cls->name)) != upcase(k.text))) continue;
        if (!any_title && upcase(w->title()) != upcase(title)) continue;
        return w->hwnd;
    }
    if (!any_class || !any_title) {
        static int miss_log = 0;
        if (miss_log < 80) {
            miss_log++;
            PN_INFO("[win32k] FindWindowEx miss: class='%s' atom=%x title='%s'", narrow(k.text).c_str(), k.atom,
                    narrow(title).c_str());
        }
    }
    return 0;
}

// NtUserWindowFromPoint(POINT)
static void split_point(u64 v, i32& x, i32& y) {
    x = static_cast<i32>(v & 0xFFFFFFFF);
    y = static_cast<i32>(v >> 32);
}
NTSYS(NtUserWindowFromPoint) {
    i32 x, y;
    split_point(c.arg(0), x, y);
    Window* w = window_from_point(x, y);
    return w ? w->hwnd : desktop()->hwnd;
}
NTSYS(NtUserWindowFromPhysicalPoint) { return sys_NtUserWindowFromPoint(c); }

// Between a window's own coordinates and the screen's, (window, POINT*), changed where it is. They only differ for programs whose
// window Windows enlarges for them, and here it does not. Explorer's ribbon places its menus with the first.
static u64 same_point(Call& c) { return window(c.arg(0)) && c.arg(1); }
NTSYS(NtUserLogicalToPerMonitorDPIPhysicalPoint) { return same_point(c); }
NTSYS(NtUserPerMonitorDPIPhysicalToLogicalPoint) { return same_point(c); }
NTSYS(NtUserLogicalToPhysicalPoint) { return same_point(c); }
NTSYS(NtUserPhysicalToLogicalPoint) { return same_point(c); }

// (window, monitor, without the taskbar, RECT*): the monitor as the window sees it. The ribbon keeps its menus within it.
NTSYS(NtUserGetOwnerTransformedMonitorRect) {
    if (!c.arg(3)) return 0;
    *gp<Rect>(c.arg(3)) = c.arg32(2) ? work_area() : desktop()->rect();
    return 1;
}

// NtUserChildWindowFromPointEx(parent, POINT client, flags): CWP_SKIPINVISIBLE 1, DISABLED 2, TRANSPARENT 4
NTSYS(NtUserChildWindowFromPointEx) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    i32 x, y;
    split_point(c.arg(1), x, y);
    x = screen_x(w, x);
    y += w->client().top;
    auto in = [&](const Rect& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
    if (!in(w->client())) return 0;
    u32 fl = c.arg32(2);
    for (Window* k = w->first_child(); k; k = k->next()) {
        if (!in(k->rect()) || ((fl & 1) && !k->visible()) || ((fl & 2) && (k->style() & WS_DISABLED)) ||
            ((fl & 4) && (k->exstyle() & WS_EX_TRANSPARENT)))
            continue;
        return k->hwnd;
    }
    return w->hwnd;
}
NTSYS(NtUserRealChildWindowFromPoint) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    i32 x, y;
    split_point(c.arg(1), x, y);
    x = screen_x(w, x);
    y += w->client().top;
    for (Window* k = w->first_child(); k; k = k->next()) {
        const Rect& r = k->rect();
        if (k->visible() && x >= r.left && x < r.right && y >= r.top && y < r.bottom) return k->hwnd;
    }
    return w->hwnd;
}

// NtUserQueryWindow(hwnd, what): 0 process, 1 real process, 2 thread, 3 active, 4 focus, 5 hung
NTSYS(NtUserQueryWindow) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Queue* q = find_queue(w->tid);
    switch (c.arg32(1)) {
    case 0: case 1: return w->f<u32>(wnd::pid);
    case 2: return w->f<u32>(wnd::tid);
    case 3: return q ? q->active : 0;
    case 4: return q ? q->focus : 0;
    case 5: return q && hung(*q);
    }
    return 0;
}

// NtUserEnableWindow(hwnd, enable) -> whether it was disabled
NTSYS(NtUserEnableWindow) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    bool was_disabled = (w->style() & WS_DISABLED) != 0, on = c.arg32(1) != 0;
    if (on == !was_disabled) return was_disabled;
    if (!on) {
        send_message(c, w, 0x1F /*WM_CANCELMODE*/, 0, 0);
        if (w->dead) return was_disabled;
        w->style() |= WS_DISABLED;
        Queue& q = queue_of(w->tid);
        for (Window* f = window(q.focus); f; f = f->parent())
            if (f == w) {
                if (w->tid == w32(c).tid) set_focus(c, nullptr);
                break;
            }
    } else {
        w->style() &= ~WS_DISABLED;
    }
    if (!w->dead) send_message(c, w, 0x0A /*WM_ENABLE*/, on, 0);
    return was_disabled;
}

// WINDOWPLACEMENT {length, flags, showCmd, ptMinPosition, ptMaxPosition, rcNormalPosition@0x1c}. A top-level window's place
// is counted from the work area there, not from the screen, unless it is a tool window.
static Rect from_work_area(Window* w, const Rect& r, i32 sign) {
    if (w->child() || (w->exstyle() & 0x80 /*WS_EX_TOOLWINDOW*/)) return r;
    return offset(r, sign * work_area().left, sign * work_area().top);
}
NTSYS(NtUserGetWindowPlacement) {
    Window* w = window(c.arg(0));
    u64 p = c.arg(1);
    if (!w || !p) return 0;
    *gp<u32>(p + 4) = w->was_maximized && (w->style() & WS_MINIMIZE) ? 2 : 0;  // WPF_RESTORETOMAXIMIZED
    *gp<u32>(p + 8) = (w->style() & WS_MINIMIZE) ? 2 : (w->style() & WS_MAXIMIZE) ? 3 : 1;
    for (int i = 0; i < 4; ++i) gp<i32>(p + 0xc)[i] = -1;
    Rect r = w->rect();
    if (w->child()) r = to_parent(w, r);
    if ((w->style() & (WS_MINIMIZE | WS_MAXIMIZE)) && w->have_normal) r = w->normal;
    *gp<Rect>(p + 0x1c) = from_work_area(w, r, -1);
    return 1;
}
NTSYS(NtUserSetWindowPlacement) {
    Window* w = window(c.arg(0));
    u64 p = c.arg(1);
    if (!w || !p) return 0;
    Rect r = from_work_area(w, *gp<Rect>(p + 0x1c), 1);
    u32 cmd = *gp<u32>(p + 8);
    const bool later = *gp<u32>(p + 4) & 4;  // WPF_ASYNCWINDOWPLACEMENT
    if (!w->child()) {  // somewhere it can be seen
        i32 dx = std::max(std::min(r.left, screen_w() - 60), 60 - r.width()) - r.left;
        i32 dy = std::max(std::min(r.top, screen_h() - 30), 0) - r.top;
        r = offset(r, dx, dy);
    }
    w->normal = r;
    w->have_normal = true;
    if (!(w->style() & (WS_MINIMIZE | WS_MAXIMIZE)))
        set_window_pos(c, w, 0, r.left, r.top, r.width(), r.height(), 0x14 | (later ? SWP_ASYNCWINDOWPOS : 0));
    if (!w->dead) later ? show_window_async(c, w, cmd) : void(show_window(c, w, cmd));
    return 1;
}

// ---- deferred positions -------------------------------------------------------------------

namespace {
struct Deferred {
    u64 hwnd, after;
    i32 x, y, cx, cy;
    u32 flags;
};
std::map<u64, std::vector<Deferred>> g_defer;
u64 g_next_defer = 0x00450001;
}  // namespace

NTSYS(NtUserBeginDeferWindowPos) {
    u64 h = g_next_defer++;
    g_defer[h];
    return h;
}
// NtUserDeferWindowPosAndBand(hdwp, hwnd, after, x, y, cx, cy, flags, band, bandAfter)
NTSYS(NtUserDeferWindowPosAndBand) {
    auto it = g_defer.find(c.arg(0));
    if (it == g_defer.end()) return 0;
    it->second.push_back({c.arg(1), c.arg(2), static_cast<i32>(c.arg32(3)), static_cast<i32>(c.arg32(4)),
                          static_cast<i32>(c.arg32(5)), static_cast<i32>(c.arg32(6)), c.arg32(7)});
    return c.arg(0);
}
NTSYS(NtUserEndDeferWindowPosEx) {
    auto it = g_defer.find(c.arg(0));
    if (it == g_defer.end()) return 0;
    std::vector<Deferred> v = std::move(it->second);
    g_defer.erase(it);
    for (const Deferred& d : v)
        if (Window* w = window(d.hwnd)) set_window_pos(c, w, d.after, d.x, d.y, d.cx, d.cy, d.flags);
    return 1;
}

// ---- layered and shaped windows -----------------------------------------------------------

// NtUserSetLayeredWindowAttributes(hwnd, key, alpha, flags): LWA_COLORKEY 1, LWA_ALPHA 2
NTSYS(NtUserSetLayeredWindowAttributes) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    w->colorkey = to_pixel(c.arg32(1) & 0xFFFFFF);
    w->alpha = (c.arg32(3) & 2) ? static_cast<u8>(c.arg32(2)) : 255;
    w->layered = static_cast<u8>(0x80 | (c.arg32(3) & 3) | 8);
    if (w->own_picture) w->own_picture = false, ++layout_generation();  // its DCs draw again
    damage(w);
    return 1;
}
NTSYS(NtUserGetLayeredWindowAttributes) {
    Window* w = window(c.arg(0));
    if (!w || !(w->layered & 8)) return 0;
    if (c.arg(1)) *gp<u32>(c.arg(1)) = to_colorref(w->colorkey);
    if (c.arg(2)) *gp<u8>(c.arg(2)) = w->alpha;
    if (c.arg(3)) *gp<u32>(c.arg(3)) = w->layered & 3;
    return 1;
}

// NtUserUpdateLayeredWindow(hwnd, hdcDst, POINT* dst, SIZE*, hdcSrc, POINT* src, key, BLENDFUNCTION*, flags, dirty)
NTSYS(NtUserUpdateLayeredWindow) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Rect r = w->rect();
    i32 x = c.arg(2) ? gp<i32>(c.arg(2))[0] : r.left, y = c.arg(2) ? gp<i32>(c.arg(2))[1] : r.top;
    i32 cx = c.arg(3) ? gp<i32>(c.arg(3))[0] : r.width(), cy = c.arg(3) ? gp<i32>(c.arg(3))[1] : r.height();
    if (x != r.left || y != r.top || cx != r.width() || cy != r.height())
        set_window_pos(c, w, 0, x, y, cx, cy, 0x14 | 0x8);
    if (w->dead) return 0;
    if (auto src = c.arg(4) ? dc_get(c.arg(4)) : nullptr; src && src->surface) {
        ensure_surface(w);
        const i32 fx = c.arg(5) ? gp<i32>(c.arg(5))[0] : 0, fy = c.arg(5) ? gp<i32>(c.arg(5))[1] : 0;
        const Rect part = on_surface(*src, Rect{fx, fy, fx + cx, fy + cy});
        const i32 sx = part.left, sy = part.top;
        Bitmap& from = *src->surface;
        const Rect to = intersect(Rect{0, 0, std::min(cx, w->surf_w), std::min(cy, w->surf_h)}, Rect{-sx, -sy, from.width - sx, from.height - sy});
        for (i32 j = to.top; j < to.bottom; ++j)
            std::memmove(w->surf + size_t(j) * w->surf_w + to.left, from.row(sy + j) + sx + to.left, size_t(to.width()) * 4);
    }
    if (!w->own_picture) w->own_picture = true, ++layout_generation();  // its DCs draw no more
    u32 fl = c.arg32(8);
    if (!c.arg(4) && !fl && (w->layered & 8)) {  // only moved: it looks as before
        damage(w);
        return 1;
    }
    w->colorkey = to_pixel(c.arg32(6) & 0xFFFFFF);
    w->alpha = 255;
    w->layered = 0x80 | 8 | ((fl & 1) ? 1 : 0);
    if ((fl & 2) && c.arg(7)) {  // BLENDFUNCTION {op, flags, SourceConstantAlpha, AlphaFormat}
        w->alpha = gp<u8>(c.arg(7))[2];
        w->layered |= gp<u8>(c.arg(7))[3] & 1 ? 4 : 2;
    }
    damage(w);
    return 1;
}

// NtUserSetWindowRgn(hwnd, hrgn, redraw)
NTSYS(NtUserSetWindowRgn) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    auto r = get_region(c.arg(1));
    damage(w);
    w->has_shape = r != nullptr;
    w->shape.clear();
    if (r) w->shape.assign(r->rects.begin(), r->rects.end());
    if (mirrored(w))
        for (Rect& k : w->shape) k = Rect{w->rect().width() - k.right, k.top, w->rect().width() - k.left, k.bottom};
    ++layout_generation();
    damage(w);
    // The window hears of it as of a new frame, and is asked anew how much of it the client area takes: LINE takes its title bar away then.
    set_window_pos(c, w, 0, 0, 0, 0, 0, 0x37 /*NOSIZE, NOMOVE, NOZORDER, NOACTIVATE, FRAMECHANGED*/ | (c.arg32(2) ? 0 : 0x8 /*NOREDRAW*/));
    if (!w->dead && (c.arg32(2) || w->top_level())) invalidate(w, nullptr, true, true);  // more of it may be seen now
    return 1;
}
NTSYS(NtUserGetWindowRgnEx) {
    Window* w = window(c.arg(0));
    auto r = get_region(c.arg(1));
    if (!w || !r || !w->has_shape) return 0;
    r->rects.assign(w->shape.begin(), w->shape.end());
    if (mirrored(w))
        for (Rect& k : r->rects) k = Rect{w->rect().width() - k.right, k.top, w->rect().width() - k.left, k.bottom};
    return r->rects.empty() ? 1 : r->rects.size() == 1 ? 2 : 3;
}

// ---- sounds and the like -----------------------------------------------------------

NTSYS(NtUserMessageBeep) { return 1; }
// NtUserFlashWindowEx(FLASHWINFO*): the shell shows it, on the window's button
NTSYS(NtUserFlashWindowEx) {
    if (!c.arg(0)) return 0;
    Window* w = window(*gp<u64>(c.arg(0) + 8));
    if (!w) return 0;
    shell_event(*gp<u32>(c.arg(0) + 16) & 2 /*FLASHW_TRAY*/ ? kShellFlash : kShellRedraw, w);
    return 1;
}

// NtUserGetControlBrush(hwnd, hdc, type message)
NTSYS(NtUserGetControlBrush) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Window* p = w->child() ? w->parent() : w->owner();
    if (!p) p = w;
    u64 r = send_message(c, p, c.arg32(2), c.arg(1), w->hwnd);
    if (!r) r = def_window_proc(c, w, c.arg32(2), c.arg(1), w->hwnd);
    return r;
}
// NtUserGetControlColor(hwndParent, hwnd, hdc, message)
NTSYS(NtUserGetControlColor) {
    Window *p = window(c.arg(0)), *w = window(c.arg(1));
    if (!p || !w) return 0;
    return send_message(c, p, c.arg32(3), c.arg(2), w->hwnd);
}

// NtUserGetComboBoxInfo(hwnd, COMBOBOXINFO*): the combo box answers for itself
NTSYS(NtUserGetComboBoxInfo) {
    Window* w = window(c.arg(0));
    return w && c.arg(1) ? send_message(c, w, 0x164 /*CB_GETCOMBOBOXINFO*/, 0, c.arg(1)) : 0;
}
NTSYS(NtUserGetListBoxInfo) {
    Window* w = window(c.arg(0));
    return w ? send_message(c, w, 0x1B2 /*LB_GETLISTBOXINFO*/, 0, 0) : 0;
}

// NtUserDragDetect(hwnd, POINT): whether the pointer moves away before the button comes up
NTSYS(NtUserDragDetect) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    i32 x, y;
    split_point(c.arg(1), x, y);
    Queue& q = queue_of(w32(c).tid);
    u64 h = w->hwnd;
    change_capture(c, q, h);
    bool drag = false;
    while (window(h) && q.capture == h) {
        Msg m;
        const u32 seen = q.ev.seq.load();
        if (!next_message(c, q, 0, 0x200, 0x20E, true, m)) {
            if (!wait_for_mouse(q, seen)) break;
            continue;
        }
        if (m.message == 0x202) {
            m.raw = true;
            q.input.push_front(m);
            break;
        }
        if (std::abs(m.x - x) > 4 || std::abs(m.y - y) > 4) {
            drag = true;
            break;
        }
    }
    if (q.capture == h) change_capture(c, q, 0);
    return drag;
}

// The one display. DISPLAY_DEVICEW: cb, name[32], description[128], flags, id[128], key[128]
static void put_text(u64 at, std::u16string_view s, size_t room) {
    size_t n = std::min(s.size(), room - 1);
    std::memcpy(gp<void>(at), s.data(), n * 2);
    *gp<u16>(at + n * 2) = 0;
}
// NtUserEnumDisplayDevices(PUNICODE_STRING adapter, index, DISPLAY_DEVICEW*, flags): the adapters, or
// with a name the monitors on that one
NTSYS(NtUserEnumDisplayDevices) {
    u64 out = c.arg(2);
    if (c.arg32(1) != 0 || !out) return 0xC0000001u;  // nothing more
    bool monitor = c.arg(0) && *gp<u16>(c.arg(0)) != 0;
    u32 cb = *gp<u32>(out);
    put_text(out + 4, monitor ? u"\\\\.\\DISPLAY1\\Monitor0" : u"\\\\.\\DISPLAY1", 32);
    std::u16string adapter = u"PocketNT Display";
    std::u16string device_id = u"ROOT\\BASICRENDER";
    std::u16string device_key;
    if (!monitor && gpu_enabled()) {
        if (const std::u16string name = host_gpu_name(); !name.empty()) adapter = name;
        const HostGpuInfo& hw = host_gpu_info();
        char id_buf[96];
        std::snprintf(id_buf, sizeof id_buf, "PCI\\VEN_%04X&DEV_%04X&SUBSYS_00000000&REV_00",
                      hw.valid ? hw.vendor_id : 0x1010u, hw.valid ? hw.device_id : 0x4E54u);
        device_id = widen(id_buf);
        device_key = u"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Video\\{504E5400-0001-4000-8000-000000000002}\\0000";
    }
    if (cb >= 0x144) put_text(out + 0x44, monitor ? u"Generic PnP Monitor" : adapter, 128);
    if (cb >= 0x148) *gp<u32>(out + 0x144) = monitor ? 3 : 5;  // active, attached / attached, primary
    if (cb >= 0x248) put_text(out + 0x148, monitor ? (c.arg32(3) & 1 ? monitor_path() : u"MONITOR\\PNT0001\\{4d36e96e-e325-11ce-bfc1-08002be10318}\\0000") : device_id, 128);
    if (cb >= 0x348) put_text(out + 0x248, monitor ? u"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\{4d36e96e-e325-11ce-bfc1-08002be10318}\\0000" : device_key, 128);
    return 0;
}

// NtUserEnumDisplaySettings(PUNICODE_STRING, mode, DEVMODEW*, flags): mode -1 is the current one,
// -2 the one in the registry, which is the screen's own.
NTSYS(NtUserEnumDisplaySettings) {
    u64 dm = c.arg(2);
    i32 mode = static_cast<i32>(c.arg32(1));
    const std::vector<ScreenMode> all = screen_modes();
    if (!dm || (mode >= 0 && size_t(mode) >= all.size())) return 0xC0000001u;  // nothing more
    const ScreenMode m = mode >= 0 ? all[mode] : mode == -1 ? ScreenMode{screen_w(), screen_h(), display().mode_bits} : all.back();
    if (*gp<u16>(dm + 0x44) < 0xBC) return 0xC0000023u;
    std::memset(gp<void>(dm + 0x48), 0, 0xBC - 0x48);
    put_text(dm, u"cdd", 32);
    *gp<u16>(dm + 0x40) = 0x401;      // dmSpecVersion
    *gp<u16>(dm + 0x42) = 0x401;      // dmDriverVersion
    *gp<u16>(dm + 0x46) = 0;          // dmDriverExtra
    *gp<u32>(dm + 0x48) = 0x7C0020;   // position, bits, width, height, flags, frequency
    *gp<u16>(dm + 0xA6) = static_cast<u16>(system_dpi());  // dmLogPixels
    *gp<u32>(dm + 0xA8) = m.bits;
    *gp<u32>(dm + 0xAC) = static_cast<u32>(m.w);
    *gp<u32>(dm + 0xB0) = static_cast<u32>(m.h);
    *gp<u32>(dm + 0xB8) = refresh_rate();
    return 0;
}

// NtUserChangeDisplaySettings(PUNICODE_STRING, DEVMODEW*, flags, ..): no mode is the one in the registry
NTSYS(NtUserChangeDisplaySettings) {
    constexpr u32 kBits = 0x40000, kWidth = 0x80000, kHeight = 0x100000, kFrequency = 0x400000;
    constexpr u32 kTest = 2, kDirect3D = 0x40 /*Direct3D 9 asks*/, kNoReset = 0x10000000;
    constexpr u32 kBadMode = static_cast<u32>(-2);
    const u64 dm = c.arg(1);
    const u32 flags = c.arg32(2);
    const std::vector<ScreenMode> all = screen_modes();
    ScreenMode m = all.back();
    if (dm) {
        const u32 has = *gp<u32>(dm + 0x48);
        m = {screen_w(), screen_h(), display().mode_bits};
        if (has & kBits && *gp<u32>(dm + 0xA8)) m.bits = *gp<u32>(dm + 0xA8);
        if (has & kWidth) m.w = *gp<i32>(dm + 0xAC);
        if (has & kHeight) m.h = *gp<i32>(dm + 0xB0);
        const u32 rate = has & kFrequency ? *gp<u32>(dm + 0xB8) : 0;
        if (rate > 1 && rate != 60 && rate != refresh_rate()) return kBadMode;  // 0 and 1: whatever is usual; many ask for 60
        if (std::none_of(all.begin(), all.end(), [&](auto& k) { return k.w == m.w && k.h == m.h && k.bits == m.bits; })) return kBadMode;
    }
    // For a picture of 16 bits Direct3D 9 asks for the same 32 as for any other, word for word, but then wants to hear of
    // 16, and asks again, up to five times, when it does not. So who asks again gets the other answer.
    if (flags & kDirect3D && m.bits >= 16 && display().mode_pid == current_pid() && m.w == screen_w() && m.h == screen_h() && m.bits == display().mode_bits)
        m.bits = 48 - m.bits;
    PN_INFO("[screen] %dx%d with %u bits%s", m.w, m.h, m.bits, flags & kTest ? ", only to try" : "");
    if (flags & (kTest | kNoReset)) return 0;
    const ScreenMode& own = all.back();
    return set_screen_mode(m.w == own.w && m.h == own.h && m.bits == own.bits ? nullptr : &m) ? 0 : kBadMode;
}

// NtUserEnumDisplayMonitors(hdc, RECT*, callback, data)
NTSYS(NtUserEnumDisplayMonitors) {
    HeapBlock r(sizeof(Rect));
    *gp<Rect>(r.p) = desktop()->rect();
    if (c.arg(1) && intersect(*gp<Rect>(c.arg(1)), desktop()->rect()).empty()) return 1;
    if (g_wow) {  // user32 calls it
        struct {
            u64 monitor, dc;
            Rect rect;
            u64 data, proc;
        } in = {the_monitor(), c.arg(0), *gp<Rect>(r.p), c.arg(3), c.arg(2)};
        std::vector<u8> out;
        return nt_success(user_callback(c, CB_ClientMonitorEnumProc, &in, sizeof in, &out)) && out.size() >= 4 && *reinterpret_cast<u32*>(out.data());
    }
    return guest_call(c, c.arg(2), {the_monitor(), c.arg(0), r.p, c.arg(3)});
}

NTSYS(NtUserGetDoubleClickTime) { return 500; }

// NtUserSetWindowState / ClearWindowState(hwnd, flag): the high byte is a byte of the window's
// state (styles included), from WND + 0x10; the low byte the bits.
NTSYS(NtUserSetWindowState) {
    Window* w = window(c.arg(0));
    if (w && (c.arg32(1) >> 8 & 0xFF) < 0x10) w->f<u8>(0x10 + (c.arg32(1) >> 8 & 0xFF)) |= static_cast<u8>(c.arg32(1));
    return w != nullptr;
}
NTSYS(NtUserClearWindowState) {
    Window* w = window(c.arg(0));
    if (w && (c.arg32(1) >> 8 & 0xFF) < 0x10) w->f<u8>(0x10 + (c.arg32(1) >> 8 & 0xFF)) &= static_cast<u8>(~c.arg32(1));
    return w != nullptr;
}
// NtUserAlterWindowStyle(hwnd, mask, style)
NTSYS(NtUserAlterWindowStyle) {
    Window* w = window(c.arg(0));
    if (w) w->style() = (w->style() & ~c.arg32(1)) | (c.arg32(2) & c.arg32(1));
    return w != nullptr;
}
NTSYS(NtUserSetThreadState) { return 0; }
NTSYS(NtUserInheritWindowMonitor) { return 1; }  // there is one

NTSYS(NtUserRegisterLPK) { return 1; }
NTSYS(NtUserModifyUserStartupInfoFlags) { return 1; }
NTSYS(NtUserSetMsgBox) { return 1; }
NTSYS(NtUserChangeWindowMessageFilter) { return 1; }
NTSYS(NtUserChangeWindowMessageFilterEx) { return 1; }  // every process has the same integrity
NTSYS(NtUserTraceLoggingSendMixedModeTelemetry) { return 0; }


// Every window is at the current DPI of the session.
NTSYS(NtUserIsWindowBroadcastingDpiToChildren) { return 0; }
NTSYS(NtUserIsChildWindowDpiMessageEnabled) { return 0; }
// What the process says about DPI: 0 unaware, 1 of the system, 2 per monitor, 3 the same, version 2; 0x10; and from
// bit 8 the DPI for the first two. Windows shows programs that are unaware as an enlarged picture. Here they are told
// that they are not, as with "High DPI scaling performed by: Application" in a program's properties: they draw sharp,
// and nearly all scale by the size of the font.
static u32 g_dpi_context = 0;
static bool g_dpi_set = false;
static bool g_dpi_known = false;  // to user32, that the process is aware
static u32 aware_context(u32 v) {
    const u32 dpi = system_dpi();
    if (dpi != 96 && (v & 0xF) == 0) v |= 1;
    return (v & 0xF) == 2 || (v & 0xF) == 3 ? v : (v & 0xFF) | dpi << 8;
}
u32 process_dpi_context() { return aware_context(g_dpi_context ? g_dpi_context : 0x6010); }
NTSYS(NtUserGetProcessDpiAwarenessContext) { return process_dpi_context(); }

// What a thread starts with (CLIENTINFO). user32 lets a program say once what it is, with its manifest or a call, and has
// a program that never does for unaware. So those are aware by their threads, and may still say something else.
u32 thread_dpi_context() {
    const u32 v = process_dpi_context();
    return g_dpi_known || (v & 0xF) == 0 ? 0 : v;
}
static void tell_threads(u32 before) {
    const u32 now = thread_dpi_context();
    if (now == before) return;
    for (auto& t : live_threads()) {
        std::lock_guard lk(wait_mutex());  // for the TEB
        if (u32* at = gp<u32>(t->teb + ci::Teb + ci::dpiContext); t->teb && *at == before) *at = now;
    }
}
// A program may free user32 and load it again, as Steam's web helper does. What it said before still holds and it cannot say it
// again, but the new user32 has it for unaware.
void user32_loaded() {
    const u32 before = thread_dpi_context();
    g_dpi_known = false;
    tell_threads(before);
}

// NtUserSetProcessDpiAwarenessContext(context, flags): once per process
NTSYS(NtUserSetProcessDpiAwarenessContext) {
    if (g_dpi_set) {
        set_last_error(c, 5);
        return 0;
    }
    const u32 before = thread_dpi_context();
    g_dpi_context = c.arg32(0);
    g_dpi_set = true;
    g_dpi_known = (g_dpi_context & 0xF) != 0;
    tell_threads(before);
    return 1;
}

// There is one screen, so what a window has around it never changes its scale. Qt 5 warns if this fails, and
// a program that shows warnings in a dialog does so in the middle of making its window.
NTSYS(NtUserEnableNonClientDpiScaling) { return window(c.arg(0)) != nullptr; }
NTSYS(NtUserIsNonClientDpiScalingEnabled) { return 0; }
NTSYS(NtUserGetActiveProcessesDpis) {  // (count of what follows, *u32): one
    return 0;
}
NTSYS(NtUserThreadMessageQueueAttached) { return 0; }

// GetPointerDevices({count} in and out, devices): no touch screen or pen, as with GetSystemMetrics. Some games take the count without looking at the answer.
NTSYS(NtUserGetPointerDevices) {
    u32* n = gp<u32>(c.arg(0));
    if (!n) return set_last_error(c, 87), 0;  // ERROR_INVALID_PARAMETER
    *n = 0;
    return 1;
}
NTSYS(NtUserRegisterTouchHitTestingWindow) { return 1; }
NTSYS(NtUserModifyWindowTouchCapability) { return 1; }        // RegisterTouchWindow: a finger is a mouse here
NTSYS(NtUserSetProcessLaunchForegroundPolicy) { return 1; }  // any program may bring its window to the front
// Direct Manipulation asks for a window's touches before the program sees them. It gets none: a finger that scrolls comes as the
// mouse's wheel here, which programs understand anyway. But those that use it (Zed) want it to start.
NTSYS(NtUserDelegateInput) { return window(c.arg(3)) != nullptr; }
NTSYS(NtUserUndelegateInput) { return window(c.arg(0)) != nullptr; }
NTSYS(NtUserSetGestureConfig) { return 1; }
// (hwnd, POINT*): everything is at one DPI
NTSYS(NtUserPhysicalToLogicalDpiPointForWindow) { return window(c.arg(0)) != nullptr; }
NTSYS(NtUserLogicalToPhysicalDpiPointForWindow) { return window(c.arg(0)) != nullptr; }
NTSYS(NtUserCompositionInputSinkLuidFromPoint) { return 0; }  // there are none
// NtUserSetWindowCompositionAttribute(hwnd, {as below}): 26 is a BOOL for a dark caption. dwmapi's DWMWA_USE_IMMERSIVE_DARK_MODE comes here too.
NTSYS(NtUserSetWindowCompositionAttribute) {
    Window* w = window(c.arg(0));
    if (!w || !c.arg(1)) return 0;
    const u32 what = *gp<u32>(c.arg(1));
    const u64 data = *gp<u64>(c.arg(1) + 8), size = *gp<u32>(c.arg(1) + 0x10);
    PN_TRACE("[win32k] window %llx: composition attribute %u", static_cast<unsigned long long>(w->hwnd), what);
    if (what == 26 && data && size >= 4 && w->dark != (*gp<u32>(data) != 0)) {
        w->dark = !w->dark;
        if (w->menu && !w->child()) w->ncpaint = true, invalidate(w, nullptr, false, false);  // the program paints its bar, or does no more
        redraw_title(w);
        damage(w);
    }
    return 1;
}
// NtUserGetWindowCompositionAttribute(hwnd, {u32 attribute; void* data@8; u32 size@0x10, with anything behind it}): 1 is whether
// the frame is drawn for the program, which it is; 5 where the caption buttons are, in the window; 8 is
// where the visible frame is on the screen; the rest are at their defaults.
NTSYS(NtUserGetWindowCompositionAttribute) {
    Window* w = window(c.arg(0));
    if (!w || !c.arg(1)) return 0;
    u32 what = *gp<u32>(c.arg(1));
    u64 data = *gp<u64>(c.arg(1) + 8), size = *gp<u32>(c.arg(1) + 0x10);
    if (!data || size < 4 || size > 0x1000) return 0;
    std::memset(gp<void>(data), 0, size);
    if (what == 1) *gp<u32>(data) = 1;
    if (what == 5 && size >= sizeof(Rect)) {
        Rect all{};
        for (u32 hit : {20u, 9u, 8u}) all = unite(all, button_rect(w, hit));
        if (!all.empty()) *gp<Rect>(data) = offset(all, -w->rect().left, -w->rect().top);
    }
    if (what == 8 && size >= sizeof(Rect)) *gp<Rect>(data) = w->rect();
    return 1;
}

// NtUserGetTopLevelWindow(hwnd): the window it is in, itself if it has no parent
NTSYS(NtUserGetTopLevelWindow) {
    Window* w = window(c.arg(0));
    while (w && (w->style() & 0x40000000)) w = w->parent();
    return w ? w->hwnd : 0;
}

// NtUserCreateActivationObject(hwnd, id*, id*, flags): what a XAML program's core window asks for. It keeps
// the two numbers, which only have to be unlike any others.
NTSYS(NtUserCreateActivationObject) {
    static std::atomic<u64> next{0x100};
    const u64 process = static_cast<u64>(::getpid()) << 32;
    if (c.arg(1)) *gp<u64>(c.arg(1)) = process | next++;
    if (c.arg(2)) *gp<u64>(c.arg(2)) = process | next++;
    return 1;
}
NTSYS(NtUserEnableMouseInPointerForWindow) { return 1; }
NTSYS(NtUserDisableThreadIme) { return 1; }
NTSYS(NtIsOneCoreTransformMode) { return 0; }
NTSYS(NtUserSetCoreWindow) { return window(c.arg(0)) ? 1 : 0; }
// NtUserAcquireIAMKey(ULONG64* key): returns the session's Immersive Application Management key for shell window bands.
NTSYS(NtUserAcquireIAMKey) {
    if (!c.arg(0)) return 0;
    *gp<u64>(c.arg(0)) = 0x504E5449414D3031ull;
    return 1;
}
// NtUserEnableIAMAccess(ULONG64 key, BOOL enable)
NTSYS(NtUserEnableIAMAccess) { return c.arg(0) == 0x504E5449414D3031ull ? 1 : 0; }
// Shell windowing stubs so ShellAppRuntime.exe can finish initializing its shell controller.
NTSYS(NtUserSetWindowBand) { return window(c.arg(0)) ? 1 : 0; }
NTSYS(NtUserRegisterWindowArrangementCallout) { return window(c.arg(0)) ? 1 : 0; }
NTSYS(NtUserRegisterPointerDeviceNotifications) { return window(c.arg(0)) ? 1 : 0; }
NTSYS(NtUserShellRegisterHotKey) { return 1; }
NTSYS(NtUserEnableShellWindowManagementBehavior) { return 1; }
NTSYS(NtUserSetWindowFeedbackSetting) { return 1; }
NTSYS(NtUserEnableResizeLayoutSynchronization) { return 1; }
NTSYS(NtUserGetWindowDisplayAffinity) {
    if (!window(c.arg(0)) || !c.arg(1)) return 0;
    *gp<u32>(c.arg(1)) = 0;  // WDA_NONE
    return 1;
}

// NtUserGetCurrentInputMessageSource(INPUT_MESSAGE_SOURCE*): what the message came from that the thread took last. A finger
// is a mouse here, as in the messages themselves.
NTSYS(NtUserGetCurrentInputMessageSource) {
    if (!c.arg(0)) return 0;
    const u32 m = queue_of(w32(c).tid).last.message;
    const bool key = m >= 0x100 && m <= 0x109, mouse = (m >= 0x200 && m <= 0x20E) || (m >= 0xA0 && m <= 0xAD), touch = m >= 0x240 && m <= 0x257;
    gp<u32>(c.arg(0))[0] = key ? 1 : mouse ? 2 : touch ? 4 : 0;  // IMDT_KEYBOARD, _MOUSE, _TOUCH, _UNAVAILABLE
    gp<u32>(c.arg(0))[1] = key || mouse || touch ? 1 : 0;        // IMO_HARDWARE, IMO_UNAVAILABLE
    return 1;
}

}  // namespace pn::win32k
