// The clipboard: one per session. Data in global memory is kept as copies in the session;
// text also goes in and out to the phone's own clipboard (host.cpp).
#include <algorithm>
#include <cmath>
#include <cstring>

#include "../boot.hpp"
#include "../nls.hpp"
#include "../syscall.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

struct ClipItem {
    u32 format = 0;
    u64 handle = 0;     // a memory handle (TYPE_CLIPDATA), or what the program gave
    bool from_phone = false;
    bool global = false;
    bool delayed = false;  // the owner renders it when asked
    bool made = false;     // here, from what the program gave
    i32 bmp_w = 0, bmp_h = 0;  // CF_BITMAP: its pixels, since GDI objects belong to a process
    svector<u32> pixels;
};

struct Clip {
    svector<ClipItem*> items;
    u64 owner = 0, open_window = 0;
    u32 open_thread = 0;
    u64 viewer = 0;
    svector<u64> listeners;
    u32 sequence = 1;
    bool changed = false;
};
Clip& clip() { return shared_state<Clip>(SLOT_CLIPBOARD); }

// A block of memory with a user handle: {u64 handle; u64 size; bytes}.
u64 mem_handle(const void* p, u64 n) {
    u64 obj = heap_alloc(16 + n);
    u64 h = handle_alloc(TYPE_CLIPDATA, obj, 0);
    *gp<u64>(obj + 8) = n;
    if (n) std::memcpy(gp<void>(obj + 16), p, n);
    return h;
}

void drop(ClipItem* i) {
    if (i->global && i->handle)
        if (u64 obj = handle_object(i->handle, TYPE_CLIPDATA)) {
            handle_free(i->handle);
            heap_free(obj);
        }
    shm_delete(i);
}

void clear() {
    for (ClipItem* i : clip().items) drop(i);
    clip().items.clear();
}

ClipItem* find(u32 format) {
    for (ClipItem* i : clip().items)
        if (i->format == format) return i;
    return nullptr;
}

bool is_text(u32 f) { return f == 1 || f == 7 || f == 13; }
bool is_picture(u32 f) { return f == 2 || f == 8 || f == 17; }  // CF_BITMAP, CF_DIB, CF_DIBV5

// The item a format is had from: itself, or for text and for pictures another format of the kind.
ClipItem* source(u32 format) {
    if (ClipItem* i = find(format)) return i;
    if (is_text(format))
        for (u32 f : {13u, 1u, 7u})
            if (ClipItem* i = find(f)) return i;
    if (is_picture(format))
        for (u32 f : {8u, 17u, 2u})
            if (ClipItem* i = find(f)) return i;
    return nullptr;
}

struct Picture {
    i32 w = 0, h = 0;
    std::vector<u32> pixels;  // from the top
};

// Of a picture in memory: 24 or 32 bits, blue first, with any of the headers, and with masks only if they say the same.
Picture read_dib(const u8* data, u64 size) {
    u32 h[10], masks[3] = {0xFF0000, 0xFF00, 0xFF};
    if (size < sizeof h) return {};
    std::memcpy(h, data, sizeof h);
    const u32 bits = h[3] >> 16;
    const i32 w = static_cast<i32>(h[1]), tall = static_cast<i32>(h[2]);
    if ((h[0] != 40 && h[0] != 108 && h[0] != 124) || size < h[0] || (bits != 24 && bits != 32) || (h[4] != 0 && h[4] != 3)) return {};
    if (w <= 0 || w > 16384 || !tall || tall < -16384 || tall > 16384) return {};
    u64 at = h[0];
    if (h[4] == 3) {
        if (size < 52) return {};
        std::memcpy(masks, data + 40, sizeof masks);
        if (h[0] == 40) at = 52;
    }
    const i32 height = tall < 0 ? -tall : tall;
    const u64 step = bits / 8, stride = (w * step + 3) & ~u64{3};
    if (masks[0] != 0xFF0000 || masks[1] != 0xFF00 || masks[2] != 0xFF || size - at < stride * height) return {};
    Picture p{w, height, std::vector<u32>(size_t(w) * height)};
    for (i32 y = 0; y < height; ++y) {
        const u8* from = data + at + stride * (tall < 0 ? y : height - 1 - y);
        u32* to = p.pixels.data() + size_t(y) * w;
        for (i32 x = 0; x < w; ++x, from += step) to[x] = from[0] | from[1] << 8 | from[2] << 16 | (bits == 32 ? from[3] : 0xFFu) << 24;
    }
    return p;
}

