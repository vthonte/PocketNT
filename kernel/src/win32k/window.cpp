// Window objects: creation, the window tree, position, visibility, destruction.
#include <cstring>
#include <mutex>

#include "../boot.hpp"
#include "../image.hpp"
#include "../log.hpp"
#include "../nls.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

struct WinState {
    Window* desktop = nullptr;
    Window* messages = nullptr;  // the parent of message-only windows
    u64 layout = 1;
    i32 cascade = 0;
    Window* shell = nullptr;  // the desktop's icons: behind every other window
    svector<u64> shell_hooks;  // windows that hear of others
    struct HotKey { u64 hwnd; u32 tid; u32 id; u32 mods; u32 vk; };
    svector<HotKey> hot_keys;
    sdeque<Window*> graveyard;  // destroyed; kept a while for whoever still holds a pointer
};
WinState& state() { return shared_state<WinState>(SLOT_WINDOWS); }

constexpr i32 CW_USEDEFAULT = static_cast<i32>(0x80000000);
constexpr u32 FNID_DESKTOP = 0x29D;
constexpr u64 kBackPointer = 0x1F0;  // in the WND, past what user32 knows: our Window*
Window* const kBottom = reinterpret_cast<Window*>(~0ull);

Window* at(u64 pwnd) { return pwnd ? *gp<Window*>(pwnd + kBackPointer) : nullptr; }

void relayout() { ++state().layout; }

void set_link(Window* w, u64 off, Window* to) { w->f<u64>(off) = to ? to->pwnd : 0; }

void unlink(Window* w) {
    Window* p = w->parent();
    Window* prev = w->prev();
    Window* next = w->next();
    if (prev) set_link(prev, wnd::spwndNext, next);
    else if (p && p->first_child() == w) set_link(p, wnd::spwndChild, next);
    if (next) set_link(next, wnd::spwndPrev, prev);
    set_link(w, wnd::spwndNext, nullptr);
    set_link(w, wnd::spwndPrev, nullptr);
    relayout();
}

// Links w into parent's children after `after` (null: at the top of the z-order; kBottom).
void link(Window* w, Window* parent, Window* after) {
    set_link(w, wnd::spwndParent, parent);
    relayout();
    if (!parent) return;
    Window* shell = state().shell;
    if (w == shell) after = kBottom;
    if (after == kBottom) {
        after = parent->first_child();
        while (after && after->next()) after = after->next();
    }
    if (after && after == shell) after = shell->prev();
    if (!after) {
        Window* first = parent->first_child();
        set_link(w, wnd::spwndNext, first);
        set_link(w, wnd::spwndPrev, nullptr);
        if (first) set_link(first, wnd::spwndPrev, w);
        set_link(parent, wnd::spwndChild, w);
    } else {
        Window* next = after->next();
        set_link(w, wnd::spwndPrev, after);
        set_link(w, wnd::spwndNext, next);
        set_link(after, wnd::spwndNext, w);
        if (next) set_link(next, wnd::spwndPrev, w);
    }
}

void shift(Rect& r, i32 dx, i32 dy) { r = offset(r, dx, dy); }

void offset_tree(Window* w, i32 dx, i32 dy) {
    for (Window* k = w->first_child(); k; k = k->next()) offset_window(k, dx, dy);
}

}  // namespace

u32 program_version() {
    static const u32 version = [] {
        const u64 peb = *gp<u64>(t_self->teb + 0x60);  // ImageSubsystemMajorVersion and MinorVersion
        return *gp<u32>(peb + 0x12c) << 8 | (*gp<u32>(peb + 0x130) & 0xFF);
    }();
    return version;
}

i32 frame_width(const Window* w) {
    const u32 s = w->style();
    const i32 dlg_and_sizing = 3 + dp(1) + dp(4);  // 8 at 96 DPI; the dialog frame in it does not scale
    const bool edge = s & WS_DLGFRAME, modal = w->exstyle() & WS_EX_DLGMODALFRAME;
    if (s & WS_THICKFRAME) return dlg_and_sizing - ((s & WS_CAPTION) || modal ? 0 : 1);
    if ((s & WS_CAPTION) == WS_CAPTION) return w->thin ? 3 : dlg_and_sizing;
    return edge || modal ? 3 : (s & WS_BORDER) ? 1 : 0;
}

namespace {

// Whose the desktop is for programs: a thread of the session's csrss (stand_ins in ke.hpp).
constexpr u32 kCsrssThread = 0x3C;

Window* new_window(WndClass* k, u32 tid) {
    auto* w = shm_new<Window>();
    w->cls = k;
    w->tid = tid;
    w->pid = tid ? current_pid() : 0;
    w->thin = tid && program_version() < 0x600;
    w->pwnd = heap_alloc(wnd::Size);
    w->f<u16>(wnd::dpi) = w->f<u16>(wnd::dpi + 2) = static_cast<u16>(system_dpi());
    w->f<u32>(wnd::dpiContext) = process_dpi_context();
    *gp<Window*>(w->pwnd + kBackPointer) = w;
    w->hwnd = handle_alloc(TYPE_WINDOW, w->pwnd, tid ? tid : kCsrssThread);
    w->f<u64>(wnd::pSelf) = w->pwnd;
    w->f<u64>(wnd::pcls) = w->cls->cls;
    w->f<u64>(wnd::lpfnWndProc) = w->cls->wndproc;
    if (w->cls->flags & 2) w->f<u8>(wnd::state + 2) |= 8;  // the procedure is an ANSI one
    w->f<u32>(wnd::band) = 1;
    w->f<u32>(wnd::tid) = tid;
    w->f<u32>(wnd::pid) = w->pid;
    w->f<i32>(wnd::cbwndExtra) = w->cls->cbwnd;
    if (w->cls->cbwnd > 0) w->f<u64>(wnd::pExtraBytes) = heap_alloc(u64(w->cls->cbwnd));
    w->cls->windows++;
    return w;
}

Window* new_root(const char16_t* name, u16 atom, u32 fnid) {
    auto* k = shm_new<WndClass>();
    k->atom = atom;
    k->name = name;
    k->system = true;
    k->fnid = fnid;
    k->cls = heap_alloc(0x60);
    *gp<u16>(k->cls) = k->atom;
    *gp<u16>(k->cls + 2) = k->atom;
    *gp<u64>(k->cls + kClassNameA) = ansi_name(name);
    Window* w = new_window(k, 0);
    w->server_proc = true;
    w->style() = WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    w->f<u16>(wnd::fnid) = static_cast<u16>(fnid);
    w->f<u8>(wnd::state + 2) |= 4;  // server-side window procedure
    w->f<u32>(wnd::pid) = 0x38;
    w->f<u32>(wnd::tid) = kCsrssThread;
    return w;
}

}  // namespace

Window* popup_window(Call& c, Window* owner) {
    register_system_classes(c);
    Name n;
    n.atom = 0x8000;  // #32768
    WndClass* k = find_class(n, 0);
    if (!k) return nullptr;
    Window* w = new_window(k, w32(c).tid);
    w->server_proc = true;
    w->style() = WS_POPUP | WS_CLIPSIBLINGS;
    w->exstyle() = WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    w->f<u8>(wnd::state + 2) |= 4;
    if (owner) set_link(w, wnd::spwndOwner, owner->top());
    Window* after = nullptr;
    link(w, desktop(), after);
    return w;
}

void show_popup(Window* w, const Rect& r) {
    w->rect() = w->client() = r;
    ensure_surface(w);
    w->style() |= WS_VISIBLE;
    relayout();
}

namespace {

// user32 finds the shell's windows in the desktop information.
void set_shell_link(u64 field, Window* w) {
    for (bool composited : {false, true}) *gp<u64>(desktop_info(composited) + field) = w ? w->pwnd : 0;
}

void forget_shell_window(Window* w) {
    WinState& s = state();
    if (s.shell == w) s.shell = nullptr;
    for (u64 field : {di::spwndShell, di::spwndTaskman, di::spwndProgman})
        if (*gp<u64>(desktop_info() + field) == w->pwnd) set_shell_link(field, nullptr);
    for (bool composited : {false, true})
        if (u64& h = *gp<u64>(desktop_info(composited) + di::hwndShellChangeNotify); h == w->hwnd) h = 0;
    std::erase(s.shell_hooks, w->hwnd);
    std::erase_if(s.hot_keys, [&](auto& k) { return k.hwnd == w->hwnd; });
}

// The last of a window: out of the tree, its handle and memory given back.
void bury(Window* w) {
    if (w->dead) return;
    w->dead = true;
    u64 h = w->hwnd;
    if (Queue* q = find_queue(w->top()->tid); q && q->focus == h) q->focus = 0;
    if (Queue* q = find_queue(w->tid)) {
        if (q->focus == h) q->focus = 0;
        if (q->active == h) q->active = 0;
        if (q->capture == h) set_capture(*q, 0);
        if (q->track_hwnd == h) q->track_hwnd = 0;
        std::erase_if(q->timers, [&](const Timer& t) { return t.hwnd == h; });
        std::erase(q->idle, h);
        std::erase_if(q->posted, [&](const Msg& m) { return m.hwnd == h; });
        std::erase_if(q->input, [&](const Msg& m) { return m.hwnd == h; });
    }
    unlink(w);
    forget_shell_window(w);
    set_link(w, wnd::spwndParent, nullptr);
    set_link(w, wnd::spwndOwner, nullptr);
    handle_free(h);
    scroll_forget(h);
    w->cls->windows--;
    if (w->surf) shm_free(reinterpret_cast<u64>(w->surf));
    w->surf = nullptr;
    if (w->over) shm_free(reinterpret_cast<u64>(w->over));
    w->over = nullptr;
    auto& yard = state().graveyard;
    yard.push_back(w);
    while (yard.size() > 256) {
        Window* o = yard.front();
        yard.pop_front();
        heap_free(o->f<u64>(wnd::pExtraBytes));
        heap_free(o->pwnd);
        if (o->text_buf) heap_free(o->text_buf);
        if (const u64 bars = o->f<u64>(wnd::pSBInfo)) heap_free(bars);
        shm_delete(o);
    }
}

bool can_activate(Window* w) {
    return w->visible() && !w->destroying && !(w->style() & (WS_DISABLED | WS_MINIMIZE)) &&
           !(w->exstyle() & 0x08000000 /*WS_EX_NOACTIVATE*/) && !w->server_proc;
}

// w is going away or being hidden: another window takes over.
void activate_next(Call* c, Window* w) {
    Window* to = nullptr;
    for (Window* o = w->owner(); o && !to; o = o->owner())
        if (can_activate(o)) to = o;
    for (Window* k = desktop()->first_child(); k && !to; k = k->next())
        if (k != w && can_activate(k) && !(k->exstyle() & WS_EX_TOOLWINDOW)) to = k;
    if (to) activate(c, to);
}

// The CREATESTRUCTW of WM_NCCREATE and WM_CREATE.
static_assert(sizeof(CreateStruct) == 0x50);

// Sends a message whose lParam points at a structure; the structure comes back updated.
template <typename T>
u64 send_struct(Call& c, Window* w, u32 msg, u64 wp, T& s) {
    u64 p = heap_alloc(sizeof(T));
    std::memcpy(gp<void>(p), &s, sizeof(T));
    u64 r = send_message(c, w, msg, wp, p);
    std::memcpy(&s, gp<void>(p), sizeof(T));
    heap_free(p);
    return r;
}

}  // namespace

