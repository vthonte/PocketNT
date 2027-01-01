// Menus in use: the menu bar and popup menus, followed by mouse and keyboard in a modal loop
// on the owner's thread. The popups are windows the kernel draws itself.
#include <algorithm>
#include <cstring>

#include "../boot.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "menu.hpp"

namespace pn::win32k {

namespace {

constexpr u32 TPM_CENTERALIGN = 0x4, TPM_RIGHTALIGN = 0x8, TPM_VCENTERALIGN = 0x10, TPM_BOTTOMALIGN = 0x20,
              TPM_NONOTIFY = 0x80, TPM_RETURNCMD = 0x100, TPM_LAYOUTRTL = 0x8000;
// At 96 DPI.
constexpr i32 kRow = 22, kGap = 7, kLeft = 30, kRight = 20, kArrow = 14;

// The colours of Windows' own style for menus (the classes Menu and DarkMode::Menu). What a menu is drawn with: see look_of.
struct Look {
    u32 face, edge, line, hot, hot_gray, ink, gray;
};
constexpr Look kLight{0xF9F9F9, 0xE5E5E5, 0xD7D7D7, 0x90C8F6, 0xECECEC, 0x000000, 0x9F9F9F},
               kDark{0x2B2B2B, 0x808080, 0x3E3E3E, 0x414141, 0x2B2B2B, 0xFFFFFF, 0x6D6D6D};

// The brush that a program gave the menu (MENUINFO.hbrBack), if it can be painted with.
std::shared_ptr<Brush> brush_of(const Menu& m) {
    auto b = m.brush && m.brush != stock_object(18 /*DC_BRUSH*/) ? gdi_get_as<Brush>(m.brush, GDI_BRUSH) : nullptr;
    return b && b->style != 1 /*BS_NULL*/ ? b : nullptr;
}

// What the kernel draws itself has to be seen on that brush. Without one: dark if the program has asked for it.
const Look& look_of(const Menu& m, bool dark) {
    auto b = brush_of(m);
    if (!b) return dark ? kDark : kLight;
    if (b->style || b->pattern) return kLight;
    const u32 c = b->color;
    return (c & 0xFF) * 3 + (c >> 8 & 0xFF) * 6 + (c >> 16 & 0xFF) < 1280 ? kDark : kLight;
}

void paint_back(Painter& p, const Menu& m, const Look& look, const Rect& r) {
    if (brush_of(m)) fill_brush(p.d, offset(p.place(r), -p.d.top_x, -p.d.top_y), m.brush);
    else p.fill(r, look.face);
}

i32 width_of(const std::u16string& s, bool bold) {
    auto f = font_instance(u"Segoe UI", dp(-12), bold ? 700 : 400, false, false, false, 1);
    return f ? line_width(*f, s) : static_cast<i32>(s.size()) * 7;
}

// The bitmap that is shown beside an item (MENUITEMINFO.hbmpItem). Small numbers are Windows' own pictures, -1 and all of an
// owner-drawn item are drawn by the program.
std::shared_ptr<Bitmap> picture_of(const MenuItem& x) {
    return x.bmp > 16 && !x.owner_drawn() && !x.separator() ? gdi_get_as<Bitmap>(x.bmp, GDI_BITMAP) : nullptr;
}

std::u16string shortcut(const MenuItem& x) {
    size_t t = x.text.find_first_of(u"\t\b");
    return t == sstring::npos ? std::u16string() : std::u16string(x.text.data() + t + 1, x.text.size() - t - 1);
}

struct Level {
    u64 menu = 0, hwnd = 0;
    i32 sel = -1;
    i32 content = 0, scroll = 0;  // height of all items, and what is scrolled off the top
    i32 view = 0;                 // height shown for items
    i32 left = 0;                 // where the text begins, after the pictures and check marks
    bool arrows = false;
    bool dark = false;            // as the program wanted its menus when this one was opened
};

void bar_unselect(Call& c, Window* w) {
    Menu* m = w ? menu_of(w->menu) : nullptr;
    if (!m || m->hot < 0) return;
    m->hot = -1;
    if (!w->bar_own) {
        if (!w->bar_own) {
            Painter p(w);
            menu_bar_paint(p, w, menu_bar_rect(w));
        }
        menu_bar_by_program(c, w);
    }
    menu_bar_by_program(c, w);
}

struct Tracker {
    Call& c;
    Queue& q;
    u64 owner;
    bool bar = false;     // from the menu bar
    bool system = false;  // the system menu
    u32 flags = 0;
    std::vector<Level> levels;
    i32 bar_sel = -1;
    bool done = false;
    u32 command = 0;
    u64 command_menu = 0;
    i32 command_index = 0;
    u64 open_at = 0;  // when to open the submenu under the pointer
    i32 mx = -1, my = -1;
    bool rtl = false;     // laid out from the right: the popups are mirrored windows, and Painter turns what is drawn in them

