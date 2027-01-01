// Cursors and icons: user objects any process of the session can draw. The bitmaps a program
// hands over belong to it, so their pixels are copied into the session.
#include <algorithm>
#include <cstring>

#include "../log.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

struct Frame {
    i32 cx = 0, cy = 0;
    bool has_alpha = false, has_color = false;
    svector<u32> color;  // BGRA
    svector<u8> mask;    // 1: transparent (or, without a colour bitmap, the XOR half in bit 1)
};

struct CurIcon {
    u64 h = 0, obj = 0;
    u32 pid = 0;
    sstring module;  // upper case
    u32 res_id = 0;
    sstring res_name;
    bool icon = false, shared = false;
    i32 hot_x = 0, hot_y = 0;
    Frame frame;
};

struct Cursors {
    smap<u64, CurIcon> all;  // by handle
};
Cursors& cursors() { return shared_state<Cursors>(SLOT_CURSORS); }

CurIcon* find(u64 h) {
    auto it = cursors().all.find(h & 0xFFFFFFFF);
    return it == cursors().all.end() ? nullptr : &it->second;
}

CurIcon& new_curicon(u32 tid, bool icon) {
    u64 obj = heap_alloc(0x40);
    u64 h = handle_alloc(TYPE_CURSOR, obj, tid);
    CurIcon& ci = cursors().all[h];
    ci.h = h;
    ci.obj = obj;
    ci.icon = icon;
    ci.pid = tid ? current_pid() : 0;
    return ci;
}

// A UNICODE_STRING that may hold an integer resource id in its Buffer.
void read_res(u64 us, u32& id, sstring& name) {
    id = 0;
    name.clear();
    if (!us) return;
    u64 buf = *gp<u64>(us + 8);
    if (buf && buf < 0x10000) id = static_cast<u32>(buf);
    else if (buf) name.assign(gp<char16_t>(buf), *gp<u16>(us) / 2);
}

sstring module_name(u64 us) {
    if (!us || !*gp<u64>(us + 8)) return sstring();
    std::u16string s(gp<char16_t>(*gp<u64>(us + 8)), *gp<u16>(us) / 2);
    size_t slash = s.find_last_of(u'\\');
    if (slash != std::u16string::npos) s = s.substr(slash + 1);
    s = upcase(s);
    if (s.size() > 4 && s.compare(s.size() - 4, 4, u".DLL") == 0) s.resize(s.size() - 4);
    return sstr(s);
}

void take_bitmaps(Frame& f, u64 hmask, u64 hcolor) {
    auto mask = gdi_get_as<Bitmap>(hmask, GDI_BITMAP), color = gdi_get_as<Bitmap>(hcolor, GDI_BITMAP);
    f = Frame{};
    if (!mask && !color) return;
    if (mask && mask->shadow) mask->load();
    if (color && color->shadow) color->load();
    f.cx = color ? color->width : mask->width;
    f.cy = color ? color->height : mask->height / 2;
    f.has_color = color != nullptr;
    size_t n = size_t(f.cx) * f.cy;
    f.color.assign(n, 0);
    f.mask.assign(n, 0);
    for (i32 y = 0; y < f.cy; ++y)
        for (i32 x = 0; x < f.cx; ++x) {
            size_t i = size_t(y) * f.cx + x;
            if (color) {
                f.color[i] = color->row(y)[x];
                if (color->bpp == 32 && f.color[i] >> 24) f.has_alpha = true;
            }
            if (mask && x < mask->width && y < mask->height) f.mask[i] = (mask->row(y)[x] & 0xFFFFFF) ? 1 : 0;
            if (!color && y + f.cy < mask->height && (mask->row(y + f.cy)[x] & 0xFFFFFF)) f.mask[i] |= 2;
        }
}

}  // namespace

void cursors_gone(u32 pid) {
    auto& all = cursors().all;
    for (auto it = all.begin(); it != all.end();) {
        if (it->second.pid == pid) {
            handle_free(it->second.h);
            heap_free(it->second.obj);
            it = all.erase(it);
        } else {
            ++it;
        }
    }
}

u32 cursor_shape(u64 h) {
    if (!h) return 0;
    CurIcon* ci = find(h);
    return ci && ci->res_id >= 32512 && ci->res_id <= 32651 ? ci->res_id : 1;
}

