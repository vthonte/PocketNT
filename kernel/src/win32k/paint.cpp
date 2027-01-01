// Painting: visible regions, update areas, WM_PAINT, scrolling, and the window frame.
#include <algorithm>
#include <cstring>

#include "../boot.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "window.hpp"

namespace pn::win32k {

Rects visible_region(Window* w, bool whole, bool clip_children, bool clip_siblings) {
    Rects v;
    if (!w || !really_visible(w)) return v;
    Rect r = whole ? w->rect() : intersect(w->client(), w->rect());
    Window* desk = desktop();
    for (Window* p = w->parent(); p && p != desk; p = p->parent()) r = intersect(r, p->client());
    if (r.empty()) return v;
    v.push_back(r);
    auto shown = [](Window* k) { return k->visible() && !k->destroying && !(k->exstyle() & WS_EX_TRANSPARENT) && !k->layer(); };
    if (clip_children)
        for (Window* k = w->first_child(); k; k = k->next())
            if (shown(k)) subtract(v, k->rect());
    // Siblings above it, and above the windows it is in. A top-level window has its own surface, and so has a layer.
    for (Window* k = w; !k->layer() && k->parent() && k->parent() != desk; k = k->parent()) {
        if (!(k->style() & WS_CLIPSIBLINGS) || (k == w && !clip_siblings)) continue;
        for (Window* o = k->prev(); o; o = o->prev())
            if (shown(o)) subtract(v, o->rect());
    }
    return v;
}

void damage(const Rect& r0) {
    Rect r = intersect(r0, Rect{0, 0, screen_w(), screen_h()});  // views are no larger
    if (r.empty()) return;
    Display& s = display();
    bool first = s.dirty.empty();
    s.dirty = unite(s.dirty, r);
    if (first) s.ev.notify_all();
}

Rect shadow_bounds(Rect r) {
    const i32 d = dp(20), y = dp(5);
    return {r.left - d, r.top - d + y, r.right + d, r.bottom + d + y};
}

void damage(Window* w) {
    if (w && w->visible()) damage(w->top_level() ? shadow_bounds(w->rect()) : w->rect());
}

void invalidate(Window* w, const Rect* r, bool erase, bool children) {
    if (!w || w == desktop() || !w->tid) return;
    Rect area = r ? intersect(*r, w->rect()) : w->rect();
    if (area.empty() || !really_visible(w)) return;
    Rect cl = intersect(area, w->client());
    if (!cl.empty()) {
        w->set_update(unite(w->update, cl));
        w->erase = w->erase || erase;
    }
    // Any part outside the client area is frame.
    if (!r || area.left < w->client().left || area.top < w->client().top || area.right > w->client().right ||
        area.bottom > w->client().bottom)
        w->ncpaint = true;
    if (children)
        for (Window* k = w->first_child(); k; k = k->next())
            if (k->visible()) invalidate(k, &area, erase, true);
    Queue& q = queue_of(w->tid);
    q.paint_pending = true;
    q.notify(0x20 /*QS_PAINT*/);
}

void frame_changed(Window* w) {
    if (!w->tid) return;
    w->ncpaint = true;
    Queue& q = queue_of(w->tid);
    q.paint_pending = true;
    q.notify(0x20 /*QS_PAINT*/);
}

// A window that does not clip its children draws over them, so they have to be drawn after it.
void repaint_children(Window* w, const Rect& area) {
    if ((w->style() & WS_CLIPCHILDREN) || area.empty()) return;
    for (Window* k = w->first_child(); k; k = k->next())
        if (k->visible() && !intersect(area, k->rect()).empty()) invalidate(k, &area, true, true);
}

// w draws over the siblings below it that do not clip it. One of them whose ground was cleared ahead of its WM_PAINT, which is
// still to come, clears it again then.
void erase_siblings(Window* w, const Rect& area) {
    if (!w->child() || area.empty() || (w->exstyle() & WS_EX_TRANSPARENT)) return;
    for (Window* p = w->parent(); p; p = p->parent())
        if (p->exstyle() & WS_EX_COMPOSITED) return;  // the other way round there
    for (Window* k = w->next(); k; k = k->next())
        if (k->visible() && k->cleared && !(k->style() & WS_CLIPSIBLINGS) && !intersect(area, k->update).empty()) k->erase = true;
}

void paint_frame(Call& c, Window* w) {
    w->ncpaint = false;
    w->frame_ours = false;
    // Like DWM's, the frame does not depend on the program: themes leave it out where there is composition.
    if (!w->child()) draw_frame(w);
    menu_bar_by_program(c, w);
    if (w->dead) return;
    send_message(c, w, 0x85 /*WM_NCPAINT*/, 1, 0);
    if (!w->dead && !w->frame_ours) draw_scroll_bars(w);
}

Window* window_to_paint(Call& c, u32 tid) {
    for (;;) {
        Window* found = nullptr;
        each_descendant(desktop(), [&](Window* w) {
            if (found || w->tid != tid || w->destroying || w->server_proc) return;
            if ((!w->update.empty() || w->ncpaint || w->internal_paint) && really_visible(w)) found = w;
        });
        // A window whose only damage is its frame gets the frame drawn here, without WM_PAINT.
        if (!found || !found->update.empty() || found->internal_paint) return found;
        paint_frame(c, found);
    }
}

void update_now(Call& c, Window* w) {
    if (!w || w->dead) return;
    if (really_visible(w) && w->tid == w32(c).tid) {
        if (!w->update.empty() || w->internal_paint) {
            w->internal_paint = false;
            send_message(c, w, 0x0F /*WM_PAINT*/, 0, 0);
        }
        else if (w->ncpaint) {
            paint_frame(c, w);
        }
        if (w->dead) return;
    }
    std::vector<Window*> kids;
    for (Window* k = w->first_child(); k; k = k->next()) kids.push_back(k);
    for (Window* k : kids)
        if (!k->dead) update_now(c, k);
}

// Erases what is to be painted now and leaves the painting for WM_PAINT. Windows does so when a
// window is shown, moved or sized; dialogs that take WM_PAINT themselves rely on it.
void erase_now(Call& c, Window* w) {
    if (!w || w->dead || !w->visible()) return;
    if (w->erase && w->tid == w32(c).tid && really_visible(w)) {
        Rect u = intersect(w->update, w->client());
        if (!u.empty()) {
            repaint_children(w, u);
            u64 hdc = window_dc(w, false, &u);
            if (send_message(c, w, 0x14 /*WM_ERASEBKGND*/, hdc, 0)) w->erase = false, w->cleared = true;
            release_dc(hdc);
            if (w->dead) return;
        }
    }
    std::vector<Window*> kids;
    for (Window* k = w->first_child(); k; k = k->next()) kids.push_back(k);
    for (Window* k : kids)
        if (!k->dead) erase_now(c, k);
}

// The glyphs of the caption buttons, centred in b.
static void caption_glyph(Painter& p, const Rect& b, int kind, u32 px, bool optical_center) {
    const i32 n = dp(10), pen = std::max(1, dp(1)), x = (b.left + b.right) / 2 - n / 2, y = (b.top + b.bottom) / 2 - n / 2;
    auto box = [&](i32 l, i32 t, i32 n) {
        p.fill(Rect{l, t, l + n, t + pen}, px);
        p.fill(Rect{l, t + n - pen, l + n, t + n}, px);
        p.fill(Rect{l, t, l + pen, t + n}, px);
        p.fill(Rect{l + n - pen, t, l + n, t + n}, px);
    };
    if (kind == 0) {  // close
        for (i32 k = 0; k < pen; ++k) {
            p.line(x + k, y, x + n - pen + k, y + n - 1, px);
            p.line(x + n - pen + k, y, x + k, y + n - 1, px);
        }
    } else if (kind == 1) {  // maximize
        box(x, y, n);
    } else if (kind == 2) {  // restore
        const i32 by = dp(2);
        box(x, y + by, n - by);
        p.fill(Rect{x + by, y, x + n, y + pen}, px);
        p.fill(Rect{x + n - pen, y, x + n, y + n - by}, px);
        p.fill(Rect{x + n - by, y + n - by - pen, x + n, y + n - by}, px);
        p.fill(Rect{x + by, y, x + by + pen, y + by}, px);
    } else {  // minimize
        // Centre the actual stroke, not the top row of a multi-pixel pen.
        const i32 mid = optical_center ? b.top + (b.height() - pen) / 2 : y + n / 2;
        p.fill(Rect{x, mid, x + n, mid + pen}, px);
    }
}

// The buttons at the end of the caption, y0 being its top and x1 its right end. Returns where they begin.
static i32 caption_buttons(Painter& p, Window* w, i32 x1, i32 y0, i32 height, bool optical_center = false) {
    u32 style = w->style(), ex = w->exstyle(), ink = !w->nc_active ? 0x808080 : w->dark ? 0xFFFFFF : 0x000000;
    const u32 faint = w->dark ? 0x5A5A5A : 0xC0C0C0;
    if (!(style & WS_SYSMENU)) return x1;
    i32 bx = x1, bw = (style & WS_MINIMIZE) || (ex & WS_EX_TOOLWINDOW) ? dp(28) : dp(46);
    auto button = [&](u32 hit, int kind, u32 px) {
        bx -= bw;
        if (w->pressed == hit) {
            p.fill(Rect{bx, y0, bx + bw, y0 + height}, hit == 20 ? 0xC42B1C : w->dark ? 0x454545 : 0xE0E0E0);
            if (hit == 20) px = 0xFFFFFF;
        }
        caption_glyph(p, Rect{bx, y0, bx + bw, y0 + height}, kind, px, optical_center);
    };
    button(20, 0, ink);
    if (style & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX)) {
        button(9, (style & (WS_MAXIMIZE | WS_MINIMIZE)) ? 2 : 1, (style & WS_MAXIMIZEBOX) ? ink : faint);
        button(8, 3, (style & WS_MINIMIZEBOX) ? ink : faint);
    }
    return bx;
}