    Window* own() { return window(owner); }
    bool notify() const { return !(flags & TPM_NONOTIFY); }

    u64 tell(u32 msg, u64 wp, u64 lp) {
        Window* w = own();
        return w ? send_message(c, w, msg, wp, lp) : 0;
    }

    void menu_select(Menu* m, i32 i, bool mouse) {
        if (!m || i < 0 || i >= static_cast<i32>(m->items.size())) {
            tell(0x11F /*WM_MENUSELECT*/, 0, m ? m->h : 0);
            return;
        }
        const MenuItem& x = m->items[static_cast<size_t>(i)];
        u32 f = 0x80 /*MF_HILITE*/ | (x.state & 0xB) | (x.type & 0x900) | (x.sub ? 0x10 : 0) | (mouse ? 0x8000 : 0) |
                (system ? 0x2000 : 0);
        tell(0x11F, (x.sub ? static_cast<u32>(i) : x.id & 0xFFFF) | (u64(f & 0xFFFF) << 16), m->h);
    }

    // ---- the look of a popup ----

    void measure(Level& l) {
        Menu* m = menu_of(l.menu);
        if (!m) return;
        size_t n = m->items.size();
        for (size_t i = 0; i < n; ++i) {
            m = menu_of(l.menu);
            if (!m || i >= m->items.size()) return;
            MenuItem& x = m->items[i];
            if (!x.owner_drawn() || x.measured) continue;
            struct { u32 type, ctl, id, cx, cy, pad; u64 data; } mi{1, 0, x.id, 0, static_cast<u32>(dp(kRow)), 0, x.data};
            HeapBlock b(sizeof mi);
            std::memcpy(gp<void>(b.p), &mi, sizeof mi);
            tell(0x2C /*WM_MEASUREITEM*/, 0, b.p);
            std::memcpy(&mi, gp<void>(b.p), sizeof mi);
            m = menu_of(l.menu);
            if (!m || i >= m->items.size()) return;
            m->items[i].cx = static_cast<i32>(mi.cx);
            m->items[i].cy = static_cast<i32>(mi.cy);
            m->items[i].measured = true;
        }
    }

    // Lays items out from (3, 3); returns the size with the border, and where the text begins.
    static void lay_out(Menu* m, i32& cx, i32& cy, i32& left) {
        i32 text = dp(60), keys = 0;
        left = dp(kLeft);
        for (MenuItem& x : m->items) {
            if (x.separator()) continue;
            bool bold = x.state & MFS_DEFAULT;
            if ((x.type & MFT_OWNERDRAW) && x.measured) text = std::max(text, x.cx);
            else text = std::max(text, width_of(item_label(x), bold) + (x.bmp == ~0ull ? x.cx : 0));
            std::u16string s = shortcut(x);
            if (!s.empty()) keys = std::max(keys, width_of(s, false) + dp(24));
            if (auto b = picture_of(x)) left = std::max(left, b->width + dp(14));
        }
        cx = left + text + keys + dp(kRight) + 6;
        i32 y = 0;
        for (MenuItem& x : m->items) {
            i32 h = x.separator() ? dp(kGap) : dp(kRow);
            if (x.measured && x.owner_drawn()) h = (x.type & MFT_OWNERDRAW) ? std::max(x.cy, 1) : std::max(x.cy, h);
            else if (auto b = picture_of(x)) h = std::max(h, b->height + dp(4));
            x.rc = Rect{3, y, cx - 3, y + h};
            y += h;
        }
        cy = y;
    }

    Rect item_rect(const Level& l, const MenuItem& x) {  // screen coordinates, before mirroring
        Window* w = window(l.hwnd);
        if (!w) return Rect{};
        return offset(x.rc, w->rect().left, w->rect().top + 3 + (l.arrows ? dp(kArrow) : 0) - l.scroll);
    }
    Rect view_rect(const Level& l) {
        Window* w = window(l.hwnd);
        if (!w) return Rect{};
        i32 t = w->rect().top + 3 + (l.arrows ? dp(kArrow) : 0);
        return Rect{w->rect().left + 1, t, w->rect().right - 1, t + l.view};
    }