u32 pointer_shape() {
    const Input& in = input_state();
    Window* w = window(in.capture);
    if (!w) w = window(in.over);
    if (const Queue* q = w && w->tid ? find_queue(w->tid) : nullptr; q && q->cursor_count < 0) return 0;
    return cursor_shape(in.cursor);
}

bool pointer_held() {
    const Input& in = input_state();
    if (pointer_shape() != 0) return false;
    const Rect r = cursor_clip();
    if (r.width() < screen_w() || r.height() < screen_h()) return true;
    return in.warps >= 3 && now_ms() - in.warped < 2000;
}

i32 icon_pixels(u64 h, std::vector<u32>& out) {
    CurIcon* ci = find(h);
    if (!ci || ci->frame.color.empty() || ci->frame.cx != ci->frame.cy || ci->frame.cx > 256) return 0;
    const Frame& f = ci->frame;
    out.assign(f.color.begin(), f.color.end());
    if (!f.has_alpha)
        for (size_t i = 0; i < out.size(); ++i) out[i] = (f.mask[i] & 1) ? 0 : out[i] | 0xFF000000;
    return f.cx;
}

bool draw_icon(Dc& d, u64 h, i32 x, i32 y, i32 cx, i32 cy, u32 flags, bool flip) {
    CurIcon* ci = find(h);
    if (!ci || ci->frame.color.empty() || !d.surface) return false;
    const Frame& f = ci->frame;
    if (!cx) cx = f.cx;
    if (!cy) cy = f.cy;
    if (cx <= 0 || cy <= 0) return false;
    Rect to{x, y, x + cx, y + cy}, done;
    // Scaled by averaging the source pixels each destination pixel covers.
    for (const Rect& k : d.clips) {
        Rect r = intersect(to, k);
        if (r.empty()) continue;
        done = unite(done, r);
        for (i32 py = r.top; py < r.bottom; ++py) {
            u32* row = d.surface->row(py);
            i32 y0 = (py - y) * f.cy / cy, y1 = std::max(y0 + 1, (py - y + 1) * f.cy / cy);
            for (i32 px = r.left; px < r.right; ++px) {
                i32 x0 = (px - x) * f.cx / cx, x1 = std::max(x0 + 1, (px - x + 1) * f.cx / cx);
                u32 sa = 0, sr = 0, sg = 0, sb = 0, n = 0, alpha = 0;
                bool invert = false;
                for (i32 j = y0; j < y1; ++j)
                    for (i32 i = x0; i < x1; ++i, ++n) {
                        size_t at = size_t(j) * f.cx + (flip ? f.cx - 1 - i : i);
                        u32 v = f.color[at], a;
                        if (f.has_alpha) {
                            a = v >> 24;
                            alpha += a;
                        } else {
                            a = (f.mask[at] & 1) ? 0 : 255;
                            if (!f.has_color) {
                                v = (f.mask[at] & 2) ? 0xFFFFFF : 0;
                                if (f.mask[at] == 3) invert = true;
                            }
                        }
                        if (!(flags & 1)) a = 255;       // DI_IMAGE only
                        if (!(flags & 2)) v = a ? 0 : 0xFFFFFF, a = 255;  // DI_MASK only
                        sa += a;
                        sr += (v >> 16 & 0xFF) * a;
                        sg += (v >> 8 & 0xFF) * a;
                        sb += (v & 0xFF) * a;
                    }
                if (invert && !sa) {
                    row[px] ^= 0xFFFFFF;
                    continue;
                }
                if (!(flags & 1) && f.has_alpha) {  // DI_IMAGE only: the picture as it is, for who keeps the transparency too
                    row[px] = alpha / n << 24 | (sr / sa) << 16 | (sg / sa) << 8 | sb / sa;
                    continue;
                }
                if (!sa) continue;
                u32 a = sa / n, dst = row[px];
                auto mix = [&](u32 s, u32 dv) { return (s / sa * a + dv * (255 - a)) / 255; };
                row[px] = (std::max(dst >> 24, a) << 24) | (mix(sr, dst >> 16 & 0xFF) << 16) |
                          (mix(sg, dst >> 8 & 0xFF) << 8) | mix(sb, dst & 0xFF);
            }
        }
    }
    touched(d, done);
    return true;
}

