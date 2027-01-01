// The GDI handle table, stock objects, and object creation.
#include <sys/mman.h>
#include <unistd.h>

#include <cstring>

#include "../boot.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "host.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

constexpr u32 kCells = 0x10000;
constexpr u32 kSessionCells = 0xC000;  // from here on: bitmaps every process sees (sessdib.cpp)
constexpr u64 kCellSize = 0x18;
constexpr u64 kSharedInfo = kCells * kCellSize;  // GDI shared information follows the cells
constexpr u64 kStock = kSharedInfo + 0xB0;        // u64 stock object handles
constexpr u64 kSharedSize = kSharedInfo + 0x10000;
// gdi32 decodes a cell's user pointer as ror(p, 64 - cookie) ^ cookie; 64 makes that p ^ 64.
constexpr u64 kCookie = 64;

constexpr u64 kAttrSize = 0x400;
std::vector<u64> g_attr_free;

struct Table {
    std::mutex mu;
    u64 shared = 0;
    std::map<u32, std::shared_ptr<GdiObject>> objects;
    u32 next = 0x10;
    std::vector<u32> free;
    u64 stock[22] = {};
};

Table& table() {
    static Table t;
    return t;
}

u64 cell(Table& t, u32 i) { return t.shared + u64(i) * kCellSize; }

void make_stock_objects(Table& t);

}  // namespace

u64 gdi_insert(std::shared_ptr<GdiObject> obj, bool stock) {
    Table& t = table();
    std::lock_guard lk(t.mu);
    u32 i;
    if (!t.free.empty()) {
        i = t.free.back();
        t.free.pop_back();
    } else {
        if (t.next >= kSessionCells) fatal("win32k: out of GDI handles");
        i = t.next++;
    }
    u64 c = cell(t, i);
    u8 reuse = static_cast<u8>(*gp<u8>(c + 0xd) + 1);
    u16 upper = static_cast<u16>((reuse << 8) | obj->type | (stock ? 0x80 : 0));
    *gp<u64>(c + 0x00) = 0;
    *gp<u32>(c + 0x08) = static_cast<u32>(process().pid) & ~3u;
    *gp<u16>(c + 0x0c) = upper;
    *gp<u8>(c + 0x0e) = obj->type & 0x1f;  // the base type: a pen is a kind of brush
    *gp<u64>(c + 0x10) = obj->user ? (obj->user ^ kCookie) : 0;
    obj->handle = i | (u64(upper) << 16);
    obj->stock = stock;
    t.objects[i] = obj;
    return obj->handle;
}

// Puts an object of the whole session into this process's table, under the handle it already has.
void gdi_adopt(std::shared_ptr<GdiObject> obj, u64 handle) {
    Table& t = table();
    std::lock_guard lk(t.mu);
    u32 i = handle & 0xFFFF;
    u64 c = cell(t, i);
    *gp<u64>(c + 0x00) = 0;
    *gp<u32>(c + 0x08) = 0;  // no owner: public
    *gp<u16>(c + 0x0c) = static_cast<u16>(handle >> 16);
    *gp<u8>(c + 0x0e) = obj->type & 0x1f;
    *gp<u64>(c + 0x10) = 0;
    obj->handle = handle;
    obj->stock = true;  // DeleteObject by one process must not take it from the others
    t.objects[i] = obj;
}

std::shared_ptr<GdiObject> gdi_get(u64 h) {
    if ((h & 0xFFFF) >= kSessionCells) session_dib(h);
    Table& t = table();
    std::lock_guard lk(t.mu);
    auto it = t.objects.find(h & 0xFFFF);
    if (it == t.objects.end() || it->second->handle != (h & 0xFFFFFFFF)) return nullptr;
    return it->second;
}

bool gdi_delete(u64 h) {
    Table& t = table();
    std::lock_guard lk(t.mu);
    auto it = t.objects.find(h & 0xFFFF);
    if (it == t.objects.end() || it->second->handle != (h & 0xFFFFFFFF)) return false;
    if (it->second->stock) return true;
    u64 c = cell(t, it->first);
    *gp<u8>(c + 0x0e) = 0;
    *gp<u64>(c + 0x10) = 0;
    *gp<u32>(c + 0x08) = 0;
    if (it->second->user) g_attr_free.push_back(it->second->user);
    t.free.push_back(it->first);
    t.objects.erase(it);
    return true;
}

u32 gdi_count() {
    Table& t = table();
    std::lock_guard lk(t.mu);
    return static_cast<u32>(std::count_if(t.objects.begin(), t.objects.end(), [](const auto& o) { return !o.second->stock; }));
}

u64 stock_object(int index) {
    Table& t = table();
    return index >= 0 && index < 22 ? t.stock[index] : 0;
}

std::shared_ptr<Bitmap> screen() {
    static std::shared_ptr<Bitmap> s = [] {
        return std::make_shared<Bitmap>();
    }();
    s->width = screen_w();
    s->height = screen_h();
    s->external = gp<u32>(display().background);
    return s;
}