    void draw_item(Level& l, Painter& p, i32 i) {
        Menu* m = menu_of(l.menu);
        Window* w = window(l.hwnd);
        if (!m || !w || i < 0 || i >= static_cast<i32>(m->items.size())) return;
        const MenuItem& x = m->items[static_cast<size_t>(i)];
        Rect r = item_rect(l, x), view = view_rect(l);
        if (intersect(r, view).empty()) return;
        bool hot = l.sel == i, gray = (x.state & MFS_GRAYED) != 0;
        const Look& look = look_of(*m, l.dark);
        if (hot && !x.separator() && !(x.type & MFT_OWNERDRAW)) p.fill(r, gray ? look.hot_gray : look.hot, view);
        else paint_back(p, *m, look, intersect(r, view));
        if (x.separator() && !(x.type & MFT_OWNERDRAW)) {
            p.fill(Rect{r.left + l.left - 2, (r.top + r.bottom) / 2, r.right - 2, (r.top + r.bottom) / 2 + 1}, look.line, view);
            return;
        }
        if ((x.type & MFT_OWNERDRAW) || x.bmp == ~0ull) {
            u64 hdc = window_dc(w, true);  // mirrored as the window is
            auto d = dc_get(hdc);
            if (d) {
                Rect rr = offset(r, -w->rect().left, -w->rect().top), vv = offset(view, -w->rect().left, -w->rect().top);
                const Rect part = intersect(rr, vv);
                d->region = {rtl ? Rect{w->rect().width() - part.right, part.top, w->rect().width() - part.left, part.bottom} : part};
                d->has_region = true;
                d->layout = ~0ull;
                struct { u32 type, ctl, id, action, state, pad; u64 item, dc; Rect rc; u64 data; } di{};
                di.type = 1;
                di.id = x.id;
                di.action = 1;
                di.state = (hot ? 1 : 0) | (gray ? 6 : 0) | ((x.state & MFS_CHECKED) ? 8 : 0) | ((x.state & MFS_DEFAULT) ? 0x20 : 0);
                di.item = m->h;
                di.dc = hdc;
                di.rc = (x.type & MFT_OWNERDRAW) ? rr : Rect{rr.left + dp(6), rr.top + dp(2), rr.left + dp(6) + x.cx, rr.bottom - dp(2)};
                di.data = x.data;
                HeapBlock b(sizeof di);
                std::memcpy(gp<void>(b.p), &di, sizeof di);
                tell(0x2B /*WM_DRAWITEM*/, 0, b.p);
            }
            release_dc(hdc);
            m = menu_of(l.menu);
            if (!m || !window(l.hwnd) || i >= static_cast<i32>(m->items.size())) return;
        }
        const MenuItem& y = m->items[static_cast<size_t>(i)];
        if (y.type & MFT_OWNERDRAW) return;
        u32 ink = gray ? look.gray : look.ink;
        const i32 middle = r.left + dp(13) + (l.left - dp(kLeft)) / 2;  // of a picture or a check mark
        if (y.state & MFS_CHECKED) {
            i32 cx = middle, cy = (r.top + r.bottom) / 2;
            if (y.type & MFT_RADIOCHECK) {
                p.fill(Rect{cx - dp(1), cy - dp(3), cx + dp(3), cy + dp(3)}, ink, view);
                p.fill(Rect{cx - dp(2), cy - dp(2), cx + dp(4), cy + dp(2)}, ink, view);
            } else if (!intersect(r, view).empty() && r.top >= view.top && r.bottom <= view.bottom) {
                for (i32 k = 0; k < dp(2); ++k) {
                    p.line(cx - dp(4), cy + k, cx - dp(1), cy + dp(3) + k, ink);
                    p.line(cx - dp(1), cy + dp(3) + k, cx + dp(5), cy - dp(3) + k, ink);
                }
            }
        } else if (auto b = picture_of(y)) {
            i32 bx = middle - b->width / 2, by = (r.top + r.bottom - b->height) / 2;
            Dc src;
            src.surface = b;
            src.user = p.d.user;
            HeapBlock attr(dca::Size);  // blit reads the colours of both
            p.d.user = src.user = attr.p;
            Rects saved = p.d.clips;
            p.d.clips = intersect_with(p.d.clips, offset(p.place(view), -p.d.top_x, -p.d.top_y));
            PixelOp over = [](u32 s, u32 t) {
                u32 a = s >> 24;
                auto ch = [&](int sh) { return std::min<u32>(255, (s >> sh & 0xFF) + (t >> sh & 0xFF) * (255 - a) / 255) << sh; };
                return ch(16) | ch(8) | ch(0);
            };
            if (p.flip) bx = p.axis - bx - b->width;
            blit(p.d, bx - p.d.top_x, by - p.d.top_y, b->width, b->height, &src, 0, 0, b->width, b->height, 0xCC0020,
                 b->bpp == 32 ? &over : nullptr);
            p.d.clips = std::move(saved);
            p.d.user = src.user = 0;
        }
        int mark;
        bool bold = y.state & MFS_DEFAULT;
        std::u16string s = item_label(y, &mark), keys = shortcut(y);
        i32 ty = (r.top + r.bottom) / 2 - dp(8);
        p.text(intersect(r, view), r.left + l.left, ty, s, ink, bold);
        if (mark >= 0) {
            const Rect u = p.letter(s, mark, bold);
            p.fill(Rect{r.left + l.left + u.left, ty + dp(14), r.left + l.left + u.right, ty + dp(15)}, ink, view);
        }
        if (!keys.empty()) p.text(intersect(r, view), r.right - dp(kRight) - width_of(keys, false), ty, keys, ink);
        if (y.sub) {
            i32 ax = r.right - dp(10), ay = (r.top + r.bottom) / 2;
            for (i32 k = 0; k < dp(4); ++k) p.fill(Rect{ax + k, ay - dp(4) + 1 + k, ax + k + 1, ay + dp(4) - k}, ink, view);
        }
    }

