// The session host. It has no Windows code of its own: it composes the windows' surfaces
// into the frame buffer, feeds input in, and cleans up after processes that died.
//
// With a socket (--session NAME) it serves one display at a time over an abstract Unix
// stream socket, to the same user only. Everything is lines of text:
//
//   to the display:   f <width> <height> <stride> <header>   first, with the frame's descriptor
//                     d <x> <y> <width> <height>             this part of the frame is new
//                     i <x> <y> <width> <height>             where the caret is; zeros: none
//                     c <x> <y> <buttons>                    the pointer, where it is now
//                     k <left> <top> <right> <bottom>        where a mouse can go: a program may keep it in
//                     L <klid> <only>                        keyboard after a switch, or the only one for Ctrl+Shift
//                     n <count>                              visible top-level windows
//                     p <text>                               the clipboard's text (\n, \\ escaped)
//                     a 1                                    a program records: the microphone is needed
//                     a 2                                    a program uses the camera: camera permission is needed
//                     y <0|1>                                whether a program needs the screen to stay on
//                     s <verb> <path or address>             Android is to open or share a file
//                     x <restart>                            the session has ended
//   from it:          input lines (input.cpp), and
//                     z <width> <height> [dpi]             desktop pixels and optional live scale
//                     r<TAB>program<TAB>argument...          starts a program
//
// Without one, input comes from the file or FIFO POCKETNT_INPUT, and the frame is also
// written to the BMP file POCKETNT_SCREEN when it has changed.
#include "host.hpp"

#include "blend.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

#include "../../../driver/common/camera.hpp"
#include "../crash.hpp"
#include "../../../driver/common/sound.hpp"
#include "../boot.hpp"
#include "../fs.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../oldlinux.hpp"
#include "../nls.hpp"
#include "../nt/nsi.hpp"
#include "../nt/pad.hpp"
#include "../nt/power.hpp"
#include "draw.hpp"
#include "gpu.hpp"
#include "window.hpp"

namespace pn::win32k {

Display& display() { return shared_state<Display>(SLOT_DISPLAY); }

namespace {

struct FrameHeader {
    u32 magic, width, height, stride;
    std::atomic<u64> frames;
};

u8* g_frame = nullptr;  // the screen's
i32 g_w = 0, g_h = 0;
std::mutex g_held_mu;
std::string g_held_clip;  // from outside, before there is a desktop to put it on
std::vector<std::string> g_args;

// What is being composed: the screen, or a view of one window.
struct Target {
    u32* pixels = nullptr;
    i32 w = 0, h = 0;
    u64 view = 0;
} g_to;
u32* frame_pixels() { return g_to.pixels; }

// Whether the Windows side has set the desktop up.
bool ready() { return session_has(SLOT_SHARED) && session_has(SLOT_WINDOWS) && session_has(SLOT_QUEUES); }

std::string numbers(char what, std::initializer_list<i32> v) {
    std::string s(1, what);
    for (i32 n : v) s += " " + std::to_string(n);
    return s;
}

// ---- who shows it -------------------------------------------------------------------------
//
// The display connects once for the desktop, and once more for each window it shows alone. It says
// what it is first:
//   z <width> <height>          the desktop; 0 0 when nobody sees it at the moment
//   v <hwnd> <width> <height>   a view of this window; 0 0 when nobody sees it, and it keeps its size
// and again when it has another size. Then it may send what input.cpp describes, and
//   r<TAB>program<TAB>argument...   starts a program
//   f                               the input comes from here now
//   g                               first, that it says so for each d, and then: that part is copied, the picture may change again
//   o <hwnd>                        asks for a window's icon
//   x <hwnd>                        asks a window to close
// It is told, by lines too:
//   f <width> <height> <bytes a row> <offset>   the picture, with its shared memory
//   d <x> <y> <width> <height>                  a part of it changed; it stays as it is until the display's g
//   i <x> <y> <w> <h> <x> <y> <w> <h>           the caret, and the window it is in
//   g <1|2> <x> <y>             what a finger that moves does there: 1 scroll, 2 drag
//   q <shape>                   the pointer (IDC_*), 0 for none
//   c <x> <y> <buttons>         where the pointer is, in screen pixels; buttons: 1 left, 2 right, 4 middle
//   e | m                       a view's window is gone | was minimized
// and, for the desktop:
//   l <hwnd> <1 if minimized><TAB>program<TAB>title   a window, new or changed;  - <hwnd>   it is gone
//   T <hwnd> <id> <size> <hex><TAB>tip                a Windows tray icon, new or changed;  t <hwnd> <id>   it is gone
//   w <hwnd>                    the window in front, 0 for none;  u <hwnd>   the same, but it has a view
//   o <hwnd> <size> <hex>       an icon, BGRA
//   h 1                         the shell is there, with its taskbar
//   n <windows>, p <text>, N <title><TAB><body>, a 1 (a program records), y <0|1> (the screen has to stay on), s <verb> <path>, x <1 to start again>

struct Client {
    int fd = -1;
    bool known = false, gone = false, fresh = false;
    bool rgba = false;  // client requested pre-swizzled R8G8B8A8 shared frame
    u64 view = 0;
    i32 w = 0, h = 0;  // what it asks for
    std::atomic<u32> new_dpi{0};
    std::atomic<bool> hidden{false};
    std::string pending;     // an icon asked for
    std::atomic<u32> told{1}, copied{0};  // how many d it was sent, and how many g came, both with the first one
    std::atomic<bool> held{false};        // a part changed that it has not been sent, as it still copies
    // Only the composing thread uses these.
    int memory = -1;
    u8* frame = nullptr;
    i32 frame_w = 0, frame_h = 0;
    std::vector<u32> compose_buf;  // BGRA scratch when view && rgba so DrawnCaret stays in BGRA
    Rect caret, caret_in;
    bool away = false;  // a view that was not drawn, since nobody saw it
    DrawnCaret drawn;
    bool closed = false, minimized = false;
    i32 touch_x = -1, touch_y = -1;
    u32 touch = 0, shape = 1;
    i32 seen_x = -1, seen_y = -1;  // the pointer, as last told: where it is and which buttons are down
    u32 seen_buttons = ~0u;
    Rect clip;             // where the mouse can go, as last told
    bool mouse_held = false;  // whether a game holds it, as last told
    Rect unseen;           // of a view: what changed since it was drawn
    u64 told_at = 0;
    bool late = false;     // it took too long to copy, and is not waited for until it has caught up
    int ahb_fd = -1;       // companion SOCK_SEQPACKET for direct AHardwareBuffer handles
    bool direct_shown = false;
    std::vector<std::string> direct_msgs;  // queued "H ..." lines to send on fd from compose thread
    ~Client() {
        if (ahb_fd >= 0) {
            ::close(ahb_fd);
            if (session_has(SLOT_DISPLAY)) display().direct_clients.fetch_sub(1, std::memory_order_acq_rel);
        }
        if (frame) munmap(frame, kFrameHeader + size_t(frame_w) * frame_h * 4);
        if (memory >= 0) ::close(memory);
        if (fd >= 0) ::close(fd);
    }
};
std::mutex g_clients_mu;
std::vector<std::shared_ptr<Client>> g_clients;

struct DirectPacket {
    std::vector<u8> data;
    std::vector<int> fds;
    ~DirectPacket() {
        for (int fd : fds) ::close(fd);
    }
};

bool recv_direct_packet(int sock, DirectPacket& out) {
    out.data.resize(4096);
    alignas(cmsghdr) char ctl[CMSG_SPACE(16 * sizeof(int))] = {};
    iovec io{out.data.data(), out.data.size()};
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    m.msg_control = ctl;
    m.msg_controllen = sizeof ctl;
    ssize_t n;
    do n = ::recvmsg(sock, &m, MSG_CMSG_CLOEXEC);
    while (n < 0 && errno == EINTR);
    if (n <= 0) return false;
    out.data.resize(static_cast<size_t>(n));
    for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        const size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < count; ++i) {
            int fd = -1;
            std::memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(int));
            if (fd >= 0) out.fds.push_back(fd);
        }
    }
    return true;
}

bool send_direct_packet(int sock, const DirectPacket& in) {
    iovec io{const_cast<u8*>(in.data.data()), in.data.size()};
    std::vector<char> ctl(in.fds.empty() ? 0 : CMSG_SPACE(in.fds.size() * sizeof(int)), 0);
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    if (!in.fds.empty()) {
        m.msg_control = ctl.data();
        m.msg_controllen = ctl.size();
        cmsghdr* c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(in.fds.size() * sizeof(int));
        std::memcpy(CMSG_DATA(c), in.fds.data(), in.fds.size() * sizeof(int));
    }
    ssize_t n;
    do n = ::sendmsg(sock, &m, MSG_NOSIGNAL);
    while (n < 0 && errno == EINTR);
    return n == static_cast<ssize_t>(in.data.size());
}

void accept_direct_android(int listener) {
    for (;;) {
        int fd = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            ::usleep(100000);
            continue;
        }
        ucred who{};
        socklen_t n = sizeof who;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &n) != 0 || who.uid != getuid()) {
            ::close(fd);
            continue;
        }
        u64 view_hwnd = 0;
        ssize_t got;
        do got = ::recv(fd, &view_hwnd, sizeof view_hwnd, 0);
        while (got < 0 && errno == EINTR);
        if (got != sizeof view_hwnd) {
            ::close(fd);
            continue;
        }
        bool attached = false;
        for (int tries = 0; !attached && tries < 20; ++tries) {
            {
                std::lock_guard lk(g_clients_mu);
                for (auto it = g_clients.rbegin(); it != g_clients.rend(); ++it) {
                    auto& c = *it;
                    if (c->gone || c->view != view_hwnd || c->ahb_fd >= 0) continue;
                    c->ahb_fd = fd;
                    attached = true;
                    if (session_has(SLOT_DISPLAY)) {
                        display().direct_next_id.fetch_add(1, std::memory_order_relaxed);  // it has none of the images made before
                        display().direct_clients.fetch_add(1, std::memory_order_acq_rel);
                    }
                    break;
                }
            }
            if (!attached) ::usleep(10000);
        }
        if (!attached) ::close(fd);
    }
}