// The frame where it is extended into the client area, for the compositor to put behind the window.
void draw_glass(Painter& p, Window* w) {
    Rect r = w->rect();
    p.fill(r, w->dark ? 0x202020 : 0xFFFFFF);
    if (w->client().top > r.top || !(w->style() & WS_THICKFRAME)) return;
    u32 line = to_pixel(w->nc_active ? sys_color(13) : 0xAAAAAA);
    p.fill(Rect{r.left, r.top, r.right, r.top + 1}, line);
    p.fill(Rect{r.left, r.top, r.left + 1, r.bottom}, line);
    p.fill(Rect{r.right - 1, r.top, r.right, r.bottom}, line);
    p.fill(Rect{r.left, r.bottom - 1, r.right, r.bottom}, line);
    if (mirrored(w)) p.mirror(r);
    // Use the same visible sizing margin and hit bounds as a standard caption.
    const Rect close = in_frame(w, button_rect(w, 20));
    if (!close.empty()) {
        const bool floating = close.top == r.top + 1;
        caption_buttons(p, w, close.right, close.top, floating ? close.height() : dp(22), floating);
    }
    p.flip = false;
}

// The strips of the client area with the frame behind, in screen coordinates; and what frame there is
// beside the client area where that takes the caption's place.
Rects glass_region(Window* w) {
    const Rect r = w->rect(), cl = w->client();
    // The frame beside a client area that takes the caption's place is the compositor's, whatever the program does
    // about WM_NCPAINT: browsers fill it with black, which is transparent there.
    auto sides = [&](Rects& out) {
        for (const Rect& s : {Rect{r.left, r.top, cl.left, r.bottom}, Rect{cl.right, r.top, r.right, r.bottom}, Rect{cl.left, cl.bottom, cl.right, r.bottom}})
            if (!s.empty()) out.push_back(s);
    };
    Rects out;
    if (!w->glass) {
        const u32 framed = WS_CAPTION | WS_THICKFRAME;
        if ((w->style() & framed) == framed && !(w->style() & WS_MINIMIZE) && !w->child() && cl.top == r.top && !cl.empty()) sides(out);
        return out;
    }
    const Rect& m = w->glass_margins;
    if (m.left < 0 || m.top < 0 || m.right < 0 || m.bottom < 0) return {cl};
    for (const Rect& s : {Rect{cl.left, cl.top, cl.right, cl.top + m.top}, Rect{cl.left, cl.bottom - m.bottom, cl.right, cl.bottom},
                          Rect{cl.left, cl.top + m.top, cl.left + m.left, cl.bottom - m.bottom},
                          Rect{cl.right - m.right, cl.top + m.top, cl.right, cl.bottom - m.bottom}})
        if (Rect k = intersect(s, cl); !k.empty()) out.push_back(k);
    if (!out.empty() && m.top > 0 && cl.top == r.top) sides(out);
    return out;
}

