// Menus: MENU objects user32 reads in place, the menu bar of a window, and the services that
// build them.
//
// MENU {h@0, pSelf@8, menu data@0x10, brush@0x18, rgItems@0x20, flags@0x28, cItems u32@0x2c}; ITEM is 0x70 bytes {fType@0, fState@4,
// wID@8, spSubMenu@0x10, lpstr@0x28, cch@0x30, dwItemData@0x38, hbmp@0x60}.
#include <cstring>

#include "../log.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "menu.hpp"

namespace pn::win32k {

namespace mn {
constexpr u64 h = 0x00, pSelf = 0x08, dwMenuData = 0x10, hbrBack = 0x18, rgItems = 0x20, fFlags = 0x28,
              cItems = 0x2c, dwContextHelpId = 0x30, cyMax = 0x34, Size = 0x100;
}
namespace it {
constexpr u64 fType = 0x00, fState = 0x04, wID = 0x08, spSubMenu = 0x10, lpstr = 0x28, cch = 0x30,
              dwItemData = 0x38, hbmp = 0x60, Size = 0x70;
}

namespace {

struct Menus {
    smap<u64, Menu*> all;  // by handle index
};
Menus& menus() { return shared_state<Menus>(SLOT_MENUS); }

i32 text_cx(const std::u16string& s, bool bold = false) {
    auto f = font_instance(u"Segoe UI", dp(-12), bold ? 700 : 400, false, false, false, 1);
    return f ? line_width(*f, s) : static_cast<i32>(s.size()) * 7;
}

}  // namespace

Menu* menu_of(u64 h) {
    auto& all = menus().all;
    auto it = all.find(h & 0xFFFF);
    if (it == all.end()) return nullptr;
    if ((h >> 16 & 0xFFFF) && (it->second->h & 0xFFFFFFFF) != (h & 0xFFFFFFFF)) return nullptr;
    return it->second;
}

void menu_publish(Menu* m) {
    if (m->rg) heap_free(m->rg);
    for (u64 s : m->strings) heap_free(s);
    m->strings.clear();
    m->rg = 0;
    if (!m->items.empty()) {
        m->rg = heap_alloc(it::Size * m->items.size());
        for (size_t i = 0; i < m->items.size(); ++i) {
            const MenuItem& x = m->items[i];
            u64 p = m->rg + i * it::Size;
            *gp<u32>(p + it::fType) = x.type;
            *gp<u32>(p + it::fState) = x.state;
            *gp<u32>(p + it::wID) = x.id;
            Menu* sub = x.sub ? menu_of(x.sub) : nullptr;
            *gp<u64>(p + it::spSubMenu) = sub ? sub->obj : 0;
            if (!x.text.empty()) {
                u64 s = heap_alloc((x.text.size() + 1) * 2);
                std::memcpy(gp<void>(s), x.text.data(), x.text.size() * 2);
                m->strings.push_back(s);
                *gp<u64>(p + it::lpstr) = s;
                *gp<u32>(p + it::cch) = static_cast<u32>(x.text.size());
            }
            *gp<u64>(p + it::dwItemData) = x.data;
            *gp<u64>(p + it::hbmp) = x.bmp;
        }
    }
    *gp<u64>(m->obj + mn::rgItems) = m->rg;
    *gp<u32>(m->obj + mn::cItems) = static_cast<u32>(m->items.size());
    *gp<u64>(m->obj + mn::dwMenuData) = m->data;
    *gp<u64>(m->obj + mn::hbrBack) = m->brush;
    *gp<u32>(m->obj + mn::fFlags) = (m->style & 0xFC000000) | (m->popup ? 1 : 0);
}

u64 create_menu(u32 tid, bool popup) {
    auto* m = shm_new<Menu>();
    m->obj = heap_alloc(mn::Size);
    m->h = handle_alloc(TYPE_MENU, m->obj, tid);
    m->pid = current_pid();
    *gp<u64>(m->obj + mn::pSelf) = m->obj;
    m->popup = popup;
    menus().all[m->h & 0xFFFF] = m;
    menu_publish(m);
    return m->h;
}

// The item an (item, by-position) pair names, searching submenus by command id.
MenuItem* find_menu_item(Menu* m, u32 item, bool by_pos, Menu** owner, size_t* index, int depth) {
    if (!m || depth > 8) return nullptr;
    if (by_pos) {
        if (item >= m->items.size()) return nullptr;
        if (owner) *owner = m;
        if (index) *index = item;
        return &m->items[item];
    }
    for (size_t i = 0; i < m->items.size(); ++i) {
        MenuItem& x = m->items[i];
        if (x.id == item && !x.sub) {
            if (owner) *owner = m;
            if (index) *index = i;
            return &x;
        }
        if (x.sub)
            if (MenuItem* r = find_menu_item(menu_of(x.sub), item, false, owner, index, depth + 1)) return r;
    }
    return nullptr;
}

static void free_menu(Menu* m, bool subs, int depth = 0) {
    if (subs && depth < 8)
        for (auto& x : m->items)
            if (Menu* s = x.sub ? menu_of(x.sub) : nullptr) free_menu(s, true, depth + 1);
    for (u64 s : m->strings) heap_free(s);
    if (m->rg) heap_free(m->rg);
    menus().all.erase(m->h & 0xFFFF);
    handle_free(m->h);
    heap_free(m->obj);
    shm_delete(m);
}

void destroy_menu(u64 h) {
    if (Menu* m = menu_of(h)) free_menu(m, true);
}

void menus_gone(u32 pid) {
    std::vector<Menu*> v;
    for (auto& [k, m] : menus().all)
        if (m->pid == pid) v.push_back(m);
    for (Menu* m : v) free_menu(m, false);
}

std::u16string item_label(const MenuItem& x, int* mark) {
    std::u16string s;
    if (mark) *mark = -1;
    for (size_t i = 0; i < x.text.size(); ++i) {
        char16_t ch = x.text[i];
        if (ch == u'\t' || ch == u'\b') break;
        if (ch == u'&') {
            if (i + 1 < x.text.size() && x.text[i + 1] == u'&') ++i;
            else {
                if (mark) *mark = static_cast<int>(s.size());
                continue;
            }
        }
        s.push_back(ch);
    }
    return s;
}

char16_t item_mnemonic(const MenuItem& x) {
    int mark;
    std::u16string s = item_label(x, &mark);
    if (mark < 0 || mark >= static_cast<int>(s.size())) return 0;
    char16_t ch = s[static_cast<size_t>(mark)];
    return ch >= u'a' && ch <= u'z' ? static_cast<char16_t>(ch - 32) : ch;
}

// ---- the menu bar -------------------------------------------------------------------------

// Lays the items out in rows; returns the height.
static i32 lay_out(Menu* m, i32 left, i32 top, i32 right) {
    i32 x = left, y = top;
    for (MenuItem& item : m->items) {
        i32 cx = item.owner_drawn() && item.measured ? item.cx + dp(14) : text_cx(item_label(item)) + dp(14);
        if (item.separator()) cx = dp(8);
        if (x > left && x + cx > right && right > left) {
            x = left;
            y += dp(20);
        }
        item.rc = Rect{x, y, x + cx, y + dp(20)};
        x += cx;
    }
    return y + dp(20) - top;
}

void menu_bar_layout(Window*, Menu* m, i32 left, i32 top, i32 right) { lay_out(m, left, top, right); }

i32 menu_bar_height(Window* w) {
    if (!w || w->child()) return 0;
    Menu* m = menu_of(w->menu);
    if (!m || m->items.empty()) return 0;
    i32 b = frame_width(w);
    return lay_out(m, 0, 0, w->rect().width() - 2 * b);
}

Rect menu_bar_rect(Window* w) {
    i32 b = frame_width(w), h = menu_bar_height(w);
    Rect r = w->rect();
    i32 top = r.top + b + ((w->style() & WS_CAPTION) == WS_CAPTION ? dp(23) : 0);
    return Rect{r.left + b, top, r.right - b, top + h};
}

void menu_bar_paint(Painter& p, Window* w, const Rect& bar) {
    Menu* m = menu_of(w->menu);
    u32 ink = 0, gray = 0x6D6D6D, hot = 0;
    const bool own = m && menu_ground(p, *m, bar, ink, gray, hot);
    if (!own) p.fill(bar, 0xFFFFFF);
    if (!m) return;
    i32 ox = w->rect().left, oy = w->rect().top;
    lay_out(m, bar.left - ox, bar.top - oy, bar.right - ox);
    for (size_t i = 0; i < m->items.size(); ++i) {
        const MenuItem& x = m->items[i];
        if (x.separator()) continue;
        Rect r = offset(x.rc, ox, oy);
        if (own && m->hot == static_cast<i32>(i)) {
            p.fill(r, hot, bar);
        } else if (m->hot == static_cast<i32>(i)) {
            p.fill(r, 0x99D1FF, bar);
            p.fill(Rect{r.left + 1, r.top + 1, r.right - 1, r.bottom - 1}, 0xCCE8FF, bar);
        }
        int mark;
        std::u16string s = item_label(x, &mark);
        u32 px = (x.state & MFS_GRAYED) || !w->nc_active ? gray : ink;
        p.text(intersect(r, bar), r.left + dp(7), r.top + dp(2), s, px);
        if (m->hot >= 0 && mark >= 0) {  // underlined while the menu is in use
            const Rect u = p.letter(s, mark, false);
            p.fill(Rect{r.left + dp(7) + u.left, r.top + dp(16), r.left + dp(7) + u.right, r.top + dp(17)}, px, bar);
        }
    }
}

// A program with a dark look of its own paints the menu bar too: Windows tells it to with two messages that are in no header, one for the ground
// and one for each item. Who does not know them leaves them to DefWindowProc. Only windows that asked for a dark caption get them here.
void menu_bar_by_program(Call& c, Window* w) {
    if (!w || w->dead || w->bar_asked || w->child() || !w->menu || w->pid != current_pid()) return;
    if (!w->dark) {
        if (w->bar_own) {
            w->bar_own = false;
            Painter p(w);
            menu_bar_paint(p, w, menu_bar_rect(w));
        }
        return;
    }
    const u64 h = w->hwnd, menu = w->menu;
    Menu* m = menu_of(menu);
    const Rect bar = menu_bar_rect(w);
    if (!m || bar.empty() || (w->style() & WS_MINIMIZE) || !really_visible(w)) return;
    struct Bar { u64 menu, dc; u32 flags, pad; };
    struct Item {
        u32 type, ctl, id, action, state, pad;
        u64 item, dc;
        Rect rc;
        u64 data;
        Bar bar;
        i32 position, sizes[8], widths[4];
        u32 widest;
    };
    static_assert(sizeof(Item) == 144);
    const i32 ox = w->rect().left, oy = w->rect().top;
    const u64 hdc = window_dc(w, true);
    auto d = dc_get(hdc);
    if (!d) return release_dc(hdc);
    d->region = {offset(bar, -ox, -oy)};
    d->has_region = true;
    d->layout = ~0ull;
    // Points along its top: whether one of them changes tells whether the program painted. A program can leave out a part for buttons of its own.
    constexpr u32 kMark = 0xFEFFFE;
    constexpr int kMarks = 8;
    u32 under[kMarks];
    auto mark = [&](int i) { const i32 x = bar.right - 1 - bar.width() * i / kMarks; return Rect{x, bar.top, x + 1, bar.top + 1}; };
    {
        Painter p(w);
        for (int i = 0; i < kMarks; ++i) under[i] = p.at(mark(i).left, bar.top);
        for (int i = 0; i < kMarks; ++i) p.fill(mark(i), kMark);
    }
    w->bar_asked = true;
    HeapBlock b(sizeof(Item));
    auto told = [&](u32 msg, const void* what, size_t n) {
        std::memcpy(gp<void>(b.p), what, n);
        send_message(c, w, msg, 0, b.p);
        w = window(h);
        m = w && !w->dead && w->menu == menu ? menu_of(menu) : nullptr;
        return m != nullptr;
    };
    const Bar all{menu, hdc, 0xA00, 0};
    bool there = told(0x91 /*WM_UAHDRAWMENU*/, &all, sizeof all), own = false;
    if (there) {
        {
            Painter p(w);
            for (int i = 0; i < kMarks; ++i) {
                if (p.at(mark(i).left, bar.top) != kMark) own = true;
                else p.fill(mark(i), under[i]);
            }
        }
        for (size_t i = 0; there && own && i < m->items.size(); ++i) {
            const MenuItem& x = m->items[i];
            if (x.separator()) continue;
            Item it{};
            it.type = 1, it.id = x.sub ? static_cast<u32>(x.sub) : x.id, it.action = 1;
            it.state = (m->hot == static_cast<i32>(i) ? 1 : 0) | ((x.state & MFS_GRAYED) ? 6 : 0) | (w->nc_active ? 0 : 0x80) | (m->hot >= 0 ? 0 : 0x100);
            it.item = menu, it.dc = hdc, it.rc = x.rc, it.data = x.data, it.bar = all;
            it.position = static_cast<i32>(i);
            it.sizes[0] = x.rc.width(), it.sizes[1] = x.rc.height();
            there = told(0x92 /*WM_UAHDRAWMENUITEM*/, &it, sizeof it);
        }
    }
    release_dc(hdc);
    if (!w || w->dead) return;
    w->bar_asked = false;
    if (own != w->bar_own || !own) {
        w->bar_own = own;
        if (own) return;
        Painter p(w);
        menu_bar_paint(p, w, menu_bar_rect(w));
    }
}

// ---- services -----------------------------------------------------------------------------

NTSYS(NtUserCreateMenu) { return create_menu(w32(c).tid, false); }
NTSYS(NtUserCreatePopupMenu) { return create_menu(w32(c).tid, true); }

// NtUserDestroyMenu(hmenu): with its submenus
NTSYS(NtUserDestroyMenu) {
    if (!menu_of(c.arg(0))) {
        set_last_error(c, 1401);  // ERROR_INVALID_MENU_HANDLE
        return 0;
    }
    destroy_menu(c.arg(0));
    return 1;
}

// NtUserThunkedMenuItemInfo(hmenu, item, byPosition, insert, MENUITEMINFOW*, UNICODE_STRING* text)
NTSYS(NtUserThunkedMenuItemInfo) {
    Menu* m = menu_of(c.arg(0));
    if (!m) return 0;
    u32 item = c.arg32(1);
    bool by_pos = c.arg32(2) != 0, insert = c.arg32(3) != 0;
    u64 mii = c.arg(4), us = c.arg(5);
    u32 mask = *gp<u32>(mii + 4);
    MenuItem fresh, *x = nullptr;
    Menu* owner = m;
    size_t index = 0;
    if (insert) {
        x = &fresh;
    } else {
        x = find_menu_item(m, item, by_pos, &owner, &index);
        if (!x) return 0;
    }
    if (mask & 0x10) x->type = *gp<u32>(mii + 8);       // MIIM_TYPE: fType (+ string)
    if (mask & 0x100) x->type = *gp<u32>(mii + 8);      // MIIM_FTYPE
    if (mask & 0x01) x->state = *gp<u32>(mii + 0xc);    // MIIM_STATE
    if (mask & 0x02) x->id = *gp<u32>(mii + 0x10);      // MIIM_ID
    if (mask & 0x04) x->sub = *gp<u64>(mii + 0x18);     // MIIM_SUBMENU
    if (mask & 0x20) x->data = *gp<u64>(mii + 0x30);    // MIIM_DATA
    if (mask & 0x08) {                                  // MIIM_CHECKMARKS
        x->checked = *gp<u64>(mii + 0x20);
        x->unchecked = *gp<u64>(mii + 0x28);
    }
    x->measured = false;
    if (mask & 0x80) x->bmp = *gp<u64>(mii + 0x48);     // MIIM_BITMAP
    if ((mask & 0x50) && us) {
        u16 len = *gp<u16>(us);
        u64 buf = *gp<u64>(us + 8);
        x->text = buf ? sstring(gp<char16_t>(buf), len / 2) : sstring();
    }
    if (insert) {
        // Menu templates say "separator" with an item that has nothing. One without a text is a separator whatever its number, as
        // Task Manager's are; with an empty text it is a blank item.
        const bool text = (mask & 0x50) && us && *gp<u64>(us + 8);
        if (!fresh.type && !fresh.sub && !fresh.bmp && fresh.text.empty() && (!text || !fresh.id)) fresh.type = MFT_SEPARATOR;
        size_t at = m->items.size();
        if (by_pos) at = std::min<size_t>(item, m->items.size());
        else if (find_menu_item(m, item, false, &owner, &index) && owner == m) at = index;
        m->items.insert(m->items.begin() + static_cast<ptrdiff_t>(at), fresh);
        menu_publish(m);
    } else {
        menu_publish(owner);
    }
    return 1;
}

// NtUserRemoveMenu(hmenu, item, flags) / NtUserDeleteMenu: MF_BYPOSITION 0x400
static u64 remove_item(Call& c, bool destroy) {
    Menu* m = menu_of(c.arg(0));
    Menu* owner = nullptr;
    size_t index = 0;
    if (!m || !find_menu_item(m, c.arg32(1), (c.arg32(2) & 0x400) != 0, &owner, &index)) return 0;
    if (destroy && owner->items[index].sub) destroy_menu(owner->items[index].sub);
    owner->items.erase(owner->items.begin() + static_cast<ptrdiff_t>(index));
    menu_publish(owner);
    return 1;
}
NTSYS(NtUserRemoveMenu) { return remove_item(c, false); }
NTSYS(NtUserDeleteMenu) { return remove_item(c, true); }

// NtUserEnableMenuItem(hmenu, item, flags) -> previous state
NTSYS(NtUserEnableMenuItem) {
    Menu* m = menu_of(c.arg(0));
    Menu* owner = nullptr;
    u32 fl = c.arg32(2);
    MenuItem* x = m ? find_menu_item(m, c.arg32(1), (fl & 0x400) != 0, &owner) : nullptr;
    if (!x) return static_cast<u64>(-1);
    u32 old = x->state & 3;
    x->state = (x->state & ~3u) | (fl & 3);
    menu_publish(owner);
    return old;
}

// NtUserCheckMenuItem(hmenu, item, flags) -> previous check state
NTSYS(NtUserCheckMenuItem) {
    Menu* m = menu_of(c.arg(0));
    Menu* owner = nullptr;
    u32 fl = c.arg32(2);
    MenuItem* x = m ? find_menu_item(m, c.arg32(1), (fl & 0x400) != 0, &owner) : nullptr;
    if (!x) return static_cast<u64>(-1);
    u32 old = x->state & 8;
    x->state = (x->state & ~8u) | (fl & 8);
    menu_publish(owner);
    return old;
}

// NtUserSetMenu(hwnd, hmenu, redraw)
NTSYS(NtUserSetMenu) {
    Window* w = window(c.arg(0));
    if (!w || w->child()) return 0;
    w->menu = c.arg(1);
    w->f<u64>(wnd::spmenu) = 0;
    {
            if (Menu* m = menu_of(w->menu)) w->f<u64>(wnd::spmenu) = m->obj;
    }
    if (c.arg32(2)) set_window_pos(c, w, 0, 0, 0, 0, 0, 0x37 /*NOSIZE|NOMOVE|NOZORDER|NOACTIVATE|FRAMECHANGED*/);
    return 1;
}

// NtUserDrawMenuBar(hwnd)
static u64 redraw_frame(Window* w) {
    if (!w) return 0;
    w->ncpaint = true;
    invalidate(w, nullptr, false, false);
    return 1;
}
NTSYS(NtUserDrawMenuBar) { return redraw_frame(window(c.arg(0))); }
NTSYS(NtUserRedrawFrame) { return redraw_frame(window(c.arg(0))); }
NTSYS(NtUserRedrawTitle) { return redraw_frame(window(c.arg(0))); }
NTSYS(NtUserRedrawFrameAndHook) { return redraw_frame(window(c.arg(0))); }

// NtUserPaintMenuBar(hwnd, hdc, left, right, top, flags) -> its height. The frame is drawn as a whole
// (paint.cpp), after uxtheme's own part of it, so nothing is left to draw.
NTSYS(NtUserPaintMenuBar) {
    Window* w = window(c.arg(0));
    return w && w->menu ? static_cast<u64>(menu_bar_height(w)) : 0;
}

// The system menu of a window, made when first asked for.
u64 system_menu(Call& c, Window* w) {
    Menu* m = menu_of(w->sysmenu);
    if (!m) {
        w->sysmenu = create_menu(w32(c).tid, true);
        m = menu_of(w->sysmenu);
        m->system = w->hwnd;
        auto put = [&](u32 id, const char16_t* text) {
            MenuItem x;
            x.id = id;
            if (text) x.text = text;
            else x.type = MFT_SEPARATOR;
            m->items.push_back(x);
        };
        auto items = user32_menu(16);
        for (auto& [id, text] : items) put(id, id ? text.c_str() : nullptr);
        if (items.empty()) {
            put(0xF120, u"&Restore");
            put(0xF010, u"&Move");
            put(0xF000, u"&Size");
            put(0xF020, u"Mi&nimize");
            put(0xF030, u"Ma&ximize");
            put(0, nullptr);
            put(0xF060, u"&Close\tAlt+F4");
        }
    }
    u32 s = w->style();
    for (MenuItem& x : m->items) {
        bool on = true;
        switch (x.id) {
        case 0xF120: on = (s & (WS_MINIMIZE | WS_MAXIMIZE)) != 0; break;
        case 0xF010: on = !(s & (WS_MINIMIZE | WS_MAXIMIZE)); break;
        case 0xF000: on = (s & WS_THICKFRAME) && !(s & (WS_MINIMIZE | WS_MAXIMIZE)); break;
        case 0xF020: on = (s & WS_MINIMIZEBOX) && !(s & WS_MINIMIZE); break;
        case 0xF030: on = (s & WS_MAXIMIZEBOX) && !(s & WS_MAXIMIZE); break;
        default: continue;
        }
        x.state = (x.state & ~MFS_GRAYED) | (on ? 0 : MFS_GRAYED);
    }
    menu_publish(m);
    return m->h;
}

// NtUserGetSystemMenu(hwnd, revert)
NTSYS(NtUserGetSystemMenu) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    if (c.arg32(1)) {  // back to the original
        destroy_menu(w->sysmenu);
        w->sysmenu = 0;
        return 0;
    }
    return w->has_sysmenu || (w->style() & WS_SYSMENU) ? system_menu(c, w) : 0;
}

