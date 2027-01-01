// Windows, classes and messages.
#pragma once
#include <map>
#include <memory>

#include "gdi.hpp"
#include "internal.hpp"
#include "session.hpp"

namespace pn::win32k {

struct Painter;

// ---- atoms (atom.cpp) ---------------------------------------------------------------------

struct AtomTable;
AtomTable& user_atoms();
AtomTable& global_atoms();  // NtAddAtom's, which window properties use
NTSTATUS atom_add(AtomTable& t, const std::u16string& name, u16& out);
NTSTATUS atom_find(AtomTable& t, const std::u16string& name, u16& out);
bool atom_name(AtomTable& t, u16 atom, std::u16string& out);

// A class or window name argument: an atom, or a UNICODE_STRING / LARGE_STRING.
struct Name {
    u16 atom = 0;
    std::u16string text;
};
Name read_name(u64 p, bool large = false);  // a UNICODE_STRING, or a LARGE_STRING

// ---- classes (class.cpp) ------------------------------------------------------------------

// Every process has its own classes, the built-in ones included: their procedures are at
// that process's addresses.
struct WndClass {
    u16 atom = 0;
    u32 pid = 0;
    u64 cls = 0;  // CLS in the desktop heap
    u64 hinst = 0;
    bool global = false, system = false;
    sstring name;
    u32 fnid = 0, flags = 0, style = 0;
    u64 wndproc = 0, icon = 0, cursor = 0, background = 0, icon_small = 0;
    i32 cbcls = 0, cbwnd = 0;
    int windows = 0;
};
WndClass* find_class(const Name& name, u64 hinst);
u32 current_pid();
void classes_gone(u32 pid);
// The built-in controls (Button, Edit, ...), registered on first use.
void register_system_classes(Call& c);

// ---- windows (window.cpp) -----------------------------------------------------------------

constexpr u32 WS_POPUP = 0x80000000, WS_CHILD = 0x40000000, WS_MINIMIZE = 0x20000000,
              WS_VISIBLE = 0x10000000, WS_DISABLED = 0x08000000, WS_CLIPSIBLINGS = 0x04000000,
              WS_CLIPCHILDREN = 0x02000000, WS_MAXIMIZE = 0x01000000, WS_CAPTION = 0x00C00000,
              WS_BORDER = 0x00800000, WS_DLGFRAME = 0x00400000, WS_VSCROLL = 0x00200000,
              WS_HSCROLL = 0x00100000, WS_SYSMENU = 0x00080000, WS_THICKFRAME = 0x00040000,
              WS_MINIMIZEBOX = 0x00020000, WS_MAXIMIZEBOX = 0x00010000;
constexpr u32 WS_EX_DLGMODALFRAME = 0x1, WS_EX_TRANSPARENT = 0x20, WS_EX_TOPMOST = 0x8, WS_EX_TOOLWINDOW = 0x80,
              WS_EX_WINDOWEDGE = 0x100, WS_EX_CLIENTEDGE = 0x200, WS_EX_STATICEDGE = 0x20000,
              WS_EX_NOPARENTNOTIFY = 0x4, WS_EX_COMPOSITED = 0x02000000;

struct Window;
void await_paint(Window* w);  // it is about to paint: the screen waits for that, but not for long (paint.cpp)
void painted(Window* w);      // it or a part of it may be whole again

// All rectangles are in screen coordinates. A top-level window has a surface of its size
// that it and its children draw on; the session host puts the surfaces on the screen.
// What a new surface is filled with: white to the eye, and no colour that programs use.
constexpr u32 kUndrawn = 0x00FFFEFF;

struct Window {
    u64 hwnd = 0, pwnd = 0;
    WndClass* cls = nullptr;
    u32 tid = 0, pid = 0;
    sstring text;
    u64 text_buf = 0;  // the window text in the desktop heap, for user32
    Rect update;               // what is to be painted (screen coordinates); see set_update
    bool erase = false, ncpaint = false;
    bool cleared = false;  // its ground was cleared ahead of its WM_PAINT; see erase_now
    bool internal_paint = false;  // a program wants WM_PAINT though nothing is to be painted (RDW_INTERNALPAINT)
    bool destroying = false, dead = false;
    bool telling = false;  // WM_DESTROY is with its procedure, which may destroy the window itself
    bool tell_size = false;  // WM_SIZE and WM_MOVE are due when it is first shown
    bool thin = false;         // of a program older than Windows Vista: fixed frames have no padding
    u32 previous_dpi = 0;  // before the first scale change still waiting for this thread
    bool server_proc = false;  // messages are handled by the kernel (menus)
    bool frame_ours = true;    // WM_NCPAINT came to us; otherwise uxtheme draws the frame, but for the scroll bars
    bool nc_active = false;    // the caption shows the window as active
    bool dark = false;         // the program wants a dark caption
    bool bar_own = false;      // it paints its menu bar itself, see menu_bar_by_program
    bool bar_asked = false;    // it is painting it
    bool dark_bars = false;    // scroll bars, see match_scroll_bars
    u8 pressed = 0;            // the caption button that is held down, as a hit test code
    // DwmExtendFrameIntoClientArea: how far the frame shows through the client area where the program
    // left it transparent. Negative: everywhere.
    bool glass = false;
    Rect glass_margins;
    u64 menu = 0;              // HMENU of a top-level window
    u64 sysmenu = 0;           // its copy of the system menu, once asked for
    bool has_sysmenu = false;  // it was made with WS_SYSMENU: the menu stays when the style goes, and says whether it can be closed
    smap<u16, u64> props;
    u64 owndc = 0;             // the DC of a CS_OWNDC window
    u64 icon = 0, icon_small = 0;  // WM_SETICON
    // Placement: where a minimized or maximized window goes back to.
    Rect normal;
    bool have_normal = false, was_maximized = false;
    Rect snapped, before_snap;  // the half of the screen that it was dragged to, and where it was then
    bool maximized_bare = false;  // when it had no caption: it covers the taskbar
    // The size of the view that shows this window alone (view.cpp), 0 without one.
    i32 view_w = 0, view_h = 0;
    bool viewed = false, was_free = false;  // it was put there; it was not maximized before
    sstring program;                        // of a top-level window: the path of its process's image
    // The surface.
    u32* surf = nullptr;
    i32 surf_w = 0, surf_h = 0;
    u64 blank_until = 0;       // milliseconds; until then it waits for the program's first picture (host.cpp), 1: that has come
    // What DirectComposition puts over the client area, colours multiplied by alpha (dcomp.cpp).
    u32* over = nullptr;
    i32 over_w = 0, over_h = 0;
    u64 over_by = 0;  // the channel that drew it (dcomp.cpp)
    bool overlays = false;     // of a top-level window: it or a child has that
    svector<Rect> shape;       // SetWindowRgn, relative to the window; empty: a rectangle
    bool has_shape = false;
    u8 layered = 0;            // LWA_COLORKEY 1, LWA_ALPHA 2, per-pixel 4
    u8 alpha = 255;
    u32 colorkey = 0;
    bool own_picture = false;  // UpdateLayeredWindow gave all of it: what is painted into the window is not shown
    // Painting (paint.cpp): until when, in now_ms(), it is to be whole; 0: it is.
    u64 paint_by = 0;
    bool paints_late = false;  // it had not, the last time
    bool painting = false;     // between BeginPaint and EndPaint