// The title or the icon changed. A program that draws them itself, on the extended frame, does so again.
void redraw_title(Window* w) {
    if ((w->style() & WS_CAPTION) == WS_CAPTION) draw_frame(w);
    for (const Rect& g : glass_region(w)) invalidate(w, &g, false, false);
}

void draw_frame(Window* w) {
    if (!w || w == desktop() || w->dead || !really_visible(w)) return;
    const Rect r = w->rect(), cl = in_frame(w, w->client());  // laid out from the left; the painter turns it if need be
    u32 style = w->style(), ex = w->exstyle();
    if (w->server_proc) return;
    Painter p(w);
    if (!(style & WS_MINIMIZE)) subtract(p.d.clips, offset(w->client(), -p.d.top_x, -p.d.top_y));
    for (const Rect& g : glass_region(w)) damage(g);
    bool active = w->nc_active, top = !w->child();
    i32 x0 = r.left, y0 = r.top, x1 = r.right, y1 = r.bottom;
    auto frame = [&](i32 n, u32 px) {
        for (i32 i = 0; i < n; ++i) {
            p.fill(Rect{x0, y0, x1, y0 + 1}, px);
            p.fill(Rect{x0, y1 - 1, x1, y1}, px);
            p.fill(Rect{x0, y0, x0 + 1, y1}, px);
            p.fill(Rect{x1 - 1, y0, x1, y1}, px);
            ++x0; ++y0; --x1; --y1;
        }
    };
    u32 face = (style & WS_CAPTION) == WS_CAPTION ? (w->dark ? 0x202020 : 0xFFFFFF) : to_pixel(sys_color(15));
    if (style & WS_MINIMIZE) {
        frame(1, 0xAAAAAA);
    } else if ((style & (WS_THICKFRAME | WS_DLGFRAME | WS_BORDER)) || (ex & WS_EX_DLGMODALFRAME)) {
        // A one-pixel outline in the accent colour or grey, the rest of the frame face colour.
        frame(1, to_pixel(top ? (active ? sys_color(13) : 0xAAAAAA) : sys_color(6)));
        i32 rest = frame_width(w) - 1;
        if (rest > 0) frame(rest, face);
    }
    if ((style & WS_CAPTION) == WS_CAPTION) {
        // Include the top sizing margin in the visible title bar. The menu
        // and client still start at their original positions.
        const bool floating = top && !(style & (WS_MINIMIZE | WS_MAXIMIZE)) && !w->view_w && !w->layered && !w->has_shape;
        const i32 cap_top = floating ? r.top + 1 : y0;
        Rect cap{x0, cap_top, x1, (style & WS_MINIMIZE) ? y1 : y0 + dp(23)};
        bool small = (ex & WS_EX_TOOLWINDOW) != 0;
        p.fill(cap, w->dark ? (active ? 0x202020 : 0x2B2B2B) : floating ? (active ? 0xF3F4F6 : 0xF7F7F7) : 0xFFFFFF);
        const i32 content_y = y0 - (y0 - cap_top + 1) / 2;
        i32 bx = x1, tx = x0 + dp(8);
        u32 ink = !active ? 0x808080 : w->dark ? 0xFFFFFF : 0x000000;
        if (style & WS_SYSMENU) {
            if (!small && !(ex & WS_EX_DLGMODALFRAME)) {
                u64 icon = w->icon_small ? w->icon_small : w->icon ? w->icon : w->cls->icon_small ? w->cls->icon_small : w->cls->icon;
                const i32 icon_x = x0 + dp(floating ? 8 : 6);
                Rect ir = offset(p.place(Rect{icon_x, content_y + dp(3), icon_x + dp(16), content_y + dp(19)}), -p.d.top_x, -p.d.top_y);
                if (!draw_icon(p.d, icon, ir.left, ir.top, dp(16), dp(16))) {
                    p.fill(Rect{icon_x, content_y + dp(4), icon_x + dp(15), content_y + dp(18)}, to_pixel(sys_color(13)));
                    p.fill(Rect{icon_x + dp(1), content_y + dp(7), icon_x + dp(14), content_y + dp(17)}, 0xFFFFFF);
                }
                tx = x0 + dp(floating ? 30 : 28);
            }
            bx = caption_buttons(p, w, x1, cap_top, floating ? cap.height() : dp(22), floating);
        }
        // Segoe UI is drawn from its ascent. Its visible ink sits about one DIP
        // below centre; shift the text, not the caption or its hit targets.
        const i32 text_y = content_y + dp(floating ? 3 : 4);
        p.text(Rect{tx, cap_top, bx - dp(4), cap.bottom}, tx, text_y, w->title(), ink);
        y0 += dp(23);
    }
    if (style & WS_MINIMIZE) return;
    // The menu bar of a top-level window.
    if (top && w->menu) {
        Rect bar{x0, y0, x1, std::min(y0 + menu_bar_height(w), cl.top)};
        if (!bar.empty() && !w->bar_own) menu_bar_paint(p, w, bar);
        y0 = bar.bottom;
    }
    bool vs = style & WS_VSCROLL, hs = style & WS_HSCROLL;
    if (ex & (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)) {
        i32 n = ((ex & WS_EX_CLIENTEDGE) ? 2 : 0) + ((ex & WS_EX_STATICEDGE) ? 1 : 0);
        const bool left = (ex & 0x4000 /*WS_EX_LEFTSCROLLBAR*/) != 0;  // as laid out here
        Rect e{cl.left - n - (vs && left ? dp(17) : 0), cl.top - n, cl.right + n + (vs && !left ? dp(17) : 0), cl.bottom + n + (hs ? dp(17) : 0)};
        x0 = e.left; y0 = e.top; x1 = e.right; y1 = e.bottom;
        frame(1, 0x7A7A7A);
        if (n > 1) frame(n - 1, 0xFFFFFF);
    }
    if (vs) draw_scroll_bar(p, w, 1, scroll_bar_rect(w, 1));
    if (hs) draw_scroll_bar(p, w, 0, scroll_bar_rect(w, 0));
    if (vs && hs) {
        const Rect v = in_frame(w, scroll_bar_rect(w, 1));
        p.fill(Rect{v.left, cl.bottom, v.right, cl.bottom + dp(17)}, 0xF0F0F0);
    }
}

