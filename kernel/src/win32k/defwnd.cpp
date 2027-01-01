// The server half of DefWindowProc, and NtUserMessageCall, through which user32 sends
// messages and asks for default processing.
//
// user32's DefWindowProc handles some messages itself and passes the ones SHAREDINFO's
// DefWindowMsgs bitmap names to the server; the DefWindowSpecMsgs bitmap names the ones it
// handles on the client.
#include <cstring>

#include "../boot.hpp"
#include "../log.hpp"
#include "../nls.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "keyboard.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

constexpr u32 kServerMsgs[] = {
    0x0002, 0x0006, 0x000b, 0x000c, 0x000f, 0x0010, 0x0011, 0x0013, 0x0014, 0x0018, 0x0020, 0x0021,
    0x0024, 0x0046, 0x0050, 0x0051, 0x007f, 0x0080, 0x0081, 0x0082, 0x0083, 0x0084, 0x0085, 0x0086, 0x0088, 0x00a1, 0x00a2,
    0x00a3, 0x00a5, 0x0100, 0x0104, 0x0105, 0x0106, 0x0112, 0x001f, 0x007b, 0x0205, 0x020a, 0x020e, 0x0313,
    0x0317,
};

i32 lo16(u64 v) { return static_cast<i16>(v & 0xFFFF); }
i32 hi16(u64 v) { return static_cast<i16>((v >> 16) & 0xFFFF); }

}  // namespace

static i32 frame_size(Window* w) {
    u32 s = w->style();
    if (s & WS_MINIMIZE) return 1;
    return std::max(frame_width(w), 1);
}

// Where a caption button is, as draw_frame places them; empty if the window has none.
Rect button_rect(Window* w, u32 hit) {
    u32 s = w->style();
    if (!(s & WS_SYSMENU) || (s & WS_CAPTION) != WS_CAPTION) return Rect{};
    i32 bw = (s & WS_MINIMIZE) || (w->exstyle() & WS_EX_TOOLWINDOW) ? dp(28) : dp(46);
    i32 f = frame_size(w), x = w->rect().right - f, y = w->rect().top + f;
    i32 n = hit == 20 ? 0 : hit == 9 ? 1 : 2;
    if (n && !(s & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX))) return Rect{};
    const bool floating = !w->child() && !(s & (WS_MINIMIZE | WS_MAXIMIZE)) && !w->view_w && !w->layered && !w->has_shape;
    return in_frame(w, Rect{x - bw * (n + 1), floating ? w->rect().top + 1 : y, x - bw * n, y + dp(23)});
}

// WM_NCHITTEST for a point in screen coordinates.
u64 hit_test(Window* w, i32 x, i32 y) {
    Rect r = w->rect(), cl = w->client();
    if (x < r.left || y < r.top || x >= r.right || y >= r.bottom) return 0;  // HTNOWHERE
    if (x >= cl.left && y >= cl.top && x < cl.right && y < cl.bottom) return 1;  // HTCLIENT
    u32 s = w->style();
    if (s & WS_THICKFRAME) {
        i32 b = frame_width(w);
        bool l = x < r.left + b, rt = x >= r.right - b, t = y < r.top + b, bt = y >= r.bottom - b;
        if (t && l) return 13;
        if (t && rt) return 14;
        if (bt && l) return 16;
        if (bt && rt) return 17;
        if (l) return 10;
        if (rt) return 11;
        if (t) return 12;
        if (bt) return 15;
    }
    if ((s & WS_CAPTION) == WS_CAPTION) {
        i32 ct = r.top + frame_size(w);
        if (y >= r.top && y < ct + dp(23)) {
            for (u32 hit : {20u, 9u, 8u}) {
                Rect b = button_rect(w, hit);
                if (x >= b.left && x < b.right && y >= r.top) return hit;
            }
            if ((s & WS_SYSMENU) && !(w->exstyle() & (WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME)) &&
                (mirrored(w) ? x >= r.right - frame_size(w) - dp(26) : x < r.left + frame_size(w) + dp(26)))
                return 3;  // HTSYSMENU
            return 2;  // HTCAPTION
        }
        if (s & WS_MINIMIZE) return 2;
    }
    if (!w->child() && w->menu) {
        i32 mt = r.top + frame_size(w) + ((s & WS_CAPTION) == WS_CAPTION ? dp(23) : 0);
        if (y >= mt && y < mt + menu_bar_height(w)) return 5;  // HTMENU
    }
    if (const Rect v = scroll_bar_rect(w, 1); (s & WS_VSCROLL) && x >= v.left && x < v.right && y >= v.top && y < v.bottom) return 7;
    if ((s & WS_HSCROLL) && y >= cl.bottom && y < cl.bottom + dp(17) && x >= cl.left && x < cl.right) return 6;
    return 18;  // HTBORDER
}