    void draw(Level& l) {
        Window* w = window(l.hwnd);
        Menu* m = menu_of(l.menu);
        if (!w || !m) return;
        {
            Painter p(w);
            Rect r = w->rect();
            const Look& look = look_of(*m, l.dark);
            p.fill(r, look.edge);
            paint_back(p, *m, look, Rect{r.left + 1, r.top + 1, r.right - 1, r.bottom - 1});
            if (l.arrows) {
                i32 cx = (r.left + r.right) / 2;
                for (i32 k = 0; k < dp(4); ++k) {
                    p.fill(Rect{cx - k, r.top + dp(6) + k, cx + k + 1, r.top + dp(6) + 1 + k}, l.scroll > 0 ? look.ink : look.gray);
                    p.fill(Rect{cx - k, r.bottom - dp(6) - 1 - k, cx + k + 1, r.bottom - dp(6) - k}, l.scroll < l.content - l.view ? look.ink : look.gray);
                }
            }
        }
        for (i32 i = 0; i < static_cast<i32>(m->items.size()); ++i) {
            Painter p(w);
            draw_item(l, p, i);
            if (!window(l.hwnd) || !(m = menu_of(l.menu))) return;
        }
    }

    // ---- opening and closing ----

    // Opens a popup beside or below `from` (screen coordinates).
    bool open(u64 hmenu, const Rect& from, bool below, u32 align, u32 index) {
        if (notify()) tell(0x117 /*WM_INITMENUPOPUP*/, hmenu, index | (system ? 0x10000 : 0));
        Level l;
        l.dark = wants_dark_menus(c);
        Menu* m = menu_of(hmenu);
        if (!m || m->items.empty() || !own()) return false;
        l.menu = hmenu;
        // The window is there before the owner measures items: the shell looks for it, for a device context.
        Window* w = popup_window(c, own());
        if (!w) return false;
        l.hwnd = w->hwnd;
        if (rtl) w->exstyle() |= 0x400000 /*WS_EX_LAYOUTRTL*/;
        measure(l);
        m = menu_of(hmenu);
        if (!(w = window(l.hwnd))) return false;
        if (!m || !own()) {
            destroy_window(c, w);
            return false;
        }
        i32 cx, cy;
        lay_out(m, cx, cy, l.left);
        l.content = l.view = cy;
        i32 sw = screen_w(), sh = screen_h();
        i32 h = cy + 6;
        if (h > sh) {
            l.arrows = true;
            h = sh;
            l.view = sh - 6 - 2 * dp(kArrow);
        }
        i32 x, y;
        if (below) {
            x = rtl ? from.right : from.left;
            y = from.bottom;
            if (rtl) align ^= TPM_RIGHTALIGN;
            if (align & TPM_CENTERALIGN) x -= cx / 2;
            if (align & TPM_RIGHTALIGN) x -= cx;
            if (align & TPM_VCENTERALIGN) y -= h / 2;
            if (align & TPM_BOTTOMALIGN) y -= h;
            if (y + h > sh && from.top - h >= 0) y = from.top - h;
        } else {
            const i32 before = from.left - cx + 3, after = from.right - 3;
            y = from.top - 3;
            x = rtl ? (before >= 0 || after + cx > sw ? before : after) : after + cx > sw && before >= 0 ? before : after;
        }
        x = std::clamp(x, 0, std::max(0, sw - cx));
        y = std::clamp(y, 0, std::max(0, sh - h));
        show_popup(w, Rect{x, y, x + cx, y + h});
        levels.push_back(l);
        draw(levels.back());
        damage(w);
        return true;
    }

    void close_to(size_t n) {
        while (levels.size() > n) {
            Level l = levels.back();
            levels.pop_back();
            if (Window* w = window(l.hwnd)) destroy_window(c, w);
            if (notify()) tell(0x125 /*WM_UNINITMENUPOPUP*/, l.menu, system ? 0x20000000 : 0);
        }
    }

    // ---- selection ----

    void bar_select(i32 i) {
        Window* w = own();
        Menu* m = w ? menu_of(w->menu) : nullptr;
        if (!m || bar_sel == i) return;
        bar_sel = i;
        m->hot = i;
        Painter p(w);
        menu_bar_paint(p, w, menu_bar_rect(w));
    }