// ---- services -----------------------------------------------------------------------------

static Rect client_to_screen(Window* w, const Rect& r) { return from_client(w, r); }

// NtUserInvalidateRect(hwnd, RECT*, bErase)
NTSYS(NtUserInvalidateRect) {
    Window* w = c.arg(0) ? window(c.arg(0)) : nullptr;
    if (!w) {  // the whole screen
        for (Window* k = desktop()->first_child(); k; k = k->next()) invalidate(k, nullptr, true, true);
        return 1;
    }
    if (u64 p = c.arg(1)) {
        Rect r = client_to_screen(w, *gp<Rect>(p));
        r = intersect(r, w->client());
        invalidate(w, &r, c.arg32(2) != 0, (w->style() & WS_CLIPCHILDREN) == 0);
    } else {
        Rect r = w->client();
        invalidate(w, &r, c.arg32(2) != 0, (w->style() & WS_CLIPCHILDREN) == 0);
    }
    return 1;
}

// NtUserInvalidateRgn(hwnd, hrgn, bErase)
NTSYS(NtUserInvalidateRgn) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Rect r = w->client();
    invalidate(w, &r, c.arg32(2) != 0, true);
    return 1;
}

// NtUserValidateRect(hwnd, RECT*)
NTSYS(NtUserValidateRect) {
    Window* w = window(c.arg(0));
    if (!w) return 1;
    if (!c.arg(1)) w->set_update(Rect{});
    else {
        Rect r = client_to_screen(w, *gp<Rect>(c.arg(1)));
        Rect i = intersect(r, w->update);
        if (i.left == w->update.left && i.top == w->update.top && i.right == w->update.right &&
            i.bottom == w->update.bottom)
            w->set_update(Rect{});
    }
    if (w->update.empty()) w->erase = false;
    return 1;
}