// The mouse went down on a caption button: a command if it comes up there too.
void track_button(Call& c, Window* w, u32 hit) {
    u64 h = w->hwnd;
    Queue& q = queue_of(w->tid);
    Rect b = button_rect(w, hit);
    u32 s = w->style();
    if (hit == 9 && !(s & WS_MAXIMIZEBOX) && !(s & WS_MINIMIZE)) return;
    if (hit == 8 && !(s & WS_MINIMIZEBOX)) return;
    change_capture(c, q, h);
    if (w->dead) return;
    bool over = true, done = false;
    auto show = [&] {
        w->pressed = over ? static_cast<u8>(hit) : 0;
        draw_frame(w);
    };
    show();
    while (window(h) && q.capture == h) {
        Msg m;
        const u32 seen = q.ev.seq.load();
        if (!next_message(c, q, 0, 0x200, 0x20E, true, m)) {
            if (!wait_for_mouse(q, seen)) break;
            continue;
        }
        bool now = m.x >= b.left && m.x < b.right && m.y >= w->rect().top && m.y < b.bottom;
        if (now != over) {
            over = now;
            show();
        }
        if (m.message == 0x202) {
            done = over;
            break;
        }
    }
    if (q.capture == h) change_capture(c, q, 0);
    if (!window(h)) return;
    w->pressed = 0;
    draw_frame(w);
    if (!done) return;
    i32 x, y;
    cursor_pos(x, y);
    s = w->style();
    u32 cmd = hit == 20 ? 0xF060 : hit == 8 ? 0xF020 : (s & (WS_MAXIMIZE | WS_MINIMIZE)) ? 0xF120 : 0xF030;
    send_message(c, w, 0x112, cmd, u64(u32(x) & 0xFFFF) | (u64(u32(y) & 0xFFFF) << 16));
}

static u64 forward(Call& c, Window* w, u32 msg, u64 wp, u64 lp) {
    Window* p = w->child() ? w->parent() : nullptr;
    return p && p != desktop() ? send_message(c, p, msg, wp, lp) : 0;
}

static u64 screen_point(i32 x, i32 y) { return u64(u32(x) & 0xFFFF) | (u64(u32(y) & 0xFFFF) << 16); }