Window* Window::parent() const { return at(f<u64>(wnd::spwndParent)); }
Window* Window::owner() const { return at(f<u64>(wnd::spwndOwner)); }
Window* Window::first_child() const { return at(f<u64>(wnd::spwndChild)); }
Window* Window::next() const { return at(f<u64>(wnd::spwndNext)); }
Window* Window::prev() const { return at(f<u64>(wnd::spwndPrev)); }

bool Window::top_level() const { return parent() && parent() == state().desktop; }
Window* Window::top() {
    Window* w = this;
    while (w->parent() && w->parent() != state().desktop) w = w->parent();
    return w;
}

// Since Windows 11 24H2 the desktop is made of such layers: the icons are one, and programs with moving wallpapers put theirs below.
// A child that has no bitmap either is none: it shows its visuals only, as the ones do that Edge has in its menus.
bool Window::layer() const {
    constexpr u32 kLayered = 0x80000 /*WS_EX_LAYERED*/, kNoBitmap = 0x200000 /*WS_EX_NOREDIRECTIONBITMAP*/;
    const Window* p = parent();
    return p && p->top_level() && (exstyle() & (kLayered | kNoBitmap)) == kLayered && (p->exstyle() & kNoBitmap);
}

Window* Window::canvas() {
    Window* w = this;
    while (!w->layer() && w->parent() && w->parent() != state().desktop) w = w->parent();
    return w;
}

u64& layout_generation() { return state().layout; }
Window* window_at(u64 pwnd) { return at(pwnd); }

Window* window(u64 hwnd) {
    if (!hwnd) return nullptr;
    if (hwnd == 0xFFFF || (hwnd & 0xFFFF) == 0) return nullptr;
    return at(handle_object(hwnd, TYPE_WINDOW));
}

Window* desktop() {
    WinState& s = state();
    if (s.desktop) return s.desktop;
    Window* w = new_root(u"#32769", 0x8001, FNID_DESKTOP);
    w->rect() = Rect{0, 0, screen_w(), screen_h()};
    w->client() = w->rect();
    for (bool composited : {false, true}) *gp<u64>(desktop_info(composited) + di::spwnd) = w->pwnd;
    s.desktop = w;
    return w;
}

Window* message_root() {
    WinState& s = state();
    if (!s.messages) s.messages = new_root(u"Message", 0x8002, 0x29F);
    return s.messages;
}

void offset_window(Window* w, i32 dx, i32 dy) {
    shift(w->rect(), dx, dy);
    shift(w->client(), dx, dy);
    if (!w->update.empty()) shift(w->update, dx, dy);
    offset_tree(w, dx, dy);
}

bool enabled(Window* w) {
    for (; w && w != state().desktop; w = w->parent())
        if (w->style() & WS_DISABLED) return false;
    return true;
}

bool really_visible(Window* w) {
    for (; w; w = w->parent()) {
        if (!w->visible()) return false;
        if (w == state().desktop) return true;
        if ((w->style() & WS_MINIMIZE) && w->child()) return false;
    }
    return false;
}

Rect default_client_rect(Window* w, const Rect& r) {
    Rect c = r;
    u32 s = w->style(), x = w->exstyle();
    if (s & WS_MINIMIZE) return Rect{r.left, r.top, r.left, r.top};
    i32 b = frame_width(w);
    if (x & WS_EX_CLIENTEDGE) b += 2;
    if (x & WS_EX_STATICEDGE) b += 1;
    c.left += b; c.right -= b; c.bottom -= b; c.top += b;
    if ((s & WS_CAPTION) == WS_CAPTION) c.top += dp(23);
    if (!w->child() && w->f<u64>(wnd::spmenu)) c.top += menu_bar_height(w);
    if (s & (WS_VSCROLL | WS_HSCROLL)) scroll_share(w, false);
    // Where there is a visual style, the common controls take the mouse on the bars, and need to know which there are.
    w->f<u8>(wnd::state) = static_cast<u8>((w->f<u8>(wnd::state) & ~6) | (s & WS_VSCROLL ? 2 : 0) | (s & WS_HSCROLL ? 4 : 0));
    if (s & WS_VSCROLL) {  // on the left where WS_EX_LEFTSCROLLBAR or the layout says so, if not both; r may be mirrored already
        const bool turned = w->child() && w->parent() && w->parent() != state().desktop && mirrored(w->parent());
        if (bar_on_left(w) != turned) c.left += dp(17);
        else c.right -= dp(17);
    }
    if (s & WS_HSCROLL) c.bottom -= dp(17);
    if (c.right < c.left) c.right = c.left;
    if (c.bottom < c.top) c.bottom = c.top;
    return c;
}

void set_window_text(Window* w, const std::u16string& s) {
    w->text = sstr(s);
    // LARGE_UNICODE_STRING strName {u32 Length; u32 MaximumLength; WCHAR* Buffer} at WND+0xb8
    if (w->text_buf) heap_free(w->text_buf);
    w->text_buf = heap_alloc((s.size() + 1) * 2);
    std::memcpy(gp<void>(w->text_buf), s.data(), s.size() * 2);
    w->f<u32>(0xb8) = static_cast<u32>(s.size() * 2);
    w->f<u32>(0xbc) = static_cast<u32>((s.size() + 1) * 2);
    w->f<u64>(0xc0) = w->text_buf;
}

// Parent-client coordinates of a window's rectangle.
Rect to_parent(Window* w, const Rect& r) {
    Window* p = w->parent();
    return !p || p == state().desktop ? r : to_client(p, r);
}

Rect from_parent(Window* w, const Rect& r) {
    Window* p = w->parent();
    return !p || p == state().desktop ? r : from_client(p, r);
}

// Recomputes the client rectangle through WM_NCCALCSIZE. True if the program wants all of it painted again.
static bool calc_client(Call& c, Window* w, bool params = false) {
    Rect cr;
    bool again = false;
    if (params) {
        struct {
            Rect r[3];
            u64 pos;
            struct { u64 hwnd, after; i32 x, y, cx, cy; u32 flags, pad; } wp;
        } p{};
        p.r[0] = to_parent(w, w->rect());
        p.r[1] = p.r[0];
        p.r[2] = to_parent(w, w->client());
        p.wp = {w->hwnd, 0, p.r[0].left, p.r[0].top, p.r[0].width(), p.r[0].height(), 0, 0};
        HeapBlock b(sizeof p);
        p.pos = b.p + offsetof(decltype(p), wp);
        std::memcpy(gp<void>(b.p), &p, sizeof p);
        again = (send_message(c, w, 0x83, 1, b.p) & 0x300 /*WVR_REDRAW*/) != 0;
        cr = *gp<Rect>(b.p);
    } else {
        Rect r = to_parent(w, w->rect());
        send_struct(c, w, 0x83 /*WM_NCCALCSIZE*/, 0, r);
        cr = r;
    }
    if (w->dead) return again;
    cr = from_parent(w, cr);
    Rect old = w->client();
    w->client() = cr;
    relayout();
    const i32 dx = mirrored(w) ? cr.right - old.right : cr.left - old.left;  // children keep their place from where x counts
    if (dx || cr.top != old.top) offset_tree(w, dx, cr.top - old.top);
    return again;
}

MinMaxInfo min_max_info(Call& c, Window* w) {
    MinMaxInfo mm{};
    i32 b = (w->style() & WS_THICKFRAME) ? frame_width(w) : 0;  // a maximized window's frame is off the screen
    // A maximized window covers the taskbar if it has no caption, unless it could have one by its kind and has a maximize box:
    // that is a program that draws its own frame, as many made with Electron do.
    Rect full = screen_for(w);
    const u32 style = w->style();
    const bool framed = (style & WS_CAPTION) == WS_CAPTION || ((style & WS_MAXIMIZEBOX) && !(style & (WS_POPUP | WS_CHILD)));
    const Rect& area = framed && !w->view_w ? work_area() : full;
    mm.max_size[0] = area.width() + 2 * b;
    mm.max_size[1] = area.height() + 2 * b;
    mm.max_pos[0] = area.left - b;
    mm.max_pos[1] = area.top - b;
    mm.min_track[0] = dp(136);
    mm.min_track[1] = dp(39);
    mm.max_track[0] = screen_w() + dp(16);
    mm.max_track[1] = screen_h() + dp(16);
    send_struct(c, w, 0x24 /*WM_GETMINMAXINFO*/, 0, mm);
    return mm;
}