    void bar_open(i32 i, bool first) {
        Window* w = own();
        Menu* m = w ? menu_of(w->menu) : nullptr;
        if (!m || i < 0 || i >= static_cast<i32>(m->items.size())) return;
        close_to(0);
        bar_select(i);
        const MenuItem& x = m->items[static_cast<size_t>(i)];
        menu_select(m, i, !first);
        if (!own() || !(m = menu_of(w->menu)) || i >= static_cast<i32>(m->items.size())) return;
        const MenuItem& y = m->items[static_cast<size_t>(i)];
        if (!y.sub || (y.state & MFS_GRAYED)) return;
        Rect r = in_frame(w, offset(y.rc, w->rect().left, w->rect().top));
        if (open(y.sub, r, true, 0, static_cast<u32>(i)) && first) select(levels.back(), step(levels.back(), -1, 1), false);
        (void)x;
    }

    void select(Level& l, i32 i, bool mouse) {
        if (l.sel == i) return;
        i32 old = l.sel;
        l.sel = i;
        u64 hm = l.menu, hw = l.hwnd;
        Menu* m = menu_of(hm);
        Window* w = window(hw);
        if (!m || !w) return;
        // The keyboard brings the item into view.
        if (!mouse && l.arrows && i >= 0) {
            const Rect& r = m->items[static_cast<size_t>(i)].rc;
            i32 s = l.scroll;
            if (r.top < s) s = r.top;
            if (r.bottom > s + l.view) s = r.bottom - l.view;
            if (s != l.scroll) {
                l.scroll = s;
                draw(l);
            }
        }
        { Painter p(w); draw_item(l, p, old); }
        if (!window(hw)) return;
        { Painter p(w); draw_item(l, p, i); }
        if (notify()) menu_select(menu_of(hm), i, mouse);
    }

    // The next item that can be selected, from i in direction d.
    i32 step(const Level& l, i32 i, i32 d) {
        Menu* m = menu_of(l.menu);
        i32 n = m ? static_cast<i32>(m->items.size()) : 0;
        for (i32 k = 0; k < n; ++k) {
            i += d;
            if (i < 0) i = n - 1;
            if (i >= n) i = 0;
            if (!m->items[static_cast<size_t>(i)].separator()) return i;
        }
        return -1;
    }

    // Opens the submenu of the selected item, or ends with its command.
    void choose(size_t level, bool keyboard) {
        Level& l = levels[level];
        Menu* m = menu_of(l.menu);
        if (!m || l.sel < 0 || l.sel >= static_cast<i32>(m->items.size())) return;
        const MenuItem x = m->items[static_cast<size_t>(l.sel)];
        if (x.separator() || (x.state & MFS_GRAYED)) return;
        if (x.sub) {
            if (levels.size() > level + 1 && levels[level + 1].menu == x.sub) return;
            close_to(level + 1);
            Window* in = window(levels[level].hwnd);
            if (!in) return;
            if (open(x.sub, in_frame(in, item_rect(levels[level], x)), false, 0, static_cast<u32>(levels[level].sel)) && keyboard)
                select(levels.back(), step(levels.back(), -1, 1), false);
            return;
        }
        command = x.id;
        command_menu = m->h;
        command_index = l.sel;
        done = true;
    }

    // ---- events ----

    // Which popup a point is on, and which item; -1: none.
    i32 level_at(i32 x, i32 y, i32& item) {
        item = -1;
        for (size_t k = levels.size(); k-- > 0;) {
            Window* w = window(levels[k].hwnd);
            if (!w) continue;
            const Rect& r = w->rect();
            if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) continue;
            Menu* m = menu_of(levels[k].menu);
            Rect v = view_rect(levels[k]);
            if (m && y >= v.top && y < v.bottom)
                for (size_t i = 0; i < m->items.size(); ++i) {
                    Rect ir = item_rect(levels[k], m->items[i]);
                    if (y >= ir.top && y < ir.bottom && !m->items[i].separator()) item = static_cast<i32>(i);
                }
            return static_cast<i32>(k);
        }
        return -1;
    }

    i32 bar_at(i32 x, i32 y) {
        Window* w = own();
        Menu* m = bar && w ? menu_of(w->menu) : nullptr;
        if (!m) return -1;
        for (size_t i = 0; i < m->items.size(); ++i) {
            Rect r = in_frame(w, offset(m->items[i].rc, w->rect().left, w->rect().top));
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom && !m->items[i].separator()) return static_cast<i32>(i);
        }
        return -1;
    }

    bool scroll_by(Level& l, i32 d) {
        i32 s = std::clamp(l.scroll + d, 0, std::max(0, l.content - l.view));
        if (s == l.scroll) return false;
        l.scroll = s;
        draw(l);
        return true;
    }