u64 def_window_proc(Call& c, Window* w, u32 msg, u64 wp, u64 lp, bool ansi) {
    switch (msg) {
    case 0x81: {  // WM_NCCREATE
        u64 name = lp ? *gp<u64>(lp + 0x38) : 0;
        if (name && *gp<u16>(name) != 0xFFFF) {
            std::u16string s;
            if (ansi) s = cp_to_utf16(g_config.acp, std::string(gp<char>(name)));
            else s = gp<char16_t>(name);
            set_window_text(w, s);
        }
        // Scroll bars get their state now.
        return 1;
    }
    case 0x317: {  // WM_PRINT(hdc, flags): 2 frame, 4 client area, 8 background, 0x10 children, 1 only if visible
        if (!wp || ((lp & 1) && !really_visible(w))) return 0;
        u64 h = w->hwnd;
        if (lp & 8) send_message(c, w, 0x14 /*WM_ERASEBKGND*/, wp, 0);
        if ((lp & 4) && window(h)) send_message(c, w, 0x318 /*WM_PRINTCLIENT*/, wp, lp);
        if ((lp & 0x10) && window(h)) {
            std::vector<u64> kids;
            for (Window* k = w->first_child(); k; k = k->next())
                if (k->visible()) kids.push_back(k->hwnd);
            for (size_t i = kids.size(); i-- > 0;) {  // from the bottom up
                Window* k = window(kids[i]);
                auto d = dc_get(wp);
                if (!k || !d || !window(h)) continue;
                i32* org = gp<i32>(d->user + dca::ptlViewportOrg);
                i32 dx = d->mirrored() ? k->client().right - w->client().right : k->client().left - w->client().left, dy = k->client().top - w->client().top;
                org[0] += dx;
                org[1] += dy;
                update_matrix(*d);
                send_message(c, k, 0x317, wp, lp & ~2ull);
                if (!(d = dc_get(wp))) break;
                org = gp<i32>(d->user + dca::ptlViewportOrg);
                org[0] -= dx;
                org[1] -= dy;
                update_matrix(*d);
            }
        }
        return 0;
    }
    case 0x46: {  // WM_WINDOWPOSCHANGING: no smaller than the window may be, as when it is made
        if (!lp || (*gp<u32>(lp + 0x20) & 0x1 /*SWP_NOSIZE*/)) return 0;
        const u32 style = w->style();
        if (w->child() || (style & (WS_MINIMIZE | WS_MAXIMIZE)) || (!(style & WS_THICKFRAME) && (style & WS_POPUP))) return 0;
        const MinMaxInfo mm = min_max_info(c, w);
        if (w->dead) return 0;
        i32* size = gp<i32>(lp + 0x18);
        size[0] = std::max(size[0], mm.min_track[0]);
        size[1] = std::max(size[1], mm.min_track[1]);
        return 0;
    }
    case 0x83: {  // WM_NCCALCSIZE
        if (!lp) return 0;
        Rect& r = *gp<Rect>(lp);
        // A child's rectangle is in its parent's client coordinates: inset it the same way.
        Rect sr = r;
        Rect cr = default_client_rect(w, sr);
        r = cr;
        return 0;
    }
    case 0x85:  // WM_NCPAINT
        w->frame_ours = true;
        draw_frame(w);
        menu_bar_by_program(c, w);
        return 0;
    case 0x86:  // WM_NCACTIVATE
        if (w->top_level() && w->nc_active != (wp != 0)) damage(w);
        w->nc_active = wp != 0;
        // user32's GetWindowInfo reads it there; ribbons colour their title by it.
        if (wp) w->f<u8>(wnd::state) |= 0x40;
        else w->f<u8>(wnd::state) &= ~0x40;
        // With -1 the program draws its frame itself; what DWM draws changes all the same.
        if (w->glass) redraw_title(w);
        else draw_frame(w);
        menu_bar_by_program(c, w);
        return 1;
    case 0x7f:  // WM_GETICON
        return wp == 1 ? w->icon : w->icon_small;
    case 0x80: {  // WM_SETICON
        u64& slot = wp == 1 ? w->icon : w->icon_small;
        u64 old = slot;
        slot = lp;
        if (old != lp) redraw_title(w);
        return old;
    }
    case 0x0b:  // WM_SETREDRAW
        if (wp) w->style() |= WS_VISIBLE;
        else w->style() &= ~WS_VISIBLE;
        ++layout_generation();
        return 0;
    case 0x20: {  // WM_SETCURSOR: the parent first, then the class's
        if (w->child() && w->parent() != desktop() && forward(c, w, msg, wp, lp)) return 1;
        if (w->dead) return 1;
        Window* k = window(wp);
        if ((lp & 0xFFFF) == 1 && k && k->cls->cursor) input_state().cursor = k->cls->cursor;
        return 0;
    }
    case 0x7b:  // WM_CONTEXTMENU
        if (w->child()) return forward(c, w, msg, wp, lp);
        if (static_cast<u32>(lp) != 0xFFFFFFFF) {
            u64 hit = hit_test(w, lo16(lp), hi16(lp));
            if ((hit == 2 || hit == 3) && (w->style() & WS_SYSMENU))
                track_popup(c, system_menu(c, w), 2, lo16(lp), hi16(lp), w, nullptr);
        }
        return 0;
    case 0x205: {  // WM_RBUTTONUP
        send_message(c, w, 0x7b, w->hwnd, screen_point(screen_x(w, lo16(lp)), w->client().top + hi16(lp)));
        return 0;
    }
    case 0xa5:  // WM_NCRBUTTONUP
        send_message(c, w, 0x7b, w->hwnd, lp);
        return 0;
    case 0x20a: case 0x20e:  // WM_MOUSEWHEEL, WM_MOUSEHWHEEL
        return forward(c, w, msg, wp, lp);
    case 0x1f:  // WM_CANCELMODE
        if (Queue& q = queue_of(w->tid); q.capture == w->hwnd) {
            if (q.menu_owner == w->hwnd) cancel_menu(c, w);
            if (q.capture == w->hwnd) change_capture(c, q, 0);
        }
        return 0;
    case 0x0c: {  // WM_SETTEXT
        std::u16string s;
        if (lp) s = ansi ? cp_to_utf16(g_config.acp, std::string(gp<char>(lp))) : std::u16string(gp<char16_t>(lp));
        set_window_text(w, s);
        redraw_title(w);
        if (w->visible()) shell_event(kShellRedraw, w);
        return 1;
    }
    case 0x14: {  // WM_ERASEBKGND
        u64 hbr = w->cls ? w->cls->background : 0;
        if (!hbr) return 0;
        auto d = dc_get(wp);
        if (!d) return 0;
        Rect r = dc_bounds(*d);
        if (hbr <= 31) fill(*d, r, to_pixel(sys_color(static_cast<int>(hbr) - 1)));
        else fill_brush(*d, r, hbr);
        return 1;
    }
    case 0x0f:  // WM_PAINT: erase and validate
        erase_now(c, w);
        w->set_update(Rect{});
        w->erase = false;
        if (w->ncpaint) paint_frame(c, w);
        return 0;
    case 0x10:  // WM_CLOSE
        destroy_window(c, w);
        return 0;
    case 0x11: case 0x13:  // WM_QUERYENDSESSION, WM_QUERYOPEN
        return 1;
    case 0x06:  // WM_ACTIVATE
        if ((wp & 0xFFFF) && !(w->style() & WS_MINIMIZE)) set_focus(c, w);
        return 0;
    case 0x21: {  // WM_MOUSEACTIVATE
        u64 r = forward(c, w, msg, wp, lp);
        return r ? r : 1;
    }
    case 0x84:  // WM_NCHITTEST
        return hit_test(w, lo16(lp), hi16(lp));
    case 0xa1: {  // WM_NCLBUTTONDOWN
        switch (wp) {
        case 2: send_message(c, w, 0x112, 0xF012, lp); break;                             // SC_MOVE
        case 3: send_message(c, w, 0x112, 0xF093, lp); break;                             // SC_MOUSEMENU
        case 5: send_message(c, w, 0x112, 0xF095, lp); break;
        case 6: send_message(c, w, 0x112, 0xF086, lp); break;                             // SC_HSCROLL
        case 7: send_message(c, w, 0x112, 0xF077, lp); break;                             // SC_VSCROLL
        case 8: case 9: case 20: track_button(c, w, static_cast<u32>(wp)); break;
        default:
            if (wp >= 10 && wp <= 17) send_message(c, w, 0x112, 0xF000 + (wp - 9), lp);  // SC_SIZE
        }
        return 0;
    }
    case 0xa3: {  // WM_NCLBUTTONDBLCLK
        u32 s = w->style();
        if (wp == 2 && (s & WS_MINIMIZE)) send_message(c, w, 0x112, 0xF122, lp);
        else if (wp == 2 && (s & WS_MAXIMIZEBOX)) send_message(c, w, 0x112, (s & WS_MAXIMIZE) ? 0xF122 : 0xF032, lp);
        else if (wp == 3) send_message(c, w, 0x112, 0xF063, lp);
        else if (wp != 2) return def_window_proc(c, w, 0xa1, wp, lp, ansi);
        return 0;
    }
    case 0x313:  // the taskbar asks for the window's menu, at a point on the screen
        if (enabled(w) && (w->style() & WS_SYSMENU)) {
            activate(&c, w);
            if (!w->dead) track_popup(c, system_menu(c, w), 0, lo16(lp), hi16(lp), w, nullptr);
        }
        return 0;
    case 0x112: {  // WM_SYSCOMMAND
        u32 low = static_cast<u32>(wp & 0xF);
        if (!enabled(w) || call_hooks(c, WH_CBT, HCBT_SYSCOMMAND, wp, lp) || w->dead) return 0;
        switch (wp & 0xFFF0) {
        case 0xF000: move_size_loop(c, w, low ? low + 9 : 0, low == 0); break;           // SC_SIZE
        case 0xF010:                                                                      // SC_MOVE
            if (w->style() & WS_MINIMIZE) send_message(c, w, 0x112, 0xF120, lp);          // a tap restores
            else move_size_loop(c, w, 2, low == 0);
            break;
        case 0xF020: if (!(w->style() & WS_MINIMIZE)) show_window(c, w, 6); break;        // SC_MINIMIZE
        case 0xF030:                                                                      // SC_MAXIMIZE
            // Nothing for a window with the style already, also a hidden one: Chrome gives its window the style
            // and the command before it is ready to be shown and made active.
            if (!(w->style() & WS_MAXIMIZE)) show_window(c, w, 3);
            break;
        case 0xF060: send_message(c, w, 0x10, 0, 0); break;                               // SC_CLOSE
        case 0xF070: track_scroll_bar(c, w, 1, lo16(lp), hi16(lp)); break;
        case 0xF080: track_scroll_bar(c, w, 0, lo16(lp), hi16(lp)); break;
        case 0xF090: track_menu_bar(c, w, true, lo16(lp), hi16(lp), low == 3 ? ' ' : 0); break;
        case 0xF100: track_menu_bar(c, w, false, 0, 0, static_cast<u32>(lp)); break;      // SC_KEYMENU
        case 0xF120: show_window(c, w, 9); break;                                         // SC_RESTORE
        case 0xF130: shell_task_list(); break;                                            // SC_TASKLIST
        }
        return 0;
    }
    case 0x50: {  // WM_INPUTLANGCHANGEREQUEST: activate the layout and tell the window
        const u32 next = klid_from_hkl(lp);
        if (!next) return 0;
        Queue& q = queue_of(w->tid);
        if (next == thread_layout(w->tid)) return 0;
        q.layout = next;
        q.accent = 0;
        Window* top = w->top();
        if (top && top != desktop()) send_message(c, top, 0x51, layout_charset(next), layout_handle_of(next));
        return 0;
    }
    case 0x51: {  // WM_INPUTLANGCHANGE: a child can destroy itself or its siblings while handling it.
        std::vector<u64> children;
        for (Window* k = w->first_child(); k; k = k->next()) children.push_back(k->hwnd);
        for (u64 h : children)
            if (Window* k = window(h)) send_message(c, k, 0x51, wp, lp);
        return 0;
    }
    case 0x100:  // WM_KEYDOWN
        return 0;
    case 0x104:  // WM_SYSKEYDOWN
        if (wp == 0x73 && (key_modifiers(queue_of(w->tid).keys) & 4)) {  // Alt+F4
            Window* t = w->top();
            if (!(t->cls->style & 0x200 /*CS_NOCLOSE*/)) post_message(t, 0x112, 0xF060, 0);
        }
        return 0;
    case 0x105:  // WM_SYSKEYUP: Alt alone, or F10, goes to the menu
        if (((wp == 0x12 || wp == 0xA4 || wp == 0xA5) && input_state().alt_alone) || (wp == 0x79 && !key_modifiers(queue_of(w->tid).keys))) {
            input_state().alt_alone = false;
            Window* t = w->top();
            if (t->tid == w->tid) send_message(c, t, 0x112, 0xF100, 0);
        }
        return 0;
    case 0x106: {  // WM_SYSCHAR
        if (wp == 0x0D || wp == 0x1B || wp == 0x09) return 0;
        Window* t = w->top();
        u64 ch = wp >= 'a' && wp <= 'z' ? wp - 32 : wp;
        if (t->tid == w->tid) send_message(c, t, 0x112, 0xF100, ch);
        return 0;
    }
    default:
        return 0;
    }
}