// NtUserFindExistingCursorIcon(UNICODE_STRING* module, UNICODE_STRING* resource,
//                              u32* {?, ?, type: RT_CURSOR 1 or RT_ICON 3, cx, cy})
NTSYS(NtUserFindExistingCursorIcon) {
    sstring mod = module_name(c.arg(0)), name;
    u32 id;
    read_res(c.arg(1), id, name);
    u64 want = c.arg(2);
    bool icon = want && *gp<u32>(want + 8) == 3;
    i32 cx = want ? *gp<i32>(want + 12) : 0;
    if (!id && name.empty()) return 0;
    for (auto& [h, ci] : cursors().all)
        if (ci.shared && (!ci.pid || ci.pid == current_pid()) && ci.icon == icon && ci.module == mod && ci.res_id == id && ci.res_name == name &&
            (!cx || !ci.frame.cx || ci.frame.cx == cx))
            return h;
    if (!icon && id >= 32512 && id <= 32672 && (mod.empty() || mod == u"USER32")) {
        // A system cursor: nothing draws it here, so it needs no picture.
        CurIcon& ci = new_curicon(0, false);
        ci.module = mod;
        ci.res_id = id;
        ci.shared = true;
        return ci.h;
    }
    // IDI_APPLICATION, _ERROR, _QUESTION, _WARNING, _INFORMATION, _WINLOGO, _SHIELD: Windows loads them when
    // the session starts, here they are when the first program asks.
    if (icon && id >= 32512 && id <= 32518 && mod == u"USER32") {
        static const u32 kGroups[] = {100, 103, 102, 101, 104, 105, 106};
        i32 size = cx ? cx : 32;
        std::vector<u32> pixels = user32_icon(kGroups[id - 32512], size);
        if (pixels.empty()) return 0;
        CurIcon& ci = new_curicon(0, true);
        ci.module = mod;
        ci.res_id = id;
        ci.shared = true;
        Frame& f = ci.frame;
        f.cx = f.cy = size;
        f.has_color = f.has_alpha = true;
        f.color.assign(pixels.begin(), pixels.end());
        f.mask.assign(pixels.size(), 0);
        for (size_t i = 0; i < pixels.size(); ++i) f.mask[i] = pixels[i] >> 24 ? 0 : 1;
        return ci.h;
    }
    return 0;
}

// NtUserCreateEmptyCursorObject(bIcon) -> handle
NTSYS(NtUserCreateEmptyCursorObject) { return new_curicon(w32(c).tid, c.arg32(0) != 0).h; }

// NtUserSetCursorIconData(h, UNICODE_STRING* module, UNICODE_STRING* resource, CURSORDATA*)
static u64 set_icon_data(Call& c) {
    CurIcon* ci = find(c.arg(0));
    if (!ci) return 0;
    ci->module = module_name(c.arg(1));
    read_res(c.arg(2), ci->res_id, ci->res_name);
    u64 p = c.arg(3);
    if (!p) return 1;
    if (g_verbose >= 2) {
        std::string s;
        for (int i = 0; i < 0x90; i += 8) {
            char b[24];
            std::snprintf(b, sizeof b, " %llx", (unsigned long long)*gp<u64>(p + i));
            s += b;
        }
        logf("[win32k] cursor data:%s", s.c_str());
    }
    // CURSORDATA {lpName, lpModName, u16 rt, .., u32 flags@0x18, i16 hot x, y@0x1c, hbmMask@0x20,
    // hbmColor@0x28, hbmAlpha@0x30, ...}
    u32 flags = *gp<u32>(p + 0x18);
    ci->shared = (flags & 0x80 /*CURSORF_LRSHARED*/) || (flags & 0x8);
    // What it is, whatever was said as the object was made: a class's small icon, which user32 copies from the large one.
    if (const u16 rt = *gp<u16>(p + 0x10); rt == 1 /*RT_CURSOR*/ || rt == 3 /*RT_ICON*/) ci->icon = rt == 3;
    ci->hot_x = *gp<i16>(p + 0x1c);
    ci->hot_y = *gp<i16>(p + 0x1e);
    if (ci->shared && !ci->res_id && ci->res_name.empty()) ci->shared = false;
    take_bitmaps(ci->frame, *gp<u64>(p + 0x20), *gp<u64>(p + 0x28));
    // They are the icon's from now on, user32 does not delete them.
    for (u64 at : {0x20, 0x28, 0x30})
        if (const u64 h = *gp<u64>(p + at); gdi_get_as<Bitmap>(h, GDI_BITMAP)) gdi_delete(h);
    return 1;
}
NTSYS(NtUserSetCursorIconData) { return set_icon_data(c); }
NTSYS(NtUserSetCursorIconDataEx) { return set_icon_data(c); }