    // A press outside: the menu goes, and the press goes where it would have.
    void press_outside(const Msg& m) {
        done = true;
        Msg again = m;
        again.raw = true;
        again.hwnd = 0;
        q.input.push_front(again);
        q.notify(0x4);
    }

    void mouse(const Msg& m) {
        i32 item, k = level_at(m.x, m.y, item);
        bool down = m.message == 0x201 || m.message == 0x204, up = m.message == 0x202 || m.message == 0x205;
        if (k >= 0) {
            size_t lv = static_cast<size_t>(k);
            Level& l = levels[lv];
            bool moved = m.x != mx || m.y != my;
            if (item >= 0 && (moved || down || up) && l.sel != item) {
                if (levels.size() > lv + 1) close_to(lv + 1);
                select(levels[lv], item, true);
                open_at = now_ms() + 300;
            }
            if (lv < levels.size() && item >= 0) {
                Menu* menu = menu_of(levels[lv].menu);
                bool sub = menu && item < static_cast<i32>(menu->items.size()) && menu->items[static_cast<size_t>(item)].sub;
                if ((down && sub) || (up && !(m.message == 0x205 && !(flags & 2)))) choose(lv, false);
            }
            if (item < 0 && lv < levels.size() && levels[lv].arrows && (down || moved))
                scroll_by(levels[lv], m.y < view_rect(levels[lv]).top ? -dp(kRow) : dp(kRow));
        } else if (i32 b = bar_at(m.x, m.y); b >= 0) {
            if (down) {
                if (b == bar_sel && !levels.empty()) done = true;
                else bar_open(b, false);
            } else if (b != bar_sel && !levels.empty()) {
                bar_open(b, false);
            }
        } else if (down) {
            press_outside(m);
        } else if (!levels.empty() && levels.back().sel >= 0 && !up) {
            Menu* menu = menu_of(levels.back().menu);
            if (menu) select(levels.back(), -1, true);
        }
        mx = m.x;
        my = m.y;
    }

    void letter(char16_t ch) {
        if (ch >= u'a' && ch <= u'z') ch = static_cast<char16_t>(ch - 32);
        Window* w = own();
        Menu* m = levels.empty() ? (w && bar ? menu_of(w->menu) : nullptr) : menu_of(levels.back().menu);
        if (!m) return;
        i32 from = levels.empty() ? bar_sel : levels.back().sel, n = static_cast<i32>(m->items.size()), hit = -1, count = 0;
        for (i32 k = 1; k <= n; ++k) {
            i32 i = (from + k + n) % n;
            const MenuItem& x = m->items[static_cast<size_t>(i)];
            if (x.separator()) continue;
            char16_t mn = item_mnemonic(x);
            if (mn == ch) {
                if (hit < 0) hit = i;
                ++count;
            }
        }
        if (hit < 0) {
            u64 r = tell(0x120 /*WM_MENUCHAR*/, ch | (u64(levels.empty() ? 0 : 0x10) << 16), m->h);
            u32 what = static_cast<u32>(r >> 16 & 0xFFFF);
            if (what == 1) done = true;
            if (what < 2) return;
            hit = static_cast<i32>(r & 0xFFFF);
            count = what == 2 ? 1 : 2;
        }
        if (levels.empty()) {
            bar_open(hit, true);
            command_on_bar();
            return;
        }
        select(levels.back(), hit, false);
        if (count == 1) choose(levels.size() - 1, true);
    }

    // An item of the bar itself without a popup is a command.
    void command_on_bar() {
        Window* w = own();
        Menu* m = w ? menu_of(w->menu) : nullptr;
        if (!m || bar_sel < 0 || bar_sel >= static_cast<i32>(m->items.size())) return;
        const MenuItem& x = m->items[static_cast<size_t>(bar_sel)];
        if (x.sub || (x.state & MFS_GRAYED)) return;
        command = x.id;
        command_menu = m->h;
        command_index = bar_sel;
        done = true;
    }

    void bar_move(i32 d) {
        Window* w = own();
        Menu* m = w ? menu_of(w->menu) : nullptr;
        if (!m || m->items.empty()) return;
        i32 n = static_cast<i32>(m->items.size()), i = bar_sel;
        for (i32 k = 0; k < n; ++k) {
            i = (i + d + n) % n;
            if (!m->items[static_cast<size_t>(i)].separator()) break;
        }
        if (levels.empty()) bar_select(i);
        else bar_open(i, true);
    }