// The DefWindowMsgs and DefWindowSpecMsgs bitmaps (for SHAREDINFO): server messages, and
// everything else below WM_USER for the client.
namespace {
struct Maps {
    u64 server, client, all;
    Maps() {
        server = shm_alloc(0x80);
        client = shm_alloc(0x80);
        all = shm_alloc(0x80);
        std::memset(gp<void>(client), 0xFF, 0x80);
        std::memset(gp<void>(all), 0xFF, 0x80);
        for (u32 m : kServerMsgs) {
            gp<u8>(server)[m >> 3] |= static_cast<u8>(1u << (m & 7));
            gp<u8>(client)[m >> 3] &= static_cast<u8>(~(1u << (m & 7)));
        }
    }
};
}  // namespace

void fill_default_message_maps(u64 sh) {
    constexpr u32 kMax = 0x3ff;
    Maps& m = shared_state<Maps>(SLOT_MSGMAPS);
    // The controls' own procedures take every message below WM_USER; what they leave goes
    // to DefWindowProc from there.
    for (u64 i = 0; i < 31; ++i) {
        *gp<u32>(sh + si::awmControl + i * 0x10) = kMax;
        *gp<u64>(sh + si::awmControl + i * 0x10 + 8) = m.all;
    }
    *gp<u32>(sh + si::DefWindowMsgs) = kMax;
    *gp<u64>(sh + si::DefWindowMsgs + 8) = m.server;
    *gp<u32>(sh + si::DefWindowSpecMsgs) = kMax;
    *gp<u64>(sh + si::DefWindowSpecMsgs + 8) = m.client;
}