// ---- surfaces and z-order -----------------------------------------------------------------

void ensure_surface(Window* t) {
    i32 cx = std::max(t->rect().width(), 1), cy = std::max(t->rect().height(), 1);
    cx = std::min(cx, 8192);
    cy = std::min(cy, 8192);
    if (t->surf && t->surf_w == cx && t->surf_h == cy) return;
    auto* n = gp<u32>(shm_alloc(u64(cx) * u64(cy) * 4));
    // New memory is zeros already, and takes no room until somebody reads or writes it: nor does an old picture without anything on it.
    const u32 undrawn = t->no_bitmap() || t->layer() ? 0 : (t->exstyle() & 0x200000) ? (t->dark ? 0x00202020u : 0x00FFFFFFu) : t->blank_until == 1 ? 0x00FFFFFF : kUndrawn;
    const bool drawn = t->surf && (undrawn || !shm_untouched(t->surf, u64(t->surf_w) * t->surf_h * 4));
    for (i32 y = 0; y < cy; ++y) {
        const i32 keep = drawn && y < t->surf_h ? std::min(cx, t->surf_w) : 0;
        u32* row = n + size_t(y) * cx;
        if (keep) std::memcpy(row, t->surf + size_t(y) * t->surf_w, size_t(keep) * 4);
        if (undrawn) std::fill(row + keep, row + cx, undrawn);
    }
    if (t->surf) shm_free(reinterpret_cast<u64>(t->surf));
    t->surf = n;
    t->surf_w = cx;
    t->surf_h = cy;
    relayout();
}

static bool owned_by(Window* w, Window* o) {
    for (int guard = 0; w && guard < 64; w = w->owner(), ++guard)
        if (w == o) return true;
    return false;
}

// Whether w is o or lies in it.
static bool within(Window* w, Window* o) {
    for (; w; w = w->parent())
        if (w == o) return true;
    return false;
}

// Whether w or a window that it lies in belongs to o in the end, or is o.
static bool depends_on(Window* w, Window* o) {
    for (int guard = 0; w && guard < 64; w = w->top()->owner(), ++guard)
        if (within(w, o)) return true;
    return false;
}

// The last of the topmost windows, such as the taskbar, which are in front of all others; null if there is none.
static Window* last_topmost() {
    Window* last = nullptr;
    for (Window* k = desktop()->first_child(); k && (k->exstyle() & WS_EX_TOPMOST); k = k->next()) last = k;
    return last;
}

void raise_window(Window* w) {
    Window* d = desktop();
    if (!w || w->parent() != d) return;
    Window* root = w;
    while (root->owner()) root = root->owner();
    // The owner's family keeps its order, except that w and what it owns come first.
    std::vector<Window*> first, rest;
    for (Window* k = d->first_child(); k; k = k->next()) {
        if (!owned_by(k, root)) continue;
        if (owned_by(k, w)) first.push_back(k);
        else rest.push_back(k);
    }
    first.insert(first.end(), rest.begin(), rest.end());
    for (Window* k : first) {
        damage(k);
        unlink(k);
    }
    Window *top_after = nullptr, *after = last_topmost();
    for (Window* k : first) {
        if (k->exstyle() & WS_EX_TOPMOST) {
            bool was_last = after == top_after;
            link(k, d, top_after);
            top_after = k;
            if (was_last) after = k;
        } else {
            link(k, d, after);
            after = k;
        }
    }
}

Rect beside_maximized(Window* w, int side) {
    if ((w->style() & (WS_CAPTION | WS_MAXIMIZE | WS_MINIMIZE)) != (WS_CAPTION | WS_MAXIMIZE) || w->view_w || w->has_shape || w->server_proc) return {};
    const Rect work = work_area(), r = w->rect();
    if (r.left > work.left || r.right < work.right || r.left < 0 || r.right > screen_w()) return {};
    return side ? Rect{work.right, std::max(r.top, 0), screen_w(), std::min(r.bottom, work.bottom)}
                : Rect{0, std::max(r.top, 0), work.left, std::min(r.bottom, work.bottom)};
}

Window* window_from_point(i32 x, i32 y, bool all) {
    auto inside = [&](const Rect& r) { return x >= r.left && y >= r.top && x < r.right && y < r.bottom; };
    Window* found = nullptr;
    Window* level = desktop();
    for (;;) {
        Window* hit = nullptr;
        for (Window* k = level->first_child(); k; k = k->next()) {
            if (!k->visible() || k->destroying) continue;
            if (!inside(k->rect()) && !(level == desktop() && (inside(beside_maximized(k, 0)) || inside(beside_maximized(k, 1))))) continue;
            if (level == desktop() && !in_front_view(k)) continue;
            if (!all && level != desktop() && (k->style() & WS_DISABLED)) continue;
            if ((k->exstyle() & 0x80020) == 0x80020) continue;  // layered and transparent: mouse goes through
            if (k->has_shape) {
                bool in = false;
                for (const Rect& r : k->shape) in = in || inside(offset(r, k->rect().left, k->rect().top));
                if (!in) continue;
            }
            hit = k;
            break;
        }
        if (!hit) break;
        found = hit;
        if (!inside(hit->client())) break;
        level = hit;
    }
    return found;
}

// NtUserCreateWindowEx(ExStyle, ClassName, ClassVersion, WindowName, Style, x, y, cx, cy, Parent, Menu,
//                      hInstance, Param, Flags, ...) -> HWND
static void maximize_hidden(Call& c, Window* w);