// NtUserRedrawWindow(hwnd, RECT*, hrgn, flags)
NTSYS(NtUserRedrawWindow) {
    Window* w = c.arg(0) ? window(c.arg(0)) : desktop();
    if (!w) return 0;
    u32 fl = c.arg32(3);
    constexpr u32 RDW_INVALIDATE = 1, RDW_INTERNALPAINT = 2, RDW_ERASE = 4, RDW_NOINTERNALPAINT = 0x10, RDW_VALIDATE = 8, RDW_NOCHILDREN = 0x40, RDW_ALLCHILDREN = 0x80,
                  RDW_UPDATENOW = 0x100, RDW_ERASENOW = 0x200, RDW_FRAME = 0x400, RDW_NOFRAME = 0x800;
    if (w == desktop()) {
        if (fl & RDW_INVALIDATE)
            for (Window* k = w->first_child(); k; k = k->next()) invalidate(k, nullptr, true, true);
        return 1;
    }
    if (fl & RDW_INVALIDATE) {
        Rect r = (fl & RDW_FRAME) ? w->rect() : w->client();
        if (c.arg(1)) r = client_to_screen(w, *gp<Rect>(c.arg(1)));
        else if (auto rg = get_region(c.arg(2))) r = client_to_screen(w, bounds(rg->rects));
        invalidate(w, &r, (fl & RDW_ERASE) != 0,
                   (fl & RDW_ALLCHILDREN) || (!(w->style() & WS_CLIPCHILDREN) && !(fl & RDW_NOCHILDREN)));
        if ((fl & RDW_FRAME) && really_visible(w)) w->ncpaint = true;
    }
    if (fl & RDW_VALIDATE) {
        w->set_update(Rect{});
        w->erase = false;
        if (fl & RDW_NOFRAME) w->ncpaint = false;
    }
    if (fl & RDW_NOINTERNALPAINT) w->internal_paint = false;
    if (fl & RDW_INTERNALPAINT) {  // programs that draw frame by frame ask for the next one like this
        w->internal_paint = true;
        Queue& q = queue_of(w->tid);
        q.paint_pending = true;
        q.notify(0x20 /*QS_PAINT*/);
    }
    if (fl & RDW_UPDATENOW) update_now(c, w);
    else if (fl & RDW_ERASENOW) erase_now(c, w);
    return 1;
}