namespace {
// Text in a message between an ANSI caller and a Unicode window, or the other way round.
struct MessageText {
    HeapBlock buf, names[2];
    u64 out = 0, room = 0;  // where text the window gives goes, and how many characters fit
    bool to_ansi = false;
    u64 lp;

    MessageText(Call& c, Window* w, u32 msg, u64 wp, u64 lp0, bool from_ansi, bool wants_ansi) : lp(lp0) {
        if (from_ansi == wants_ansi || !lp0 || lp0 == ~0ull || w->server_proc) return;
        u32 style = w->style();
        bool list = msg >= 0x180 && msg <= 0x1B7, combo = msg >= 0x140 && msg <= 0x163;
        if ((style & 0x30) && ((list && !(style & 0x40)) || (combo && !(style & 0x200)))) return;  // data, not text
        switch (msg) {
        case 0x0C: case 0x1A: case 0xC2:                              // WM_SETTEXT, WM_SETTINGCHANGE, EM_REPLACESEL
        case 0x143: case 0x145: case 0x14A: case 0x14C: case 0x14D: case 0x158:  // CB_ with a string
        case 0x180: case 0x181: case 0x18C: case 0x18D: case 0x18F: case 0x196: case 0x1A2: {  // LB_ with one
            other_kind(lp0, from_ansi, buf);
            break;
        }
        case 0x01: case 0x81: {  // WM_CREATE, WM_NCCREATE: a CREATESTRUCT, with the window's name and its class's
            buf.alloc(sizeof(CreateStruct));
            CreateStruct& cs = *gp<CreateStruct>(buf.p);
            cs = *gp<CreateStruct>(lp0);
            other_names(cs.lpszName, cs.lpszClass, from_ansi);
            break;
        }
        case 0x220: {  // WM_MDICREATE: an MDICREATESTRUCT {class, title, module, x, y, cx, cy, style, parameter}
            buf.alloc(0x38);
            u64* const m = gp<u64>(buf.p);
            std::memcpy(m, gp<void>(lp0), 0x38);
            other_names(m[1], m[0], from_ansi);
            break;
        }
        case 0x0D: room = wp; break;                                     // WM_GETTEXT
        case 0xC4: room = *gp<u16>(lp0); break;                          // EM_GETLINE
        case 0x148: room = text_length(c, w, 0x149, wp); break;          // CB_GETLBTEXT
        case 0x189: room = text_length(c, w, 0x18A, wp); break;          // LB_GETTEXT
        default: return;
        }
        if (!buf.p) {
            if (room == 0 || room > 0x100000) { room = 0; return; }
            buf.alloc(room * 2 + 2);
            std::memset(gp<void>(buf.p), 0, room * 2 + 2);
            if (msg == 0xC4) *gp<u16>(buf.p) = static_cast<u16>(room);
            out = lp0;
            to_ansi = from_ansi;
        }
        lp = buf.p;
    }
    void other_names(u64& name, u64& type, bool from_ansi) {
        u64* const at[2] = {&name, &type};
        for (int i = 0; i < 2; ++i) {
            if (*at[i] < 0x10000 || (*gp<u8>(*at[i]) == 0xFF && (from_ansi || *gp<u16>(*at[i]) == 0xFFFF))) continue;  // a resource
            *at[i] = other_kind(*at[i], from_ansi, names[i]);
        }
    }
    static u64 other_kind(u64 text, bool from_ansi, HeapBlock& to) {
        if (from_ansi) {
            std::u16string s = cp_to_utf16(g_config.acp, std::string(gp<char>(text)));
            to.alloc((s.size() + 1) * 2);
            std::memcpy(gp<void>(to.p), s.c_str(), (s.size() + 1) * 2);
        } else {
            std::string s = cp_from_utf16(g_config.acp, std::u16string(gp<char16_t>(text)));
            to.alloc(s.size() + 1);
            std::memcpy(gp<void>(to.p), s.c_str(), s.size() + 1);
        }
        return to.p;
    }
    static u64 text_length(Call& c, Window* w, u32 msg, u64 wp) {
        i32 n = static_cast<i32>(send_message(c, w, msg, wp, 0));
        return n < 0 ? 0 : static_cast<u64>(n) * 2 + 1;  // a character is two bytes at most
    }
    u64 finish(u64 r, u32 msg) {
        if (!out || static_cast<i64>(r) <= 0 || static_cast<i32>(r) < 0) {
            if (out && msg == 0x0D && r == 0) {
                if (to_ansi) *gp<u8>(out) = 0;
                else *gp<u16>(out) = 0;
            }
            return r;
        }
        bool zero = msg != 0xC4;  // EM_GETLINE does not end it
        u64 fit = zero ? room - 1 : room;
        if (to_ansi) {
            std::string s = cp_from_utf16(g_config.acp, std::u16string(gp<char16_t>(buf.p), std::min(r, room)));
            r = std::min<u64>(s.size(), fit);
            std::memcpy(gp<void>(out), s.data(), r);
            if (zero) gp<char>(out)[r] = 0;
        } else {
            std::u16string s = cp_to_utf16(g_config.acp, std::string(gp<char>(buf.p), std::min(r, room)));
            r = std::min<u64>(s.size(), fit);
            std::memcpy(gp<void>(out), s.data(), r * 2);
            if (zero) gp<u16>(out)[r] = 0;
        }
        return r;
    }
};
}  // namespace