void accept_direct_guest(int listener) {
    for (;;) {
        int fd = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            ::usleep(100000);
            continue;
        }
        ucred who{};
        socklen_t n = sizeof who;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &n) != 0 || who.uid != getuid()) {
            ::close(fd);
            continue;
        }
        DirectSwapWire wire{};
        ssize_t got;
        do got = ::recv(fd, &wire, sizeof wire, 0);
        while (got < 0 && errno == EINTR);
        if (got != sizeof wire || !wire.swap_id || wire.count == 0 || wire.count > ::gpu::kDirectSlots) {
            ::close(fd);
            continue;
        }
        std::vector<DirectPacket> pkts(wire.count);
        bool ok = true;
        for (u32 i = 0; ok && i < wire.count; ++i) ok = recv_direct_packet(fd, pkts[i]);
        ::close(fd);
        if (!ok) continue;
        const std::string msg = numbers('H', {static_cast<i32>(wire.swap_id), static_cast<i32>(wire.width),
                                              static_cast<i32>(wire.height), static_cast<i32>(wire.count)});
        bool any = false;
        {
            std::lock_guard lk(g_clients_mu);
            for (auto& c : g_clients) {
                if (c->gone || c->ahb_fd < 0) continue;
                bool sent = true;
                for (u32 i = 0; sent && i < wire.count; ++i) sent = send_direct_packet(c->ahb_fd, pkts[i]);
                if (sent) {
                    c->direct_msgs.push_back(msg);
                    any = true;
                }
            }
        }
        if (any && session_has(SLOT_DISPLAY)) display().ev.notify_all();
    }
}

std::vector<std::shared_ptr<Client>> clients() {
    std::lock_guard lk(g_clients_mu);
    std::erase_if(g_clients, [](auto& c) { return c->gone; });
    return g_clients;
}

// Whether its picture has to stay as it is: one that changes while it is copied shows a window that moves in two places at
// once. A display that never says when it has copied is not waited for, nor one that has stopped.
bool copying(Client& c) {
    if (c.gone || !c.known || c.hidden || !c.copied) return false;
    if (c.copied == c.told) c.late = false;
    else if (now_ms() - c.told_at >= 1000) c.late = true;
    return c.copied != c.told && !c.late;
}

// Whether what changed has to wait for this display. Its g wakes the composing thread then.
bool hold(Client& c, const Rect& changed) {
    c.held = !changed.empty();  // before the look, or a g could come unseen in between
    if (!copying(c)) c.held = false;
    return c.held;
}

std::string changed(Client& c, const Rect& r) {
    ++c.told;
    c.told_at = now_ms();
    return numbers('d', {r.left, r.top, r.width(), r.height()});
}

// Only the composing thread writes to the display.
void say(Client& c, const std::string& line) {
    if (c.gone) return;
    std::string s = line + "\n";
    for (size_t at = 0; at < s.size();) {
        ssize_t n = ::send(c.fd, s.data() + at, s.size() - at, MSG_NOSIGNAL);
        if (n <= 0) {
            ::shutdown(c.fd, SHUT_RDWR);
            return;
        }
        at += static_cast<size_t>(n);
    }
}

void say(const std::string& line) {
    for (auto& c : clients())
        if (c->known && !c->view) say(*c, line);
}

// ---- composing ----------------------------------------------------------------------------

