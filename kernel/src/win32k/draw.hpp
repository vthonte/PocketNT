// Drawing on bitmaps: clipping, raster operations, text.
#pragma once
#include "font.hpp"
#include "gdi.hpp"

namespace pn::win32k {

struct Window;

// DC_ATTR fields gdi32 reads and writes in place.
namespace dca {
constexpr u64 mxWorldToDevice = 0x20;  // {f32 11, 12, 21, 22, dx, dy; i32 dx, dy; u32 accel}, in sixteenths
constexpr u64 mxDeviceToWorld = 0x44;  // the same the other way
constexpr u64 iMapMode = 0x68;
constexpr u64 dwLayout = 0x6c;  // LAYOUT_*, for GetLayout
constexpr u64 dpiScale = 0x88;  // how much larger the device is than the program knows
constexpr u64 ulDirty = 0x98;
constexpr u64 hbrush = 0xa0;
constexpr u64 hpen = 0xa8;
constexpr u64 ulBackground = 0xb0;
constexpr u64 crBackground = 0xb4;
constexpr u64 ulForeground = 0xb8;
constexpr u64 crForeground = 0xbc;
constexpr u64 crBrush = 0xc0;  // DC_BRUSH colour
constexpr u64 crPen = 0xc8;    // DC_PEN colour
constexpr u64 iGraphicsMode = 0xd0;
constexpr u64 jROP2 = 0xd4;    // u8
constexpr u64 jStretchBltMode = 0xd7;  // u8
constexpr u64 ptlCurrent = 0xd8;
constexpr u64 lBkMode = 0xe0;
constexpr u64 lTextAlign = 0x114;
constexpr u64 lTextExtra = 0x118;
constexpr u64 hfont = 0x128;    // kept by gdi32, which reports it as the previous font
constexpr u64 ptlWindowOrg = 0x134;
constexpr u64 szlWindowExt = 0x13c;
constexpr u64 ptlViewportOrg = 0x144;
constexpr u64 szlViewportExt = 0x14c;
constexpr u64 flXform = 0x154;  // 0xe000: the matrices above are out of date; 0x10: there is none from the device
constexpr u64 ptlBrushOrg = 0x158;
constexpr u64 Size = 0x400;
}  // namespace dca

inline Rect intersect(const Rect& a, const Rect& b) {
    Rect r{std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
    if (r.empty()) return Rect{};
    return r;
}
inline Rect unite(const Rect& a, const Rect& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return Rect{std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
}
inline Rect offset(Rect r, i32 dx, i32 dy) { return Rect{r.left + dx, r.top + dy, r.right + dx, r.bottom + dy}; }

// COLORREF (0x00BBGGRR) <-> pixel (0x00RRGGBB).
inline u32 to_pixel(u32 cr) { return ((cr & 0xFF) << 16) | (cr & 0xFF00) | ((cr >> 16) & 0xFF); }
inline u32 to_colorref(u32 px) { return ((px & 0xFF) << 16) | (px & 0xFF00) | ((px >> 16) & 0xFF); }

struct Point { i32 x, y; };

// The program's coordinates to the surface's; a rectangle also back. The same for both where x counts from the right.
inline Rect on_surface(const Dc& d, const Rect& r) {
    if (!d.mirrored()) return offset(r, d.org_x, d.org_y);
    return Rect{d.axis() - r.right, r.top + d.org_y, d.axis() - r.left, r.bottom + d.org_y};
}
inline Rect from_surface(const Dc& d, const Rect& r) {
    if (!d.mirrored()) return offset(r, -d.org_x, -d.org_y);
    return Rect{d.axis() - r.right, r.top - d.org_y, d.axis() - r.left, r.bottom - d.org_y};
}
inline i32 pixel_x(const Dc& d, i32 x) { return d.mirrored() ? d.axis() - 1 - x : d.org_x + x; }
// A closed polygon, or n of them, with so many points each; and an ellipse or rounded rectangle as one.
Rects polygon_rects(const std::vector<Point>& v);
Rects polygon_rects(const Point* p, const u32* counts, u32 n, bool winding);
std::vector<Point> ellipse_points(const Rect& r, i32 round_w, i32 round_h);

u64 new_region(Rects r);

// Works out the matrix gdi32 maps points with, from the DC's origins and world transform.
void update_matrix(Dc& d);
void set_layout(Dc& d, u32 layout);  // LAYOUT_*
std::shared_ptr<Dc> new_dc(std::shared_ptr<Bitmap> surface, bool memory);
// The bounds of what a DC may draw in, in surface coordinates.
Rect dc_bounds(Dc& d);
bool clipped_out(const Dc& d, i32 x, i32 y);
// Pixels of the DC's surface changed: if it is a window's, the screen is to show them.
void touched(Dc& d, const Rect& r);
// Fills r (device coordinates) with a solid pixel value, ternary raster op applied.
void fill(Dc& d, const Rect& r, u32 pixel, u32 rop = 0xF00021 /*PATCOPY*/);
void fill_brush(Dc& d, const Rect& r, u64 hbrush, u32 rop = 0xF00021);
void draw_line(Dc& d, i32 x0, i32 y0, i32 x1, i32 y1, u32 pixel);
// Copies or combines a source rectangle (null: none), stretching. op: a pixel function of
// (source, destination) in place of the raster operation.
using PixelOp = std::function<u32(u32, u32)>;
using RowOp = void (*)(u32* dst, const u32* src, i32 n, u64 ctx);
void blit(Dc& dst, i32 x, i32 y, i32 cx, i32 cy, Dc* src, i32 xs, i32 ys, i32 cxs, i32 cys, u32 rop,
          const PixelOp* op = nullptr, RowOp row_op = nullptr, u64 row_ctx = 0);
// Puts `from` of a program's finished frame at `to`, stretched as needed. rgba: red comes first.
void put_frame(Dc& dst, const Rect& to, Bitmap& frame, const Rect& from, bool rgba);
// The pixels of a DIB: BITMAPINFO (or BITMAPCOREINFO) and bits, all of them or some rows.
std::shared_ptr<Bitmap> dib_decode(u64 info, u64 bits, u32 usage, i32 rows = -1);
// An empty DIB section with the format and the colours of another one; null if there is no memory.
std::shared_ptr<Bitmap> dib_like(const Bitmap& from, i32 width, i32 height);
// Draws text with the DC's font at a device position (pen at the left of the baseline).
// Returns the advance.
i32 draw_text(Dc& d, FontInstance& f, i32 x, i32 baseline, const char16_t* s, size_t n, u32 pixel,
              const i32* dx = nullptr, bool glyphs = false,
              const i32* dy = nullptr);
// Where text goes that does not run from left to right, by its font or the world transform: what a pixel along the line and one
// down from it are on the surface. False for upright text.
bool text_turn(const Dc& d, float turn[4]);
// The world transform's scale: 1, 1 with a rotation or a mirror, which only text follows.
void world_scale(const Dc& d, float& x, float& y);
std::shared_ptr<FontInstance> dc_font(Dc& d, float scale = 1);
i32 text_width(FontInstance& f, const char16_t* s, size_t n, bool glyphs = false);
// bidi.cpp: a line of text as it is drawn from the left, in a window that is laid out from the right or not; from: where each
// character was.
std::u16string as_drawn(const std::u16string& s, bool rtl, std::vector<i32>* from = nullptr);
i32 line_width(FontInstance& f, const std::u16string& s);
// Left and right of one character, from the side where the line begins.
Rect letter_at(FontInstance& f, const std::u16string& s, i32 mark, bool rtl);

// A painter draws on the surface of a window's top-level window, in screen coordinates,
// where the window shows.
// In a window that is laid out from the right (WS_EX_LAYOUTRTL) they are mirrored in its rectangle.
struct Painter {
    explicit Painter(Window* w, bool whole = true);
    void mirror(const Rect& in) { flip = true, axis = in.left + in.right; }
    bool flip = false;
    i32 axis = 0;
    Rect place(const Rect& r) const { return flip ? Rect{axis - r.right, r.top, axis - r.left, r.bottom} : r; }
    Painter(u32* pixels, i32 width, i32 height, const Rect& clip);  // any picture, such as the screen
    Dc d;
    u32 at(i32 x, i32 y) const;  // the color there now, 0 outside
    void fill(const Rect& r, u32 pixel);
    void fill(const Rect& r, u32 pixel, const Rect& clip);
    void text(const Rect& clip, i32 x, i32 y, const std::u16string& s, u32 pixel, bool bold = false);
    Rect letter(const std::u16string& s, i32 mark, bool bold);  // left and right of one, from where text() was told to begin
    void line(i32 x0, i32 y0, i32 x1, i32 y1, u32 pixel);  // 45 degrees or straight, end included
};

// Fills a TEXTMETRICW.
void write_text_metrics(u64 t, const FontInstance& f);

}  // namespace pn::win32k