NTSYS(NtUserCreateWindowEx) {
    W32Thread& t = w32(c);
    u32 exstyle = c.arg32(0) & 0x7FFFFFFF;  // the high bit: the caller is ANSI
    Name cname = read_name(c.arg(1), true), vname = read_name(c.arg(2), true);
    Name title = read_name(c.arg(3), true);
    u32 style = c.arg32(4);
    i32 x = static_cast<i32>(c.arg32(5)), y = static_cast<i32>(c.arg32(6));
    i32 cx = static_cast<i32>(c.arg32(7)), cy = static_cast<i32>(c.arg32(8));
    u64 hparent = c.arg(9), hmenu = c.arg(10), hinst = c.arg(11), param = c.arg(12);
    register_system_classes(c);
    // The versioned name, from the activation context, is the one that counts.
    WndClass* k = find_class(vname.atom || !vname.text.empty() ? vname : cname, hinst);
    if (!k) {
        // Usual with a versioned name: the DLL then registers it, and user32 asks again.
        if (!vname.text.empty()) PN_TRACE("    no class '%s' yet", narrow(vname.text).c_str());
        else PN_INFO("[win32k] CreateWindowEx: no class '%s' '%s' (atom %x)", narrow(cname.text).c_str(),
                narrow(vname.text).c_str(), cname.atom);
        set_last_error(c, 1407);  // ERROR_CANNOT_FIND_WND_CLASS: user32 then loads the class's DLL
        return 0;
    }
    Window* parent = nullptr;
    Window* owner = nullptr;
    if (hparent == static_cast<u64>(-3)) {  // HWND_MESSAGE: a message-only window
        parent = message_root();
    } else if (hparent) {
        parent = window(hparent);
        if (!parent) {
            set_last_error(c, 1400);  // ERROR_INVALID_WINDOW_HANDLE
            return 0;
        }
    }
    if ((style & (WS_CHILD | WS_POPUP)) == WS_CHILD) {
        if (!parent) return 0;
    } else {
        if (parent != message_root()) {
            owner = parent;
            while (owner && owner->child()) owner = owner->parent();
            if (owner == desktop()) owner = nullptr;
            parent = desktop();
        }
    }
    Window* w = new_window(k, t.tid);
    w->f<u64>(wnd::actctx) = c.arg(16);  // the one that is active now
    // Overlapped windows always have a caption; captioned windows clip their siblings.
    if (!(style & (WS_CHILD | WS_POPUP))) style |= WS_CAPTION | WS_CLIPSIBLINGS;
    if ((style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME) || (exstyle & WS_EX_DLGMODALFRAME))
        exstyle |= WS_EX_WINDOWEDGE;
    if (w->style() = style & ~WS_VISIBLE; (style & (WS_CHILD | WS_POPUP)) == WS_CHILD) {
        if (parent != desktop() && mirrored(parent) && !(parent->exstyle() & 0x100000 /*WS_EX_NOINHERITLAYOUT*/)) exstyle |= 0x400000;
    } else if (!owner && parent == desktop() && (g_default_layout & 1)) {
        exstyle |= 0x400000 /*WS_EX_LAYOUTRTL*/;
    }
    w->has_sysmenu = style & WS_SYSMENU;
    w->exstyle() = exstyle;
    w->f<u64>(wnd::hModule) = hinst;
    set_link(w, wnd::spwndOwner, owner);
    if (parent == desktop()) w->program = sstr(process().image_path);
    if (!w->child() && !hmenu && k->cls && *gp<u64>(k->cls + 0x28)) {
        // The class's menu, which user32 loads from the module's resources.
        struct {
            u64 pad0;
            u32 capture, pad1;
            u64 pad2[2];
            u64 buffer;  // a capture buffer; none
            u64 hinst;
            u64 pad3;
            u64 name;
        } in{};
        in.hinst = k->hinst;
        in.name = *gp<u64>(k->cls + 0x28);
        std::vector<u8> out;
        if (nt_success(user_callback(c, CB_ClientLoadMenu, &in, sizeof in, &out)) && out.size() >= 8)
            std::memcpy(&hmenu, out.data(), 8);
    }
    if (w->child()) w->f<u64>(wnd::id) = hmenu;
    else w->menu = hmenu;
    if (!w->child() && hmenu) w->f<u64>(wnd::spmenu) = handle_object(hmenu, TYPE_MENU);
    if (exstyle & 0x80000 /*WS_EX_LAYERED*/) w->layered = 0x80;  // shows nothing until it is told how
    link(w, parent, w->child() ? kBottom : nullptr);
    if (!w->child()) raise_window(w);
    if (!title.text.empty()) set_window_text(w, title.text);

    // Default position and size, for overlapped windows: pop-ups and children get 0. With CW_USEDEFAULT for x, y is a ShowWindow command.
    u32 show_cmd = 5;
    if (!(style & (WS_POPUP | WS_CHILD))) {
        if (x == CW_USEDEFAULT) {
            if (y != CW_USEDEFAULT && y) show_cmd = static_cast<u32>(y);
            // Each a little further down, as long as a window of the default size ends above the taskbar.
            i32 steps = std::max(1, work_area().height() / 4 / 26);
            x = work_area().left + 26 * (1 + state().cascade++ % steps) - 26 * (steps > 1);
            y = work_area().top + x - work_area().left;
        }
        if (cx == CW_USEDEFAULT) {
            cx = work_area().width() * 3 / 4;
            cy = work_area().height() * 3 / 4;
        }
    } else {
        if (x == CW_USEDEFAULT) x = y = 0;
        if (cx == CW_USEDEFAULT) cx = cy = 0;
    }
    // The hooks come before any message; MFC and others make the window theirs here.
    if (hooked(c, WH_CBT)) {
        CreateStruct hs{};
        hs.lpCreateParams = param;
        hs.hInstance = hinst;
        hs.hMenu = hmenu;
        hs.hwndParent = hparent;
        hs.cx = cx; hs.cy = cy; hs.x = x; hs.y = y;
        hs.style = static_cast<i32>(style);
        hs.dwExStyle = exstyle;
        const bool plain = title.text.empty() || title.text[0] != 0xFFFF;
        hs.lpszName = c.arg(3) && plain ? reinterpret_cast<u64>(title.text.c_str()) : 0;
        hs.lpszClass = c.arg(1) < 0x10000 ? c.arg(1) : reinterpret_cast<u64>(cname.text.c_str());
        struct { u64 cs, after; } cbt{reinterpret_cast<u64>(&hs), w->child() ? 1ull : 0ull};
        const u64 made = w->hwnd;
        if (call_hooks(c, WH_CBT, HCBT_CREATEWND, made, reinterpret_cast<u64>(&cbt))) {
            if (window(made)) bury(w);
            return 0;
        }
        if (!window(made)) return 0;
        x = hs.x, y = hs.y, cx = hs.cx, cy = hs.cy;
    }
    if (!w->child() && ((style & WS_THICKFRAME) || !(style & (WS_POPUP | WS_CHILD)))) {
        w->rect() = Rect{x, y, x + cx, y + cy};
        MinMaxInfo mm = min_max_info(c, w);
        cx = std::max(cx, mm.min_track[0]);
        cy = std::max(cy, mm.min_track[1]);
    }
    w->rect() = from_parent(w, Rect{x, y, x + cx, y + cy});
    w->client() = w->rect();
    relayout();

    CreateStruct cs{};
    cs.lpCreateParams = param;
    cs.hInstance = hinst;
    cs.hMenu = hmenu;
    cs.hwndParent = hparent;
    cs.cx = cx; cs.cy = cy; cs.x = x; cs.y = y;
    cs.style = static_cast<i32>(style);
    cs.lpszName = c.arg(3) ? *gp<u64>(c.arg(3) + 8) : 0;
    cs.lpszClass = c.arg(1) < 0x10000 ? c.arg(1) : *gp<u64>(c.arg(1) + 8);
    cs.dwExStyle = exstyle;
    // Each name is as the caller had it, ANSI or not; the window's procedure wants its own kind.
    bool to_ansi = (w->f<u8>(wnd::state + 2) & 8) != 0;
    HeapBlock names[2];
    {
        auto convert = [&](u64& at, u64 large_string, const std::u16string& text, HeapBlock& to) {
            if (at < 0x10000 || large_string < 0x10000) return;
            bool from_ansi = (*gp<u32>(large_string + 4) & 0x80000000u) != 0;
            if (from_ansi == to_ansi) return;
            // {0xFFFF, id}: a resource, the same for both
            if (*gp<u8>(at) == 0xFF && (from_ansi || *gp<u16>(at) == 0xFFFF)) return;
            std::string a = to_ansi ? cp_from_utf16(g_config.acp, text) : std::string();
            size_t n = to_ansi ? a.size() + 1 : (text.size() + 1) * 2;
            to.alloc(n);
            std::memcpy(gp<void>(to.p), to_ansi ? static_cast<const void*>(a.c_str()) : text.c_str(), n);
            at = to.p;
        };
        convert(cs.lpszName, c.arg(3), title.text, names[0]);
        convert(cs.lpszClass, c.arg(1), cname.text, names[1]);
    }
    u64 h = w->hwnd;
    if (!send_struct(c, w, 0x81 /*WM_NCCREATE*/, 0, cs)) {
        PN_INFO("[win32k] CreateWindowEx: WM_NCCREATE failed for '%s'", narrow(str(k->name)).c_str());
        if (window(h)) destroy_window(c, w);
        return 0;
    }
    if (!window(h)) return 0;
    calc_client(c, w);
    if (static_cast<i64>(send_struct(c, w, 0x01 /*WM_CREATE*/, 0, cs)) == -1) {
        if (window(h)) destroy_window(c, w);
        return 0;
    }
    if (!window(h)) return 0;
    // WM_SIZE and WM_MOVE report the client area; a top-level window hears when it is shown.
    if (!w->child()) {
        w->tell_size = true;
    } else {
    Rect cr = w->client();
    Rect pc = to_parent(w, cr);
    send_message(c, w, 0x05 /*WM_SIZE*/, 0, u64(u32(cr.width() & 0xFFFF) | (u32(cr.height()) << 16)));
    send_message(c, w, 0x03 /*WM_MOVE*/, 0, u64(u32(pc.left & 0xFFFF) | (u32(pc.top & 0xFFFF) << 16)));
    }
    if (!window(h)) return 0;
    window_event(EVENT_CREATE, h);
    if (w->child() && !(exstyle & WS_EX_NOPARENTNOTIFY) && w->parent())
        send_message(c, w->parent(), 0x210 /*WM_PARENTNOTIFY*/, 1 /*WM_CREATE*/ | (u64(w->f<u64>(wnd::id) & 0xFFFF) << 16), h);
    if (!window(h)) return 0;
    if (style & WS_VISIBLE) {
        if (style & WS_MAXIMIZE) show_window(c, w, 3);
        else if (style & WS_MINIMIZE) show_window(c, w, 2);
        else show_window(c, w, show_cmd);
    } else if ((style & WS_MAXIMIZE) && w->top_level()) {
        maximize_hidden(c, w);
        if (!window(h)) return 0;
    }
    PN_TRACE("[win32k] window %llx '%s' class '%s' at %d,%d %dx%d", (unsigned long long)h,
             narrow(w->title()).c_str(), narrow(str(k->name)).c_str(), w->rect().left, w->rect().top, w->rect().width(),
             w->rect().height());
    return h;
}

// A part of w is to be drawn: at once what is composed there, which the program need not paint.
static void expose(Window* w, const Rect* r = nullptr) {
    if (w->top()->overlays || w->layer()) damage(r ? *r : w->rect());
    invalidate(w, r, true, true);
}

// What w covered in its parent (or on the screen) shows again.
static void uncover(Window* w, const Rect& r) {
    if (w->parent() == desktop()) damage(shadow_bounds(r));
    else if (w->layer()) damage(r);  // what it covered is all there
    else if (w->parent() && really_visible(w->parent())) expose(w->parent(), &r);
}

// Tells the taskbar about a top-level window.
void shell_event(u32 code, Window* w) {
    WinState& s = state();
    if (s.shell_hooks.empty() || !w || !w->top_level() || w->owner()) return;
    u16 msg = 0;
    if (!nt_success(atom_add(user_atoms(), u"SHELLHOOK", msg))) return;
    for (u64 h : s.shell_hooks)
        if (Window* to = window(h); to && to != w) post_message(to, msg, code, w->hwnd);
}

void shell_task_list() {
    u16 msg = 0;
    if (state().shell_hooks.empty() || !nt_success(atom_add(user_atoms(), u"SHELLHOOK", msg))) return;
    for (u64 h : state().shell_hooks)
        if (Window* to = window(h)) post_message(to, msg, kShellTaskList, 0);
}

// ---- hot keys -----------------------------------------------------------------------------

constexpr u32 MOD_NOREPEAT = 0x4000;

// NtUserRegisterHotKey(hwnd, id, modifiers, vk): MOD_ALT 1, MOD_CONTROL 2, MOD_SHIFT 4, MOD_WIN 8
NTSYS(NtUserRegisterHotKey) {
    Window* w = window(c.arg(0));
    u32 id = c.arg32(1), mods = c.arg32(2), vk = c.arg32(3) & 0xFF, me = w32(c).tid;
    if (c.arg(0) && (!w || w->tid != me)) {
        set_last_error(c, w ? 1408 : 1400);  // ERROR_WINDOW_OF_OTHER_THREAD, ERROR_INVALID_WINDOW_HANDLE
        return 0;
    }
    auto& all = state().hot_keys;
    for (auto& k : all)
        if (k.vk == vk && (k.mods & 15) == (mods & 15) && !(k.hwnd == c.arg(0) && k.tid == me && k.id == id)) {
            set_last_error(c, 1409);  // ERROR_HOTKEY_ALREADY_REGISTERED
            return 0;
        }
    std::erase_if(all, [&](auto& k) { return k.hwnd == c.arg(0) && k.tid == me && k.id == id; });
    queue_of(me);  // for the message
    all.push_back({c.arg(0), me, id, mods, vk});
    return 1;
}