Bitmap* shown_screen() {
    static Bitmap* b = []() -> Bitmap* {
        void* p = mmap(nullptr, kFrameSize, PROT_READ, MAP_SHARED, kFrameFd, 0);
        if (p == MAP_FAILED) return screen().get();
        auto* m = new Bitmap;
        m->external = reinterpret_cast<u32*>(static_cast<u8*>(p) + kFrameHeader);
        return m;
    }();
    // What was drawn before is on it, if the host is not too busy.
    display().reading = 1;
    u32 depth = user_unlock_all();
    for (int i = 0; i < 100; ++i) {
        {
            UserGuard g;
            if (display().dirty.empty()) break;
        }
        ::usleep(1000);
    }
    user_relock(depth);
    b->width = screen_w();
    b->height = screen_h();
    return b;
}

// User attributes of GDI objects: ordinary memory of the process, in fixed-size cells.
u64 attr_alloc() {
    static std::mutex mu;
    static u64 at = 0, end = 0;
    std::lock_guard lk(mu);
    if (!g_attr_free.empty()) {
        u64 p = g_attr_free.back();
        g_attr_free.pop_back();
        std::memset(gp<void>(p), 0, kAttrSize);
        return p;
    }
    if (at == end) {
        u64 base = 0, size = 64 * kAttrSize;
        if (!nt_success(AddressSpace::get().allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
            fatal("win32k: no memory for DC attributes");
        at = base;
        end = base + 64 * kAttrSize;
    }
    u64 p = at;
    at += kAttrSize;
    return p;
}

namespace {

std::shared_ptr<Brush> new_brush(u32 style, u32 color) {
    auto b = std::make_shared<Brush>();
    b->style = style;
    b->color = color;
    return b;
}

std::shared_ptr<Pen> new_pen(u32 style, u32 color) {
    auto p = std::make_shared<Pen>();
    p->style = style;
    p->color = color;
    return p;
}

std::shared_ptr<Font> new_font(i32 height, i32 weight, const char16_t* face, u8 charset = 1) {
    auto f = std::make_shared<Font>();
    f->height = height;
    f->weight = weight;
    f->face = face;
    f->charset = charset;
    return f;
}

void make_stock_objects(Table& t) {
    auto put = [&](int i, std::shared_ptr<GdiObject> o) {
        t.mu.unlock();
        u64 h = gdi_insert(std::move(o), true);
        t.mu.lock();
        t.stock[i] = h;
        *gp<u64>(t.shared + kStock + u64(i) * 8) = h;
    };
    put(0, new_brush(0, 0xFFFFFF));  // WHITE_BRUSH
    put(1, new_brush(0, 0xC0C0C0));  // LTGRAY_BRUSH
    put(2, new_brush(0, 0x808080));  // GRAY_BRUSH
    put(3, new_brush(0, 0x404040));  // DKGRAY_BRUSH
    put(4, new_brush(0, 0x000000));  // BLACK_BRUSH
    put(5, new_brush(1, 0));         // NULL_BRUSH
    put(6, new_pen(0, 0xFFFFFF));    // WHITE_PEN
    put(7, new_pen(0, 0x000000));    // BLACK_PEN
    put(8, new_pen(5, 0));           // NULL_PEN
    put(10, new_font(12, 400, u"Terminal", 255));  // OEM_FIXED_FONT
    put(11, new_font(12, 400, u"Courier"));        // ANSI_FIXED_FONT
    put(12, new_font(12, 400, u"MS Sans Serif"));  // ANSI_VAR_FONT
    put(13, new_font(16, 700, u"System"));         // SYSTEM_FONT
    put(14, new_font(16, 400, u"System"));         // DEVICE_DEFAULT_FONT
    auto pal = std::make_shared<Palette>();
    static const u32 sys20[20] = {0x000000, 0x000080, 0x008000, 0x008080, 0x800000, 0x800080, 0x808000,
                                  0xC0C0C0, 0xC0DCC0, 0xF0CAA6, 0xF0FBFF, 0xA4A0A0, 0x808080, 0x0000FF,
                                  0x00FF00, 0x00FFFF, 0xFF0000, 0xFF00FF, 0xFFFF00, 0xFFFFFF};
    pal->entries.assign(sys20, sys20 + 20);
    put(15, pal);                                   // DEFAULT_PALETTE
    put(16, new_font(16, 400, u"Fixedsys"));        // SYSTEM_FIXED_FONT
    put(17, new_font(dp(-12), 400, u"MS Shell Dlg"));   // DEFAULT_GUI_FONT
    put(18, new_brush(0, 0xFFFFFF));                // DC_BRUSH
    put(19, new_pen(0, 0x000000));                  // DC_PEN
    auto bm = std::make_shared<Bitmap>();           // the 1x1 monochrome bitmap of a new memory DC
    bm->width = bm->height = 1;
    bm->bpp = 1;
    bm->pixels = Pixels(1);
    put(21, bm);
    fill_server_brushes(server_info(), [&](u32 color) {
        t.mu.unlock();
        u64 h = gdi_insert(new_brush(0, color), true);
        t.mu.lock();
        return h;
    });
    // The checkerboard behind a scroll bar's thumb, in the DC's two colours.
    auto check = std::make_shared<Bitmap>();
    check->width = check->height = 8;
    check->bpp = 1;
    check->pixels = Pixels(64);
    for (int i = 0; i < 64; ++i) check->pixels[i] = (i + i / 8) & 1 ? 0xFFFFFF : 0;
    auto gray = new_brush(3, 0);
    gray->pattern = check;
    t.mu.unlock();
    *gp<u64>(server_info() + srv::hbrGray) = gdi_insert(gray, true);
    t.mu.lock();
}

}  // namespace

// The process's handle table, which gdi32 looks for in the PEB as soon as it loads.
void gdi_connect() {
    Table& t = table();
    std::lock_guard lk(t.mu);
    if (t.shared) return;
    u64 base = 0, size = kSharedSize;
    if (!nt_success(AddressSpace::get().allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))) return;
    t.shared = base;
    make_stock_objects(t);
    for (u32 i = 0; i < 22; ++i) *gp<u64>(base + 0x1800b0 + 8 * i) = stock_object(i);  // GetStockObject's table
    *gp<u32>(base + 0x180094) = 1;              // the language pack: gdi32 shapes text itself (Uniscribe)
    // How often the display has changed (GdiEntry13). It is never 0 on Windows, and DXGI asks for the refresh rate only where it differs from its
    // own 0: without it, a program that wants a picture's statistics divides by zero.
    *gp<u32>(base + 0x180090) = 1;
    *gp<u64>(process().peb + 0xF8) = base;      // PEB->GdiSharedHandleTable
    PN_INFO("[gdi] handle table at %llx", (unsigned long long)base);
}

// NtGdiInit2() -> the cookie for the handle table's user pointers
NTSYS(NtGdiInit2) {
    gdi_connect();
    return kCookie;
}

// ---- object creation ----------------------------------------------------------------------

// NtGdiCreateSolidBrush(Color, hbrOld)
NTSYS(NtGdiCreateSolidBrush) { return gdi_insert(new_brush(0, c.arg32(0) & 0xFFFFFF)); }

// NtGdiCreateBitmap(cx, cy, planes, bpp, bits)
NTSYS(NtGdiCreateBitmap) {
    i32 w = static_cast<i32>(c.arg32(0)), h = static_cast<i32>(c.arg32(1));
    u32 planes = c.arg32(2), bpp = c.arg32(3);
    if (!bitmap_fits(w, h)) return 0;
    auto b = std::make_shared<Bitmap>();
    b->width = w;
    b->height = h;
    b->planes = static_cast<u16>(planes);
    b->bpp = static_cast<u16>(bpp * planes);
    b->pixels = Pixels(size_t(w) * h);
    if (u64 bits = c.arg(4)) {  // rows of the given format, each padded to 16 bits
        u32 stride = ((u32(w) * b->bpp + 15) / 16) * 2;
        for (i32 y = 0; y < h; ++y) {
            const u8* r = gp<u8>(bits + u64(y) * stride);
            for (i32 x = 0; x < w; ++x) {
                u32 v = 0;
                switch (b->bpp) {
                case 1: v = (r[x / 8] >> (7 - x % 8)) & 1 ? 0xFFFFFF : 0; break;
                case 16: { u16 p = r[2 * x] | (r[2 * x + 1] << 8);
                    v = ((p >> 10 & 31) << 19) | ((p >> 5 & 31) << 11) | ((p & 31) << 3); break; }
                case 24: v = r[3 * x] | (r[3 * x + 1] << 8) | (r[3 * x + 2] << 16); break;
                case 32: v = *reinterpret_cast<const u32*>(r + 4 * x); break;
                default: break;
                }
                b->row(y)[x] = v;
            }
        }
    }
    return gdi_insert(b);
}

// NtGdiHfontCreate(ENUMLOGFONTEXDVW*, cj, type, flags, pvCliData)
NTSYS(NtGdiHfontCreate) {
    u64 lf = c.arg(0);
    if (!lf) return 0;
    auto f = std::make_shared<Font>();
    f->height = *gp<i32>(lf + 0x00);
    f->width = *gp<i32>(lf + 0x04);
    f->escapement = *gp<i32>(lf + 0x08);
    f->orientation = *gp<i32>(lf + 0x0c);
    f->weight = *gp<i32>(lf + 0x10);
    f->italic = *gp<u8>(lf + 0x14);
    f->underline = *gp<u8>(lf + 0x15);
    f->strikeout = *gp<u8>(lf + 0x16);
    f->charset = *gp<u8>(lf + 0x17);
    const char16_t* face = gp<char16_t>(lf + 0x1c);
    size_t n = 0;
    while (n < 32 && face[n]) ++n;
    f->face.assign(face, n);
    PN_TRACE("    font \"%s\" height %d width %d weight %d charset %u", narrow(f->face).c_str(), f->height, f->width, f->weight, f->charset);
    return gdi_insert(f);
}

// NtGdiDeleteObjectApp(h)
NTSYS(NtGdiDeleteObjectApp) { return gdi_delete(c.arg(0)) ? 1 : 0; }

}  // namespace pn::win32k