Picture picture(ClipItem* i) {
    if (!i || i->delayed) return {};
    if (i->format == 2) return {i->bmp_w, i->bmp_h, {i->pixels.begin(), i->pixels.end()}};
    u64 obj = i->global ? handle_object(i->handle, TYPE_CLIPDATA) : 0;
    return obj ? read_dib(gp<u8>(obj + 16), *gp<u64>(obj + 8)) : Picture{};
}

// As CF_DIB, or as CF_DIBV5, both with 32 bits and from the bottom, as every program reads them.
std::string write_dib(const Picture& p, bool v5) {
    const u32 header = v5 ? 124 : 40;
    std::string s(header + p.pixels.size() * 4, '\0');
    const u32 h[] = {header, static_cast<u32>(p.w), static_cast<u32>(p.h), 32u << 16 | 1, v5 ? 3u : 0u, static_cast<u32>(p.pixels.size() * 4)};
    std::memcpy(s.data(), h, sizeof h);
    if (v5) {
        const u32 masks[] = {0xFF0000, 0xFF00, 0xFF, 0xFF000000, 0x73524742 /*LCS_sRGB*/};
        std::memcpy(s.data() + 40, masks, sizeof masks);
        const u32 intent = 4;  // LCS_GM_IMAGES
        std::memcpy(s.data() + 108, &intent, 4);
    }
    for (i32 y = 0; y < p.h; ++y) std::memcpy(s.data() + header + size_t(p.h - 1 - y) * p.w * 4, p.pixels.data() + size_t(y) * p.w, size_t(p.w) * 4);
    return s;
}

// The picture in another format than it was given in. It stays, for whoever asks next.
ClipItem* converted(ClipItem* from, u32 format) {
    Picture p = picture(from);
    if (p.pixels.empty()) return nullptr;
    auto* i = shm_new<ClipItem>();
    i->format = format;
    i->made = true;
    i->from_phone = from->from_phone;
    if (format == 2) {
        i->bmp_w = p.w;
        i->bmp_h = p.h;
        i->pixels.assign(p.pixels.begin(), p.pixels.end());
    } else {
        const std::string s = write_dib(p, format == 17);
        i->global = true;
        i->handle = mem_handle(s.data(), s.size());
    }
    clip().items.push_back(i);
    return i;
}

// No more than so many pixels: each is the mean of those it stands for.
Picture smaller(Picture p, double most) {
    const double by = std::max({std::sqrt(double(p.w) * p.h / most), p.w / 4096.0, p.h / 4096.0});
    if (by <= 1) return p;
    Picture q{std::max(1, static_cast<i32>(p.w / by)), std::max(1, static_cast<i32>(p.h / by)), {}};
    q.pixels.resize(size_t(q.w) * q.h);
    for (i32 y = 0; y < q.h; ++y)
        for (i32 x = 0; x < q.w; ++x) {
            const i32 x0 = i32(i64(x) * p.w / q.w), x1 = std::max(x0 + 1, i32(i64(x + 1) * p.w / q.w));
            const i32 y0 = i32(i64(y) * p.h / q.h), y1 = std::max(y0 + 1, i32(i64(y + 1) * p.h / q.h));
            u32 sum[4] = {}, n = u32(x1 - x0) * u32(y1 - y0), v = 0;
            for (i32 b = y0; b < y1; ++b)
                for (i32 a = x0; a < x1; ++a)
                    for (int k = 0; k < 4; ++k) sum[k] += p.pixels[size_t(b) * p.w + a] >> (k * 8) & 255;
            for (int k = 0; k < 4; ++k) v |= sum[k] / n << (k * 8);
            q.pixels[size_t(y) * q.w + x] = v;
        }
    return q;
}

void put(ClipItem* n) {
    std::erase_if(clip().items, [n](ClipItem* i) {
        if (i->format != n->format && !(i->made && is_picture(n->format))) return false;
        drop(i);
        return true;
    });
    clip().items.push_back(n);
    ++clip().sequence;
    clip().changed = true;
    display().ev.notify_all();
}