NTSYS(NtUserUnregisterHotKey) {
    u32 id = c.arg32(1), me = w32(c).tid;
    if (std::erase_if(state().hot_keys, [&](auto& k) { return k.hwnd == c.arg(0) && k.tid == me && k.id == id; })) return 1;
    set_last_error(c, 1419);  // ERROR_HOTKEY_NOT_REGISTERED
    return 0;
}

bool hot_key(u8 vk, u32 mods) {
    // The order of the bits is another one here.
    u32 want = (mods & 4 ? 1 : 0) | (mods & 2) | (mods & 1 ? 4 : 0) | (mods & 8);
    for (auto& k : state().hot_keys) {
        if (k.vk != vk || (k.mods & 15) != want) continue;
        if ((k.mods & MOD_NOREPEAT) && input_state().eaten == vk) return true;
        u64 lp = want | (u64(vk) << 16);
        if (k.hwnd) post_message(window(k.hwnd), 0x312 /*WM_HOTKEY*/, k.id, lp);
        else post_thread_message(k.tid, 0x312, k.id, lp);
        return true;
    }
    return false;
}

// NtUserSetShellWindowEx(window, its list view)
NTSYS(NtUserSetShellWindowEx) {
    WinState& s = state();
    Window* w = window(c.arg(0));
    if (!w || !w->top_level() || (s.shell && s.shell != w)) {
        set_last_error(c, w ? 5 : 1400);
        return 0;
    }
    s.shell = w;
    set_shell_link(di::spwndShell, w);
    Window* parent = w->parent();
    unlink(w);
    link(w, parent, kBottom);
    return 1;
}

NTSYS(NtUserSetProgmanWindow) {
    set_shell_link(di::spwndProgman, window(c.arg(0)));
    return 1;
}

NTSYS(NtUserSetTaskmanWindow) {
    set_shell_link(di::spwndTaskman, window(c.arg(0)));
    return 1;
}

// The window that shell32, in any process, tells of changes.
NTSYS(NtUserSetShellChangeNotifyHWND) {
    for (bool composited : {false, true}) *gp<u64>(desktop_info(composited) + di::hwndShellChangeNotify) = c.arg(0);
    return 1;
}

u32 shell_pid() { return state().shell ? state().shell->pid : 0; }

bool shell_shown() {
    for (u64 h : state().shell_hooks)
        if (Window* w = window(h); w && w->visible()) return true;
    return false;
}

NTSYS(NtUserRegisterShellHookWindow) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    auto& all = state().shell_hooks;
    if (std::find(all.begin(), all.end(), w->hwnd) == all.end()) all.push_back(w->hwnd);
    return 1;
}

NTSYS(NtUserDeregisterShellHookWindow) {
    std::erase(state().shell_hooks, c.arg(0));
    return 1;
}

// What is left once a window knows that it goes: its children, then the last message.
static void end_window(Call& c, Window* w) {
    while (Window* k = w->first_child()) {
        if (k->destroying || k->tid != w->tid) {
            unlink(k);
            set_link(k, wnd::spwndParent, nullptr);
            continue;
        }
        destroy_window(c, k);
    }
    if (w->dead) return;
    send_message(c, w, 0x82 /*WM_NCDESTROY*/, 0, 0);
    bury(w);
}

void destroy_window(Call& c, Window* w) {
    if (!w || w == state().desktop || w == state().messages) return;
    u64 h = w->hwnd;
    if (w->destroying) {
        // Its own WM_DESTROY destroys it once more: that call is the one that finishes, as the pages of
        // property sheets count on, which free what WM_NCDESTROY would go to.
        if (!w->telling) return;
        w->telling = false;
        send_message(c, w, 0x02 /*WM_DESTROY*/, 0, 0);
        if (!w->dead) end_window(c, w);
        return;
    }
    if (call_hooks(c, WH_CBT, HCBT_DESTROYWND, h, 0) || w->dead) return;
    bool top = w->top_level();
    if (w->visible()) {
        shell_event(kShellDestroyed, w);
        bool was = really_visible(w);
        w->style() &= ~WS_VISIBLE;
        relayout();
        if (was) uncover(w, w->rect());
        Queue& q = queue_of(w->tid);
        if (top && (q.active == h || !q.active)) activate_next(&c, w);
        if (w->dead) return;
    }
    w->destroying = true;
    view_gone(w);
    if (!top && !(w->exstyle() & WS_EX_NOPARENTNOTIFY) && w->child() && w->parent())
        send_message(c, w->parent(), 0x210 /*WM_PARENTNOTIFY*/, 2 | (u64(w->f<u64>(wnd::id) & 0xFFFF) << 16), h);
    // What it owns goes with it.
    if (top) {
        std::vector<Window*> owned;
        for (Window* k = desktop()->first_child(); k; k = k->next())
            if (k->owner() == w) owned.push_back(k);
        for (Window* o : owned) {
            if (o->dead) continue;
            if (o->tid == w->tid) destroy_window(c, o);
            else set_link(o, wnd::spwndOwner, nullptr);
        }
    }
    w->telling = true;
    send_message(c, w, 0x02 /*WM_DESTROY*/, 0, 0);
    if (w->dead) return;
    w->telling = false;
    end_window(c, w);
}

static void reap(Window* w) {
    if (w->dead) return;
    while (Window* k = w->first_child()) {
        reap(k);
        if (w->first_child() == k) unlink(k);
    }
    if (w->visible() && w->parent()) {
        w->style() &= ~WS_VISIBLE;
        uncover(w, w->rect());
    }
    bury(w);
}

// Window records are shared with user32, including those of child windows.
void update_window_dpi() {
    const u32 dpi = system_dpi();
    for (u64 p : handle_objects(TYPE_WINDOW)) {
        Window* w = at(p);
        if (!w) continue;
        w->f<u16>(wnd::dpi) = w->f<u16>(wnd::dpi + 2) = static_cast<u16>(dpi);
        u32& context = w->f<u32>(wnd::dpiContext);
        if ((context & 0xF) < 2) context = (context & 0xFF) | (dpi << 8);
    }
}

// Run on the window's thread. A suggested rectangle must live through the
// procedure call, so it cannot be the lParam of a posted message.
void notify_window_dpi(Call& c, Window* w, u32 before) {
    const u32 dpi = system_dpi();
    if (dpi == before) return;
    if ((w->f<u32>(wnd::dpiContext) & 0xF) >= 2) {
        Rect r = w->rect();
        auto scale = [&](i32 n) { return static_cast<i32>((i64(n) * dpi + before / 2) / before); };
        if (!(w->style() & (WS_MINIMIZE | WS_MAXIMIZE))) {
            r.right = r.left + scale(r.width());
            r.bottom = r.top + scale(r.height());
        }
        send_struct(c, w, 0x2E0 /*WM_DPICHANGED*/, dpi | (dpi << 16), r);
    }
    if (!w->dead && w->visible()) {
        if ((w->style() & WS_CAPTION) == WS_CAPTION) {
            const Rect client = w->client();
            set_window_pos(c, w, 0, 0, 0, 0, 0, 0x37 /*SWP_FRAMECHANGED, no move, size, z or activation*/);
            if (!w->dead) invalidate(w, nullptr, true, true);
            // Fixed dialogs lay their controls out once. Keep their client area
            // intact when the new caption takes up more or less space.
            if (!w->dead && !(w->style() & (WS_MINIMIZE | WS_MAXIMIZE | WS_THICKFRAME))) {
                const i32 dx = client.width() - w->client().width(), dy = client.height() - w->client().height();
                if (dx || dy) set_window_pos(c, w, 0, 0, 0, w->rect().width() + dx, w->rect().height() + dy, 0x16);
            }
        }
        if (!w->dead) invalidate(w, nullptr, true, true);
    }
}

void thread_gone(u32 tid) {
    UserGuard g;
    std::vector<Window*> mine;
    for (u64 p : handle_objects(TYPE_WINDOW))
        if (Window* w = at(p); w && w->tid == tid) mine.push_back(w);
    for (Window* w : mine) reap(w);
    std::erase_if(state().hot_keys, [&](auto& k) { return k.tid == tid; });
    raw_gone(tid);
    if (Input& in = input_state(); in.clip_tid == tid) in.clip_tid = 0;
    queue_gone(tid);
    hooks_gone(tid);
    window_hooks_gone(tid);
    // The keyboard goes to whoever is in front now.
    if (!foreground_thread()) {
        for (Window* k = desktop()->first_child(); k; k = k->next()) {
            if (!can_activate(k) || k->tid == tid) continue;
            activate(nullptr, k);
            break;
        }
    }
}

// A window is shown and comes to the front, unless another program came there meanwhile: w has been in front, and its thread is yet to hear that it
// no longer is; or w is the shell's desktop, which can take longer to start than a program. It took the keyboard from that.
static void activate_shown(Call& c, Window* w) {
    const Queue* front = find_queue(foreground_thread());
    if (front && front->pid != w->pid && (queue_of(w->tid).active == w->hwnd || w == state().shell)) return;
    activate(&c, w);
}

constexpr i32 kMinimizedWidth = 160, kMinimizedHeight = 28;  // at 96 DPI