// NtUserSetCursorContents(h, ICONINFO* {fIcon, xHot, yHot, hbmMask@0x10, hbmColor@0x18})
NTSYS(NtUserSetCursorContents) {
    CurIcon* ci = find(c.arg(0));
    u64 p = c.arg(1);
    if (!ci || !p) return 0;
    ci->icon = *gp<u32>(p) != 0;
    ci->hot_x = *gp<i32>(p + 4);
    ci->hot_y = *gp<i32>(p + 8);
    take_bitmaps(ci->frame, *gp<u64>(p + 0x10), *gp<u64>(p + 0x18));
    return 1;
}

// NtUserGetIconInfo(h, ICONINFO*, UNICODE_STRING* module, UNICODE_STRING* resource, u32* bpp, bInternal)
NTSYS(NtUserGetIconInfo) {
    CurIcon* ci = find(c.arg(0));
    if (!ci) {
        set_last_error(c, 1402);  // ERROR_INVALID_CURSOR_HANDLE
        return 0;
    }
    const Frame& f = ci->frame;
    if (u64 p = c.arg(1)) {
        auto mask = std::make_shared<Bitmap>();
        i32 cx = f.cx ? f.cx : 32, cy = f.cy ? f.cy : 32;
        bool color = f.has_color;
        mask->width = cx;
        // Inside of user32 the mask is as tall as when the icon was made, with room for both halves: it takes half of that for
        // the height as it copies an icon.
        mask->height = color && !c.arg32(5) ? cy : 2 * cy;
        mask->bpp = 1;
        mask->pixels = Pixels(size_t(cx) * mask->height);
        for (size_t i = 0; i < f.mask.size(); ++i) {
            mask->pixels[i] = (f.mask[i] & 1) ? 0xFFFFFF : 0;
            if (!color) mask->pixels[i + f.mask.size()] = (f.mask[i] & 2) ? 0xFFFFFF : 0;
        }
        *gp<u32>(p) = ci->icon;
        *gp<i32>(p + 4) = ci->icon ? cx / 2 : ci->hot_x;
        *gp<i32>(p + 8) = ci->icon ? cy / 2 : ci->hot_y;
        *gp<u64>(p + 0x10) = gdi_insert(mask);
        *gp<u64>(p + 0x18) = 0;
        if (color) {
            auto b = std::make_shared<Bitmap>();
            b->width = cx;
            b->height = cy;
            b->bpp = 32;
            b->pixels = Pixels(f.color.size());
            std::copy(f.color.begin(), f.color.end(), b->pixels.data());
            *gp<u64>(p + 0x18) = gdi_insert(b);
        }
    }
    auto put = [&](u64 us, const sstring& s, u32 id) {
        if (!us) return;
        u64 buf = *gp<u64>(us + 8);
        if (s.empty() && id) {
            *gp<u16>(us) = 0;
            *gp<u64>(us + 8) = id;
            return;
        }
        u32 n = std::min<u32>(static_cast<u32>(s.size()), *gp<u16>(us + 2) / 2);
        if (buf) std::memcpy(gp<void>(buf), s.data(), n * 2);
        *gp<u16>(us) = static_cast<u16>(n * 2);
    };
    put(c.arg(2), ci->module, 0);
    put(c.arg(3), ci->res_name, ci->res_id);
    if (c.arg(4)) *gp<u32>(c.arg(4)) = f.has_color ? 32 : 1;
    return 1;
}

// NtUserGetIconSize(h, step, *cx, *cy)
NTSYS(NtUserGetIconSize) {
    CurIcon* ci = find(c.arg(0));
    if (!ci) return 0;
    if (c.arg(2)) *gp<i32>(c.arg(2)) = ci->frame.cx ? ci->frame.cx : 32;
    if (c.arg(3)) *gp<i32>(c.arg(3)) = 2 * (ci->frame.cy ? ci->frame.cy : 32);  // the mask's height: both halves
    return 1;
}