void announce() {
    Clip& k = clip();
    if (!k.changed) return;
    k.changed = false;
    for (u64 h : k.listeners)
        if (Window* w = window(h)) post_message(w, 0x31D /*WM_CLIPBOARDUPDATE*/, 0, 0);
    if (Window* v = window(k.viewer)) send_notify(v, 0x308 /*WM_DRAWCLIPBOARD*/, 0, 0);
}

}  // namespace

u32 clipboard_sequence() { return clip().sequence; }

void clipboard_gone(u32 pid) {
    Clip& k = clip();
    if (Queue* q = find_queue(k.open_thread); k.open_thread && (!q || q->pid == pid)) k.open_thread = 0;
    std::erase_if(k.items, [](ClipItem* i) {
        if (!i->delayed || window(clip().owner)) return false;
        drop(i);
        return true;
    });
    std::erase_if(k.listeners, [](u64 h) { return !window(h); });
}

// Only packed, uncompressed CF_DIB. Bound both the shared allocation and the line sent to the display.
constexpr size_t kMaxDib = 40 + 12 * 1024 * 1024;
static bool valid_dib(const char* data, size_t size) {
    if (size < 40 || size > kMaxDib) return false;
    u32 h[10];
    std::memcpy(h, data, sizeof h);
    if (h[0] != 40 || h[4] || h[8] || h[9]) return false;
    if (h[3] != ((24u << 16) | 1u) && h[3] != ((32u << 16) | 1u)) return false;
    const u32 w = h[1], height = (h[2] >> 31) ? 0u - h[2] : h[2];
    if (!w || w > 4096 || !height || height > 4096) return false;
    const size_t stride = (w * (h[3] >> 19) + 3) & ~3u;
    return size == 40 + stride * height && (!h[5] || h[5] == size - 40);
}

static int digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static std::string decode_dib(const std::string& line) {
    if (line.size() < 82 || line.size() > 2 + 2 * kMaxDib || line.size() % 2) return {};
    std::string data((line.size() - 2) / 2, '\0');
    for (size_t i = 0; i < data.size(); ++i) {
        int hi = digit(line[2 + i * 2]), lo = digit(line[3 + i * 2]);
        if (hi < 0 || lo < 0) return {};
        data[i] = static_cast<char>(hi * 16 + lo);
    }
    if (!valid_dib(data.data(), data.size())) return {};
    return data;
}

std::string clipboard_image() {
    ClipItem* i = source(8);
    if (!i || i->from_phone) return {};
    const Picture p = smaller(picture(i), (kMaxDib - 40) / 4);
    if (p.pixels.empty()) return {};
    const std::string data = write_dib(p, false);
    constexpr char hex[] = "0123456789abcdef";
    std::string line = "I ";
    line.reserve(2 + data.size() * 2);
    for (const char v : data) {
        line.push_back(hex[static_cast<u8>(v) >> 4]);
        line.push_back(hex[v & 15]);
    }
    return line;
}

void clipboard_set_image(const std::string& line) {
    std::string data = decode_dib(line);
    if (data.empty() || clip().open_thread) return;
    auto* i = shm_new<ClipItem>();
    i->format = 8;
    i->global = i->from_phone = true;
    i->handle = mem_handle(data.data(), data.size());
    clear();
    clip().owner = 0;
    put(i);
    announce();
}

bool clipboard_text(std::u16string& s) {
    ClipItem* i = source(13);
    u64 obj = i && i->global ? handle_object(i->handle, TYPE_CLIPDATA) : 0;
    if (!obj) return false;
    u64 n = *gp<u64>(obj + 8);
    if (i->format == 13) {
        s.assign(gp<char16_t>(obj + 16), n / 2);
    } else {
        std::string a(gp<char>(obj + 16), n);
        s = cp_to_utf16(i->format == 7 ? g_config.oemcp : g_config.acp, a);
    }
    if (size_t z = s.find(u'\0'); z != std::u16string::npos) s.resize(z);
    return true;
}

void clipboard_set_text(const std::u16string& s) {
    clear();
    clip().owner = 0;
    auto* i = shm_new<ClipItem>();
    i->format = 13;
    i->global = true;
    i->handle = mem_handle(s.c_str(), (s.size() + 1) * 2);
    put(i);
    announce();
}