NTSYS(NtUserUpdateWindow) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    update_now(c, w);
    return 1;
}

NTSYS(NtUserValidateRgn) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    w->set_update(Rect{});
    w->erase = false;
    return 1;
}

// NtUserGetUpdateRect(hwnd, RECT*, bErase)
NTSYS(NtUserGetUpdateRect) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Rect u = intersect(w->update, w->client());
    if (u64 p = c.arg(1)) *gp<Rect>(p) = u.empty() ? Rect{} : to_client(w, u);
    if (c.arg32(2) && w->erase && !u.empty()) {
        u64 hdc = window_dc(w, false, &u);
        if (send_message(c, w, 0x14, hdc, 0)) w->erase = false;
        release_dc(hdc);
    }
    return !u.empty();
}

// NtUserGetUpdateRgn(hwnd, hrgn, bErase) -> region type
NTSYS(NtUserGetUpdateRgn) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Rect u = intersect(w->update, w->client());
    if (auto rg = get_region(c.arg(1))) {
        rg->rects.clear();
        if (!u.empty()) rg->rects.push_back(to_client(w, u));
        region_changed(*rg);
    }
    return u.empty() ? 1 /*NULLREGION*/ : 2 /*SIMPLEREGION*/;
}

// ---- scrolling ----------------------------------------------------------------------------