    template <typename T>
    T& f(u64 off) const { return *gp<T>(pwnd + off); }
    u32& style() const { return f<u32>(wnd::style); }
    u32& exstyle() const { return f<u32>(wnd::ExStyle); }
    Rect& rect() const { return f<Rect>(wnd::rcWindow); }    // screen coordinates
    Rect& client() const { return f<Rect>(wnd::rcClient); }  // screen coordinates
    bool child() const { return (style() & (WS_CHILD | WS_POPUP)) == WS_CHILD; }
    bool visible() const { return (style() & WS_VISIBLE) != 0; }
    // user32 answers GetUpdateRect itself when the window has no update region.
    void set_update(const Rect& r) {
        update = r;
        cleared = cleared && !r.empty();
        f<u64>(wnd::hrgnUpdate) = r.empty() ? 0 : 1 /*HRGN_FULL*/;
        if (paint_by && r.empty()) painted(this);
    }
    Window* parent() const;
    Window* owner() const;
    Window* first_child() const;
    Window* next() const;
    Window* prev() const;
    bool top_level() const;    // a child of the desktop
    Window* top();             // the top-level window this one is in
    bool layer() const;        // a layered child with a bitmap, in a window that has none: it has its own picture
    // WS_EX_NOREDIRECTIONBITMAP, without a caption of ours: where nothing is drawn it is transparent, all zeros.
    bool no_bitmap() const { return (exstyle() & 0x200000) && (style() & WS_CAPTION) != WS_CAPTION; }
    Window* canvas();          // whose picture this one draws into: such a layer's, else the top-level window's
    std::u16string title() const { return str(text); }
};
// WS_EX_LAYOUTRTL: x counts from the right edge of its client area, for what it draws and where its children are.
inline bool mirrored(const Window* w) { return (w->exstyle() & 0x400000) != 0; }
inline Rect to_client(const Window* w, const Rect& r) {
    const Rect& c = w->client();
    if (mirrored(w)) return Rect{c.right - r.right, r.top - c.top, c.right - r.left, r.bottom - c.top};
    return Rect{r.left - c.left, r.top - c.top, r.right - c.left, r.bottom - c.top};
}
inline Rect from_client(const Window* w, const Rect& r) {
    const Rect& c = w->client();
    if (mirrored(w)) return Rect{c.right - r.right, r.top + c.top, c.right - r.left, r.bottom + c.top};
    return Rect{r.left + c.left, r.top + c.top, r.right + c.left, r.bottom + c.top};
}
// A point's x, as user32's ClientToScreen and ScreenToClient have it.
inline i32 screen_x(const Window* w, i32 x) { return mirrored(w) ? w->client().right - x : w->client().left + x; }
inline i32 client_x(const Window* w, i32 x) { return mirrored(w) ? w->client().right - x : x - w->client().left; }
// Something as wide as the window, such as its frame, is laid out from the left and then turned with this.
inline Rect in_frame(const Window* w, const Rect& r) {
    const i32 axis = w->rect().left + w->rect().right;
    return mirrored(w) ? Rect{axis - r.right, r.top, axis - r.left, r.bottom} : r;
}
Rect to_parent(Window* w, const Rect& r);  // screen coordinates to those of its parent's client area, where it is placed
Rect from_parent(Window* w, const Rect& r);
extern u32 g_default_layout;  // of windows without a parent: LAYOUT_RTL 1
// Something changed that decides where windows can draw: device contexts look again.
u64& layout_generation();

Window* window(u64 hwnd);  // a live window, or null
Window* window_at(u64 pwnd);
Window* desktop();
Window* message_root();  // the parent of message-only windows
// Whether the window and all its ancestors are visible.
bool really_visible(Window* w);
void destroy_window(Call& c, Window* w);
// Moves or sizes a window: SetWindowPos with SWP_* flags. Returns false if it failed. With SWP_ASYNCWINDOWPOS a window of another
// thread is left to that one. Windows does it itself where the input of the two is attached, which nobody notes here (AttachThreadInput).
constexpr u32 SWP_ASYNCWINDOWPOS = 0x4000;
bool set_window_pos(Call& c, Window* w, u64 after, i32 x, i32 y, i32 cx, i32 cy, u32 flags);
bool show_window(Call& c, Window* w, u32 cmd);
void show_window_async(Call& c, Window* w, u32 cmd);  // a window of another thread is left to that one
// A window of the menu class at r (screen coordinates), shown, which the kernel draws.
Window* popup_window(Call& c, Window* owner);  // a menu's, hidden
void show_popup(Window* w, const Rect& r);
// The client rectangle a window of this style and rectangle has (the default WM_NCCALCSIZE).
Rect default_client_rect(Window* w, const Rect& r);
// The width of a window's frame, without the caption and the edges of the client area.
i32 frame_width(const Window* w);
// The version of Windows this process's program says it is made for, as 0x0A00.
u32 program_version();
void offset_window(Window* w, i32 dx, i32 dy);  // with its children
// Puts a top-level window above the others of its kind, its owned windows with it.
void raise_window(Window* w);
bool enabled(Window* w);  // it and its ancestors
template <typename F>
void each_descendant(Window* w, F&& f) {
    for (Window *k = w ? w->first_child() : nullptr, *n; k; k = n) {
        n = k->next();
        f(k);
        each_descendant(k, f);
    }
}
Window* window_from_point(i32 x, i32 y, bool all = false);
void ensure_surface(Window* top);
void set_window_text(Window* w, const std::u16string& s);

// ---- messages (message.cpp) ---------------------------------------------------------------

struct Msg {
    u64 hwnd = 0;
    u32 message = 0;
    u64 wParam = 0, lParam = 0;
    u32 time = 0;
    i32 x = 0, y = 0;
    bool raw = false;  // a mouse event whose window part (hit test) is still to be asked
    bool still = false;  // not the user has moved the mouse, but the windows under it (look_under_mouse) or a program (mouse_put)
};

struct Timer {
    u64 hwnd = 0, id = 0, proc = 0;
    u32 elapse = 0;
    u64 due = 0;  // ms
    bool system = false;
};

// A message sent to a window of another thread, or something that thread is to do.
struct Sent {
    // Callback asks for a Reply, which calls the sender's function with the result.
    enum Kind : u8 { Send, Notify, Callback, Reply, Activate, Deactivate, Fit, Show, Place } kind = Send;
    u64 hwnd = 0;
    u32 msg = 0;
    u64 wp = 0, lp = 0, result = 0;
    u64 callback = 0, data = 0;
    Rect at;  // Place: where to; msg has the flags, wp the window before it. Show has its command in msg
    u64 text = 0;  // what lp points to, where nobody waits: it goes with the message
    u32 from = 0;  // sender's thread
    bool done = false, orphan = false, replied = false;
};

struct LlKey {
    u32 msg = 0, vk = 0, scan = 0, flags = 0, time = 0;
    u64 extra = 0;
    u64 target = 0, legacy_vk = 0, legacy_lp = 0;
    bool quiet = false;
    u8 key = 0, mods = 0;  // as they were when the key went down or up, for hot keys
    bool win_tap = false;  // the Windows key, and no other meanwhile
};

struct LlMouse {
    u32 msg = 0, data = 0, flags = 0, time = 0;
    u64 extra = 0;
    i32 x = 0, y = 0;              // where the pointer would be
    i32 to_x = 0, to_y = 0;        // what was said of it, and how far a mouse went
    i32 by[2] = {};
    bool relative = false;
};

struct Queue {
    u32 tid = 0, pid = 0;
    ShmEvent ev;  // anything new
    u64 looked = 0;  // when the thread last looked here; waiting threads do every second
    sdeque<Msg> posted;
    sdeque<Msg> input;
    sdeque<Sent*> sent;
    sdeque<LlKey> ll_keys;  // low-level keyboard hook events (WH_KEYBOARD_LL) for this thread
    sdeque<LlMouse> ll_mice;  // the same for WH_MOUSE_LL
    svector<Sent*> handling;  // taken off sent, being answered
    svector<Timer> timers;
    svector<u64> idle;  // windows that want to hear when nothing else is left here
    bool quit = false;
    char16_t accent = 0;  // a dead key that waits for its letter
    char16_t packet = 0;  // what the last VK_PACKET stands for
    char16_t types[256] = {};  // what the last press of each key typed, 0: what the layout says
    u32 layout = 0;  // KLID of the thread's keyboard layout; 0: the default
    i32 exit_code = 0;
    u32 wake = 0;  // QS_* bits not yet looked at
    u64 timers_seen = 0;  // when the program last looked; timers that ran out before are not news
    Msg last;      // the last message retrieved (GetMessagePos, GetMessageTime)
    u64 focus = 0, active = 0, capture = 0;
    u8 keys[256] = {};  // the keyboard as of the last input retrieved (GetKeyState)
    sdeque<Msg> events;  // window events for this thread's hooks (events.cpp)
    u64 menu_owner = 0, move_size = 0;  // GUITHREADINFO
    bool paint_pending = false;
    bool arranges = false;  // the taskbar's thread, until all is in its place on a screen that has changed
    // TrackMouseEvent
    u64 track_hwnd = 0, hover_due = 0;
    u32 track_flags = 0, hover_time = 400;
    i32 cursor_count = 0;
    u64 cti = 0;  // CLIENTTHREADINFO
    void notify(u32 bits);
};
Queue& queue_of(u32 tid);
void queue_gone(u32 tid);  // answers those who wait for it, and forgets it
Queue* find_queue(u32 tid);  // null when the thread has none
void set_process_layout(u32 pid, u32 klid);  // KLID for every thread of a process

// Sends a message and returns the window procedure's result. For a window of another
// thread it waits for that thread, answering messages sent here meanwhile.
// With unless_hung it gives up on a thread that does not look at its messages.
u64 send_message(Call& c, Window* w, u32 msg, u64 wp, u64 lp, u32 timeout_ms = 0, bool* ok = nullptr,
                 bool unless_hung = false);
bool hung(const Queue& q);
void send_notify(Window* w, u32 msg, u64 wp, u64 lp);  // does not wait
// Leaves it to the window's thread to show or place it, once that looks at its messages: who asks does not wait for a program that hangs.
// False, and nothing done, for a window of the caller's own thread.
bool leave_to_thread(Call& c, Window* w, Sent::Kind kind, u32 what, u64 after = 0, const Rect& at = {});
void send_callback(Call& c, Window* w, u32 msg, u64 wp, u64 lp, u64 callback, u64 data);  // SendMessageCallback
// Every message says when it was made and where the mouse was then, also one that nobody posted: at a timer a tooltip asks for the place.
Msg message_now(u64 hwnd, u32 msg, u64 wp = 0, u64 lp = 0);
void post_message(Window* w, u32 msg, u64 wp, u64 lp);
void post_thread_message(u32 tid, u32 msg, u64 wp, u64 lp);
// Answers the messages other threads sent to this one; true if there was one of a program's.
bool receive_sent(Call& c, Queue& q);
// Takes the next message (as PeekMessage does); with wait, only returns with one.
bool next_message(Call& c, Queue& q, u64 hwnd, u32 lo, u32 hi, bool remove, Msg& m);
// Timers that ran out before `after` do not end the wait.
void wait_for_message(Queue& q, u64 max_ms = 500, u64 after = 0);
// Waits until something comes that was not there at `seen`, the queue's ev.seq before it was looked through. For those who
// want the mouse only: what they leave in the queue, such as a timer that ran out, must not end the wait, as nothing gets into
// the queue while they have the lock. False: the button is up, and nobody will say so any more.
bool wait_for_mouse(Queue& q, u32 seen, u64 max_ms = 500);
u64 dispatch(Call& c, const Msg& m);
// Makes a top-level window active and foreground, from any thread.
void activate(Call* c, Window* w, bool mouse = false);
void deactivate(Call& c, Queue& q, u64 by);
void set_focus(Call& c, Window* w);
bool shell_shown();  // a window that hears of other programs' windows, as a taskbar does, can be seen
u32 shell_pid();  // the process of the desktop, 0 for none
u32 foreground_thread();
// Gives all of the mouse to a window of this thread, or lets it go (0). The window that had it is told, and may end any window.
void change_capture(Call& c, Queue& q, u64 hwnd);
void set_capture(Queue& q, u64 hwnd);  // tells nobody: for a window that is gone

// Client pfn tables user32 gave ntdll (RtlRetrieveNtUserPfn): entries of PFNCLIENT.
enum ClientPfn {
    PFN_DesktopWndProc = 3, PFN_DefWindowProc = 4, PFN_HookCwp = 17, PFN_HookCwpRet = 18, PFN_DispatchHook = 19, PFN_DispatchDefWindowProc = 20, PFN_DispatchMessage = 21,
};
u64 client_pfn(Call& c, int index, bool ansi = false);
void find_narrow_procedures();  // those of a 32-bit program, once

// ---- painting (paint.cpp) -----------------------------------------------------------------

void repaint_children(Window* w, const Rect& area);  // before w is drawn
void erase_siblings(Window* w, const Rect& area);
void invalidate(Window* w, const Rect* r, bool erase, bool children);
void frame_changed(Window* w);  // it is painted again, and what is in it is not
// A window of the thread that needs painting, or null.
Window* window_to_paint(Call& c, u32 tid);
void paint_frame(Call& c, Window* w);  // by who draws it
// Draws the non-client area: frame, caption, menu bar, scroll bars.
void draw_frame(Window* w);
Rect& work_area();  // of the screen: what the taskbar leaves
// What the picture of a maximized window has beside it (0: at the left, 1: at the right), where the work area stays clear of
// the screen's round corners: the desktop is not to be seen there. Empty for other windows.
Rect beside_maximized(Window* w, int side);
Rect button_rect(Window* w, u32 hit);           // a caption button by its hit test code; empty if there is none
void track_button(Call& c, Window* w, u32 hit);     // follows a press on one until the mouse comes up
bool fills_screen(Window* w);
bool fit_screen(Window* w, Rect& r);  // whether r, for a window that can be sized, had to be made to fit
void redraw_title(Window* w);
void draw_glass(Painter& p, Window* w);         // the frame as extended into the client area
std::vector<Rect> glass_region(Window* w);      // where that is, in screen coordinates
// Asks for WM_PAINT now for what is to be painted in w and below.
void update_now(Call& c, Window* w);
void erase_now(Call& c, Window* w);
// A part of the screen (screen coordinates) looks different: the host composes it again.
void damage(const Rect& r);
Rect shadow_bounds(Rect r);
void damage(Window* w);  // the whole top-level window
// Where a window can draw: its rectangle or client area, less what covers it.
std::vector<Rect> visible_region(Window* w, bool whole, bool clip_children, bool clip_siblings = true);

// ---- DCs (dc.cpp) -------------------------------------------------------------------------

// A DC for a window: client area, or the whole window.
u64 window_dc(Window* w, bool whole, const Rect* clip = nullptr, u32 dcx = 0);
void release_dc(u64 hdc);
// A DC, its surface and clipping brought up to date with its window.
std::shared_ptr<Dc> dc_get(u64 hdc);

// ---- icons and cursors (cursor.cpp) --------------------------------------------------------

// Draws an icon at a surface position. False if the handle has no picture.
bool draw_icon(Dc& d, u64 hicon, i32 x, i32 y, i32 cx, i32 cy, u32 flags = 3, bool flip = false);
u32 pointer_shape();  // the same of the pointer as it is now: 0 as well where the program has hidden it
bool pointer_held();  // a game turns its view with the mouse: it hides the pointer, and keeps it in one place
u32 cursor_shape(u64 hcursor);  // an IDC_* number, 0 for none, 1 for a program's own
i32 icon_pixels(u64 hicon, std::vector<u32>& bgra);  // its width and height, 0 if it has none

// ---- menus (menu.cpp) ---------------------------------------------------------------------

i32 menu_bar_height(Window* w);
void menu_bar_paint(Painter& p, Window* w, const Rect& bar);
void menu_bar_by_program(Call& c, Window* w);  // after our own painting; the window can be gone after it

// ---- thread state (message.cpp) -----------------------------------------------------------

u64 thread_state(Call& c, u32 what);
void post_quit(Call& c, i32 code);

// ---- default processing (defwnd.cpp) -----------------------------------------------------

// A window procedure for callers of the other kind, ANSI or Unicode; and back.
u64 call_proc_handle(Call& c, u64 proc, bool ansi);
bool unwrap_proc(u64& proc, bool& ansi);
// Calls a window procedure of the calling process.
u64 call_client_proc(Call& c, Window* w, u64 proc, bool ansi, u32 msg, u64 wp, u64 lp);
u64 def_window_proc(Call& c, Window* w, u32 msg, u64 wp, u64 lp, bool ansi = false);
// The default WM_NCHITTEST answer for a point in screen coordinates.
u64 hit_test(Window* w, i32 x, i32 y);

// ---- scroll bars (scroll.cpp) -------------------------------------------------------------

bool bar_on_left(const Window* w);  // the vertical one

struct ScrollState {
    i32 min = 0, max = 0, page = 0, pos = 0, track = 0;
    bool tracking = false;
    bool disabled = false;
    bool stale = false;  // changed, and not drawn yet
};
ScrollState& scroll_state(u64 hwnd, u32 bar);  // SB_HORZ 0, SB_VERT 1, SB_CTL 2
void scroll_share(Window* w, bool changed);
void scroll_forget(u64 hwnd);
void draw_scroll_bars(Window* w);
void match_scroll_bars(Window* w);  // light or dark, once it is painted
void draw_scroll_bar(Painter& p, Window* w, u32 bar, const Rect& r);
Rect scroll_bar_rect(Window* w, u32 bar);
// The mouse went down on a scroll bar: follows it until it is let go.
void track_scroll_bar(Call& c, Window* w, u32 bar, i32 x, i32 y);

// ---- moving and sizing (sizing.cpp) -------------------------------------------------------

void move_size_loop(Call& c, Window* w, u32 hit, bool keyboard);
struct MinMaxInfo {
    i32 reserved[2], max_size[2], max_pos[2], min_track[2], max_track[2];
};
MinMaxInfo min_max_info(Call& c, Window* w);

// ---- menus in use (popup.cpp) -------------------------------------------------------------

// Follows the menu bar of w from a click at a screen point, or from the keyboard (key 0 or a
// letter).
void track_menu_bar(Call& c, Window* w, bool mouse, i32 x, i32 y, u32 key);
void cancel_menu(Call& c, Window* owner);  // ends the menu that this window has open
u64 track_popup(Call& c, u64 hmenu, u32 flags, i32 x, i32 y, Window* owner, const Rect* exclude);
u64 system_menu(Call& c, Window* w);

// ---- input (input.cpp) --------------------------------------------------------------------

struct Input {
    u8 keys[256] = {};  // bit 7: down; bit 0: toggled
    char16_t types[256] = {};  // what the key types on the keyboard it is from, 0: what the layout says
    i32 x = 0, y = 0;
    u32 buttons = 0;
    u32 foreground = 0;  // thread
    u64 capture = 0;     // the window all mouse input goes to
    // The last click, to tell double clicks.
    u64 click_hwnd = 0;
    u32 click_msg = 0, click_time = 0;
    i32 click_x = 0, click_y = 0;
    u64 cursor = 0;
    u64 over = 0;        // the window the pointer was last on
    u64 under = 0, layout = 0;  // the topmost one there, and layout_generation, when look_under_mouse last looked
    bool alt_alone = false;  // Alt went down and nothing else since
    bool win_alone = false;  // the same for the Windows key
    u8 eaten = 0;            // a hot key that is still down
    u8 lang_pending = 0;     // 1 Alt+Shift or 2 Ctrl+Shift held, with nothing else pressed
    bool menu_ended = false; // EndMenu
    i32 touch_x = -1, touch_y = -1;  // what a finger that moves does at this place, as last found out:
    u32 touch = 0;                   // 1 scroll, 2 drag
    // The left button's last press and the last key, in ms, for drawncaret.cpp.
    u64 click = 0, click_in = 0, typed = 0;
    i32 click_at_x = 0, click_at_y = 0;
    // Raw input (rawinput.cpp): who wants it, and where the pointer was last said to be.
    struct RawUser { u32 pid, tid; u16 usage; u32 flags; u64 hwnd; };
    svector<RawUser> raw;
    i32 said_x = 0, said_y = 0;
    u32 told_buttons = 0;  // as a hook heard of them, which may be ahead of `buttons`
    u64 warped = 0;  // ms: when a program last moved the pointer
    u32 warps = 0;   // how often in a row, without half a second between
    // ClipCursor: where the thread keeps the mouse, until another one is in front. A finger still goes everywhere.
    Rect clip;
    u32 clip_tid = 0;
};
Input& input_state();
// Shift 1, Ctrl 2, Alt 4, and of key_modifiers() Windows 8.
u32 key_modifiers();                // as it is now
u32 key_modifiers(const u8* keys);  // as a thread sees it
u32 thread_layout(u32 tid);        // effective KLID of the thread, including its default
void set_key(u8* keys, u8 vk, bool down);
void cursor_pos(i32& x, i32& y);
void set_cursor_pos(i32 x, i32 y);
Rect cursor_clip();                  // where the mouse can go: the screen, if no program says less
void keep_in_clip(i32& x, i32& y);
u64 mouse_keys();  // MK_* of the buttons and modifiers
// What a mouse or keyboard did, for the programs that asked for it. True: the program in front wants no other messages of it.
bool raw_move(i32 dx, i32 dy);
bool raw_button(u32 flags, u32 data);  // RI_MOUSE_*
bool raw_mouse_only();                 // the same answer for the mouse, without anything having happened
bool raw_key(u8 vk, u32 scan, bool down);
void raw_pad(int i, u32 seq);  // a game controller has another state (nt/pad.cpp)
void raw_pad_came(int i, bool there);
void raw_gone(u32 tid);
// One line of input from outside (host.cpp): see the format there.
void input_line(const std::string& line);
void check_leave(i32 x, i32 y, Window* now);  // the pointer is on `now`: tells the window it was on, if that asked
void look_under_mouse();

// ---- window events (events.cpp) -----------------------------------------------------------

constexpr u32 EVENT_FOREGROUND = 3, EVENT_CREATE = 0x8000, EVENT_DESTROY = 0x8001, EVENT_SHOW = 0x8002, EVENT_HIDE = 0x8003,
              EVENT_FOCUS = 0x8005, EVENT_LOCATION = 0x800B;
constexpr i32 OBJID_WINDOW = 0, OBJID_CARET = -8;
constexpr u32 kShellCreated = 1, kShellDestroyed = 2, kShellActivated = 4, kShellRedraw = 6, kShellTaskList = 7,
              kShellFlash = 0x8006;
void shell_event(u32 code, Window* w);
void shell_task_list();  // the user asks for the Start menu
bool hot_key(u8 vk, u32 mods);  // a key went down: whether a program had asked for it
void window_event(u32 event, u64 hwnd, i32 object = OBJID_WINDOW, i32 child = 0);
void deliver_events(Call& c, Queue& q);
void hooks_gone(u32 tid);

// ---- window hooks (hook.cpp) --------------------------------------------------------------

struct CreateStruct {
    u64 lpCreateParams, hInstance, hMenu, hwndParent;
    i32 cy, cx, y, x;
    i32 style;
    u32 pad;
    u64 lpszName, lpszClass;
    u32 dwExStyle, pad2;
};

enum HookType : i32 {
    WH_MSGFILTER = -1, WH_KEYBOARD = 2, WH_GETMESSAGE = 3, WH_CALLWNDPROC = 4, WH_CBT = 5, WH_SYSMSGFILTER = 6, WH_MOUSE = 7,
    WH_FOREGROUNDIDLE = 11, WH_CALLWNDPROCRET = 12, WH_KEYBOARD_LL = 13, WH_MOUSE_LL = 14,
};
enum CbtCode : u32 {
    HCBT_MOVESIZE, HCBT_MINMAX, HCBT_QS, HCBT_CREATEWND, HCBT_DESTROYWND, HCBT_ACTIVATE, HCBT_CLICKSKIPPED, HCBT_KEYSKIPPED,
    HCBT_SYSCOMMAND, HCBT_SETFOCUS,
};
void update_hooks(W32Thread& t);
u64 client_load_library(Call& c, const char16_t* dll, const char16_t* init);  // theme.cpp
bool hooked(Call& c, i32 type);
// What the calling thread's hooks of this kind say, 0 without any.
u64 call_hooks(Call& c, i32 type, u32 code, u64 wp, u64 lp);
void call_message_hooks(Call& c, i32 type, Window* w, u32 msg, u64 wp, u64 lp, u64 result = 0);
u64 next_message_hook(Call& c, i32 type, Window* w, u32 msg, u64 wp, u64 lp);
bool call_message_filter(Call& c, u32 code, u64 msg);  // msg: a MSG as programs know it
bool ll_key_hook_wants_text();  // characters rather than keys
u32 ll_key_hook_owner();
u64 call_ll_key_hooks(Call& c, const LlKey& k);
void deliver_ll_keys(Call& c, Queue& q);
void deliver_legacy_key(const LlKey& k);
u32 ll_mouse_hook_owner();
u64 call_ll_mouse_hooks(Call& c, const LlMouse& m);
void deliver_ll_mice(Call& c, Queue& q);
void deliver_mouse(const LlMouse& m);  // which no hook has kept
void window_hooks_gone(u32 tid);
void write_msg(u64 p, const Msg& m);

// ---- the display (host.cpp, caret.cpp) ----------------------------------------------------

constexpr u32 kAccountsMaking = 1, kAccountsReady = 2;  // lsass makes its databases; the user is logged on
// What a process needs of the display (nt/power.cpp).
struct DisplayRequest {
    std::atomic<u32> pid{0}, needs{0};
    std::atomic<u64> until{0};
};

struct TrayIcon {
    u64 hwnd = 0, icon = 0;
    u32 id = 0, callback = 0, version = 0, seq = 0;
    bool hidden = false;
    char tip[256]{};
};

struct Display {
    i32 w = 0, h = 0;  // the screen
    std::atomic<u32> dpi{96};  // shared by the desktop and all its views
    u32 mode_pid = 0;  // the program that wanted a screen of another size, which w and h are then
    u32 mode_bits = 32;         // what it hears of the colors: they stay as they are
    i32 own_w = 0, own_h = 0;   // the size without it
    Rect dirty;
    u64 not_before = 0;  // in now_ms(): a window has a new size, has scrolled or paints, and is not whole until it has
    u64 scroll_by = 0;   // the same for all that scrolled or paint since the last picture: that comes then at the latest
    ShmEvent ev;
    u64 background = 0, background_size = 0;  // the desktop's own pixels
    u32 views = 0;   // how many windows are in views of their own
    u64 front = 0;   // the one that has the input, 0: the desktop
    u32 keyboard_notice = 0;  // KLID to show after a keyboard shortcut, under the user lock
    bool only_keyboard = false;  // Ctrl+Shift found just one keyboard for this language
    std::atomic<u32> reading{0};  // a program looks at the screen's pixels
    std::atomic<u32> event_log{0};  // the event log service: 1 when a program wants it, 2 when it was started
    std::atomic<u32> workstation{0};  // the same for the one that knows the names of the computer and its workgroup
    std::atomic<u32> translations{0};  // the same for the one that keeps translated code
    std::atomic<u32> scheduler{0};    // the same for the Task Scheduler; 3 when that is done
    std::atomic<u32> sign_in{0};      // the same for the User Manager
    std::atomic<u32> triggered{0};    // `service` is to start
    char16_t service[128];
    std::atomic<u32> user_manager{0};  // 1 when that service starts, 2 while it is told who is logged on, then 0
    std::atomic<u32> services{0};  // Windows' services: 1 when a program wants them, 2 lsass runs, 3 all started
    std::atomic<u32> accounts{0};  // nt/accounts.cpp: kAccounts...
    std::atomic<u32> logged_on{0};  // 1 when the service that knows the sessions has been told of the user
    std::atomic<u32> theme{0};     // the visual style: 1 wanted, 2 being loaded, 3 done
    std::atomic<u32> ending{0};    // the session: 1 shut down, 2 restart
    std::atomic<u32> networks{0};  // counts up when the phone has another network; a futex (nt/nsi.cpp)
    std::atomic<u32> battery{0};  // percentage, then present, online, charging, discharging in bits 8..11
    DisplayRequest requests[32];
    std::atomic<u32> said{0};      // `message` is for the display
    char message[4096];
    TrayIcon tray[16]{};
    u32 tray_count = 0;
    std::atomic<u32> tray_seq{0};
    std::atomic<u32> notify_seq{0};
    char notify_title[256]{};
    char notify_body[512]{};
    // Zero-readback AHardwareBuffer direct present coordination between guest processes and session host.
    char session_socket[96];
    std::atomic<u32> direct_clients{0};
    std::atomic<u32> direct_next_id{1};
    std::atomic<u64> direct_blocked{0};  // the window that is not to do so, as something is over it
    std::atomic<u64> direct_watched{0};  // when somebody last read the screen, or a window of another program
    // The window whose frames the display has directly from the GPU. What is composed has an old frame there, until `copied`.
    struct DirectFlip {
        std::atomic<u32> seq{0};     // of the last frame,
        std::atomic<u32> copied{0};  // the last one that is in the window's own pixels too,
        std::atomic<u32> ended{0};   // and the last one that a frame of the usual kind followed
        u32 swap_id = 0, slot = 0, pid = 0;
        u64 hwnd = 0, at = 0;        // when, in now_ms()
        Rect rect{};
        } direct_flip;
};
Display& display();
// Draws the caret; r: the part of the frame being composed.
void draw_caret(u32* pixels, i32 width, i32 height, const Rect& r);
bool caret_position(Rect& r, Rect* in = nullptr);  // in: the window that has it
// The caret of a program that draws its own (drawncaret.cpp), found in what a picture's changes look like.
class DrawnCaret {
public:
    DrawnCaret();
    ~DrawnCaret();
    DrawnCaret(const DrawnCaret&) = delete;
    // Around composing the dirty part of the desktop (view 0) or of a view. after(): whether it has news.
    void before(const u32* px, i32 w, i32 h, u64 view, const Rect& dirty);
    bool after(const u32* px, i32 stride);
    bool position(const u32* px, i32 stride, i32 height, Rect& at, Rect& in);
private:
    struct State;
    State* s_;
};
u32 clipboard_sequence();
std::string clipboard_image();
void clipboard_set_image(const std::string& line);
bool clipboard_text(std::u16string& s);  // for the outside
void clipboard_set_text(const std::u16string& s);
void clipboard_gone(u32 pid);
void cursors_gone(u32 pid);
void menus_gone(u32 pid);
void accels_gone(u32 pid);

// ---- the screen, and windows in views of their own (view.cpp) -----------------------------

i32 screen_w();
i32 screen_h();
u32 system_dpi();
i32 dp(i32 v);  // a length at 96 DPI, at the DPI of the session
void resize_screen(i32 w, i32 h, u32 dpi = 0);
void update_window_dpi();
void notify_window_dpi(Call& c, Window* w, u32 before);
struct ScreenMode {
    i32 w, h;
    u32 bits;
};
std::vector<ScreenMode> screen_modes();       // those a program can choose from, the screen's own last
bool set_screen_mode(const ScreenMode* mode);  // for this process, until it ends; null: the screen's own
void mode_gone(u32 pid);
void own_screen(i32 w, i32 h, u32 dpi = 0);  // the screen's own size is this now
void fill_screen_metrics(u64 psi);  // sysparams.cpp
void screen_in_monitor();           // shared.cpp
bool main_window(Window* w);        // one a taskbar would list
u64 view_of(Window* w);             // the window whose view shows this one, 0: the desktop does
Window* dialog_of(Window* w);       // the window in a view that this one belongs to and is shown with, null: none
bool in_front_view(Window* w);      // whether it is where the input goes
Rect screen_for(Window* w);         // what a maximized window without a caption covers
void set_view(Window* w, i32 cx, i32 cy);  // 0, 0: back to the desktop
void view_gone(Window* w);          // the window is being destroyed
void bring_to_front(u64 view);      // the input is for this view from now on, 0: the desktop
void fit_later(Window* w);          // has its thread call
void fit_window(Call& c, Window* w);

// ---- the end of threads and processes (window.cpp) ----------------------------------------

std::vector<u32> gui_processes();

u32 process_dpi_context();  // misc.cpp
void user32_loaded();

}  // namespace pn::win32k