// NtUserOpenClipboard(hwnd, u32* emptyClient)
NTSYS(NtUserOpenClipboard) {
    Clip& k = clip();
    u32 me = w32(c).tid;
    if (c.arg(1)) *gp<u32>(c.arg(1)) = 1;  // forget handles user32 cached
    if (k.open_thread && k.open_thread != me && find_queue(k.open_thread)) {
        set_last_error(c, 5);
        return 0;
    }
    if (c.arg(0) && !window(c.arg(0))) return 0;
    k.open_thread = me;
    k.open_window = c.arg(0);
    return 1;
}

NTSYS(NtUserCloseClipboard) {
    Clip& k = clip();
    if (k.open_thread != w32(c).tid) {
        set_last_error(c, 1418);  // ERROR_CLIPBOARD_NOT_OPEN
        return 0;
    }
    k.open_thread = 0;
    k.open_window = 0;
    announce();
    return 1;
}

NTSYS(NtUserEmptyClipboard) {
    Clip& k = clip();
    if (k.open_thread != w32(c).tid) {
        set_last_error(c, 1418);
        return 0;
    }
    if (Window* o = window(k.owner)) send_message(c, o, 0x307 /*WM_DESTROYCLIPBOARD*/, 0, 0, 2000);
    clear();
    k.owner = k.open_window;
    ++k.sequence;
    k.changed = true;
    return 1;
}

// NtUserConvertMemHandle(ptr, size) -> a memory handle
NTSYS(NtUserConvertMemHandle) {
    if (!c.arg(0) || c.arg32(1) > (256u << 20)) return 0;
    return mem_handle(gp<void>(c.arg(0)), c.arg32(1));
}

// NtUserCreateLocalMemHandle(h, buffer, size, u32* needed): the contents of a memory handle
NTSYS(NtUserCreateLocalMemHandle) {
    u64 obj = handle_object(c.arg(0), TYPE_CLIPDATA);
    if (!obj) return st::INVALID_HANDLE;
    u64 n = *gp<u64>(obj + 8);
    if (c.arg(3)) *gp<u32>(c.arg(3)) = static_cast<u32>(n);
    if (!c.arg(1) || c.arg32(2) < n) return st::BUFFER_TOO_SMALL;
    std::memcpy(gp<void>(c.arg(1)), gp<void>(obj + 16), n);
    return st::SUCCESS;
}

// NtUserSetClipboardData(format, handle, {u32 bGlobalHandle, bIncSerialNumber}*)
NTSYS(NtUserSetClipboardData) {
    Clip& k = clip();
    u32 format = c.arg32(0);
    u64 h = c.arg(1);
    if (!format) return 0;
    bool rendering = window(k.owner) && window(k.owner)->tid == w32(c).tid;  // in answer to WM_RENDERFORMAT
    if (k.open_thread != w32(c).tid && !rendering) {
        set_last_error(c, 1418);
        return 0;
    }
    auto* i = shm_new<ClipItem>();
    i->format = format;
    i->handle = h;
    i->global = c.arg(2) && *gp<u32>(c.arg(2)) != 0;
    i->delayed = h == 0;
    if (format == 2 && h)
        if (auto b = gdi_get_as<Bitmap>(h, GDI_BITMAP)) {
            i->bmp_w = b->width;
            i->bmp_h = b->height;
            for (i32 y = 0; y < b->height; ++y) i->pixels.insert(i->pixels.end(), b->row(y), b->row(y) + b->width);
        }
    put(i);
    return 1;
}

// NtUserGetClipboardData(format, {u32 formatFound, bGlobalHandle; u64 hLocale}*) -> handle
NTSYS(NtUserGetClipboardData) {
    Clip& k = clip();
    if (k.open_thread != w32(c).tid) {
        set_last_error(c, 1418);
        return 0;
    }
    ClipItem* i = source(c.arg32(0));
    if (i && i->delayed) {
        u32 f = i->format;
        if (Window* o = window(k.owner)) send_message(c, o, 0x305 /*WM_RENDERFORMAT*/, f, 0, 5000);
        i = find(f);
        if (i && i->delayed) i = nullptr;
    }
    if (i && is_picture(i->format) && i->format != c.arg32(0)) i = converted(i, c.arg32(0));
    if (!i) return 0;
    if (u64 p = c.arg(1)) {
        gp<u32>(p)[0] = i->format;
        gp<u32>(p)[1] = i->global;
        *gp<u64>(p + 8) = 0;
    }
    if (i->format == 2 && !i->pixels.empty()) {
        auto b = std::make_shared<Bitmap>();
        b->width = i->bmp_w;
        b->height = i->bmp_h;
        b->pixels = Pixels(i->pixels.size());
        std::copy(i->pixels.begin(), i->pixels.end(), b->pixels.data());
        return gdi_insert(b);
    }
    return i->handle;
}