bool set_window_pos(Call& c, Window* w, u64 hafter, i32 x, i32 y, i32 cx, i32 cy, u32 flags) {
    if (!w || w == state().desktop || w->dead) return false;
    if ((flags & SWP_ASYNCWINDOWPOS) && leave_to_thread(c, w, Sent::Place, flags, hafter, Rect{x, y, x + cx, y + cy})) return true;
    if (w->maximized_bare && (flags & 0x23) == 0x23 && (w->style() & (WS_MAXIMIZE | WS_CAPTION)) == (WS_MAXIMIZE | WS_CAPTION)) {
        // It has got its caption since, as Visual Studio's window does: now it leaves the taskbar free.
        w->maximized_bare = false;
        const MinMaxInfo mm = min_max_info(c, w);
        if (w->dead) return false;
        x = mm.max_pos[0], y = mm.max_pos[1], cx = mm.max_size[0], cy = mm.max_size[1];
        flags &= ~3u;
    }
    u64 h = w->hwnd;
    Rect before = w->rect();
    Rect before_client = w->client();
    bool was_visible = really_visible(w);
    Rect cur = to_parent(w, w->rect());
    if (flags & 0x1 /*SWP_NOSIZE*/) { cx = cur.width(); cy = cur.height(); }
    if (flags & 0x2 /*SWP_NOMOVE*/) { x = cur.left; y = cur.top; }
    struct WindowPos {
        u64 hwnd, after;
        i32 x, y, cx, cy;
        u32 flags, pad;
    } wp{h, hafter, x, y, cx, cy, flags, 0};
    if (!(flags & 0x400 /*SWP_NOSENDCHANGING*/)) {
        send_struct(c, w, 0x46 /*WM_WINDOWPOSCHANGING*/, 0, wp);
        if (w->dead) return false;
        flags = wp.flags;
        hafter = wp.after;
        cur = to_parent(w, w->rect());
        if (flags & 0x1) { wp.cx = cur.width(); wp.cy = cur.height(); }
        if (flags & 0x2) { wp.x = cur.left; wp.y = cur.top; }
        x = wp.x; y = wp.y; cx = wp.cx; cy = wp.cy;
    }
    if (w->style() & WS_MINIMIZE) {
        // It has the size of its title bar, and out of sight it stays there. Where it is given a place all the same, as LINE's window
        // is, it was on the desktop with nothing in it.
        if (!(flags & 0x1)) cx = dp(kMinimizedWidth), cy = dp(kMinimizedHeight);
        if (!(flags & 0x2) && cur.left <= -32000 && cur.top <= -32000) x = y = -32000;
    }
    cx = std::clamp(cx, 0, 32767);
    cy = std::clamp(cy, 0, 32767);
    bool top = w->top_level();
    bool reordered = false;
    if (!(flags & 0x4 /*SWP_NOZORDER*/) && w->parent()) {
        Window* p = w->parent();
        i32 special = static_cast<i32>(hafter);
        if (top && special >= -2 && special <= 0) {
            if (special == -1) w->exstyle() |= WS_EX_TOPMOST;
            if (special == -2) w->exstyle() &= ~WS_EX_TOPMOST;
            raise_window(w);
        } else {
            Window* after = special == 1 ? kBottom : special <= 0 ? nullptr : window(hafter);
            if (after && after != kBottom && after->parent() != p) after = nullptr;
            if (after != w) {
                if (top) damage(w);
                unlink(w);
                link(w, p, after);
            }
        }
        reordered = true;
    }
    bool shown = w->visible();
    if (flags & 0x40 /*SWP_SHOWWINDOW*/) w->style() |= WS_VISIBLE;
    if (flags & 0x80 /*SWP_HIDEWINDOW*/) w->style() &= ~WS_VISIBLE;
    if (shown != w->visible()) shell_event(shown ? kShellDestroyed : kShellCreated, w);
    Rect nr = from_parent(w, Rect{x, y, x + cx, y + cy});
    bool moved = nr.left != before.left || nr.top != before.top;
    bool sized = nr.width() != before.width() || nr.height() != before.height();
    bool frame = (flags & 0x20 /*SWP_FRAMECHANGED*/) != 0, all = true;
    if (moved && !sized && !frame) {
        offset_window(w, nr.left - before.left, nr.top - before.top);
    } else if (sized || moved || frame) {
        w->rect() = nr;
        Rect oldc = w->client();
        // Children keep their place relative to the client origin.
        i32 dx = mirrored(w) ? nr.right - before.right : nr.left - before.left, dy = nr.top - before.top;
        shift(w->client(), dx, dy);
        offset_tree(w, dx, dy);
        relayout();
        all = calc_client(c, w, true) || std::memcmp(&w->client(), &before_client, sizeof(Rect)) != 0;
        if (w->dead) return false;
        if (oldc.width() != w->client().width() || oldc.height() != w->client().height()) w->set_update(Rect{});
    }
    relayout();
    bool now_visible = really_visible(w);
    if (frame && !all && !sized && !moved && !reordered && was_visible && now_visible) {
        // Only the frame is painted again. LibreOffice sets a theme for each thing that it paints in dark colors, by which its window
        // hears of a new frame: it painted without end.
        if (top) damage(w);
        if (!(flags & 0x8) || top) frame_changed(w);
    } else if (!(flags & 0x8 /*SWP_NOREDRAW*/) || top) {
        if (was_visible && (moved || sized || !now_visible)) uncover(w, before);
        if (now_visible && top) {
            damage(w);
            if (sized || frame || !was_visible) invalidate(w, nullptr, true, true);
        } else if (now_visible && (sized || moved || frame || !was_visible || reordered)) {
            expose(w);
        }
    }
    // SWP_NOCLIENTSIZE / SWP_NOCLIENTMOVE tell DefWindowProc not to send WM_SIZE / WM_MOVE.
    const Rect& ac = w->client();
    bool client_sized = ac.width() != before_client.width() || ac.height() != before_client.height();
    bool client_moved = ac.left != before_client.left || ac.top != before_client.top;
    u32 done = flags | (moved ? 0 : 2u) | (sized ? 0 : 1u) | (client_sized ? 0 : 0x800u) | (client_moved ? 0 : 0x1000u);
    wp = WindowPos{h, hafter, x, y, cx, cy, done, 0};
    if (top && !(flags & 0x10 /*SWP_NOACTIVATE*/) && now_visible && !(flags & 0x4) && can_activate(w)) {
        activate_shown(c, w);
        if (w->dead) return false;
    }
    if (w->child() && !(flags & 0x10)) {  // how MDI learns which of its windows is the active one
        send_message(c, w, 0x22 /*WM_CHILDACTIVATE*/, 0, 0);
        if (w->dead) return false;
    }
    if (now_visible && !(flags & 0x2000 /*SWP_DEFERERASE*/)) erase_now(c, w);
    if (w->dead) return false;
    // Not if all is as it was: AnyDesk's window sets its size again each time that it is told.
    if (moved || sized || frame || reordered || (flags & 0xC0 /*SWP_SHOWWINDOW, SWP_HIDEWINDOW*/))
        send_struct(c, w, 0x47 /*WM_WINDOWPOSCHANGED*/, 0, wp);
    if (w->dead) return false;
    if (top && was_visible && !now_visible && queue_of(w->tid).active == h) activate_next(&c, w);
    return !w->dead;
}

// Where a minimized window goes: out of sight where a taskbar has a button for it, else title bars side by side at the bottom left.
static Rect minimized_place(Window* w) {
    const i32 kw = dp(kMinimizedWidth), kh = dp(kMinimizedHeight);
    if (w->top_level())
        for (Window* k = desktop()->first_child(); k; k = k->next())
            if (k->cls && !k->destroying && str(k->cls->name) == u"Shell_TrayWnd") return Rect{-32000, -32000, -32000 + kw, -32000 + kh};
    i32 per_row = std::max(1, screen_w() / kw);
    for (i32 i = 0;; ++i) {
        i32 x = (i % per_row) * kw, y = screen_h() - kh * (i / per_row + 1);
        Rect r{x, y, x + kw, y + kh};
        bool taken = false;
        for (Window* k = desktop()->first_child(); k; k = k->next())
            if (k != w && k->visible() && (k->style() & WS_MINIMIZE) && !intersect(k->rect(), r).empty()) taken = true;
        if (!taken) return r;
    }
}

// All views share one screen, as large as the largest. A dialog that is put in the middle of that may be outside a smaller view, which is all
// that shows it: it goes to the middle of its view.
static bool fit_view(Window* w, const Window* view, Rect& r) {
    if (intersect(r, Rect{0, 0, screen_w(), screen_h()}).empty()) return false;
    const bool sizes = (w->style() & WS_THICKFRAME) != 0;
    const i32 edge = sizes ? 2 * frame_width(w) : 0;
    if (r.left >= -edge && r.top >= -edge && r.right <= view->view_w + edge && r.bottom <= view->view_h + edge) return false;
    const i32 cx = sizes ? std::min(r.width(), view->view_w) : r.width(), cy = sizes ? std::min(r.height(), view->view_h) : r.height();
    const i32 x = std::max(0, (view->view_w - cx) / 2), y = std::max(0, (view->view_h - cy) / 2);
    if (x == r.left && y == r.top && cx == r.width() && cy == r.height()) return false;
    r = Rect{x, y, x + cx, y + cy};
    return true;
}

// What the program draws is just the screen: a game in full screen. Its frame, if any, is outside on purpose.
bool fills_screen(Window* w) {
    const Rect c = w->client(), s = desktop()->rect();
    return w->top_level() && !w->view_w && c.left == s.left && c.top == s.top && c.right == s.right && c.bottom == s.bottom;
}