// NtUserSetSystemMenu(hwnd, hmenu)
NTSYS(NtUserSetSystemMenu) {
    Window* w = window(c.arg(0));
    if (!w || !menu_of(c.arg(1))) return 0;
    w->sysmenu = c.arg(1);
    return 1;
}

// NtUserSetSysMenu(hwnd): grays what the window cannot do now, which is done here when the menu opens
NTSYS(NtUserSetSysMenu) { return 1; }

// NtUserSetMenuDefaultItem(hmenu, item, byPosition)
NTSYS(NtUserSetMenuDefaultItem) {
    Menu* m = menu_of(c.arg(0));
    if (!m) return 0;
    for (MenuItem& x : m->items) x.state &= ~MFS_DEFAULT;
    if (static_cast<i32>(c.arg32(1)) != -1) {
        MenuItem* x = find_menu_item(m, c.arg32(1), c.arg32(2) != 0);
        if (!x) return 0;
        x->state |= MFS_DEFAULT;
    }
    menu_publish(m);
    return 1;
}

NTSYS(NtUserSetMenuContextHelpId) {
    Menu* m = menu_of(c.arg(0));
    if (!m) return 0;
    *gp<u32>(m->obj + mn::dwContextHelpId) = c.arg32(1);
    return 1;
}
NTSYS(NtUserSetMenuFlagRtoL) { return 1; }