// NtUserGetTitleBarInfo(hwnd, TITLEBARINFO* {cb, RECT, state[6]}): states of the bar itself, nothing,
// minimize, maximize, help and close
NTSYS(NtUserGetTitleBarInfo) {
    Window* w = window(c.arg(0));
    u64 out = c.arg(1);
    if (!w || !out || *gp<u32>(out) != 0x2C) return 0;
    u32* st = gp<u32>(out + 0x14);
    for (int i = 0; i < 6; ++i) st[i] = 0x8000;  // STATE_SYSTEM_INVISIBLE
    Rect r{};
    u32 s = w->style();
    if ((s & WS_CAPTION) == WS_CAPTION) {
        i32 f = frame_size(w);
        r = Rect{w->rect().left + f, w->rect().top + f, w->rect().right - f, w->rect().top + f + dp(23)};
        st[0] = 0x100000;  // STATE_SYSTEM_FOCUSABLE
        if (s & WS_SYSMENU) {
            st[5] = 0;
            if (s & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) {
                st[2] = s & WS_MINIMIZEBOX ? 0 : 1;  // STATE_SYSTEM_UNAVAILABLE
                st[3] = s & WS_MAXIMIZEBOX ? 0 : 1;
            }
        }
    }
    *gp<Rect>(out + 4) = r;
    return 1;
}