// Programs open their windows as large as suits a monitor. On a phone, above all upright and with everything drawn large, the
// buttons of such a window are off the screen, and its edges, too: one that can be sized gets a size and a place that fit, another one a
// place, unless it is out of sight on purpose. True if they are others.
bool fit_screen(Window* w, Rect& r) {
    if (!w->top_level() || (w->style() & WS_CAPTION) != WS_CAPTION || (w->exstyle() & WS_EX_TOOLWINDOW) || w->view_w) return false;
    if (const Window* view = dialog_of(w)) return fit_view(w, view, r);
    const Rect work = work_area();
    if (!(w->style() & WS_THICKFRAME)) {
        if (intersect(r, work).empty()) return false;
        const i32 x = std::max(work.left, std::min(r.left, work.right - r.width())), y = std::max(work.top, std::min(r.top, work.bottom - r.height()));
        if (x == r.left && y == r.top) return false;
        r = offset(r, x - r.left, y - r.top);
        return true;
    }
    const i32 edge = 2 * frame_width(w);  // most of the frame cannot be seen
    if (r.left >= work.left - edge && r.top >= work.top - edge && r.right <= work.right + edge && r.bottom <= work.bottom + edge) return false;
    const i32 cx = std::min(r.width(), work.width()), cy = std::min(r.height(), work.height());
    const i32 x = std::max(work.left, std::min(r.left, work.right - cx)), y = std::max(work.top, std::min(r.top, work.bottom - cy));
    r = Rect{x, y, x + cx, y + cy};
    return true;
}

// Makes w a maximized window, and says where that is. The program is asked, and can end it.
static Rect maximized_place(Call& c, Window* w) {
    MinMaxInfo mm = min_max_info(c, w);
    if (w->dead) return {};
    const bool top = w->top_level();
    w->style() = (w->style() | WS_MAXIMIZE) & ~WS_MINIMIZE;
    w->maximized_bare = top && (w->style() & WS_CAPTION) != WS_CAPTION && !w->view_w;
    if (!top && w->parent()) {  // an MDI child fills its parent
        Rect pc = w->parent()->client();
        return Rect{-8, -8, pc.width() + 8, pc.height() + 8};
    }
    return Rect{mm.max_pos[0], mm.max_pos[1], mm.max_pos[0] + mm.max_size[0], mm.max_pos[1] + mm.max_size[1]};
}

// A window that is made maximized and hidden has its size at once: who shows it later only says "show".
static void maximize_hidden(Call& c, Window* w) {
    w->normal = w->rect();
    w->have_normal = true;
    Rect r = maximized_place(c, w);
    if (!w->dead) set_window_pos(c, w, 0, r.left, r.top, r.width(), r.height(), 0x4 | 0x10 | 0x20 /*NOZORDER, NOACTIVATE, FRAMECHANGED*/);
}

bool show_window(Call& c, Window* w, u32 cmd) {
    if (!w || w->dead) return false;
    bool was = w->visible();
    u32 st = w->style();
    bool top = w->top_level();
    if (cmd == 10) cmd = 1;          // SW_SHOWDEFAULT
    if (cmd == 11) cmd = 6;          // SW_FORCEMINIMIZE
    if (cmd == 0 && !was) return was;
    bool minimize = cmd == 2 || cmd == 6 || cmd == 7;
    if (cmd == 9 && (st & WS_MINIMIZE) && w->was_maximized) cmd = 3;  // back to maximized
    bool maximize = cmd == 3;
    bool normal = cmd == 1 || cmd == 9 || cmd == 4;
    if ((minimize || maximize || (normal && (st & (WS_MINIMIZE | WS_MAXIMIZE)))) && (call_hooks(c, WH_CBT, HCBT_MINMAX, w->hwnd, cmd) || w->dead)) return was;
    if ((minimize && (st & WS_MINIMIZE) && was) || (maximize && (st & WS_MAXIMIZE) && was) ||
        (!minimize && !maximize && cmd != 0 && was && !(normal && (st & (WS_MINIMIZE | WS_MAXIMIZE))))) {
        // Not for SW_SHOW: the shell shows its desktop a second time, when a program may be in front already.
        if (top && cmd != 4 && cmd != 5 && cmd != 7 && cmd != 8) activate(&c, w);
        return was;
    }
    if ((cmd != 0) != was) send_message(c, w, 0x18 /*WM_SHOWWINDOW*/, cmd != 0, 0);
    if (w->dead) return was;
    u32 flags = 0x4 /*NOZORDER*/ | 0x1 | 0x2;
    Rect r = to_parent(w, w->rect());
    if (cmd == 0) {
        flags |= 0x80 | 0x10;
    } else {
        flags |= 0x40;
        if ((!(st & (WS_MINIMIZE | WS_MAXIMIZE)) || !w->have_normal) && (minimize || maximize)) {
            w->normal = r;
            w->have_normal = true;
        }
        if (minimize) {
            w->was_maximized = (st & WS_MAXIMIZE) != 0;
            w->style() = (st | WS_MINIMIZE) & ~WS_MAXIMIZE;
            r = minimized_place(w);
            flags = (flags & ~3u) | 0x20 | 0x10;
        } else if (maximize) {
            r = maximized_place(c, w);
            if (w->dead) return was;
            flags = (flags & ~3u) | 0x20;
        } else if (normal && (st & (WS_MINIMIZE | WS_MAXIMIZE))) {
            w->style() &= ~(WS_MINIMIZE | WS_MAXIMIZE);
            if (w->have_normal) r = w->normal;
            fit_screen(w, r);
            flags = (flags & ~3u) | 0x20;
        } else if (w->tell_size && !minimize && !(st & (WS_MINIMIZE | WS_MAXIMIZE)) && fit_screen(w, r)) {
            flags &= ~3u;
        }
        if (cmd == 4 || cmd == 8 || cmd == 7 || (!top && !(w->exstyle() & 0x40 /*WS_EX_MDICHILD*/))) flags |= 0x10;
    }
    set_window_pos(c, w, 0, r.left, r.top, r.width(), r.height(), flags);
    if (w->dead) return was;
    if (cmd != 0 && w->tell_size) {
        w->tell_size = false;
        Rect cr = w->client();
        send_message(c, w, 0x05, minimize ? 1 : w->style() & WS_MAXIMIZE ? 2 : 0, u64(u32(cr.width() & 0xFFFF) | (u32(cr.height()) << 16)));
        if (!w->dead) send_message(c, w, 0x03, 0, u64(u32(cr.left & 0xFFFF) | (u32(cr.top & 0xFFFF) << 16)));
        if (w->dead) return was;
    }
    if (!top) return was;
    if (minimize && cmd != 7) {
        if (queue_of(w->tid).active == w->hwnd) activate_next(&c, w);
    } else if (cmd != 0 && !(flags & 0x10)) {
        activate_shown(c, w);
    }
    return was;
}

void show_window_async(Call& c, Window* w, u32 cmd) {
    if (!leave_to_thread(c, w, Sent::Show, cmd)) show_window(c, w, cmd);
}

// NtUserSetDialogPointer(hwnd, DLG*): a window became a dialog. user32 finds its own data
// for it where DWLP_DLGPROC is.
NTSYS(NtUserSetDialogPointer) {
    Window* w = window(c.arg(0));
    if (!w || w->pid != static_cast<u32>(process().pid)) return 0;
    u64 extra = w->f<u64>(wnd::pExtraBytes);
    if (extra) *gp<u64>(extra + 8) = c.arg(1);
    if (c.arg(1)) w->f<u8>(wnd::state + 2) |= 1;
    else w->f<u8>(wnd::state + 2) &= ~1;
    return 1;
}

// NtUserSetDialogSystemMenu(hwnd): a dialog's own, without what it cannot do; made when shown.
NTSYS(NtUserSetDialogSystemMenu) { return window(c.arg(0)) != nullptr; }

// NtUserShowWindow(hwnd, cmd)
NTSYS(NtUserShowWindow) {
    Window* w = window(c.arg(0));
    return show_window(c, w, c.arg32(1)) ? 1 : 0;
}

// NtUserShowWindowAsync(hwnd, cmd)
NTSYS(NtUserShowWindowAsync) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    show_window_async(c, w, c.arg32(1));
    return 1;  // it was begun; not, as for NtUserShowWindow, whether it was seen before
}

// NtUserSetWindowPos(hwnd, after, x, y, cx, cy, flags)
NTSYS(NtUserSetWindowPos) {
    Window* w = window(c.arg(0));
    return set_window_pos(c, w, c.arg(1), static_cast<i32>(c.arg32(2)), static_cast<i32>(c.arg32(3)),
                          static_cast<i32>(c.arg32(4)), static_cast<i32>(c.arg32(5)), c.arg32(6)) ? 1 : 0;
}

// NtUserArrangeIconicWindows(parent) -> the height of a row of minimized windows; they keep their places
NTSYS(NtUserArrangeIconicWindows) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    for (Window* k = w->first_child(); k; k = k->next())
        if (k->style() & WS_MINIMIZE) return static_cast<u64>(k->rect().height());
    return 0;
}

// NtUserMoveWindow(hwnd, x, y, cx, cy, repaint)
NTSYS(NtUserMoveWindow) {
    Window* w = window(c.arg(0));
    return set_window_pos(c, w, 0, static_cast<i32>(c.arg32(1)), static_cast<i32>(c.arg32(2)),
                          static_cast<i32>(c.arg32(3)), static_cast<i32>(c.arg32(4)),
                          0x4 | 0x10 | (c.arg32(5) ? 0 : 0x8)) ? 1 : 0;
}

// NtUserDestroyWindow(hwnd)
NTSYS(NtUserDestroyWindow) {
    Window* w = window(c.arg(0));
    if (!w) {
        set_last_error(c, 1400);  // ERROR_INVALID_WINDOW_HANDLE
        return 0;
    }
    if (w->tid != w32(c).tid) {
        set_last_error(c, 5);  // ERROR_ACCESS_DENIED
        return 0;
    }
    destroy_window(c, w);
    return 1;
}

// NtUserSetWindowFNID(hwnd, fnid)
NTSYS(NtUserSetWindowFNID) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    u16 fnid = static_cast<u16>(c.arg32(1));
    if (fnid == 0x4000 /*FNID_DESTROY*/) w->f<u16>(wnd::fnid) |= 0x4000;
    else w->f<u16>(wnd::fnid) = fnid;
    return 1;
}