u32 mix(u32 s, u32 d, u32 a) {
    // Two channels at a time, each with 16 bits for itself; divided by 255 so that none spills into another.
    auto two = [&](u32 x, u32 y) {
        const u32 v = x * a + y * (255 - a) + 0x800080;
        return (v + (v >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
    };
    return two(s & 0xFF00FF, d & 0xFF00FF) | two(s >> 8 & 0xFF, d >> 8 & 0xFF) << 8;
}

void copy_window(Window* w, const Rect& r0) {
    const Rect wr = w->rect();
    Rect r = intersect(r0, Rect{wr.left, wr.top, wr.left + w->surf_w, wr.top + w->surf_h});
    u32* out = frame_pixels();
    for (i32 y = r.top; y < r.bottom; ++y)
        std::memcpy(out + size_t(y) * g_to.w + r.left, w->surf + size_t(y - wr.top) * w->surf_w + (r.left - wr.left),
                    size_t(r.width()) * 4);
}

// Where a window's frame extends into its client area it is behind what the program drew, whose
// colours are multiplied by alpha.
void show_glass(Window* w, const Rect& r0) {
    const Rect wr = w->rect();
    for (const Rect& s : glass_region(w)) {
        Rect r = intersect(intersect(r0, s), Rect{wr.left, wr.top, wr.left + w->surf_w, wr.top + w->surf_h});
        if (r.empty()) continue;
        Painter p(frame_pixels(), g_to.w, g_to.h, r);
        draw_glass(p, w);
        r = intersect(r, w->client());
        for (i32 y = r.top; y < r.bottom; ++y) {
            const u32* from = w->surf + size_t(y - wr.top) * w->surf_w - wr.left;
            u32* to = frame_pixels() + size_t(y) * g_to.w;
            for (i32 x = r.left; x < r.right; ++x) {
                // Newly exposed glass has no client pixels yet. Its allocation marker
                // is not a premultiplied colour and must not be added to the frame.
                if (from[x] == kUndrawn) continue;
                u32 f = from[x], back = mix(0, to[x], f >> 24), out = 0;
                for (int sh : {16, 8, 0}) out |= std::min<u32>(255, (f >> sh & 0xFF) + (back >> sh & 0xFF)) << sh;
                to[x] = out;
            }
        }
    }
}

// A window without a bitmap of its own (WS_EX_NOREDIRECTIONBITMAP) shows what is behind it where its
// children have drawn nothing: the desktop's icons are such a layer. A frame with a caption is DWM's, and never like that.
bool see_through(Window* w) { return w->no_bitmap() && !w->overlays; }

// The same where a tree of visuals is all there is to see: docks, tips and the like have round corners and glass. One with a
// caption would have a backdrop by DWM (Mica) under its visuals, and has its surface instead.
bool visuals_alone(Window* w) { return w->no_bitmap() && w->overlays; }

// A child of the shell's that it has made itself.
bool shells_own(Window* w) {
    const Window* p = w->parent();
    return w->pid == p->pid && p->cls && str(p->cls->name) == u"Progman";
}

// Whether the window has children with pictures of their own (Window::layer).
bool has_layers(Window* w) {
    if (w->exstyle() & 0x200000)
        for (Window* k = w->first_child(); k; k = k->next())
            if (k->layer() && k->visible()) return true;
    return false;
}

void blend_window(Window* w, const Rect& r0) {
    const Rect wr = w->rect();
    Rect r = intersect(r0, Rect{wr.left, wr.top, wr.left + w->surf_w, wr.top + w->surf_h});
    if (r.empty()) return;
    u32* out = frame_pixels();
    const bool colorkey = (w->layered & 1) != 0;
    // The desktop's icons are drawn with alpha. Any other layer is as solid as it was made.
    const bool premul = (w->layered & 4) || see_through(w) || (w->layer() && shells_own(w));
    const u32 alpha = w->alpha;
    for (i32 y = r.top; y < r.bottom; ++y) {
        const u32* from = w->surf + size_t(y - wr.top) * w->surf_w - wr.left;
        u32* to = out + size_t(y) * g_to.w;
        i32 x = r.left;
        if (!colorkey && !premul && alpha == 255) {
            std::memcpy(to + x, from + x, size_t(r.right - x) * 4);
            continue;
        }
#if defined(__ARM_NEON)
        if (!colorkey && premul) {
            // 8 pixels/iter saturating premultiplied blend with constant window alpha.
            const uint8x8_t v_alpha = vdup_n_u8(uint8_t(alpha));
            const uint8x8_t v_255 = vdup_n_u8(255);
            const uint16x8_t v_128 = vdupq_n_u16(128);
            for (; x + 8 <= r.right; x += 8) {
                uint8x8x4_t s = vld4_u8(reinterpret_cast<const uint8_t*>(from + x));  // B, G, R, A
                uint8x8x4_t d = vld4_u8(reinterpret_cast<const uint8_t*>(to + x));
                uint16x8_t a16 = vmull_u8(s.val[3], v_alpha);
                a16 = vaddq_u16(a16, v_128);
                a16 = vaddq_u16(a16, vshrq_n_u16(a16, 8));
                uint8x8_t inv = vsub_u8(v_255, vshrn_n_u16(a16, 8));
                for (int c = 0; c < 3; ++c) {
                    uint16x8_t sum = vqaddq_u16(vmull_u8(s.val[c], v_alpha), vmull_u8(d.val[c], inv));
                    sum = vqaddq_u16(sum, v_128);
                    sum = vqaddq_u16(sum, vshrq_n_u16(sum, 8));
                    d.val[c] = vqshrn_n_u16(sum, 8);
                }
                d.val[3] = vdup_n_u8(0);
                vst4_u8(reinterpret_cast<uint8_t*>(to + x), d);
            }
        }
#endif
        if (!colorkey && !premul) {
            mix_row(to + x, from + x, r.right - x, static_cast<u8>(alpha));
            continue;
        }
        for (; x < r.right; ++x) {
            u32 s = from[x];
            if (colorkey && (s & 0xFFFFFF) == w->colorkey) continue;
            if (premul) {  // premultiplied, with a constant on top
                u32 a = (s >> 24) * alpha / 255, d = to[x];
                auto ch = [&](int sh) { return std::min<u32>(255, (s >> sh & 0xFF) * alpha / 255 + (d >> sh & 0xFF) * (255 - a) / 255) << sh; };
                to[x] = ch(16) | ch(8) | ch(0);
            } else {
                to[x] = alpha == 255 ? s : mix(s, to[x], alpha);
            }
        }
    }
}

// What DirectComposition shows on top of a window and the windows in it.
void lay_over(Window* w, const Rect& r0) {
    Rect r = intersect(r0, w->client());
    if (r.empty() || !w->visible()) return;
    const Rect at = w->client();
    if (w->over)
        for (i32 y = r.top; y < std::min(r.bottom, at.top + w->over_h); ++y) {
            const u32* from = w->over + size_t(y - at.top) * w->over_w + (r.left - at.left);
            over_row(frame_pixels() + size_t(y) * g_to.w + r.left, from, std::min(r.right, at.left + w->over_w) - r.left);
        }
    std::vector<Window*> kids;
    for (Window* k = w->first_child(); k; k = k->next()) kids.push_back(k);
    for (size_t i = kids.size(); i-- > 0;) lay_over(kids[i], r);
}

// A window without a bitmap of its own that has layers: from the lowest child to the highest, each with its picture and its visuals.
void show_layers(Window* w, const Rect& r0) {
    const Rect r = intersect(r0, w->client());
    std::vector<Window*> kids;
    for (Window* k = w->first_child(); k; k = k->next())
        if (k->visible() && !k->destroying) kids.push_back(k);
    for (size_t i = kids.size(); i-- > 0;) {
        Window* k = kids[i];
        // The shell's own layer for the wallpaper is black: ours is below all windows, and shows through.
        if (shells_own(k) && k->cls && str(k->cls->name) == u"WorkerW") continue;
        if (k->layer()) {
            if (!(k->layered & 8) && !shells_own(k)) continue;  // not told how to look yet
            if (k->surf) blend_window(k, r);
        }
        lay_over(k, r);
    }
}

// The resize margins belong to the window for input and layout, but only
// one pixel beside the client belongs in the picture. A custom client can
// extend through any of the margins. Never cut into it or its scroll bars.
Rect visible_frame(Window* w) {
    const u32 s = w->style();
    if ((s & WS_CAPTION) != WS_CAPTION || (s & (WS_MINIMIZE | WS_MAXIMIZE)) ||
        w->layered || w->has_shape || w->server_proc || w->own_picture || see_through(w) || w->view_w) return {};
    Rect r = w->rect(), c = w->client();
    if (c.empty() || r.width() < dp(32) || r.height() < dp(32)) return {};
    const i32 inset = std::max(0, frame_width(w) - 1);
    r.left += std::clamp(c.left - r.left - 1, 0, inset);
    r.right -= std::clamp(r.right - c.right - 1, 0, inset);
    r.bottom -= std::clamp(r.bottom - c.bottom - 1, 0, inset);
    return r;
}

void opaque_window(Window* w, const Rect& r) {
    copy_window(w, r);
    show_glass(w, r);
    // A WS_EX_NOREDIRECTIONBITMAP window with a DirectComposition overlay has no GDI redirection
    // bitmap; use DWM's backdrop colour (matching draw_glass) so transparent swapchain pixels never
    // expose stale or white kUndrawn / WM_ERASEBKGND regions on resize, move, or restore.
    if (w->over && (w->exstyle() & 0x200000)) {
        const Rect c = intersect(r, w->client());
        const u32 back = w->dark ? 0x202020u : 0xFFFFFFu;
        for (i32 y = c.top; y < c.bottom; ++y)
            std::fill_n(frame_pixels() + size_t(y) * g_to.w + c.left, c.width(), back);
    }
    if (w->overlays) lay_over(w, r);
}

// Beside a maximized window: each row goes on in the colour that the window ends with.
void extend(Window* w, const Rect& r, int side) {
    const Rect work = work_area(), c = w->client();
    const i32 from = side ? std::min(work.right, c.right) - 1 : std::max(work.left, c.left);
    const Rect column{from, r.top, from + 1, r.bottom};
    if (from < 0 || from >= g_to.w || c.empty()) return;
    // Another window may cover the column: what is there comes back.
    std::vector<u32> kept(size_t(r.height()));
    for (i32 y = r.top; y < r.bottom; ++y) kept[size_t(y - r.top)] = frame_pixels()[size_t(y) * g_to.w + from];
    opaque_window(w, column);
    for (i32 y = r.top; y < r.bottom; ++y) {
        u32* row = frame_pixels() + size_t(y) * g_to.w;
        std::fill(row + r.left, row + r.right, row[from]);
        row[from] = kept[size_t(y - r.top)];
    }
}

// Signed distance to a rounded rectangle at the pixel centre. Straight
// edges, including most of the shadow, need no square root.
float frame_distance(const Rect& b, int x, int y, int radius) {
    int dx = std::max(b.left - x, x + 1 - b.right) + radius;
    int dy = std::max(b.top - y, y + 1 - b.bottom) + radius;
    if (dx <= 0 || dy <= 0) return std::max(dx, dy) - radius - 0.5f;
    return std::sqrt((dx - 0.5f) * (dx - 0.5f) + (dy - 0.5f) * (dy - 0.5f)) - radius;
}

void compose_frame(Window* w, const Rect& b, const Rect& clip) {
    const int radius = dp(8), drop = dp(5), reach = dp(20);
    const u32 line = w->nc_active ? 0x737373 : 0xA8A8A8;
    const int strength = w->nc_active ? 66 : 35;
    const Rect body = intersect(b, clip);
    const Rect center{b.left + radius, b.top + radius, b.right - radius, b.bottom - radius};
    if (!body.empty() && body.top >= center.top && body.bottom <= center.bottom &&
        clip.left > b.left && clip.right < b.right) {
        opaque_window(w, body);
        return;
    }

    // Save only the tiny patches of background needed by the antialiased
    // corners. The client, glass and DirectComposition use their usual paths.
    std::vector<u32> corners;
    if (!body.empty()) {
        for (int y = body.top; y < body.bottom; ++y) {
            if (y >= center.top && y < center.bottom) continue;
            const u32* row = frame_pixels() + size_t(y) * g_to.w;
            for (int x = body.left; x < std::min(body.right, center.left); ++x) corners.push_back(row[x]);
            for (int x = std::max(body.left, center.right); x < body.right; ++x) corners.push_back(row[x]);
        }
        opaque_window(w, body);
    }
    size_t at = 0;
    for (int y = clip.top; y < clip.bottom; ++y) {
        u32* row = frame_pixels() + size_t(y) * g_to.w;
        const bool middle = y >= center.top && y < center.bottom;
        for (int x = clip.left; x < clip.right; ++x) {
            if (y > b.top && y < b.bottom - 1 && x >= center.left && x < center.right) {
                x = center.right - 1;
                continue;
            }
            bool inside = x >= b.left && x < b.right && y >= b.top && y < b.bottom;
            bool corner = inside && !middle && (x < center.left || x >= center.right);
            if (inside && !corner) {
                if (x == b.left || x == b.right - 1 || y == b.top || y == b.bottom - 1) row[x] = line;
                continue;
            }
            u32 back = corner ? corners[at++] : row[x];
            float fade = std::clamp(1.f - frame_distance(b, x, y - drop, radius) / reach, 0.f, 1.f);
            back = mix(0, back, u32(strength * fade * fade));
            if (!corner) {
                row[x] = back;
                continue;
            }
            float d = frame_distance(b, x, y, radius);
            u32 edge = mix(line, back, u32(255 * std::clamp(0.5f - d, 0.f, 1.f)));
            row[x] = mix(row[x], edge, u32(255 * std::clamp(-0.5f - d, 0.f, 1.f)));
        }
    }
}

u64 g_waits = 0;  // when a window below is shown however it looks, 0 without one

// A window that is all the program's own appears with the program's first picture, as DWM does it: a white one flashed up before
// ShareX's and PotPlayer's. One that takes longer than a second is shown without.
bool awaits_picture(Window* w) {
    constexpr u64 kDrawn = 1, kLongest = 1000;
    if (w->blank_until == kDrawn || w->layered || w->overlays || has_layers(w) || w->own_picture || (w->style() & WS_CAPTION) == WS_CAPTION) return false;
    const bool bare = w->no_bitmap();
    if (bare && shm_untouched(w->surf, u64(w->surf_w) * w->surf_h * 4)) return true;
    const u64 now = now_ms();
    // One without a surface of its own (WS_EX_NOREDIRECTIONBITMAP) has nothing to show before that, however long it takes.
    if (!w->blank_until) w->blank_until = bare ? ~0ull : now + kLongest;
    bool blank = now < w->blank_until;
    for (i32 y = 0; blank && y < w->surf_h; y += 8) {
        const u32* row = w->surf + size_t(y) * w->surf_w;
        blank = std::all_of(row, row + w->surf_w, [&](u32 c) { return c == kUndrawn || (bare && !c); });  // it may have had a caption before
    }
    if (!blank) w->blank_until = kDrawn;
    else if (w->blank_until != ~0ull) g_waits = g_waits ? std::min(g_waits, w->blank_until) : w->blank_until;
    return blank;
}

void compose(const Rect& dirty) {
    Rects left{dirty};
    struct Later { Window* w; Rects r; Rect frame; };
    std::vector<Later> later;
    if (ready()) {
        for (Window* w = desktop()->first_child(); w && !left.empty(); w = w->next()) {
            if (!w->visible() || !w->surf || w->destroying || view_of(w) != g_to.view) continue;
            if (w->layered && !(w->layered & 8)) continue;  // not told how to look yet
            if (awaits_picture(w)) continue;
            if (Rect b = visible_frame(w); !b.empty()) {
                Rects area = intersect_with(left, shadow_bounds(b));
                if (area.empty()) continue;
                later.push_back({w, std::move(area), b});
                // Leave the background available beneath the corners and shadow.
                subtract(left, Rect{b.left, b.top + dp(8), b.right, b.bottom - dp(8)});
                continue;
            }
            if (!w->layered && !see_through(w) && !g_to.view)
                for (int side : {0, 1})
                    if (const Rect beside = beside_maximized(w, side); !beside.empty())
                        for (const Rect& r : intersect_with(left, beside)) {
                            extend(w, r, side);
                            subtract(left, r);
                        }
            Rects mine = intersect_with(left, w->rect());
            if (mine.empty()) continue;
            if (w->has_shape) mine = intersect_all(mine, shifted(Rects(w->shape.begin(), w->shape.end()), w->rect().left, w->rect().top));
            if ((w->layered & ~0x88 && !((w->layered & 7) == 2 && w->alpha == 255)) || see_through(w) || visuals_alone(w)) {
                later.push_back({w, mine, {}});
                continue;
            }
            for (const Rect& r : mine) {
                opaque_window(w, r);
                subtract(left, r);
            }
        }
    }
    const u32* bg = g_to.view ? nullptr : reinterpret_cast<const u32*>(display().background);
    for (const Rect& r : left)
        for (i32 y = r.top; y < r.bottom; ++y) {
            u32* to = frame_pixels() + size_t(y) * g_to.w;
            if (bg) std::memcpy(to + r.left, bg + size_t(y) * g_to.w + r.left, size_t(r.width()) * 4);
            else std::fill(to + r.left, to + r.right, 0x00202020);
        }
    for (size_t i = later.size(); i-- > 0;)
        for (const Rect& r : later[i].r) {
            if (!later[i].frame.empty()) {
                compose_frame(later[i].w, later[i].frame, r);
                continue;
            }
            if (has_layers(later[i].w)) {
                show_layers(later[i].w, r);
                continue;
            }
            if (!visuals_alone(later[i].w)) blend_window(later[i].w, r);
            if (later[i].w->overlays) lay_over(later[i].w, r);
        }
    if (ready()) draw_caret(frame_pixels(), g_to.w, g_to.h, dirty);
}

void write_bmp(const std::string& path) {
    std::string tmp = path + ".tmp";
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return;
    u8 h[54] = {'B', 'M'};
    auto p32 = [&](int at, u32 v) { std::memcpy(h + at, &v, 4); };
    u32 bytes = static_cast<u32>(g_w * g_h * 4);
    p32(2, 54 + bytes);
    p32(10, 54);
    p32(14, 40);
    p32(18, static_cast<u32>(g_w));
    p32(22, static_cast<u32>(-g_h));
    p32(26, 1 | 32 << 16);
    p32(34, bytes);
    bool ok = ::write(fd, h, 54) == 54;
    const u8* p = g_frame + kFrameHeader;
    for (u32 left = bytes; ok && left;) {
        ssize_t n = ::write(fd, p, left);
        if (n <= 0) ok = false;
        else {
            p += n;
            left -= static_cast<u32>(n);
        }
    }
    ::close(fd);
    if (ok) ::rename(tmp.c_str(), path.c_str());
}

std::string escape(const std::u16string& s) {
    std::string out;
    for (char ch : cp_from_utf16(65001, s)) {
        if (ch == '\r') continue;
        if (ch == '\n') out += "\\n";
        else if (ch == '\\') out += "\\\\";
        else out += ch;
    }
    return out;
}

bool g_records = false;      // a program has recorded
bool g_camera_perm = false;  // a program needs camera permission

// Tells the desktop's display what else changed: the clipboard and the windows.
struct Outside {
    struct Known {
        bool minimized;
        sstring title;
    };
    u32 clip = 0, notify_seq = 0;
    i32 count = -1;
    bool records = false, camera_perm = false, shell = false;
    std::map<u64, Known> windows;
    std::map<std::pair<u64, u32>, u32> trays;
    void look(std::vector<std::string>& out) {
        if (!ready()) return;
        if (session_has(SLOT_CLIPBOARD) && clipboard_sequence() != clip) {
            clip = clipboard_sequence();
            std::u16string s;
            if (auto image = clipboard_image(); !image.empty()) out.push_back(std::move(image));
            else if (clipboard_text(s) && s.size() < 100000) out.push_back("p " + escape(s));
        }
        i32 n = 0;
        std::map<u64, Known> now;
        for (Window* w = desktop()->first_child(); w; w = w->next()) {
            if (w->visible() && !w->server_proc && w->rect().width() > 1) ++n;
            if (!main_window(w)) continue;
            Known k{(w->style() & WS_MINIMIZE) != 0, w->text};
            auto old = windows.find(w->hwnd);
            if (old == windows.end() || old->second.minimized != k.minimized || old->second.title != k.title) {
                std::u16string title = w->title(), program = str(w->program);
                if (program.starts_with(u"\\??\\")) program.erase(0, 4);
                for (char16_t& ch : title)
                    if (ch < 0x20) ch = u' ';
                out.push_back(numbers('l', {static_cast<i32>(w->hwnd), k.minimized}) + "\t" + cp_from_utf16(65001, program) + "\t" + cp_from_utf16(65001, title));
            }
            now.emplace(w->hwnd, std::move(k));
        }
        for (auto& [h, k] : windows)
            if (!now.contains(h)) out.push_back(numbers('-', {static_cast<i32>(h)}));
        windows = std::move(now);
        if (n != count) {
            count = n;
            out.push_back(numbers('n', {n}));
        }
        if (!shell && shell_shown()) {
            shell = true;
            out.push_back(numbers('h', {1}));
        }
        if (g_records && !records) {
            records = true;
            out.push_back(numbers('a', {1}));
        }
        if (g_camera_perm && !camera_perm) {
            camera_perm = true;
            out.push_back(numbers('a', {2}));
        }
        Display& d = display();
        for (u32 i = 0; i < d.tray_count;) {
            if (!window(d.tray[i].hwnd)) {
                for (u32 j = i + 1; j < d.tray_count; ++j) d.tray[j - 1] = d.tray[j];
                --d.tray_count;
            } else {
                ++i;
            }
        }
        std::map<std::pair<u64, u32>, u32> seen_trays;
        for (u32 i = 0; i < d.tray_count; ++i) {
            const TrayIcon& t = d.tray[i];
            if (t.hidden) continue;
            const std::pair<u64, u32> key{t.hwnd, t.id};
            seen_trays.emplace(key, t.seq);
            auto old = trays.find(key);
            if (old != trays.end() && old->second == t.seq) continue;
            std::vector<u32> px;
            i32 size = t.icon ? icon_pixels(t.icon, px) : 0;
            if (!size)
                if (Window* tw = window(t.hwnd))
                    for (u64 ic : {tw->icon, tw->cls ? tw->cls->icon : 0, tw->icon_small, tw->cls ? tw->cls->icon_small : 0})
                        if (ic && !size) size = icon_pixels(ic, px);
            std::string line = "T " + std::to_string(t.hwnd) + " " + std::to_string(t.id) + " " + std::to_string(size) + " ";
            static const char kHex[] = "0123456789abcdef";
            for (u32 v : px)
                for (int sh = 28; sh >= 0; sh -= 4) line += kHex[v >> sh & 15];
            line += '\t';
            line += t.tip;
            out.push_back(std::move(line));
        }
        for (auto& [key, seq] : trays)
            if (!seen_trays.contains(key))
                out.push_back("t " + std::to_string(key.first) + " " + std::to_string(key.second));
        trays = std::move(seen_trays);
        if (const u32 ns = display().notify_seq.load(); ns != notify_seq) {
            notify_seq = ns;
            out.push_back(std::string("N ") + display().notify_title + "\t" + display().notify_body);
        }
    }
};

// What each connection is told of its own part.
void look_at(Client& c, std::vector<std::string>& out) {
    if (!ready()) return;
    if (c.view) {
        Window* w = window(c.view);
        if (!w || !w->visible()) {
            if (!c.closed) out.push_back("e");
            c.closed = true;
            return;
        }
        const bool minimized = (w->style() & WS_MINIMIZE) != 0;
        if (minimized && !c.minimized) out.push_back("m");
        c.minimized = minimized;
    }
    Rect k, in;
    if (!caret_position(k, &in)) {
        const u32* px = c.view ? (c.rgba && !c.compose_buf.empty() ? c.compose_buf.data()
                                                                   : (c.frame ? reinterpret_cast<const u32*>(c.frame + kFrameHeader) : nullptr))
                               : (g_frame ? reinterpret_cast<const u32*>(g_frame + kFrameHeader) : nullptr);
        if (!px || !c.drawn.position(px, c.view ? c.frame_w : g_w, c.view ? c.frame_h : g_h, k, in)) k = in = Rect{};
    }
    if (std::memcmp(&k, &c.caret, sizeof k) != 0 || std::memcmp(&in, &c.caret_in, sizeof in) != 0) {
        c.caret = k;
        c.caret_in = in;
        out.push_back(numbers('i', {k.left, k.top, k.width(), k.height(), in.left, in.top, in.width(), in.height()}));
    }
    if (!session_has(SLOT_INPUT)) return;
    Input& now = input_state();
    if (now.touch && (now.touch != c.touch || now.touch_x != c.touch_x || now.touch_y != c.touch_y)) {
        c.touch = now.touch;
        c.touch_x = now.touch_x;
        c.touch_y = now.touch_y;
        out.push_back(numbers('g', {static_cast<i32>(c.touch), c.touch_x, c.touch_y}));
    }
    if (u32 shape = pointer_shape(); shape != c.shape) {
        c.shape = shape;
        out.push_back(numbers('q', {static_cast<i32>(shape)}));
    }
    if (const Rect r = cursor_clip(); std::memcmp(&r, &c.clip, sizeof r) != 0) {
        c.clip = r;
        out.push_back(numbers('k', {r.left, r.top, r.right, r.bottom}));
    }
    // The app takes the mouse from Android then, or gives it back, which ends a press: not while a button is down.
    if (const bool held = pointer_held(); held != c.mouse_held && !now.buttons) {
        c.mouse_held = held;
        out.push_back(numbers('m', {held}));
    }
    if (now.x != c.seen_x || now.y != c.seen_y || now.buttons != c.seen_buttons) {
        c.seen_x = now.x;
        c.seen_y = now.y;
        c.seen_buttons = now.buttons;
        out.push_back(numbers('c', {now.x, now.y, static_cast<i32>(now.buttons)}));
    }
    std::string asked;
    {
        std::lock_guard lk(g_clients_mu);
        std::swap(asked, c.pending);
    }
    if (asked.empty()) return;
    const u64 h = std::strtoull(asked.c_str(), nullptr, 10);
    std::vector<u32> px;
    i32 size = 0;
    if (Window* w = window(h))
        for (u64 icon : {w->icon, w->cls ? w->cls->icon : 0, w->icon_small, w->cls ? w->cls->icon_small : 0})
            if (icon && !size) size = icon_pixels(icon, px);
    if (!size) return;
    std::string line = numbers('o', {static_cast<i32>(h), size}) + " ";
    static const char kHex[] = "0123456789abcdef";
    for (u32 v : px)
        for (int sh = 28; sh >= 0; sh -= 4) line += kHex[v >> sh & 15];
    out.push_back(std::move(line));
}

bool send_frame(Client& c, int memory, i32 w, i32 h);

void swap_rb_rect(u32* dst, const u32* src, i32 stride, const Rect& r) {
    for (i32 y = r.top; y < r.bottom; ++y) {
        const size_t off = size_t(y) * stride + r.left;
        swap_rb_row(dst + off, src + off, r.width());
    }
}

bool ensure_client_frame(Client& c, i32 w, i32 h, const char* name) {
    if (w <= 0 || h <= 0) return false;
    if (c.frame && c.frame_w == w && c.frame_h == h) return true;
    if (c.frame) munmap(c.frame, kFrameHeader + size_t(c.frame_w) * c.frame_h * 4);
    if (c.memory >= 0) ::close(c.memory);
    const size_t size = kFrameHeader + size_t(w) * h * 4;
    c.memory = static_cast<int>(syscall(SYS_memfd_create, name, 1 /*MFD_CLOEXEC*/));
    c.frame = nullptr;
    c.frame_w = w;
    c.frame_h = h;
    if (c.memory < 0 || ftruncate(c.memory, static_cast<off_t>(size)) != 0) return false;
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, c.memory, 0);
    if (p == MAP_FAILED) return false;
    c.frame = static_cast<u8*>(p);
    if (c.view && c.rgba) c.compose_buf.assign(size_t(w) * h, 0);
    else c.compose_buf.clear();
    return true;
}

// Gives the screen and the views the sizes they are to have.
void arrange(std::vector<std::shared_ptr<Client>>& all) {
    static std::vector<std::shared_ptr<Client>> before;
    if (!ready()) {
        for (auto& c : all)  // nothing has drawn yet
            if (c->known && !c->view && c->fresh) {
                c->fresh = false;
                if (c->w > 0) own_screen(c->w, c->h, c->new_dpi.exchange(0));
                g_w = screen_w(), g_h = screen_h();
                if (c->rgba && !ensure_client_frame(*c, g_w, g_h, "pocketnt-rgba")) c->rgba = false;
                send_frame(*c, c->rgba ? c->memory : kFrameFd, g_w, g_h);
            }
        return;
    }
    for (auto& c : before)  // a view that ended: its window is on the desktop again
        if (c->gone && c->view)
            if (Window* w = window(c->view);
                w && std::none_of(all.begin(), all.end(), [&](auto& o) { return o->view == c->view; }))
                set_view(w, 0, 0);
    before = all;
    i32 sw = 0, sh = 0;
    u32 dpi = 0;
    for (auto& c : all) {
        if (!c->known) continue;
        if (!c->view) {
            if (c->hidden || c->w <= 0) continue;
            if (u32 next = c->new_dpi.exchange(0)) dpi = next;
        } else if (Window* w = window(c->view)) {
            // One that cannot be sized may need more.
            const bool fixed = !(w->style() & (WS_THICKFRAME | WS_MINIMIZE));
            i32 vw = std::min(kScreenMost, std::max(c->w, fixed ? w->rect().width() : 0));
            i32 vh = std::min(kScreenMost, std::max(c->h, fixed ? w->rect().height() : 0));
            const i32 room_w = vw, room_h = vh;  // what it needs of the screen
            // Or it wanted a screen of another size, and draws for that.
            if (const Queue* q = display().mode_pid ? find_queue(w->tid) : nullptr; q && q->pid == display().mode_pid && c->w > 0)
                vw = screen_w(), vh = screen_h();
            if (vw <= 0 || vh <= 0) continue;
            if (vw != c->frame_w || vh != c->frame_h || !c->frame) {
                if (!ensure_client_frame(*c, vw, vh, "pocketnt-view")) continue;
                c->fresh = true;
                set_view(w, vw, vh);
            } else if (!w->view_w) {
                set_view(w, vw, vh);
            }
            // All share one screen, which has room for what is seen. A program that is upright behind the desktop would
            // make that as high as it is wide.
            if (c->hidden) continue;
            sw = std::max(sw, room_w);
            sh = std::max(sh, room_h);
            continue;
        } else {
            continue;
        }
        sw = std::max(sw, c->w);
        sh = std::max(sh, c->h);
    }
    if (sw > 0 && sh > 0) own_screen(std::min(sw, kScreenMost), std::min(sh, kScreenMost), dpi);
    const bool other = g_w != screen_w() || g_h != screen_h();
    g_w = screen_w(), g_h = screen_h();
    for (auto& c : all) {
        if (!c->known) continue;
        // Nothing is composed for a desktop that nobody sees: what is in its memory still has the size from before. It
        // gets the frame when it is seen again, with all of it drawn anew.
        if (!c->view && c->hidden) {
            c->fresh |= other;
            continue;
        }
        if (!c->view && (c->fresh || other)) {
            if (c->rgba && !ensure_client_frame(*c, g_w, g_h, "pocketnt-rgba")) c->rgba = false;
            send_frame(*c, c->rgba ? c->memory : kFrameFd, g_w, g_h);
        }
        if (c->view && c->fresh && c->frame) send_frame(*c, c->memory, c->frame_w, c->frame_h);
        if (c->fresh || (other && !c->view)) display().dirty = Rect{0, 0, g_w, g_h};
        c->fresh = false;
    }
}

pid_t run_program(const std::string& line, bool service = false);

// The program that has Android's audio (driver/sound), next to the kernel under its own name or the
// one files need to be unpacked from an app. It runs while something plays or records.
struct SoundProcess {
    sound::Shared* shared = nullptr;
    pid_t pid = -1;
    u64 started = 0;

    bool playing() const { return pid > 0; }

    void look(u64 now) {
        if (!shared) {
            void* p = mmap(nullptr, sound::kHeader, PROT_READ | PROT_WRITE, MAP_SHARED, kSoundFd, 0);
            if (p == MAP_FAILED) return;
            shared = static_cast<sound::Shared*>(p);
        }
        if (pid > 0 && kill(pid, 0) != 0) {
            pid = -1;
            shared->alive = 0;
            shared->wanted = std::any_of(std::begin(shared->streams), std::end(shared->streams), [](auto& s) { return s.pid && s.running; });
        }
        if (!g_records)
            g_records = std::any_of(std::begin(shared->streams), std::end(shared->streams), [](auto& s) { return s.pid && s.running && s.recording; });
        if (pid > 0 || !shared->wanted || now - started < 500) return;
        started = now;
        char self[512];
        ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
        if (n <= 0) return;
        std::string dir(self, n);
        dir.resize(dir.rfind('/') + 1);
        std::string path;
        for (const char* name : {"pntsound", "libpntsound.so"})
            if (path.empty() && access((dir + name).c_str(), X_OK) == 0) path = dir + name;
        if (path.empty()) return;
        pid = fork();
        if (pid) return;
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        for (int s : {SIGCHLD, SIGPIPE}) signal(s, SIG_DFL);
        int fd = fcntl(kSoundFd, F_DUPFD, 200);
        dup2(fd, 3);
        close_from(4);
        execl(path.c_str(), "pntsound", nullptr);
        _exit(127);
    }
};

struct CameraProcess {
    camera::Shared* shared = nullptr;
    pid_t pid = -1;
    u64 started = 0;

    bool playing() const { return pid > 0 && shared && shared->running.load(std::memory_order_acquire); }

    void look(u64 now) {
        if (!shared) {
            void* p = mmap(nullptr, camera::kHeader, PROT_READ | PROT_WRITE, MAP_SHARED, kCameraFd, 0);
            if (p == MAP_FAILED) return;
            shared = static_cast<camera::Shared*>(p);
        }
        if (pid > 0 && kill(pid, 0) != 0) {
            pid = -1;
            shared->alive.store(0, std::memory_order_release);
            shared->wanted.store(std::any_of(std::begin(shared->clients), std::end(shared->clients),
                                             [](auto& c) { return c.pid.load(std::memory_order_acquire) && c.running.load(std::memory_order_acquire); }) ? 1 : 0,
                                 std::memory_order_release);
        }
        if (!g_camera_perm && (shared->perm_needed.load(std::memory_order_acquire) || shared->wanted.load(std::memory_order_acquire))) g_camera_perm = true;
        if (!g_camera_perm)
            g_camera_perm = std::any_of(std::begin(shared->clients), std::end(shared->clients),
                                        [](auto& c) { return c.pid.load(std::memory_order_acquire) && c.running.load(std::memory_order_acquire); });
        if (pid > 0 || !shared->wanted.load(std::memory_order_acquire) || now - started < 500) return;
        started = now;
        char self[512];
        ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
        if (n <= 0) return;
        std::string dir(self, n);
        dir.resize(dir.rfind('/') + 1);
        std::string path;
        for (const char* name : {"pntcamera", "libpntcamera.so"})
            if (path.empty() && access((dir + name).c_str(), X_OK) == 0) path = dir + name;
        if (path.empty()) {
            logf("[camera] daemon binary not found next to %s", dir.c_str());
            return;
        }
        pid = fork();
        if (pid) {
            logf("[camera] spawned %s (pid %d)", path.c_str(), pid);
            return;
        }
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        for (int s : {SIGCHLD, SIGPIPE}) signal(s, SIG_DFL);
        int fd = fcntl(kCameraFd, F_DUPFD, 200);
        dup2(fd, 3);
        close_from(4);
        execl(path.c_str(), "pntcamera", nullptr);
        _exit(127);
    }
};

// How often the time that programs read goes on. Each time wakes the phone's processor: every 4 ms only while there is
// something to draw, as often as Windows does (64 times a second) while nothing happens, and less when nobody looks.
constexpr u32 kTimeBusy = 4000, kTimeIdle = 15625, kTimeUnseen = 62500;
std::atomic<u32> g_time_step{kTimeBusy};

bool signalled(const char16_t* event) {
    std::lock_guard lk(wait_mutex());
    ke::Guard g;
    ke::Cell* cell = ke::find_name(event);
    return cell && cell->state;
}

bool exists(const char16_t* object) {
    std::lock_guard lk(wait_mutex());
    ke::Guard g;
    return ke::find_name(object);
}

// The desktop's process is a program like others, and can crash; Windows starts it again, too. Not when it fails at once.
std::atomic<int> g_edge{0};  // what it was told last of the screen's round corners

struct ShellKeeper {
    u32 pid = 0;
    u64 since = 0;
    int left = 5;

    bool look(u64 now) {
        const u32 now_there = shell_pid();
        if (now_there && now_there != pid) {
            pid = now_there;
            since = now;
        }
        if (now_there && now - since > 60000) left = 5;
        if (!pid || now_there || process_alive(pid)) return false;
        pid = 0;
        return left-- > 0;
    }
};

i64 now_us() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return i64{t.tv_sec} * 1000000 + t.tv_nsec / 1000;
}

