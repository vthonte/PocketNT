// Programs in windows of their own: the display can show single windows apart from the desktop
// (host.cpp), each in a view that the window then fills. And the screen, whose size may change.
//
// Only one side takes input at a time, the desktop or one view: Display::front says which. Windows
// of the others are not in its way, though all share the coordinates of one screen.
#include <algorithm>

#include "../boot.hpp"
#include "../log.hpp"
#include "../nls.hpp"
#include "draw.hpp"
#include "host.hpp"
#include "window.hpp"

namespace pn::win32k {

i32 screen_w() { return display().w; }
i32 screen_h() { return display().h; }
u32 system_dpi() { return display().dpi; }
i32 dp(i32 v) {
    const i32 dpi = static_cast<i32>(display().dpi);
    return dpi == 96 ? v : (v * dpi + (v < 0 ? -48 : 48)) / 96;
}

// ---- the size of the screen ---------------------------------------------------------------

namespace {

// The desktop's own picture, until a program paints it: a plain blue, a little darker towards the bottom.
void paint_background(i32 w, i32 h) {
    Display& d = display();
    const u64 size = u64(w) * u64(h) * 4;
    if (size > d.background_size) {  // the old one stays: a program may be drawing on it
        d.background = shm_alloc(size);
        d.background_size = size;
    }
    for (i32 y = 0; y < h; ++y) {
        u32 k = static_cast<u32>(y * 40 / h);
        std::fill_n(gp<u32>(d.background) + size_t(y) * w, w, 0x000A3A8A - 0x000100 * (k / 2) - k);
    }
}

}  // namespace

void display_init(int w, int h) {
    display().w = w;
    display().h = h;
    display().dpi = g_config.dpi;
    paint_background(w, h);
    display().dirty = Rect{0, 0, w, h};
}

void resize_screen(i32 w, i32 h, u32 dpi) {
    Display& d = display();
    const bool resized = w != d.w || h != d.h;
    const u32 before = system_dpi();
    const bool scaled = dpi && dpi != before;
    if (!resized && !scaled) return;
    if (scaled) d.dpi = dpi;
    const Rect old{0, 0, d.w, d.h};
    d.w = w;
    d.h = h;
    if (resized) paint_background(w, h);
    d.dirty = Rect{0, 0, w, h};
    if (!session_has(SLOT_SHARED) || !session_has(SLOT_WINDOWS) || !session_has(SLOT_QUEUES)) return;
    // What the taskbar takes stays as wide.
    Rect& work = work_area();
    const Rect took{work.left, work.top, old.right - work.right, old.bottom - work.bottom};
    screen_in_monitor();
    work_area() = Rect{took.left, took.top, w - took.right, h - took.bottom};
    if (scaled) {
        fill_server_metrics(server_info());
        update_window_dpi();
    } else {
        fill_screen_metrics(server_info());
    }
    desktop()->rect() = desktop()->client() = Rect{0, 0, w, h};
    set_cursor_pos(input_state().x, input_state().y);
    ++layout_generation();
    for (Window* k = desktop()->first_child(); k; k = k->next()) {
        if (k->server_proc) continue;
        if (scaled && !k->previous_dpi) k->previous_dpi = before;
        // Nobody is to see the taskbar, Start and the like as they were on the old screen, or with a part that is still blank: the next
        // picture comes when their thread has nothing left to do. One that is stuck does not stop it for long.
        if (k->visible() && k->cls && str(k->cls->name) == u"Shell_TrayWnd")
            if (Queue* q = find_queue(k->tid); q && !q->arranges) q->arranges = true, d.not_before = now_ms() + 200;
        fit_later(k);
        if (scaled) post_message(k, 0x1A /*WM_SETTINGCHANGE*/, 0, 0);
        post_message(k, 0x7E /*WM_DISPLAYCHANGE*/, d.mode_bits, u64(u32(w & 0xFFFF) | u32(h) << 16));
    }
}

// Programs may ask for a smaller screen, as older games do, which know a few sizes and draw nothing else. The screen then has
// that size, and who shows it (the app) enlarges the picture as it does any that is smaller than its view.
std::vector<ScreenMode> screen_modes() {
    const Display& d = display();
    const i32 w = d.mode_pid ? d.own_w : d.w, h = d.mode_pid ? d.own_h : d.h;
    std::vector<ScreenMode> out;
    for (auto [mw, mh] : {std::pair{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 1024}, {1366, 768}, {1600, 900}, {1920, 1080}}) {
        // The first three always: there are programs that go no lower, and the picture can also be made smaller.
        if ((mw > 1024 && (mw > w || mh > h)) || (mw == w && mh == h)) continue;
        for (u32 bits : {8u, 16u, 32u}) out.push_back({mw, mh, bits});
    }
    for (u32 bits : {8u, 16u, 32u}) out.push_back({w, h, bits});
    return out;
}

static void leave_mode() {
    Display& d = display();
    if (!d.mode_pid) return;
    d.mode_pid = 0;
    d.mode_bits = 32;
    resize_screen(d.own_w, d.own_h);
}

bool set_screen_mode(const ScreenMode* mode) {
    Display& d = display();
    if (!mode) return leave_mode(), true;
    const auto all = screen_modes();
    if (std::none_of(all.begin(), all.end(), [&](auto& m) { return m.w == mode->w && m.h == mode->h && m.bits == mode->bits; })) return false;
    if (!d.mode_pid) d.own_w = d.w, d.own_h = d.h;
    d.mode_pid = current_pid();
    d.mode_bits = mode->bits;
    resize_screen(mode->w, mode->h);
    d.ev.notify_all();
    return true;
}

void own_screen(i32 w, i32 h, u32 dpi) {
    Display& d = display();
    if (!d.mode_pid) return resize_screen(w, h, dpi);
    if (dpi) resize_screen(d.w, d.h, dpi);
    d.own_w = w;
    d.own_h = h;
}

void mode_gone(u32 pid) {
    if (display().mode_pid == pid) leave_mode();
}

// ---- windows in views ---------------------------------------------------------------------

namespace {

Window* root_owner(Window* w) {
    w = w->top();
    for (int guard = 0; w && w->owner() && w->owner()->visible() && guard < 64; ++guard) w = w->owner()->top();  // it may lie in what it owns
    return w;
}

bool of_shell(Window* w) {
    if (!w->cls) return false;
    std::u16string n = str(w->cls->name);
    return n == u"Progman" || n == u"WorkerW" || n == u"Shell_TrayWnd" || n.starts_with(u"Pnt");
}

}  // namespace

bool main_window(Window* w) {
    if (!w->visible() || w->server_proc || w->destroying || !w->top_level() || of_shell(w)) return false;
    if (w->exstyle() & 0x40000 /*WS_EX_APPWINDOW*/) return true;
    if (w->exstyle() & (WS_EX_TOOLWINDOW | 0x08000000 /*WS_EX_NOACTIVATE*/)) return false;
    if (w->owner() && w->owner()->visible()) return false;
    return !w->text.empty() && w->rect().width() > 1;
}

u64 view_of(Window* w) {
    if (!display().views) return 0;
    Window* r = root_owner(w);
    if (!r || r == desktop()) return 0;
    if (r->view_w) return r->hwnd;
    if (main_window(r)) return 0;
    // A menu, a tip and the like, without an owner: with its thread's window, or its program's.
    u64 same = 0;
    for (Window* k = desktop()->first_child(); k; k = k->next()) {
        if (!k->view_w) continue;
        if (k->tid == r->tid) return k->hwnd;
        if (k->pid == r->pid) same = k->hwnd;
    }
    return same;
}

Window* dialog_of(Window* w) {
    if (!display().views || !w->top_level() || w->server_proc) return nullptr;
    Window* r = root_owner(w);
    return r && r != w && r->view_w ? r : nullptr;
}

bool in_front_view(Window* w) { return !display().views || view_of(w) == display().front; }

Rect screen_for(Window* w) {
    if (Window* v = w ? window(view_of(w)) : nullptr) return Rect{0, 0, v->view_w, v->view_h};
    return Rect{0, 0, screen_w(), screen_h()};
}

// Puts a window where it belongs after its view or the screen has another size. On its own thread.
void fit_window(Call& c, Window* w) {
    if (u32 before = w->previous_dpi) {
        w->previous_dpi = 0;
        notify_window_dpi(c, w, before);
        if (w->dead) return;
    }
    const bool sizes = (w->style() & WS_THICKFRAME) != 0;
    if (w->view_w) {
        if (w->style() & WS_MINIMIZE) show_window(c, w, 9);
        if (w->dead) return;
        if (!w->viewed) {
            w->viewed = true;
            w->was_free = !(w->style() & WS_MAXIMIZE);
            if (sizes && w->was_free) show_window(c, w, 3);
            if (w->dead) return;
        }
        Rect r = w->rect();
        if (sizes) {
            const i32 b = (w->style() & WS_CAPTION) ? frame_width(w) : 0;
            r = Rect{-b, (w->style() & WS_CAPTION) ? -b : 0, w->view_w + b, w->view_h + b};
        } else {
            r = offset(r, std::max(0, (w->view_w - r.width()) / 2) - r.left, std::max(0, (w->view_h - r.height()) / 2) - r.top);
        }
        set_window_pos(c, w, 0, r.left, r.top, r.width(), r.height(), 0x14);
        return;
    }
    if (w->viewed) {
        w->viewed = false;
        if (sizes && w->was_free && (w->style() & WS_MAXIMIZE)) show_window(c, w, 9);
        if (w->dead) return;
    }
    if (!w->visible() || (w->style() & WS_MINIMIZE) || of_shell(w)) return;
    if (fills_screen(w)) return;
    if (w->style() & WS_MAXIMIZE) {
        MinMaxInfo mm = min_max_info(c, w);
        if (!w->dead) set_window_pos(c, w, 0, mm.max_pos[0], mm.max_pos[1], mm.max_size[0], mm.max_size[1], 0x14);
    } else if (Rect to = w->rect(); (main_window(w) || dialog_of(w)) && fit_screen(w, to)) {
        set_window_pos(c, w, 0, to.left, to.top, to.width(), to.height(), 0x14);
    } else if (main_window(w)) {  // its caption within reach
        // One without a caption may lie beside and under the taskbar, as a game does that has the screen to itself.
        const Rect r = w->rect(), work = w->style() & (WS_CAPTION | WS_THICKFRAME) ? work_area() : desktop()->rect();
        const i32 x = std::max(work.left, std::min(r.left, work.right - r.width()));
        const i32 y = std::max(work.top, std::min(r.top, work.bottom - r.height()));
        if (x != r.left || y != r.top) set_window_pos(c, w, 0, x, y, 0, 0, 0x15);
    }
}

void set_view(Window* w, i32 cx, i32 cy) {
    if (w->view_w == cx && w->view_h == cy) return;
    if (!w->view_w && cx) ++display().views;
    if (w->view_w && !cx) --display().views;
    damage(shadow_bounds(w->rect()));
    w->view_w = cx;
    w->view_h = cy;
    if (!cx && display().front == w->hwnd) display().front = 0;
    fit_later(w);
    for (Window* k = desktop()->first_child(); k; k = k->next())
        if (k->visible() && dialog_of(k) == w) fit_later(k);
}

void view_gone(Window* w) {
    if (!w->view_w) return;
    w->view_w = w->view_h = 0;
    --display().views;
    if (display().front == w->hwnd) display().front = 0;
}

void bring_to_front(u64 view) {
    Display& d = display();
    d.front = window(view) && window(view)->view_w ? view : 0;
    Queue* q = find_queue(foreground_thread());
    Window* now = q ? window(q->active) : nullptr;
    if (now && in_front_view(now)) return;
    if (d.front) {
        activate(nullptr, window(view));
        return;
    }
    Window* shell = nullptr;
    for (Window* k = desktop()->first_child(); k; k = k->next()) {
        if (!k->visible() || k->server_proc || view_of(k) || (k->style() & (WS_MINIMIZE | WS_DISABLED))) continue;
        if (main_window(k)) {
            activate(nullptr, k);
            return;
        }
        if (k->cls && str(k->cls->name) == u"Progman") shell = k;
    }
    if (shell) activate(nullptr, shell);
}

}  // namespace pn::win32k