// NtUserGetCursorFrameInfo(h, step, *rate, *steps) -> h
NTSYS(NtUserGetCursorFrameInfo) {
    if (!find(c.arg(0))) return 0;
    if (c.arg(2)) *gp<u32>(c.arg(2)) = 0;
    if (c.arg(3)) *gp<u32>(c.arg(3)) = 1;
    return c.arg(0);
}

// NtUserDestroyCursor(h, force)
NTSYS(NtUserDestroyCursor) {
    CurIcon* ci = find(c.arg(0));
    if (!ci) return 0;
    if (ci->shared) return 1;
    handle_free(ci->h);
    heap_free(ci->obj);
    cursors().all.erase(ci->h);
    return 1;
}

// NtUserDrawIconEx(hdc, x, y, hicon, cx, cy, step, hbrFlicker, flags, ...)
NTSYS(NtUserDrawIconEx) {
    auto d = dc_get(c.arg(0));
    if (!d) return 0;
    u32 flags = c.arg32(8);
    i32 cx = static_cast<i32>(c.arg32(4)), cy = static_cast<i32>(c.arg32(5));
    if (flags & 8 /*DI_DEFAULTSIZE*/) {
        if (!cx) cx = 32;
        if (!cy) cy = 32;
    }
    const i32 x = static_cast<i32>(c.arg32(1)), y = static_cast<i32>(c.arg32(2));
    if (d->mirrored() && (!cx || !cy)) {  // its place depends on its size
        std::vector<u32> any;
        const i32 n = icon_pixels(c.arg(3), any);
        if (!cx) cx = n;
        if (!cy) cy = n;
    }
    const Rect at = on_surface(*d, Rect{x, y, x + cx, y + cy});
    if (c.arg(7)) fill_brush(*d, at, c.arg(7));
    draw_icon(*d, c.arg(3), at.left, at.top, cx, cy, flags & 3 ? flags & 3 : 3, d->mirrored() && !(flags & 0x10 /*DI_NOMIRROR*/));
    return 1;
}

// NtUserInternalGetWindowIcon(hwnd, type) -> an icon for the window
NTSYS(NtUserInternalGetWindowIcon) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    return w->icon ? w->icon : w->cls->icon;
}

// ---- the cursor in use --------------------------------------------------------------------

// NtUserSetCursor(hcursor) -> the previous one
NTSYS(NtUserSetCursor) {
    Input& in = input_state();
    u64 old = in.cursor;
    in.cursor = c.arg(0);
    return old;
}
NTSYS(NtUserGetCursor) { return input_state().cursor; }

// NtUserGetCursorInfo(CURSORINFO* {cbSize, flags, hCursor@8, pt@0x10})
NTSYS(NtUserGetCursorInfo) {
    u64 p = c.arg(0);
    if (!p) return 0;
    Input& in = input_state();
    *gp<u32>(p + 4) = 1;
    *gp<u64>(p + 8) = in.cursor;
    gp<i32>(p + 0x10)[0] = in.x;
    gp<i32>(p + 0x10)[1] = in.y;
    return 1;
}

// NtUserShowCursor(show) -> the count
NTSYS(NtUserShowCursor) {
    Queue& q = queue_of(w32(c).tid);
    return static_cast<u64>(static_cast<i64>(c.arg32(0) ? ++q.cursor_count : --q.cursor_count));
}

// NtUserClipCursor(RECT*), none for the whole screen
NTSYS(NtUserClipCursor) {
    Input& in = input_state();
    in.clip_tid = 0;
    if (!c.arg(0)) return 1;
    in.clip = *gp<Rect>(c.arg(0));
    in.clip_tid = w32(c).tid;
    i32 x = in.x, y = in.y;
    keep_in_clip(x, y);
    set_cursor_pos(x, y);
    return 1;
}
NTSYS(NtUserGetClipCursor) {
    if (!c.arg(0)) return 0;
    *gp<Rect>(c.arg(0)) = cursor_clip();
    return 1;
}
// NtUserGetRequiredCursorSizes(cursor, ...): the sizes in which a cursor is wanted besides its own, for other displays. There
// is one display, so none; what the other parameters are is not known, and nothing is written there.
NTSYS(NtUserGetRequiredCursorSizes) { return 0; }

// Typing hides the pointer until it moves; there is none drawn.
NTSYS(NtUserHideCursorNoCapture) { return 0; }

}  // namespace pn::win32k