    void key(u32 vk) {
        if (vk == 0x12 || vk == 0x79) {  // Alt, F10
            done = true;
            return;
        }
        if (rtl && (vk == 0x25 || vk == 0x27)) vk ^= 2;  // the arrows are about sides
        if (levels.empty()) {
            switch (vk) {
            case 0x1B: done = true; return;
            case 0x25: bar_move(-1); return;
            case 0x27: bar_move(1); return;
            case 0x0D: case 0x28: case 0x26: bar_open(bar_sel, true); command_on_bar(); return;
            }
        } else {
            size_t top = levels.size() - 1;
            Level& l = levels[top];
            switch (vk) {
            case 0x26: close_to(top + 1); select(l, step(l, l.sel < 0 ? 0 : l.sel, -1), false); return;
            case 0x28: select(l, step(l, l.sel, 1), false); return;
            case 0x24: select(l, step(l, -1, 1), false); return;
            case 0x23: select(l, step(l, 0, -1), false); return;
            case 0x0D: choose(top, true); return;
            case 0x1B:
                if (top == 0 && !bar) done = true;
                else close_to(top);
                return;
            case 0x25:
                if (top > 0) close_to(top);
                else if (bar) bar_move(-1);
                return;
            case 0x27: {
                Menu* m = menu_of(l.menu);
                if (m && l.sel >= 0 && l.sel < static_cast<i32>(m->items.size()) && m->items[static_cast<size_t>(l.sel)].sub &&
                    !(m->items[static_cast<size_t>(l.sel)].state & MFS_GRAYED))
                    choose(top, true);
                else if (bar) bar_move(1);
                return;
            }
            }
        }
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) letter(static_cast<char16_t>(vk));
    }

    void run() {
        Input& in = input_state();
        in.menu_ended = false;
        while (!done && own() && !in.menu_ended && q.capture == owner) {
            Msg m;
            if (!next_message(c, q, 0, 0, 0, true, m)) {
                if (open_at && now_ms() >= open_at && !levels.empty()) {
                    open_at = 0;
                    // The popup under the pointer opens what it points at.
                    i32 item, k = level_at(mx, my, item);
                    if (k >= 0 && item >= 0 && levels[static_cast<size_t>(k)].sel == item) {
                        Menu* menu = menu_of(levels[static_cast<size_t>(k)].menu);
                        if (menu && item < static_cast<i32>(menu->items.size()) && menu->items[static_cast<size_t>(item)].sub)
                            choose(static_cast<size_t>(k), false);
                    }
                    continue;
                }
                wait_for_message(q, open_at ? 50 : 500);
                continue;
            }
            if (hooked(c, WH_MSGFILTER) || hooked(c, WH_SYSMSGFILTER)) {
                u64 shown[6];
                write_msg(reinterpret_cast<u64>(shown), m);
                if (call_message_filter(c, 2 /*MSGF_MENU*/, reinterpret_cast<u64>(shown))) continue;
            }
            if (m.message == 0x12 /*WM_QUIT*/) {
                post_quit(c, static_cast<i32>(m.wParam));
                break;
            }
            if (m.message >= 0x200 && m.message <= 0x20A) {
                if (m.message == 0x20A) {
                    if (!levels.empty()) scroll_by(levels.back(), -static_cast<i16>(m.wParam >> 16) * dp(kRow) * 3 / 120);
                } else {
                    mouse(m);
                }
            } else if (m.message == 0x100 || m.message == 0x104) {
                key(static_cast<u32>(m.wParam));
            } else if (m.message == 0x102 || m.message == 0x106) {
                if (m.wParam > 0x20) letter(static_cast<char16_t>(m.wParam));
            } else if (m.message == 0x101 || m.message == 0x105) {
            } else {
                dispatch(c, m);
            }
        }
        close_to(0);
        if (bar) bar_unselect(c, own());
        if (q.capture == owner) change_capture(c, q, 0);
        q.menu_owner = 0;
    }
};

// Sends what was chosen the way the menu asks for it.
void deliver(Tracker& t, u64 root) {
    Window* w = t.own();
    if (!w || !t.command_menu) return;
    Menu* m = menu_of(root);
    if (t.system) {
        i32 x, y;
        cursor_pos(x, y);
        post_message(w, 0x112 /*WM_SYSCOMMAND*/, t.command, u64(u32(x) & 0xFFFF) | (u64(u32(y) & 0xFFFF) << 16));
    } else if (m && (m->style & 0x08000000 /*MNS_NOTIFYBYPOS*/)) {
        post_message(w, 0x126 /*WM_MENUCOMMAND*/, static_cast<u64>(t.command_index), t.command_menu);
    } else {
        post_message(w, 0x111 /*WM_COMMAND*/, t.command, 0);
    }
}

}  // namespace

bool menu_ground(Painter& p, const Menu& m, const Rect& r, u32& ink, u32& gray, u32& hot) {
    if (!brush_of(m)) return false;
    const Look& look = look_of(m, false);
    paint_back(p, m, look, r);
    ink = look.ink, gray = look.gray, hot = look.hot;
    return true;
}