// NtUserLockWindowUpdate(hwnd): no drawing in a window for a while; it shows as it is drawn here.
NTSYS(NtUserLockWindowUpdate) { return 1; }

// NtUserMessageCall(hwnd, msg, wParam, lParam, ResultInfo, dwType, bAnsi)
NTSYS(NtUserMessageCall) {
    u64 hwnd = c.arg(0);
    u32 msg = c.arg32(1);
    u64 wp = c.arg(2), lp = c.arg(3), result_info = c.arg(4);
    u32 type = c.arg32(5);
    bool ansi = c.arg32(6) != 0;
    // What SendMessage and SendMessageTimeout send to HWND_BROADCAST comes as this type, to the desktop's window.
    if (type == 0x2B2 && hwnd == desktop()->hwnd) hwnd = 0xFFFF, type = 0x2B3;
    // SendMessageTimeout's {u32 flags, timeout; u64 done@8, result@0x10}
    u32 timeout = 0;
    bool unless_hung = false;
    if (type == 0x2B3 && result_info) {
        timeout = *gp<u32>(result_info + 4);  // 0: for as long as it takes
        unless_hung = *gp<u32>(result_info) & 2;  // SMTO_ABORTIFHUNG
        *gp<u64>(result_info + 8) = 0;
    }
    if (hwnd == 0xFFFF || hwnd == 0xFFFFFFFF) {  // HWND_BROADCAST
        if (type == 0x29E) return 0;
        std::vector<u64> all;
        for (Window* k = desktop()->first_child(); k; k = k->next())
            if (!k->server_proc) all.push_back(k->hwnd);
        for (u64 h : all) {
            Window* k = window(h);
            if (!k) continue;
            MessageText text(c, k, msg, wp, lp, ansi, (k->f<u8>(wnd::state + 2) & 8) != 0);
            if (type == 0x2B8 && result_info) send_callback(c, k, msg, wp, text.lp, *gp<u64>(result_info), *gp<u64>(result_info + 8));
            else if (type == 0x2B7 || type == 0x2B8) send_notify(k, msg, wp, text.lp);
            else text.finish(send_message(c, k, msg, wp, text.lp, timeout ? timeout : 5000, nullptr, unless_hung), msg);
        }
        if (type == 0x2B3 && result_info) *gp<u64>(result_info + 8) = 1;
        return 1;
    }
    Window* w = window(hwnd);
    if (!w) {
        set_last_error(c, 1400);
        return 0;
    }
    if (type == 0x2AB) return next_message_hook(c, WH_CALLWNDPROC, w, msg, wp, lp);
    if (type == 0x2AC) return next_message_hook(c, WH_CALLWNDPROCRET, w, msg, wp, lp);
    if (type == 0x2B4) {  // CallWindowProc with a handle: result_info is it
        u64 proc = result_info;
        bool proc_ansi = ansi;
        if (!unwrap_proc(proc, proc_ansi)) return 0;
        MessageText text(c, w, msg, wp, lp, ansi, proc_ansi);
        return text.finish(call_client_proc(c, w, proc, proc_ansi, msg, wp, text.lp), msg);
    }
    bool sends = type == 0x2B1 || type == 0x2B2 || type == 0x2B3 || type == 0x2B7 || type == 0x2B8;
    MessageText text(c, w, sends ? msg : 0, wp, lp, ansi, (w->f<u8>(wnd::state + 2) & 8) != 0);
    lp = text.lp;
    switch (type) {
    case 0x29E:  // FNID_DEFWINDOWPROC
        return def_window_proc(c, w, msg, wp, lp, ansi);
    case 0x2B1: case 0x2B2:  // send
        return text.finish(send_message(c, w, msg, wp, lp), msg);
    case 0x2B3: {
        bool ok = true;
        u64 r = text.finish(send_message(c, w, msg, wp, lp, timeout, &ok, unless_hung), msg);
        if (result_info) {
            *gp<u64>(result_info + 8) = ok;
            *gp<u64>(result_info + 0x10) = r;
        }
        if (!ok) set_last_error(c, 1460);  // ERROR_TIMEOUT
        return ok;
    }
    case 0x2B8:  // FNID_SENDMESSAGECALLBACK: {function, its data}
        if (result_info && *gp<u64>(result_info)) {
            send_callback(c, w, msg, wp, lp, *gp<u64>(result_info), *gp<u64>(result_info + 8));
            return 1;
        }
        // Without a function it is a note to look later, also from the window's own thread: the core
        // messaging library that programs bring wakes itself with one before it is ready to hear it.
        send_notify(w, msg, wp, lp);
        return 1;
    case 0x2B7:  // FNID_SENDNOTIFYMESSAGE
        if (w->tid == w32(c).tid) send_message(c, w, msg, wp, lp);
        else send_notify(w, msg, wp, lp);
        return 1;
    default:
        PN_INFO("[win32k] NtUserMessageCall type 0x%x (msg 0x%x) is not implemented", type, msg);
        return def_window_proc(c, w, msg, wp, lp, ansi);
    }
}

}  // namespace pn::win32k