volatile sig_atomic_t g_told_to_end;  // SIGTERM came: the display of the session has ended (linux/desktop)

// Whether all of a window's client area, dr, is to be seen, with nothing over it. With the user lock held.
bool seen_whole(Window* w, u64 view, const Rect& dr) {
    Window* top = w->top();
    if (dr.empty() || !top->visible() || (top->style() & WS_MINIMIZE)) return false;
    auto over = [&](Window* first, Window* end) {
        for (Window* o = first; o && o != end; o = o->next())
            if (o->visible() && !o->destroying && !intersect(o->rect(), dr).empty()) return true;
        return false;
    };
    for (Window* o = desktop()->first_child(); o && o != top; o = o->next())
        if (o->visible() && !o->destroying && view_of(o) == view && !(o->layered && !(o->layered & 8)) && !intersect(o->rect(), dr).empty()) return false;
    for (Window* c = w; c != top && c->parent(); c = c->parent())
        if (over(c->parent()->first_child(), c)) return false;
    return !over(w->first_child(), nullptr);
}

// Tells the displays of a frame that they have from the GPU (Display::DirectFlip), and to take it away once what is composed has it too.
// True: it is to go, and the program has not copied it yet.
bool show_direct(std::vector<std::shared_ptr<Client>>& all, u32& last) {
    if (!ready()) return false;
    auto& d = display();
    auto& f = d.direct_flip;
    const bool shown = std::any_of(all.begin(), all.end(), [](auto& c) { return c->direct_shown; });
    if (!shown && f.seq.load(std::memory_order_acquire) == last && !d.direct_blocked) return false;
    std::vector<std::pair<Client*, std::string>> tell;
    bool waits = false;
    {
        UserGuard g;
        const u32 seq = f.seq;
        Window* w = f.hwnd ? window(f.hwnd) : nullptr;
        const bool there = w && w->visible() && !w->destroying && !(w->style() & WS_MINIMIZE) && process_alive(f.pid);
        Rect r;
        u64 view = 0;
        bool whole = false;
        if (there) {
            Window* top = w->top();
            view = top->view_w ? top->hwnd : 0;
            r = w->view_w ? Rect{0, 0, w->view_w, w->view_h} : w->client();
            whole = seen_whole(w, view, r) && (view || (r.left >= 0 && r.top >= 0 && r.right <= g_w && r.bottom <= g_h));
        }
        d.direct_blocked.store(there && !whole ? f.hwnd : 0, std::memory_order_release);
        const bool watched = now_ms() - d.direct_watched < 2000;
        const bool gone = !there || f.ended == seq || ((!whole || watched) && f.copied == seq);
        // A program that does not answer is not waited for.
        if (gone || (!whole && now_ms() - f.at > 500 && f.copied != seq && shown)) {
            for (auto& c : all)
                if (std::exchange(c->direct_shown, false)) tell.emplace_back(c.get(), "D 0");
            last = seq;
        } else if (!whole) {
            waits = shown;
        } else if (seq != last || shown) {
            const std::string line = numbers('D', {static_cast<i32>(f.swap_id), static_cast<i32>(f.slot), r.left, r.top, r.width(), r.height(),
                                               w->parent() == desktop() ? beside_maximized(w, 0).width() : 0, w->parent() == desktop() ? beside_maximized(w, 1).width() : 0});
            const bool moved = std::memcmp(&r, &f.rect, sizeof r) != 0;
            if (seq != last || moved)
                for (auto& c : all) {
                    if (!c->known || c->ahb_fd < 0 || c->hidden || c->view != view) continue;
                    c->direct_shown = true;
                    tell.emplace_back(c.get(), line);
                }
            f.rect = r;
            last = seq;
        }
    }
    for (auto& [c, line] : tell) say(*c, line);
    return waits;
}