// NtUserThunkedMenuInfo(hmenu, MENUINFO* {cbSize, fMask, dwStyle@8, cyMax@c, hbrBack@10,
// dwContextHelpID@18, dwMenuData@20})
static void set_menu_info(Menu* m, u64 p, int depth) {
    u32 mask = *gp<u32>(p + 4);
    if (mask & 0x10) m->style = *gp<u32>(p + 8);
    if (mask & 0x01) *gp<u32>(m->obj + mn::cyMax) = *gp<u32>(p + 0xc);
    if (mask & 0x02) m->brush = *gp<u64>(p + 0x10);
    if (mask & 0x04) *gp<u32>(m->obj + mn::dwContextHelpId) = *gp<u32>(p + 0x18);
    if (mask & 0x08) m->data = *gp<u64>(p + 0x20);
    menu_publish(m);
    if ((mask & 0x80000000) && depth < 8)  // MIM_APPLYTOSUBMENUS
        for (MenuItem& x : m->items)
            if (Menu* s = x.sub ? menu_of(x.sub) : nullptr) set_menu_info(s, p, depth + 1);
}
NTSYS(NtUserThunkedMenuInfo) {
    Menu* m = menu_of(c.arg(0));
    if (!m || !c.arg(1)) return 0;
    set_menu_info(m, c.arg(1), 0);
    return 1;
}