u64 track_popup(Call& c, u64 hmenu, u32 flags, i32 x, i32 y, Window* owner, const Rect* exclude) {
    if (!menu_of(hmenu) || !owner) return 0;
    Queue& q = queue_of(w32(c).tid);
    if (q.menu_owner) {
        set_last_error(c, 1446);  // ERROR_POPUP_ALREADY_ACTIVE
        return 0;
    }
    Tracker t{c, q, owner->hwnd};
    t.flags = flags;
    t.system = menu_of(hmenu)->system != 0;
    t.rtl = (flags & TPM_LAYOUTRTL) || mirrored(owner);
    q.menu_owner = t.owner;
    change_capture(c, q, t.owner);
    if (t.notify()) {
        t.tell(0x211 /*WM_ENTERMENULOOP*/, 1, 0);
        t.tell(0x116 /*WM_INITMENU*/, hmenu, 0);
    }
    Rect at{x, y, x, y};
    if (exclude && !exclude->empty()) at = Rect{x, exclude->top, x, exclude->bottom};
    cursor_pos(t.mx, t.my);
    bool shown = t.open(hmenu, at, true, flags, 0);
    if (shown) t.run();
    else {
        if (q.capture == t.owner) change_capture(c, q, 0);
        q.menu_owner = 0;
    }
    if (t.notify()) {
        t.tell(0x11F, 0xFFFF0000, 0);
        t.tell(0x212 /*WM_EXITMENULOOP*/, 1, 0);
    }
    if (flags & TPM_RETURNCMD) return t.command;
    if (shown) deliver(t, hmenu);
    return shown;
}

void track_menu_bar(Call& c, Window* w, bool mouse, i32 x, i32 y, u32 key) {
    Queue& q = queue_of(w->tid);
    Menu* m = menu_of(w->menu);
    if (key == ' ' || !m || m->items.empty()) {  // the system menu
        if (!(w->style() & WS_SYSMENU) || (mouse && !key) || (key && key != ' ')) return;
        Rect r = w->rect();
        i32 b = frame_width(w);
        track_popup(c, system_menu(c, w), 0, mirrored(w) ? r.right - b : std::max(r.left + b, 0), r.top + b + dp(22), w, nullptr);
        return;
    }
    if (q.menu_owner || (w->style() & WS_MINIMIZE)) return;
    Tracker t{c, q, w->hwnd};
    t.bar = true;
    t.rtl = mirrored(w);
    q.menu_owner = t.owner;
    u64 root = m->h;
    change_capture(c, q, t.owner);
    t.tell(0x211, 0, 0);
    t.tell(0x116, root, 0);
    if (t.own() && menu_of(w->menu)) {
        Rect bar = menu_bar_rect(w);
        menu_bar_layout(w, menu_of(w->menu), bar.left - w->rect().left, bar.top - w->rect().top, bar.right - w->rect().left);
        cursor_pos(t.mx, t.my);
        if (mouse) {
            i32 i = t.bar_at(x, y);
            if (i >= 0) {
                t.bar_open(i, false);
                t.command_on_bar();
            } else {
                t.done = true;
            }
        } else if (key) {
            t.letter(static_cast<char16_t>(key));
            if (t.bar_sel < 0) t.done = true;
        } else {
            t.bar_select(0);
            t.menu_select(menu_of(w->menu), 0, false);
        }
    }
    t.run();
    t.tell(0x11F, 0xFFFF0000, 0);
    t.tell(0x212, 0, 0);
    deliver(t, root);
}

// NtUserTrackPopupMenuEx(hmenu, flags, x, y, hwnd, TPMPARAMS* {cbSize, rcExclude})
NTSYS(NtUserTrackPopupMenuEx) {
    Rect ex;
    if (c.arg(5)) ex = *gp<Rect>(c.arg(5) + 4);
    return track_popup(c, c.arg(0), c.arg32(1), static_cast<i32>(c.arg32(2)), static_cast<i32>(c.arg32(3)),
                       window(c.arg(4)), c.arg(5) ? &ex : nullptr);
}

// The menu's loop ends when it runs again. A message box or a dialog keeps it from that, so what is seen of the menu goes now.
void cancel_menu(Call& c, Window* owner) {
    input_state().menu_ended = true;
    std::vector<u64> popups;
    for (Window* w = desktop()->first_child(); w; w = w->next())
        if (w->tid == owner->tid && w->server_proc && w->visible()) popups.push_back(w->hwnd);
    for (u64 popup : popups) show_window(c, window(popup), 0 /*SW_HIDE*/);
    bar_unselect(c, window(owner->hwnd));
}

NTSYS(NtUserEndMenu) {
    input_state().menu_ended = true;
    return 1;
}

}  // namespace pn::win32k