[[noreturn]] void compose_loop(bool write_file) {
    const char* path = write_file ? std::getenv("POCKETNT_SCREEN") : nullptr;
    auto* h = reinterpret_cast<FrameHeader*>(g_frame);
    u64 written = 0, last_reap = 0, last_drawn = 0;
    pid_t loader = -1, lsass = -1, logon = -1, scheduler = -1, manager = -1, present = -1;
    bool unwritten = false;
    Outside outside;
    ShellKeeper keeper;
    Client* desk = nullptr;
    u64 front = 0;
    Rect unseen;
    int shaking[4] = {};  // what it was told of the motors of game controllers
    int awake = -1;  // what the desktop's display was told of the screen
    u32 last_direct_seq = 0;
    bool direct_waits = false;
    SoundProcess sounds;
    CameraProcess cameras;
    ShmEvent* ev;
    {
        UserGuard g;
        ev = &display().ev;
    }
    for (;;) {
        const i64 began = now_us();
        u32 seen = ev->seq.load();
        Rect dirty;
        std::vector<std::string> lines;
        std::vector<std::shared_ptr<Client>> all = clients();
        std::map<Client*, std::vector<std::string>> own;
        bool seen_by_nobody = false, desktop_held = false, held = false;  // held: by a display that still copies
        u64 blank = 0;  // for how many milliseconds nothing is to be drawn
        DrawnCaret* drawn = nullptr;  // on the desktop
        {
            UserGuard g;
            arrange(all);
            if (u32 klid = std::exchange(display().keyboard_notice, 0u))
                lines.push_back(numbers('L', {static_cast<i32>(klid), display().only_keyboard}));
            if (g_waits && now_ms() >= g_waits) g_waits = 0, damage(Rect{0, 0, screen_w(), screen_h()});
            // A window is about to paint itself for its new size, or after it has scrolled.
            if (const u64 now = now_ms(); now < display().not_before) {
                blank = display().not_before - now;
            } else {
                std::swap(dirty, display().dirty);
                display().scroll_by = 0;
            }
            dirty = intersect(dirty, Rect{0, 0, g_w, g_h});
            // Views first, then the screen: it is not composed while nobody looks.
            for (auto& c : all) {
                if (!c->known) continue;
                Rect part;
                if (c->view) {
                    const bool hidden = c->hidden;  // once: it can change at any time
                    // All of it when it is seen again: the screen can be smaller meanwhile, and what changes beyond it is not told.
                    if (c->away && !hidden) c->unseen = Rect{0, 0, c->frame_w, c->frame_h};
                    else c->unseen = unite(c->unseen, dirty);
                    c->away = hidden;
                    if (hidden) hold(*c, Rect{});
                    else if (hold(*c, c->unseen)) held = true;
                    else if (!blank) part = intersect(std::exchange(c->unseen, Rect{}), Rect{0, 0, c->frame_w, c->frame_h});
                } else if (hold(*c, unite(unseen, dirty))) {
                    held = desktop_held = true;
                }
                if (c->frame && !part.empty()) {
                    u32* bgra = c->rgba && !c->compose_buf.empty() ? c->compose_buf.data()
                                                                   : reinterpret_cast<u32*>(c->frame + kFrameHeader);
                    g_to = {bgra, c->frame_w, c->frame_h, c->view};
                    c->drawn.before(g_to.pixels, g_to.w, g_to.h, c->view, part);
                    compose(part);
                    if (c->drawn.after(g_to.pixels, g_to.w)) ev->notify_all();
                    if (c->rgba && !c->compose_buf.empty())
                        swap_rb_rect(reinterpret_cast<u32*>(c->frame + kFrameHeader), bgra, c->frame_w, part);
                    own[c.get()].push_back(changed(*c, part));
                }
                look_at(*c, own[c.get()]);
                if (!c->view) {
                    if (c.get() != desk) outside = Outside{}, awake = -1;
                    desk = c.get();
                    drawn = &c->drawn;
                    seen_by_nobody = c->hidden;
                    outside.look(lines);
                    // The user brought a window up that has a view.
                    if (ready()) {
                        Queue* q = find_queue(foreground_thread());
                        Window* w = q && !display().front ? window(q->active) : nullptr;
                        for (int guard = 0; w && !main_window(w) && w->owner() && guard < 64; ++guard) w = w->owner()->top();
                        u64 v = w && main_window(w) ? w->hwnd : 0;
                        if (v != front) lines.push_back(numbers(w && w->view_w ? 'u' : 'w', {static_cast<i32>(v)}));
                        front = v;
                    }
                }
            }
            if ((seen_by_nobody && !display().reading) || desktop_held || blank) {
                unseen = unite(unseen, dirty);
                dirty = Rect{};
            } else {
                dirty = intersect(unite(dirty, unseen), Rect{0, 0, g_w, g_h});
                unseen = Rect{};
                display().reading = 0;
            }
            g_to = {reinterpret_cast<u32*>(g_frame + kFrameHeader), g_w, g_h, 0};
            if (!dirty.empty()) {
                if (ready()) {  // what is beside a maximized window goes with its last column
                    const Rect work = work_area();
                    if (dirty.left <= work.left + 1) dirty.left = 0;
                    if (dirty.right >= work.right - 1) dirty.right = g_w;
                }
                if (drawn) drawn->before(g_to.pixels, g_w, g_h, 0, dirty);
                compose(dirty);
                if (drawn && drawn->after(g_to.pixels, g_w)) ev->notify_all();  // to be told of
            }
        }
        for (auto& c : all) {
            std::vector<std::string> dmsgs;
            {
                std::lock_guard lk(g_clients_mu);
                dmsgs.swap(c->direct_msgs);
            }
            for (auto& dm : dmsgs) say(*c, dm);
            for (auto& l : own[c.get()]) say(*c, l);
        }
        if (show_direct(all, last_direct_seq)) direct_waits = true;
        if (!dirty.empty()) {
            h->width = static_cast<u32>(g_w);
            h->height = static_cast<u32>(g_h);
            h->stride = static_cast<u32>(g_w * 4);
            h->frames.fetch_add(1, std::memory_order_release);
            // Not to one that does not know the frame's size yet.
            for (auto& c : all)
                if (c->known && !c->view && !c->fresh) {
                    if (c->rgba && c->frame && c->frame_w == g_w && c->frame_h == g_h)
                        swap_rb_rect(reinterpret_cast<u32*>(c->frame + kFrameHeader),
                                     reinterpret_cast<const u32*>(g_frame + kFrameHeader), g_w, dirty);
                    say(*c, changed(*c, dirty));
                }
            unwritten = true;
        }
        if (const int needed = (power_required(now_ms()) & kDisplayRequired) != 0; desk && needed != awake) {
            lines.push_back(numbers('y', {needed}));
            awake = needed;
        }
        for (int i = 0; i < 4; ++i) {
            u8 strong = 0, weak = 0;
            pad_motors(i, strong, weak);
            if (shaking[i] == (strong | weak << 8)) continue;
            shaking[i] = strong | weak << 8;
            lines.push_back(numbers('j', {i, strong, weak}));
        }
        for (auto& l : lines) say(l);
        if (display().said) {
            say(std::string("s ") + display().message);
            display().said = 0;
        }
        if (u32 how = display().ending) {
            say(numbers('x', {how == 2}));
            if (path) write_bmp(path);
            ke::kill_all();
            _exit(0);
        }
        if (g_told_to_end) {  // from outside: at once, with all programs
            ke::kill_all();
            _exit(0);
        }
        u64 t = now_ms();
        if (path && unwritten && t - written >= 200) {
            write_bmp(path);
            written = now_ms();
            unwritten = false;
        }
        if (!dirty.empty()) last_drawn = t;
        const bool asleep = !all.empty() && std::all_of(all.begin(), all.end(), [](auto& c) { return c->hidden.load(); }) && !sounds.playing() &&
                            !cameras.playing() && display().services == 3 && t - last_drawn >= 2000;
        g_time_step = asleep ? kTimeUnseen : t - last_drawn < 2000 ? kTimeBusy : kTimeIdle;
        if (t - last_reap >= (asleep ? 2000 : 500)) {
            last_reap = t;
            ke::reap_dead();
            power_reap();
            bool again = false;
            if (ready()) {
                UserGuard g;
                for (u32 pid : gui_processes())
                    if (!process_alive(pid)) {
                        logf("[session] process %u died", pid);
                        process_gone(pid);
                    }
                again = keeper.look(t);
            }
            if (again) {
                logf("[session] the desktop ended, starting it again");
                run_program(g_edge ? "r\tpntshell.exe\tedge\t" + std::to_string(g_edge) : "r\tpntshell.exe");
            }
        }
        if (display().services == 1) {
            display().services = 2;
            lsass = run_program("r\t--no-console\t--system\tlsass.exe", true);
        } else if (display().services == 2) {
            if (kill(lsass, 0) != 0) {  // it has made its databases (nt/accounts.cpp), or cannot run
                ke::reap_dead();
                if (display().accounts.exchange(0) != kAccountsMaking) display().accounts = kAccountsReady;
                else lsass = run_program("r\t--no-console\t--system\tlsass.exe", true);
                if (display().accounts == kAccountsReady) display().services = 3;
            } else if (display().accounts != kAccountsMaking && signalled(u"\\SAM_SERVICE_STARTED")) {
                display().services = 3;
                logon = run_program("r\t--no-console\t--system\tpntshell.exe\tlogon", true);
                run_program("r\t--no-console\t--system\tservices.exe", true);
                // Our desktop asks for this service as it comes up, and sleeps for half a second if it does not run by then. It cannot start
                // it in time itself: programs are held back until the automatic services run (nt/sync.cpp).
                if (exists(u"\\Sessions\\1\\BaseNamedObjects\\PocketNT.Shell")) run_program("r\t--no-console\t--system\tsc.exe\tstart\tAppinfo", true);
            }
        }
        sounds.look(t);
        cameras.look(t);
        // Its process ends at once if the services it calls are not there yet.
        if (display().event_log == 1 && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            display().event_log = 2;
            run_program("r\t--no-console\t--system\tsc.exe\tstart\tEventLog", true);
        }
        if (display().workstation == 1 && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            display().workstation = 2;
            run_program("r\t--no-console\t--system\tsc.exe\tstart\tLanmanWorkstation", true);
        }
        // Who had such a program before most likely starts one again, and then it is to be there for the first one.
        if (static bool looked = false; !looked && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            looked = true;
            if (has_translations()) want_translations();
        }
        if (display().translations == 1 && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            display().translations = 2;
            make_folders(u"\\??\\C:\\Windows\\XtaCache");  // it makes none, and ends without
            run_program("r\t--no-console\t--system\tsc.exe\tstart\tXtaCache", true);
        }
        if (display().triggered && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            run_program("r\t--no-console\t--system\tsc.exe\tstart\t" + narrow(display().service), true);
            display().triggered = 0;
        }
        if (display().scheduler == 1 && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            display().scheduler = 2;
            scheduler = run_program("r\t--no-console\t--system\tnet.exe\tstart\tSchedule", true);  // ends when the service runs
        }
        if (display().sign_in == 1 && display().services == 3 && signalled(u"\\BaseNamedObjects\\SC_AutoStartComplete")) {
            display().sign_in = 2;
            manager = run_program("r\t--no-console\t--system\tnet.exe\tstart\tUserManager", true);  // ends when the service runs
        }
        if (display().sign_in == 2 && (manager <= 0 || kill(manager, 0) != 0)) {
            manager = -1;
            display().sign_in = 3;
        }
        if (display().user_manager == 1) {
            display().user_manager = 2;
            present = run_program("r\t--no-console\t--system\tpntshell.exe\tpresent", true);
        } else if (present > 0 && kill(present, 0) != 0) {
            present = -1;
            u32 told = 2;
            display().user_manager.compare_exchange_strong(told, 0);
        }
        if (scheduler > 0 && kill(scheduler, 0) != 0) {
            scheduler = -1;
            display().scheduler = 3;
        }
        if (logon > 0 && kill(logon, 0) != 0) {
            logon = -1;
            display().accounts = kAccountsReady;
        }
        if (display().theme == 1) {
            display().theme = 2;
            setenv("POCKETNT_THEME_LOADER", "1", 1);
            loader = run_program("r\t--no-console\trundll32.exe\tUXInit.dll,ThemesOnEarlyCreateSession", true);
            unsetenv("POCKETNT_THEME_LOADER");
        } else if (display().theme == 2 && (loader < 0 || kill(loader, 0) != 0)) {
            display().theme = 3;
        }
        // At most about 120 frames a second. What composing took is part of the time, but programs always get a moment to draw.
        if (!dirty.empty()) ::usleep(static_cast<useconds_t>(std::clamp<i64>(8000 - (now_us() - began), 1000, 8000)));
        else if (held) ::usleep(1000);  // not at once again for each thing that a program draws
        const u64 most = display().theme == 2 || display().services == 2 || logon > 0 || scheduler > 0 || manager > 0 || present > 0 ? 10 : unwritten && path ? 50 : asleep ? 1000 : 250;
        ev->wait(seen, std::exchange(direct_waits, false) ? 4 : blank ? std::min(blank, most) : most);
    }
}