// NtUserHiliteMenuItem(hwnd, hmenu, item, flags)
NTSYS(NtUserHiliteMenuItem) {
    Window* w = window(c.arg(0));
    Menu* m = menu_of(c.arg(1));
    size_t at = 0;
    Menu* owner = nullptr;
    if (!w || !m || !find_menu_item(m, c.arg32(2), (c.arg32(3) & 0x400) != 0, &owner, &at)) return 0;
    owner->hot = (c.arg32(3) & 0x80) ? static_cast<i32>(at) : -1;
    draw_frame(w);
    menu_bar_by_program(c, w);
    return 1;
}

// NtUserCalcMenuBar(hwnd, x, xEnd, y, RECT*) -> height
NTSYS(NtUserCalcMenuBar) { return static_cast<u64>(menu_bar_height(window(c.arg(0)))); }

// NtUserGetMenuBarInfo(hwnd, idObject, idItem, MENUBARINFO* {cb, rcBar@4, hMenu@18, hwndMenu@20, focus@28})
NTSYS(NtUserGetMenuBarInfo) {
    Window* w = window(c.arg(0));
    u64 p = c.arg(3);
    if (!w || !p) return 0;
    std::memset(gp<void>(p + 4), 0, 0x2c);
    u32 item = c.arg32(2);
    if (static_cast<i32>(c.arg32(1)) != -3 /*OBJID_MENU*/) return 0;
    Menu* m = menu_of(w->menu);
    if (!m || w->child()) return 0;
    Rect bar = menu_bar_rect(w);
    lay_out(m, bar.left - w->rect().left, bar.top - w->rect().top, bar.right - w->rect().left);
    if (item > m->items.size()) return 0;
    *gp<Rect>(p + 4) = item ? in_frame(w, offset(m->items[item - 1].rc, w->rect().left, w->rect().top)) : bar;
    *gp<u64>(p + 0x18) = w->menu;
    *gp<u32>(p + 0x28) = (m->hot >= 0 ? 1 : 0) | (item && m->hot == static_cast<i32>(item) - 1 ? 2 : 0);
    return 1;
}

