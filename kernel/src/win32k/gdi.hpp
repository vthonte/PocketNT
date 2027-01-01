// GDI objects: device contexts, bitmaps, brushes, pens, fonts, regions, palettes.
//
// gdi32 reads the GDI handle table in place (PEB->GdiSharedHandleTable). A handle is a
// 16-bit index plus an upper half {u8 type | 0x80 stock; u8 reuse}; each cell is
// {u64 kernel object; u32 pid; u16 upper; u8 type; u8 -; u64 user attributes}, the last
// rotated and xored with the cookie NtGdiInit2 returned. A DC's user attributes (DC_ATTR)
// hold its current objects, colours and modes, which gdi32 changes without calling in.
#pragma once
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <vector>

#include "internal.hpp"

namespace pn::win32k {

enum GdiType : u8 {
    GDI_DC = 0x01, GDI_REGION = 0x04, GDI_BITMAP = 0x05, GDI_PALETTE = 0x08, GDI_FONT = 0x0a,
    GDI_BRUSH = 0x10, GDI_PEN = 0x30, GDI_EXTPEN = 0x50,
};

struct Rect {
    i32 left = 0, top = 0, right = 0, bottom = 0;
    bool empty() const { return right <= left || bottom <= top; }
    i32 width() const { return right - left; }
    i32 height() const { return bottom - top; }
};

struct GdiObject {
    explicit GdiObject(GdiType t) : type(t) {}
    virtual ~GdiObject() = default;
    GdiType type;
    u64 handle = 0;
    u64 user = 0;  // user attributes, or 0
    bool stock = false;
};

// The pixels of a bitmap, 0 at first. calloc gets the zeros of a large one from the system where it can, without writing
// them. Then it takes no memory where nothing is drawn.
class Pixels {
    struct Free {
        void operator()(u32* p) const { std::free(p); }
    };
    std::unique_ptr<u32[], Free> p_;

public:
    Pixels() = default;
    explicit Pixels(size_t n) : p_(n ? static_cast<u32*>(std::calloc(n, sizeof(u32))) : nullptr) {
        if (n && !p_) throw std::bad_alloc();
    }
    bool empty() const { return !p_; }
    u32* data() const { return p_.get(); }
    u32& operator[](size_t i) const { return p_[i]; }
};

// Pixels are 32-bit BGRX, top-down, whatever the bitmap's nominal format.
// A bitmap may be as long as it likes, for what matters is how much there is of it: an image list is one column of 128
// pictures, which with large ones on a sharp screen is more than 16384 lines.
inline bool bitmap_fits(i32 w, i32 h) {
    return w > 0 && h > 0 && w <= 0x100000 && h <= 0x100000 && u64(w) * u64(h) <= u64(16384) * 16384;
}

struct Bitmap : GdiObject {
    Bitmap() : GdiObject(GDI_BITMAP) {}
    i32 width = 0, height = 0;
    u16 bpp = 32, planes = 1;
    Pixels pixels;
    u32* external = nullptr;  // pixels kept elsewhere: a window's surface
    // A DIB section: its pixels are the program's memory. 32-bit ones are drawn on in place;
    // others through `pixels`, read (load) before and written back (store) after.
    u64 dib_bits = 0;
    u32 dib_stride = 0;  // bytes
    bool bottom_up = false, shadow = false;
    bool keeps = false;  // 16 bits with one of alpha: a pixel whose colour stays keeps it
    std::vector<u32> colors;  // of an indexed DIB, as pixels
    u32 masks[3] = {0x7C00, 0x3E0, 0x1F};
    // What else GetObject says of it.
    u32 compression = 0;     // BI_RGB 0, BI_BITFIELDS 3: the masks are the program's
    i32 per_meter[2] = {};
    u64 section = 0;         // the program's, if that is where the pixels are
    u32 section_offset = 0;
    void load();
    void store(i32 top, i32 bottom);
    u64 selected_into = 0;  // HDC
    u32* bits() { return external ? external : pixels.data(); }
    u8* dib_row(i32 y) const { return gp<u8>(dib_bits + u64(bottom_up ? height - 1 - y : y) * dib_stride); }  // from the top
    u32* row(i32 y) {
        if (dib_bits && !shadow) return reinterpret_cast<u32*>(dib_row(y));
        return bits() + size_t(y) * width;
    }
};

struct Brush : GdiObject {
    Brush() : GdiObject(GDI_BRUSH) {}
    u32 style = 0;  // BS_SOLID 0, BS_NULL 1, BS_HATCHED 2, BS_PATTERN 3
    u32 color = 0;  // COLORREF
    u32 hatch = 0;
    std::shared_ptr<Bitmap> pattern;
};

struct Pen : GdiObject {
    Pen() : GdiObject(GDI_PEN) {}
    u32 style = 0;  // PS_SOLID 0, PS_NULL 5
    i32 width = 1;
    u32 color = 0;
};

struct Font : GdiObject {
    Font() : GdiObject(GDI_FONT) {}
    // LOGFONTW
    i32 height = 0, width = 0, escapement = 0, orientation = 0, weight = 400;
    u8 italic = 0, underline = 0, strikeout = 0, charset = 1;
    std::u16string face;
};

struct Region : GdiObject {
    Region() : GdiObject(GDI_REGION) {}
    std::vector<Rect> rects;  // disjoint
};

struct Palette : GdiObject {
    Palette() : GdiObject(GDI_PALETTE) {}
    std::vector<u32> entries;
};
bool has_palette();                       // whether the screen has one, for this program
std::array<u32, 256> screen_palette();    // its colours, 0xFFRRGGBB

struct Dc : GdiObject {
    Dc() : GdiObject(GDI_DC) {}
    std::shared_ptr<Bitmap> surface;  // what it draws on
    u64 hwnd = 0;                     // a window DC
    bool drew = false;                // on that window, since it last scrolled
    Rect bounds;                      // drawn on since the last reset, while bounds_on
    bool bounds_on = false;
    i32 base_x = 0, base_y = 0;       // device origin on the surface
    i32 org_x = 0, org_y = 0;         // where the program's (0, 0) is: with its viewport and window origins
    // LAYOUT_*: with LAYOUT_RTL (1) x counts from the right edge of the window or bitmap, `wide` pixels from the left one.
    // Everything here stays as it is on the surface; what the program says goes through on_surface and pixel_x (draw.hpp).
    u32 dir = 0;
    i32 wide = 0;
    bool mirrored() const { return (dir & 1) != 0; }
    i32 axis() const { return 2 * base_x + wide - org_x; }
    // What may be drawn, in surface coordinates: for a window, what of it shows; then the
    // clip region the program selected (kept relative to the device origin).
    std::vector<Rect> clips;
    std::vector<Rect> region;
    bool has_region = false;
    Rect paint;  // BeginPaint: the update area, relative to the device origin
    bool has_paint = false;
    std::vector<Rect> within;  // GetDCEx: the region it was asked for, relative to the device origin
    bool has_within = false;
    bool whole = false, clip_children = false, clip_siblings = true;
    u64 layout = ~0ull;  // layout_generation the above was computed for
    i32 top_x = 0, top_y = 0;  // surface origin on the screen
    bool memory = false;
    u64 bitmap = 0;  // selected bitmap of a memory DC
    u64 font = 0;    // selected font
    u64 palette = 0; // selected palette, only where the screen has one
    float world[6] = {1, 0, 0, 1, 0, 0};  // XFORM; its translation moves what is drawn, its scale sizes text
    struct Saved {
        std::vector<u8> attr;
        std::vector<Rect> region;
        bool has_region;
        u64 bitmap, font;
        float world[6];
        u32 dir;
    };
    std::vector<Saved> saved;
};

// The table. A new object gets a handle; objects are looked up by handle and type.
u64 gdi_insert(std::shared_ptr<GdiObject> obj, bool stock = false);
std::shared_ptr<GdiObject> gdi_get(u64 h);
template <typename T>
std::shared_ptr<T> gdi_get_as(u64 h, GdiType t) {
    auto o = gdi_get(h);
    if (!o || o->type != t) return nullptr;
    return std::static_pointer_cast<T>(o);
}
bool gdi_delete(u64 h);
u32 gdi_count();  // the process's own
u64 stock_object(int index);
// A region with its user attributes {flags, complexity, box}. gdi32 creates, sets and measures
// rectangular regions in the attributes alone; get_region takes in what it changed, and
// region_changed shows it what we did.
std::shared_ptr<Region> get_region(u64 h);
void region_changed(Region& r);
u64 attr_alloc();  // zeroed; the object's end frees it

// The desktop's own bitmap, which DCs for the screen draw on.
std::shared_ptr<Bitmap> screen();  // the desktop's own picture, which drawing on the screen changes
Bitmap* shown_screen();            // with all windows on it, as reading from the screen sees it

// ---- rectangle lists: regions (region.cpp) ------------------------------------------------

using Rects = std::vector<Rect>;  // disjoint
void subtract(Rects& a, const Rect& r);
Rects intersect_with(const Rects& a, const Rect& r);
Rects intersect_all(const Rects& a, const Rects& b);
void add(Rects& a, const Rect& r);
Rects shifted(const Rects& a, i32 dx, i32 dy);
Rect bounds(const Rects& a);

void gdi_connect();

// Bitmaps of the session: gdi_adopt puts one into this process's table; session_dib makes sure the
// one with this handle is there, if it exists.
void gdi_adopt(std::shared_ptr<GdiObject> obj, u64 handle);
void session_dib(u64 handle);

}  // namespace pn::win32k