// ---- input --------------------------------------------------------------------------------

// service: one that does not keep the session alive.
pid_t run_program(const std::string& line, bool service) {
    std::vector<std::string> args = {"pocketnt"};
    args.insert(args.end(), g_args.begin(), g_args.end());
    for (size_t at = line.find('\t'); at != std::string::npos;) {
        size_t next = line.find('\t', at + 1);
        args.push_back(line.substr(at + 1, next == std::string::npos ? next : next - at - 1));
        at = next;
    }
    if (args.size() == g_args.size() + 1) return -1;
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    pid_t pid = fork();
    if (pid) return pid;
    for (int s : {SIGCHLD, SIGPIPE}) signal(s, SIG_DFL);
    int null = ::open("/dev/null", O_RDONLY);
    dup2(null, 0);
    if (service) {
        ::close(kLivenessFd);
        prctl(PR_SET_PDEATHSIG, SIGKILL);  // the host normally ends the services; this is for when it cannot
    }
    execv("/proc/self/exe", argv.data());
    _exit(127);
}

void take_line(const std::string& line, Client* from = nullptr) {
    if (line.empty()) return;
    if (line[0] == 'r') {
        int edge = 0;
        if (std::sscanf(line.c_str(), "r\tpntshell.exe\tedge\t%d", &edge) == 1) g_edge = edge;
        run_program(line);
        return;
    }
    if (line[0] == 'z' || line[0] == 'v') {
        unsigned long long hwnd = 0;
        i32 w = 0, h = 0;
        unsigned dpi = 0;
        if (line[0] == 'z') {
            if (std::sscanf(line.c_str(), "z %d %d %u", &w, &h, &dpi) < 2) return;
            if (dpi < 96 || dpi > 480) dpi = 0;
        } else if (!from || std::sscanf(line.c_str(), "v %llu %d %d", &hwnd, &w, &h) != 3) return;
        if (!from) {  // for tests
            UserGuard g;
            if (w >= 200 && h >= 200) own_screen(std::min(w, kScreenMost), std::min(h, kScreenMost), dpi);
            g_w = screen_w(), g_h = screen_h();
            return;
        }
        {
            std::lock_guard lk(g_clients_mu);
            from->hidden = w <= 0 || h <= 0;
            if (!from->hidden) {
                from->w = std::clamp(w, 200, kScreenMost);
                from->h = std::clamp(h, 200, kScreenMost);
                if (dpi) from->new_dpi = dpi;
            }
            from->view = hwnd;
            if (!from->known) from->known = from->fresh = true;
        }
        display().ev.notify_all();
        return;
    }
    if (from && line[0] == 'F') {
        int fmt = 0;
        if (std::sscanf(line.c_str(), "F %d", &fmt) == 1) {
            std::lock_guard lk(g_clients_mu);
            const bool want = fmt != 0;
            if (from->rgba != want) {
                from->rgba = want;
                if (from->known) from->fresh = true;
            }
        }
        if (from->known) display().ev.notify_all();
        return;
    }
    if (from && line[0] == 'g') {
        ++from->copied;
        if (from->held) display().ev.notify_all();
        return;
    }
    if (line[0] == 'j') return input_line(line);  // a controller is there before the desktop is
    if (line[0] == 'N') {
        std::thread([network = std::strtoull(line.c_str() + 1, nullptr, 10)] { network_changed(network); }).detach();  // it waits for a service
        return;
    }
    if (line[0] == 'B') {
        unsigned state;
        if (std::sscanf(line.c_str(), "B %u", &state) == 1 && state < 4096 && (state & 255) <= 100) {
            display().battery = state;
            power_changed();
        }
        return;
    }
    if (from && line[0] == 'o') {
        std::lock_guard lk(g_clients_mu);
        from->pending = line.substr(1);
        display().ev.notify_all();
        return;
    }
    if (!ready()) {
        if (line[0] == 'p' || line[0] == 'I') {
            std::lock_guard lk(g_held_mu);
            g_held_clip = line;
        }
        return;
    }
    std::string held;
    {
        std::lock_guard lk(g_held_mu);
        std::swap(held, g_held_clip);
    }
    if (!held.empty() && line[0] != 'p' && line[0] != 'I') input_line(held);
    if (line[0] == 'x') {
        UserGuard g;
        if (Window* w = window(std::strtoull(line.c_str() + 1, nullptr, 10))) post_message(w, 0x112 /*WM_SYSCOMMAND*/, 0xF060 /*SC_CLOSE*/, 0);
        return;
    }
    // The input goes where the user is.
    if (from && std::strchr("fkctmwh", line[0])) {
        UserGuard g;
        if (line[0] == 'f') {
            if (Window* w = window(from->view); w && (w->style() & WS_MINIMIZE)) fit_later(w);
            bring_to_front(from->view);
        } else if (display().front != from->view) {
            unsigned buttons = 0;
            if (line[0] == 'm' && std::sscanf(line.c_str(), "m %*d %*d %u", &buttons) == 1 && !buttons) return;  // a mouse that only passes
            bring_to_front(from->view);
        }
    }
    if (line[0] != 'f') input_line(line);
}