// Moves the pixels of `area` (screen coordinates) that w shows; returns what is to be drawn
// anew: the area the source did not cover. Windows inside w stay as they are if they do not move along (clip_children):
// the header of a list is no part of what the list scrolls.
static Rects scroll_bits(Window* w, i32 dx, i32 dy, const Rect& area, const Rect& clip, bool clip_children) {
    Rect to = intersect(intersect(offset(area, dx, dy), clip), w->client());
    Rects vis = visible_region(w, false, clip_children);
    Rects fresh = intersect_with(vis, intersect(intersect(area, clip), w->client()));
    // Only what is wholly visible, source and destination, can be copied.
    Rects ok = intersect_all(intersect_with(vis, to), shifted(vis, dx, dy));
    Window* t = w->canvas();
    ensure_surface(t);
    i32 ox = t->rect().left, oy = t->rect().top;
    if (!ok.empty() && !t->own_picture) {
        const Rect all{ox, oy, ox + t->surf_w, oy + t->surf_h}, b = intersect(intersect(bounds(ok), all), offset(all, dx, dy));
        // In place: first the rows, and in a row the parts, that nothing is still to be read from.
        std::sort(ok.begin(), ok.end(), [&](const Rect& p, const Rect& q) { return dx > 0 ? p.left > q.left : p.left < q.left; });
        for (i32 i = 0; i < b.height(); ++i) {
            const i32 y = dy > 0 ? b.bottom - 1 - i : b.top + i;
            u32* row = t->surf + ptrdiff_t(y - oy) * t->surf_w - ox;
            for (const Rect& r0 : ok)
                if (const Rect r = intersect(r0, b); y >= r.top && y < r.bottom)
                    std::memmove(row + r.left, row - ptrdiff_t(dy) * t->surf_w + r.left - dx, size_t(r.width()) * 4);
        }
        damage(b);
    }
    for (const Rect& r : intersect_with(vis, to)) add(fresh, r);
    for (const Rect& r : ok) subtract(fresh, r);
    return fresh;
}

static void give_update(u64 hrgn, u64 prect, const Rects& fresh, Window* w) {  // of w's client area, or of a DC as it is
    Rects local = fresh;
    if (w)
        for (Rect& r : local) r = to_client(w, r);
    if (auto rg = get_region(hrgn)) {
        rg->rects = local;
        region_changed(*rg);
    }
    if (prect) *gp<Rect>(prect) = bounds(local);
}

// Nobody is to see a window that is not yet painted: one that has scrolled, where what came free shows what was there before, or one
// that clears its ground first. A program that takes longer is not waited for the next time.
void await_paint(Window* w) {
    constexpr u64 kPaintTime = 20;
    const u64 now = now_ms();
    if (!w->paint_by) w->paint_by = now + kPaintTime;
    if (w->paints_late || now >= w->paint_by) return;
    Display& s = display();
    if (!s.scroll_by) s.scroll_by = now + kPaintTime;  // not later for one that scrolls on and on
    s.not_before = std::max(s.not_before, s.scroll_by);
}

static void scrolled(Window* w, const Rects& fresh) {
    if (!fresh.empty()) await_paint(w);
}

// A part of w may have been painted last: whether that, or what it is in, is whole again.
void painted(Window* w) {
    // The shell hosts the navigation band one border below its container's
    // top. The host erases this exposed strip with the light window brush.
    if (w && w->cls && w->cls->name == u"WorkerW" && w->child() && w->top()->dark && really_visible(w)) {
        const Rect host = w->client();
        for (Window* band = w->first_child(); band; band = band->next()) {
            if (!band->visible() || !band->cls || band->cls->name != u"ReBarWindow32") continue;
            const Rect b = band->rect();
            if (b.top > host.top && b.top <= host.top + dp(1) && b.bottom >= host.bottom)
                Painter(w, false).fill(intersect(host, Rect{b.left, host.top, b.right, b.top}), 0x202020);
        }
    }
    for (; w && w != desktop(); w = w->parent()) {
        if (!w->paint_by) continue;
        bool whole = !w->painting && w->update.empty();
        each_descendant(w, [&](Window* k) { whole = whole && !k->painting && k->update.empty(); });
        if (!whole) return;
        w->paints_late = now_ms() > w->paint_by;
        w->paint_by = 0;
        Display& s = display();
        if (!s.scroll_by || s.not_before != s.scroll_by) continue;
        s.not_before = 0;
        s.ev.notify_all();
    }
}