// NtUserGetMenuItemRect(hwnd, hmenu, item, RECT*): screen coordinates
NTSYS(NtUserGetMenuItemRect) {
    Window* w = window(c.arg(0));
    Menu* m = menu_of(c.arg(1));
    if (!m || c.arg32(2) >= m->items.size() || !c.arg(3)) return 0;
    if (w && w->menu == m->h) {
        Rect bar = menu_bar_rect(w);
        lay_out(m, bar.left - w->rect().left, bar.top - w->rect().top, bar.right - w->rect().left);
    }
    if (!w) return 0;
    *gp<Rect>(c.arg(3)) = in_frame(w, offset(m->items[c.arg32(2)].rc, w->rect().left, w->rect().top));
    return 1;
}

// NtUserMenuItemFromPoint(hwnd, hmenu, x, y) -> index or -1
NTSYS(NtUserMenuItemFromPoint) {
    Window* w = window(c.arg(0));
    Menu* m = menu_of(c.arg(1));
    if (!m || !w) return static_cast<u64>(-1);
    i32 x = static_cast<i32>(c.arg32(2)), y = static_cast<i32>(c.arg32(3)) - w->rect().top;
    x = mirrored(w) ? w->rect().right - 1 - x : x - w->rect().left;
    for (size_t i = 0; i < m->items.size(); ++i) {
        const Rect& r = m->items[i].rc;
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return static_cast<u64>(-1);
}

}  // namespace pn::win32k