void follow_input_file(std::string p) {
    off_t pos = 0;  // for a plain file: what has been read; it is followed as it grows
    for (;;) {
        int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            ::usleep(200000);
            continue;
        }
        struct stat st {};
        bool plain = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
        if (plain) ::lseek(fd, pos, SEEK_SET);
        std::string line;
        char buf[512];
        ssize_t n;
        while ((n = ::read(fd, buf, sizeof buf)) > 0)
            for (ssize_t i = 0; i < n; ++i) {
                if (plain) ++pos;
                if (buf[i] == '\n') {
                    take_line(line);
                    line.clear();
                } else {
                    line.push_back(buf[i]);
                }
            }
        ::close(fd);
        if (!line.empty()) {
            if (plain) pos -= static_cast<off_t>(line.size());  // its end is still to come
            else take_line(line);
        }
        ::usleep(30000);
    }
}

bool send_frame(Client& c, int memory, i32 w, i32 h) {
    std::string s = c.rgba ? numbers('f', {w, h, w * 4, static_cast<i32>(kFrameHeader), 1}) + "\n"
                           : numbers('f', {w, h, w * 4, static_cast<i32>(kFrameHeader)}) + "\n";
    iovec io{s.data(), s.size()};
    char ctl[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    m.msg_control = ctl;
    m.msg_controllen = sizeof ctl;
    cmsghdr* k = CMSG_FIRSTHDR(&m);
    k->cmsg_level = SOL_SOCKET;
    k->cmsg_type = SCM_RIGHTS;
    k->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(k), &memory, sizeof memory);
    return ::sendmsg(c.fd, &m, MSG_NOSIGNAL) == static_cast<ssize_t>(s.size());
}