// NtUserScrollWindowEx(hwnd, dx, dy, RECT* scroll, RECT* clip, hrgnUpdate, RECT* update, flags)
NTSYS(NtUserScrollWindowEx) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    i32 dx = static_cast<i32>(c.arg32(1)), dy = static_cast<i32>(c.arg32(2));
    if (mirrored(w)) dx = -dx;
    Rect cl = w->client();
    Rect area = c.arg(3) ? from_client(w, *gp<Rect>(c.arg(3))) : cl;
    Rect clip = c.arg(4) ? from_client(w, *gp<Rect>(c.arg(4))) : cl;
    u32 fl = c.arg32(7);
    if (!really_visible(w)) return 1;
    // What was waiting to be painted moves along.
    if (!w->update.empty()) w->set_update(intersect(unite(w->update, offset(w->update, dx, dy)), cl));
    const bool children_too = fl & 1 /*SW_SCROLLCHILDREN*/;
    Rects fresh = scroll_bits(w, dx, dy, area, clip, !children_too);
    if (children_too) {
        std::vector<Window*> kids;
        for (Window* k = w->first_child(); k; k = k->next())
            if (!c.arg(3) || !intersect(k->rect(), area).empty()) kids.push_back(k);
        for (Window* k : kids) {
            offset_window(k, dx, dy);
            ++layout_generation();
            const Rect r = to_client(w, k->rect());
            post_message(k, 0x03 /*WM_MOVE*/, 0, u64(u32(r.left) & 0xFFFF) | (u64(u32(r.top) & 0xFFFF) << 16));
        }
    }
    give_update(c.arg(5), c.arg(6), fresh, w);
    if (fl & 6 /*SW_INVALIDATE | SW_ERASE*/)
        for (const Rect& r : fresh) invalidate(w, &r, (fl & 4) != 0, true);
    scrolled(w, fresh);
    return fresh.empty() ? 1 : fresh.size() == 1 ? 2 : 3;
}

// NtUserScrollDC(hdc, dx, dy, RECT* scroll, RECT* clip, hrgnUpdate, RECT* update)
NTSYS(NtUserScrollDC) {
    auto d = dc_get(c.arg(0));
    if (!d) return 0;
    Window* w = d->hwnd ? window(d->hwnd) : nullptr;
    i32 dx = static_cast<i32>(c.arg32(1)), dy = static_cast<i32>(c.arg32(2));
    if (!w || w == desktop()) {
        // A picture in memory. Who scrolls it asks what to draw anew too: the console draws all it shows there first.
        Rect all = from_surface(*d, dc_bounds(*d));
        Rect clip = c.arg(4) ? intersect(*gp<Rect>(c.arg(4)), all) : all;
        Rect area = c.arg(3) ? *gp<Rect>(c.arg(3)) : all;
        Rect to = intersect(offset(area, dx, dy), clip), ok = intersect(to, offset(all, dx, dy));
        if (!ok.empty())
            blit(*d, ok.left, ok.top, ok.width(), ok.height(), d.get(), ok.left - dx, ok.top - dy, ok.width(), ok.height(), 0xCC0020);
        Rects fresh;
        add(fresh, intersect(area, clip));
        add(fresh, to);
        subtract(fresh, ok);
        give_update(c.arg(5), c.arg(6), fresh, nullptr);
        return 1;
    }
    Rect cl = w->client();
    Rect area = c.arg(3) ? from_client(w, *gp<Rect>(c.arg(3))) : cl;
    Rect clip = c.arg(4) ? from_client(w, *gp<Rect>(c.arg(4))) : cl;
    const Rects fresh = scroll_bits(w, mirrored(w) ? -dx : dx, dy, area, clip, d->clip_children);
    give_update(c.arg(5), c.arg(6), fresh, w);
    d->drew = false;
    scrolled(w, fresh);
    return 1;
}

}  // namespace pn::win32k