// A window procedure as seen by a caller of the other kind, ANSI or Unicode: a handle, which
// CallWindowProc has us convert the text for. {handle, .., proc@0x10, ansi@0x18}
namespace {
struct ProcHandle {
    u32 pid;
    u64 proc, handle;
    bool ansi;
};
struct ProcHandles {
    svector<ProcHandle> all;
};
ProcHandles& proc_handles() { return shared_state<ProcHandles>(SLOT_PROC_HANDLES); }
u64 find_proc_handle(u64 h) {
    if (h >> 16 != 0xFFFF) return 0;
    for (const ProcHandle& p : proc_handles().all)
        if ((p.handle & 0xFFFF) == (h & 0xFFFF) && p.pid == current_pid()) return handle_object(p.handle, TYPE_CALLPROC);
    return 0;
}
}  // namespace

u64 call_proc_handle(Call&, u64 proc, bool ansi) {
    if (!proc || proc >> 16 == 0xFFFF) return proc;
    UserGuard g;
    for (const ProcHandle& p : proc_handles().all)
        if (p.pid == current_pid() && p.proc == proc && p.ansi == ansi) return 0xFFFF0000u | (p.handle & 0xFFFF);
    u64 obj = heap_alloc(0x28);
    *gp<u64>(obj + 0x10) = proc;
    *gp<u32>(obj + 0x18) = ansi;
    u64 h = handle_alloc(TYPE_CALLPROC, obj, 0);
    proc_handles().all.push_back({current_pid(), proc, h, ansi});
    return 0xFFFF0000u | (h & 0xFFFF);
}
bool unwrap_proc(u64& proc, bool& ansi) {
    UserGuard g;
    u64 obj = find_proc_handle(proc);
    if (!obj) return false;
    proc = *gp<u64>(obj + 0x10);
    ansi = *gp<u32>(obj + 0x18) != 0;
    return true;
}

// NtUserGetCPD(hwnd, flags, proc) -> handle: flags 1 the procedure is Unicode, 2 it is ANSI
NTSYS(NtUserGetCPD) { return call_proc_handle(c, c.arg(2), (c.arg32(1) & 2) != 0); }

// NtUserSetWindowLongPtr / NtUserSetWindowLong(hwnd, index, value, bAnsi) -> old value

// SetParent -> the old parent, or 0. A window that came to lie in itself would have no end for whoever walks the tree,
// the desktop's own process included, so Windows refuses that.
static u64 set_parent(Call& c, Window* w, Window* p) {
    Window* old = w->parent();
    if (!old) {
        set_last_error(c, 5);
        return 0;
    }
    if (within(p, w)) {
        set_last_error(c, 87);
        return 0;
    }
    if (really_visible(w)) uncover(w, w->rect());
    Rect r = to_parent(w, w->rect());
    unlink(w);
    link(w, p, p == desktop() && !(w->exstyle() & WS_EX_TOPMOST) ? last_topmost() : nullptr);
    if (w->surf) {
        shm_free(reinterpret_cast<u64>(w->surf));
        w->surf = nullptr;
    }
    Rect nr = from_parent(w, r);
    offset_window(w, nr.left - w->rect().left, nr.top - w->rect().top);
    if (w->over || w->overlays) w->top()->overlays = true;
    if (really_visible(w)) expose(w);
    return old->hwnd;
}

static u64 set_window_long(Call& c, Window* w, i32 index, u64 v, bool ptr, bool ansi) {
    // 64-bit Windows rejects SetWindowLong (non-Ptr) on pointer-sized indices so a 32-bit call
    // cannot truncate a 64-bit WndProc or handle; 32-bit WOW64 processes use 32-bit pointers.
    if (!ptr && !g_wow && (index == -4 || index == -6 || index == -8 || index == -21)) {
        set_last_error(c, 1413);  // ERROR_INVALID_INDEX
        return 0;
    }
    u64 old = 0;
    switch (index) {
    case -4: {  // GWLP_WNDPROC
        old = w->f<u64>(wnd::lpfnWndProc);
        u8& st = w->f<u8>(wnd::state + 2);
        bool was_ansi = (st & 8) != 0;
        if (was_ansi != ansi && !w->server_proc) old = call_proc_handle(c, old, was_ansi);
        unwrap_proc(v, ansi);
        w->f<u64>(wnd::lpfnWndProc) = v;
        st = static_cast<u8>((st & ~0x0C) | (ansi ? 8 : 0));  // a client procedure
        break;
    }
    case -6: old = w->f<u64>(wnd::hModule); w->f<u64>(wnd::hModule) = v; break;
    case -8: {  // GWLP_HWNDPARENT: the owner of a top-level window, the parent of a child
        Window* o = window(v);
        if (v && !o) return 0;
        if (w->child() && !w->top_level()) return set_parent(c, w, o ? o : desktop());
        if (o && depends_on(o, w)) {
            set_last_error(c, 87);
            return 0;
        }
        old = w->owner() ? w->owner()->hwnd : 0;
        set_link(w, wnd::spwndOwner, o);
        break;
    }
    case -12: old = w->f<u64>(wnd::id); w->f<u64>(wnd::id) = v; break;
    case -16: {  // GWL_STYLE
        old = w->style();
        struct { u32 old_style, new_style; } ss{static_cast<u32>(old), static_cast<u32>(v)};
        send_struct(c, w, 0x7C /*WM_STYLECHANGING*/, u64(-16), ss);
        w->style() = (ss.new_style & ~WS_VISIBLE) | (w->style() & WS_VISIBLE);
        if ((ss.new_style ^ static_cast<u32>(old)) & WS_VISIBLE) {
            if (ss.new_style & WS_VISIBLE) w->style() |= WS_VISIBLE;
            else w->style() &= ~WS_VISIBLE;
            relayout();
            if (w->top_level()) damage(w);
        }
        send_struct(c, w, 0x7D /*WM_STYLECHANGED*/, u64(-16), ss);
        break;
    }
    case -20: {  // GWL_EXSTYLE
        old = w->exstyle();
        struct { u32 old_style, new_style; } ss{static_cast<u32>(old), static_cast<u32>(v)};
        send_struct(c, w, 0x7C, u64(-20), ss);
        const bool layer = w->layer();
        w->exstyle() = (ss.new_style & ~WS_EX_TOPMOST) | (static_cast<u32>(old) & WS_EX_TOPMOST);
        const bool looked = w->layered != 0;
        if (!(ss.new_style & 0x80000)) w->layered = 0, w->own_picture = false;
        relayout();
        if (looked && !w->layered) damage(w);  // it is opaque at once, whether the program paints again or not
        if (w->layer() != layer && really_visible(w)) expose(w);
        send_struct(c, w, 0x7D, u64(-20), ss);
        break;
    }
    case -2: old = w->f<u64>(wnd::theme); w->f<u64>(wnd::theme) = v; break;  // without it uxtheme starts anew with every message
    case -21: old = w->f<u64>(wnd::dwUserData); w->f<u64>(wnd::dwUserData) = v; break;
    default:
        if (index >= 0 && index + (ptr ? 8 : 4) <= w->cls->cbwnd) {
            u64 p = w->f<u64>(wnd::pExtraBytes) + u64(index);
            if (ptr) {
                old = *gp<u64>(p);
                *gp<u64>(p) = v;
            } else {
                old = *gp<u32>(p);
                *gp<u32>(p) = static_cast<u32>(v);
            }
        } else {
            PN_INFO("[win32k] SetWindowLong index %d is not supported", index);
        }
    }
    return old;
}

NTSYS(NtUserSetWindowLongPtr) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    return set_window_long(c, w, static_cast<i32>(c.arg32(1)), c.arg(2), true, c.arg32(3) != 0);
}

NTSYS(NtUserSetWindowLong) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    return set_window_long(c, w, static_cast<i32>(c.arg32(1)), c.arg32(2), false, c.arg32(3) != 0);
}

// NtUserSetParent(child, parent) -> old parent
NTSYS(NtUserSetParent) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Window* p = !c.arg(1) ? desktop() : c.arg32(1) == 0xFFFFFFFD ? message_root() : window(c.arg(1));
    return p ? set_parent(c, w, p) : 0;
}

// NtUserDefSetText(hwnd, LARGE_STRING*)
NTSYS(NtUserDefSetText) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    Name n = read_name(c.arg(1), true);
    set_window_text(w, n.text);
    if (w->visible()) shell_event(kShellRedraw, w);
    if (!w->child() && really_visible(w)) {
        draw_frame(w);
    }
    return 1;
}

// NtUserInternalGetWindowText(hwnd, buffer, chars) -> chars copied
NTSYS(NtUserInternalGetWindowText) {
    Window* w = window(c.arg(0));
    u64 buf = c.arg(1);
    i32 max = static_cast<i32>(c.arg32(2));
    if (!w || !buf || max <= 0) return 0;
    u32 n = std::min<u32>(static_cast<u32>(w->text.size()), static_cast<u32>(max - 1));
    std::memcpy(gp<void>(buf), w->text.data(), n * 2);
    gp<char16_t>(buf)[n] = 0;
    return n;
}

// NtUserGetAncestor(hwnd, flags): GA_PARENT 1, GA_ROOT 2, GA_ROOTOWNER 3
NTSYS(NtUserGetAncestor) {
    Window* w = window(c.arg(0));
    if (!w || w == state().desktop) return 0;
    switch (c.arg32(1)) {
    case 1: return w->parent() ? w->parent()->hwnd : 0;
    case 2:
        while (w->parent() && w->parent() != state().desktop) w = w->parent();
        return w->hwnd;
    case 3:
        while (w->parent() && w->parent() != state().desktop) w = w->parent();
        while (w->owner()) w = w->owner();
        return w->hwnd;
    }
    return 0;
}

}  // namespace pn::win32k