void serve(std::shared_ptr<Client> c) {
    std::string line;
    char buf[4096];
    ssize_t k;
    while ((k = ::recv(c->fd, buf, sizeof buf, 0)) > 0)
        for (ssize_t i = 0; i < k; ++i) {
            if (buf[i] == '\n') {
                take_line(line, c.get());
                line.clear();
            } else {
                line.push_back(buf[i]);
            }
        }
    {
        std::lock_guard lk(g_clients_mu);
        c->gone = true;
    }
    display().ev.notify_all();
}

void accept_all(int listener) {
    for (;;) {
        int fd = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            ::usleep(100000);
            continue;
        }
        ucred who{};
        socklen_t n = sizeof who;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &n) != 0 || who.uid != getuid()) {
            ::close(fd);
            continue;
        }
        auto c = std::make_shared<Client>();
        c->fd = fd;
        {
            std::lock_guard lk(g_clients_mu);
            g_clients.push_back(c);
        }
        std::thread(serve, c).detach();
    }
}

}  // namespace

// POCKETNT_SHARED: a folder whose files the computer around this Linux has in its memory as well (macos/).
int frame_memory() {
    const char* folder = std::getenv("POCKETNT_SHARED");
    if (!folder || !*folder) return static_cast<int>(syscall(SYS_memfd_create, "pocketnt-frame", 0));
    const std::string path = std::string(folder) + "/frame." + std::to_string(getpid());
    return ::open(path.c_str(), O_RDWR | O_CREAT | O_EXCL, 0600);
}

bool want_services() {
    if (fcntl(kLivenessFd, F_GETFD) < 0) return false;
    u32 none = 0;
    if (display().services.compare_exchange_strong(none, 1)) display().ev.notify_all();
    return true;
}

void want_workstation() {
    u32 none = 0;
    if (display().workstation.compare_exchange_strong(none, 1)) display().ev.notify_all();
}

bool want_scheduler() {
    u32 none = 0;
    if (display().scheduler.compare_exchange_strong(none, 1)) display().ev.notify_all();
    return display().scheduler == 3;
}

void want_service(const std::u16string& name) {
    if (name.empty() || name.size() >= std::size(display().service) || name.find(u'\t') != std::u16string::npos) return;
    for (int tries = 0; tries < 200; ++tries, ::usleep(5000)) {
        UserGuard g;
        if (display().triggered) continue;  // another one is about to start
        std::memcpy(display().service, name.c_str(), name.size() * 2 + 2);
        display().triggered = 1;
        display().ev.notify_all();
        return;
    }
}

void user_manager_starts() {
    display().user_manager = 1;
    display().ev.notify_all();
}
bool user_manager_ready() { return !display().user_manager; }
bool want_user_manager() {
    u32 none = 0;
    if (display().sign_in.compare_exchange_strong(none, 1)) display().ev.notify_all();
    return display().sign_in == 3;
}

// Whether the translator kept anything of a program in an earlier session.
bool has_translations() {
    ResolvedPath at;
    if (!nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\XtaCache", at)) || !at.exists) return false;
    DIR* d = opendir(at.host.c_str());
    bool any = false;
    while (dirent* e = d && !any ? readdir(d) : nullptr) any = e->d_name[0] != '.';
    if (d) closedir(d);
    return any;
}

void want_translations() {
    u32 none = 0;
    if (display().translations.compare_exchange_strong(none, 1)) display().ev.notify_all();
}

void want_event_log() {
    u32 none = 0;
    if (display().event_log.compare_exchange_strong(none, 1)) display().ev.notify_all();
}

bool tell_display(const std::string& text) {
    if (text.size() >= sizeof display().message) return false;
    for (int tries = 0; display().said; ++tries) {
        if (tries > 200) return false;
        ::usleep(5000);
    }
    UserGuard g;
    if (display().said) return false;
    std::memcpy(display().message, text.c_str(), text.size() + 1);
    display().said = 1;
    display().ev.notify_all();
    return true;
}

void end_session(bool restart) {
    display().ending = restart ? 2 : 1;
    display().ev.notify_all();
}

bool on_desktop() {
    static const bool on = std::getenv("POCKETNT_DESKTOP_HOST") != nullptr;
    return on;
}
bool theme_loader() { return std::getenv("POCKETNT_THEME_LOADER") != nullptr; }

void want_theme() {
    if (fcntl(kLivenessFd, F_GETFD) < 0) return;  // the loader itself, or a service
    for (auto* f : {u"\\SystemRoot\\System32\\UXInit.dll", u"\\SystemRoot\\System32\\rundll32.exe",
                    u"\\SystemRoot\\Resources\\Themes\\aero\\aero.msstyles"}) {
        ResolvedPath rp;
        if (!nt_success(resolve_nt_path(f, rp)) || !rp.exists) return;
    }
    u32 none = 0;
    if (display().theme.compare_exchange_strong(none, 1)) display().ev.notify_all();
    u64 until = now_ms() + 15000;
    while (display().theme != 3 && now_ms() < until) ::usleep(4000);
}

void host_main(int liveness, int liveness_write, int w, int h, const std::string& socket,
               const std::vector<std::string>& kernel_args) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);  // started programs are reaped automatically
    signal(SIGINT, SIG_IGN);
    trap_report_init();
    g_w = w;
    g_h = h;
    g_args = kernel_args;
    g_frame = static_cast<u8*>(mmap(nullptr, kFrameSize, PROT_READ | PROT_WRITE, MAP_SHARED, kFrameFd, 0));
    if (g_frame == MAP_FAILED) fatal("cannot map the frame: %s", strerror(errno));
    auto* fh = reinterpret_cast<FrameHeader*>(g_frame);
    fh->magic = 0x46544E50;  // 'PNTF'
    fh->width = static_cast<u32>(w);
    fh->height = static_cast<u32>(h);
    fh->stride = static_cast<u32>(w * 4);
    std::thread([] { keep_time(g_time_step); }).detach();
    if (!socket.empty()) {
        // Programs inherit the write end of the liveness pipe; this host stays for the display.
        if (liveness_write != kLivenessFd) {
            dup2(liveness_write, kLivenessFd);
            ::close(liveness_write);
        }
        fcntl(liveness, F_SETFD, FD_CLOEXEC);
        int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strncpy(a.sun_path + 1, socket.c_str(), sizeof a.sun_path - 2);
        socklen_t len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + std::min(socket.size(), sizeof a.sun_path - 2));
        if (s < 0 || ::bind(s, reinterpret_cast<sockaddr*>(&a), len) != 0 || ::listen(s, 4) != 0)
            fatal("session socket %s: %s", socket.c_str(), strerror(errno));
        std::thread(accept_all, s).detach();
        if (session_has(SLOT_DISPLAY)) {
            std::snprintf(display().session_socket, sizeof display().session_socket, "%s", socket.c_str());
            auto make_seq_listener = [&](const std::string& suffix) {
                std::string full = socket + suffix;
                int ls = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
                if (ls < 0) return -1;
                sockaddr_un la{};
                la.sun_family = AF_UNIX;
                std::strncpy(la.sun_path + 1, full.c_str(), sizeof la.sun_path - 2);
                const socklen_t llen = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + std::min(full.size(), sizeof la.sun_path - 2));
                if (::bind(ls, reinterpret_cast<sockaddr*>(&la), llen) != 0 || ::listen(ls, 8) != 0) {
                    ::close(ls);
                    return -1;
                }
                return ls;
            };
            if (int ls = make_seq_listener(".ahb"); ls >= 0) std::thread(accept_direct_android, ls).detach();
            if (int ls = make_seq_listener(".in"); ls >= 0) std::thread(accept_direct_guest, ls).detach();
        }
        static ShmEvent* ev;
        ev = &display().ev;
        signal(SIGTERM, [](int) { g_told_to_end = true, ev->notify_all(); });
        compose_loop(false);
    }
    if (const char* in = std::getenv("POCKETNT_INPUT")) std::thread(follow_input_file, std::string(in)).detach();
    std::thread(watch_memory).detach();
    std::thread([liveness, launcher = getppid()] {
        char b;
        while (::read(liveness, &b, 1) < 0 && errno == EINTR) {}
        // The first program and all it started are gone. What the services started for the user
        // stays as long as it shows a window, and has a while to come up with one.
        for (u64 until = now_ms() + 10000; now_ms() < until; ::usleep(100000)) {
            std::vector<u32> left = ke::user_programs();
            if (left.empty() || getppid() != launcher) break;
            UserGuard g;
            for (Window* w = desktop()->first_child(); w; w = w->next())
                if (w->visible() && std::find(left.begin(), left.end(), w->pid) != left.end()) until = now_ms() + 10000;
        }
        ke::kill_all();  // the services
        _exit(0);
    }).detach();
    compose_loop(true);
}

}  // namespace pn::win32k