NTSYS(NtUserIsClipboardFormatAvailable) { return source(c.arg32(0)) != nullptr; }

static std::vector<u32> formats() {
    std::vector<u32> v;
    bool text = false, pictures = false;
    for (ClipItem* i : clip().items) {
        if (i->made) continue;
        v.push_back(i->format);
        text = text || is_text(i->format);
        pictures = pictures || is_picture(i->format);
    }
    if (pictures)
        for (u32 f : {8u, 17u, 2u})
            if (std::find(v.begin(), v.end(), f) == v.end()) v.push_back(f);
    if (text)
        for (u32 f : {13u, 1u, 7u})
            if (std::find(v.begin(), v.end(), f) == v.end()) v.push_back(f);
    return v;
}

NTSYS(NtUserCountClipboardFormats) { return formats().size(); }

// NtUserEnumClipboardFormats(previous) -> next, or 0
NTSYS(NtUserEnumClipboardFormats) {
    std::vector<u32> v = formats();
    set_last_error(c, 0);
    u32 prev = c.arg32(0);
    if (!prev) return v.empty() ? 0 : v[0];
    for (size_t i = 0; i + 1 < v.size(); ++i)
        if (v[i] == prev) return v[i + 1];
    return 0;
}

// NtUserGetUpdatedClipboardFormats(u32* formats, count, u32* out)
NTSYS(NtUserGetUpdatedClipboardFormats) {
    std::vector<u32> v = formats();
    if (c.arg(2)) *gp<u32>(c.arg(2)) = static_cast<u32>(v.size());
    if (c.arg32(1) < v.size()) {
        set_last_error(c, 122);
        return 0;
    }
    for (size_t i = 0; i < v.size(); ++i) gp<u32>(c.arg(0))[i] = v[i];
    return 1;
}

// NtUserGetPriorityClipboardFormat(u32* list, count)
NTSYS(NtUserGetPriorityClipboardFormat) {
    if (clip().items.empty()) return 0;
    for (u32 i = 0; i < c.arg32(1); ++i)
        if (source(gp<u32>(c.arg(0))[i])) return gp<u32>(c.arg(0))[i];
    return static_cast<u64>(-1);
}

NTSYS(NtUserGetClipboardOwner) { return window(clip().owner) ? clip().owner : 0; }
NTSYS(NtUserGetOpenClipboardWindow) { return clip().open_thread ? clip().open_window : 0; }
NTSYS(NtUserGetClipboardSequenceNumber) { return clip().sequence; }
NTSYS(NtUserGetClipboardViewer) { return window(clip().viewer) ? clip().viewer : 0; }

NTSYS(NtUserSetClipboardViewer) {
    Window* w = window(c.arg(0));
    if (!w) return 0;
    u64 old = window(clip().viewer) ? clip().viewer : 0;
    clip().viewer = w->hwnd;
    send_message(c, w, 0x308, 0, 0);
    return old;
}
NTSYS(NtUserChangeClipboardChain) {
    if (clip().viewer == c.arg(0)) clip().viewer = c.arg(1);
    else if (Window* v = window(clip().viewer)) send_message(c, v, 0x30D /*WM_CHANGECBCHAIN*/, c.arg(0), c.arg(1), 2000);
    return 1;
}

NTSYS(NtUserAddClipboardFormatListener) {
    if (!window(c.arg(0))) return 0;
    auto& l = clip().listeners;
    if (std::find(l.begin(), l.end(), c.arg(0)) == l.end()) l.push_back(c.arg(0));
    return 1;
}
NTSYS(NtUserRemoveClipboardFormatListener) { return std::erase(clip().listeners, c.arg(0)) != 0; }

// Programs may always use the clipboard here.
NTSYS(NtUserCheckProcessForClipboardAccess) {
    if (c.arg(1)) *gp<u32>(c.arg(1)) = 3;
    return 1;
}

}  // namespace pn::win32k
