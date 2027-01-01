// Drawing: raster operations, lines, text, bitmaps, and the NtGdi services behind them.
#include "blend.hpp"
#include "draw.hpp"

#include <cmath>
#include <algorithm>
#include <cmath>
#include <cstring>

#include "../log.hpp"
#include "../nls.hpp"
#include "../syscall.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

// A ternary raster operation on 24-bit pixel values.
inline u32 rop3(u32 code, u32 p, u32 s, u32 d) { return rop3_fast(code, p, s, d); }

u32 brush_pixel(Dc& d, u64 hbrush, bool& null) {
    null = false;
    if (hbrush == stock_object(18)) return to_pixel(*gp<u32>(d.user + dca::crBrush) & 0xFFFFFF);
    auto b = gdi_get_as<Brush>(hbrush, GDI_BRUSH);
    if (!b) {
        // A system colour brush handle is COLOR_* + 1 in some callers.
        if (hbrush && hbrush <= 31) return to_pixel(sys_color(static_cast<int>(hbrush - 1)));
        PN_INFO("[win32k] a fill with brush %llx, which is not one", (unsigned long long)hbrush);
        null = true;
        return 0;
    }
    if (b->style == 1) {
        null = true;
        return 0;
    }
    return to_pixel(b->color);
}

u32 pen_pixel(Dc& d, bool& null) {
    u64 hpen = *gp<u64>(d.user + dca::hpen);
    null = false;
    if (hpen == stock_object(19)) return to_pixel(*gp<u32>(d.user + dca::crPen) & 0xFFFFFF);
    auto p = gdi_get_as<Pen>(hpen, GDI_PEN);
    if (!p || p->style == 5) {
        null = true;
        return 0;
    }
    return to_pixel(p->color);
}

// A DC's background or text colour as 0x00BBGGRR: PALETTEINDEX(i) is one of the palette's, and past its end the first, which is black.
// The common controls fill the ground for an icon with CLR_NONE and count on that: no light and no alpha.
u32 plain_color(u32 color) {
    if (!(color & 0x1000000)) return color & 0xFFFFFF;
    auto pal = gdi_get_as<Palette>(stock_object(15), GDI_PALETTE);
    const u32 i = color & 0xFFFF;
    return pal && i < pal->entries.size() ? pal->entries[i] & 0xFFFFFF : 0;
}

}  // namespace

Rect dc_bounds(Dc& d) {
    Rect b;
    for (const Rect& r : d.clips) b = unite(b, r);
    return b;
}

void touched(Dc& d, const Rect& r) {
    if (r.empty()) return;
    if (d.bounds_on) d.bounds = unite(d.bounds, r);
    if (d.hwnd) {
        d.drew = true;
        damage(offset(r, d.top_x, d.top_y));
    } else if (d.surface && d.surface->shadow) {
        d.surface->store(r.top, r.bottom);
    }
}

void fill(Dc& d, const Rect& r0, u32 pixel, u32 rop) {
    if (!d.surface) return;
    u32 code = rop >> 16 & 0xFF;
    Bitmap& b = *d.surface;
    Rect done;
    for (const Rect& k : d.clips) {
        Rect r = intersect(r0, k);
        if (r.empty()) continue;
        done = unite(done, r);
        // The desktop's window is painted black, and nobody sees that: where nothing was drawn before, it is so already and takes no memory.
        if (!pixel && code == 0xF0 && b.external && r.width() == b.width && shm_untouched(b.row(r.top), u64(r.height()) * b.width * 4)) continue;
        for (i32 y = r.top; y < r.bottom; ++y) {
            u32* row = b.row(y);
            if (code == 0xF0) std::fill(row + r.left, row + r.right, pixel);
            else fill_rop_row(row + r.left, r.width(), pixel, code);
        }
    }
    touched(d, done);
}

void fill_brush(Dc& d, const Rect& r0, u64 hbrush, u32 rop) {
    if (auto br = gdi_get_as<Brush>(hbrush, GDI_BRUSH); br && (br->pattern || br->style == 2) && d.surface) {
        // A bitmap or a hatch, repeated from the device origin.
        static const u8 hatch[6][8] = {
            {0, 0, 0, 0xFF, 0, 0, 0, 0}, {8, 8, 8, 8, 8, 8, 8, 8}, {0x80, 0x40, 0x20, 0x10, 8, 4, 2, 1},
            {1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80}, {8, 8, 8, 0xFF, 8, 8, 8, 8},
            {0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81}};
        Bitmap* p = br->pattern.get();
        i32 pw = p ? p->width : 8, ph = p ? p->height : 8;
        i32 bx = d.base_x + (d.user ? gp<i32>(d.user + dca::ptlBrushOrg)[0] : 0);
        i32 by = d.base_y + (d.user ? gp<i32>(d.user + dca::ptlBrushOrg)[1] : 0);
        u32 fg = d.user ? to_pixel(plain_color(*gp<u32>(d.user + dca::crForeground))) : 0;
        u32 bg = d.user ? to_pixel(plain_color(*gp<u32>(d.user + dca::crBackground))) : 0xFFFFFF;
        bool opaque = !d.user || *gp<u32>(d.user + dca::lBkMode) == 2;
        u32 code = rop >> 16 & 0xFF;
        Rect done;
        for (const Rect& k : d.clips) {
            Rect r = intersect(r0, k);
            if (r.empty()) continue;
            done = unite(done, r);
            for (i32 y = r.top; y < r.bottom; ++y) {
                u32* row = d.surface->row(y);
                i32 py = ((y - by) % ph + ph) % ph;
                for (i32 x = r.left; x < r.right; ++x) {
                    i32 px = ((x - bx) % pw + pw) % pw;
                    u32 v;
                    if (p) {
                        v = p->row(py)[px];
                        if (p->bpp == 1) v = (v & 0xFFFFFF) ? bg : fg;
                    } else {
                        bool on = hatch[br->hatch % 6][py] >> (7 - px) & 1;
                        if (!on && !opaque) continue;
                        v = on ? to_pixel(br->color) : bg;
                    }
                    row[x] = code == 0xF0 ? v : rop3(code, v, 0, row[x]);
                }
            }
        }
        touched(d, done);
        return;
    }
    bool null = false;
    u32 px = brush_pixel(d, hbrush, null);
    if (null && ((rop >> 16 & 0xFF) == 0xF0)) return;
    fill(d, r0, px, rop);
}

bool clipped_out(const Dc& d, i32 x, i32 y) {
    for (const Rect& r : d.clips)
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return false;
    return true;
}

void draw_line(Dc& d, i32 x0, i32 y0, i32 x1, i32 y1, u32 pixel) {
    if (!d.surface) return;
    Bitmap& bm = *d.surface;
    Rect done = intersect(Rect{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1) + 1, std::max(y0, y1) + 1}, dc_bounds(d));
    i32 dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0);
    i32 sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    // The end point is not drawn, as GDI does.
    while (x0 != x1 || y0 != y1) {
        if (!clipped_out(d, x0, y0)) bm.row(y0)[x0] = pixel;
        i32 e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    touched(d, done);
}

void world_scale(const Dc& d, float& x, float& y) {
    const float* m = d.world;
    bool plain = std::fabs(m[1]) + std::fabs(m[2]) < 0.001f && m[0] > 0 && m[3] > 0;
    x = plain ? m[0] : 1;
    y = plain ? m[3] : 1;
}

bool text_turn(const Dc& d, float turn[4]) {
    const float* m = d.world;
    const bool world = std::fabs(m[1]) + std::fabs(m[2]) >= 0.001f || m[0] <= 0 || m[3] <= 0;
    auto f = gdi_get_as<Font>(d.font ? d.font : stock_object(13), GDI_FONT);
    const i32 tenths = f ? f->escapement % 3600 : 0;
    if ((!world && !tenths) || d.mirrored()) return false;
    const float a = static_cast<float>(tenths) * 3.14159265f / 1800, co = std::cos(a), si = std::sin(a);
    const float w[4] = {world ? m[0] : 1, world ? m[1] : 0, world ? m[2] : 0, world ? m[3] : 1};
    // Along the line is (co, -si), down from it (si, co); then as the world goes.
    turn[0] = co * w[0] - si * w[2], turn[1] = co * w[1] - si * w[3];
    turn[2] = si * w[0] + co * w[2], turn[3] = si * w[1] + co * w[3];
    return true;
}

std::shared_ptr<FontInstance> dc_font(Dc& d, float scale) {
    auto f = gdi_get_as<Font>(d.font ? d.font : stock_object(13), GDI_FONT);
    if (!f) f = gdi_get_as<Font>(stock_object(13), GDI_FONT);
    if (!f) return nullptr;
    std::u16string face = f->face;
    i32 h = f->height;
    if (face == u"System" || face == u"MS Shell Dlg" || face.empty()) {
        if (face == u"System") h = dp(-12);
        face = installed_language().ui_font;
    }
    auto i = font_instance(face, h, f->weight, f->italic, f->underline, f->strikeout, f->charset);
    if (!i || scale == 1) return i;
    h = static_cast<i32>(std::lround((h ? h : -i->em) * scale));
    return font_instance(face, h ? h : -1, f->weight, f->italic, f->underline, f->strikeout, f->charset);
}

i32 text_width(FontInstance& f, const char16_t* s, size_t n, bool glyphs) {
    i32 w = 0;
    if (glyphs) {
        for (size_t i = 0; i < n; ++i) w += f.glyph_by_id(s[i]).advance;
        return w;
    }
    for (size_t i = 0; i < n; ++i) {
        u32 cp = s[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < n) cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
        w += f.advance(cp);
    }
    return w;
}

// One glyph with its picture's corner at gx, gy. Says what it covers of `all`.
static Rect put_glyph(Dc& d, const Glyph& g, i32 gx, i32 gy, u32 pixel, const Rect& all) {
    Bitmap& bm = *d.surface;
    if (g.width <= 0 || g.height <= 0 || g.alpha.size() < size_t(g.width) * g.height) return Rect{};
    const bool has_pixels = (bm.dib_bits && !bm.shadow) || bm.external || !bm.pixels.empty();
    if (bm.width <= 0 || bm.height <= 0 || !has_pixels) return Rect{};
    const bool mono = bm.bpp == 1;  // no smoothing: a point is on or off
    if (mono) pixel = (pixel >> 16 & 0xFF) + (pixel >> 8 & 0xFF) + (pixel & 0xFF) > 382 ? 0xFFFFFF : 0;
    const Rect surf{0, 0, bm.width, bm.height};
    const Rect box = intersect(Rect{gx, gy, gx + g.width, gy + g.height}, intersect(all, surf));
    if (!box.empty()) for (const Rect& clip : d.clips) {
        const Rect b = intersect(clip, surf);
        if (b.empty()) continue;
        const i32 yy0 = std::max(0, b.top - gy), yy1 = std::min(g.height, b.bottom - gy);
        const i32 xx0 = std::max(0, b.left - gx), xx1 = std::min(g.width, b.right - gx);
        if (yy0 >= yy1 || xx0 >= xx1) continue;
        for (i32 yy = yy0; yy < yy1; ++yy) {
            u32* row = bm.row(gy + yy) + gx;
            const u8* a = g.alpha.data() + size_t(yy) * g.width;
            if (!mono) {
                text_alpha_row(row + xx0, a + xx0, xx1 - xx0, pixel);
                continue;
            }
            for (i32 xx = xx0; xx < xx1; ++xx) {
                if (a[xx] >= 100) row[xx] = pixel;
            }
        }
    }
    return box;
}

i32 draw_text(Dc& d, FontInstance& f, i32 x, i32 baseline, const char16_t* s, size_t n, u32 pixel, const i32* dx,
              bool glyphs, const i32* dy) {
    if (!d.surface) return 0;
    Rect done, all = dc_bounds(d);
    i32 pen = x;
    for (size_t i = 0; i < n; ++i) {
        u32 cp = s[i];
        size_t at = i;
        if (!glyphs && cp >= 0xD800 && cp < 0xDC00 && i + 1 < n) cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
        const Glyph& g = glyphs ? f.glyph_by_id(static_cast<u16>(cp)) : f.glyph(cp);
        done = unite(done, put_glyph(d, g, pen + g.left, baseline - g.top, pixel, all));
        pen += dx ? dx[at] : g.advance;
        if (dy) baseline -= dy[at];
    }
    touched(d, done);
    if (f.underline) fill(d, Rect{x, baseline + 1, pen, baseline + 2}, pixel);
    if (f.strikeout) fill(d, Rect{x, baseline - f.ascent / 3, pen, baseline - f.ascent / 3 + 1}, pixel);
    return pen - x;
}

Painter::Painter(Window* w, bool whole) {
    if (!w || w->dead || !really_visible(w)) return;
    Window* t = w->canvas();
    ensure_surface(t);
    if (!t || !t->surf || t->surf_w <= 0 || t->surf_h <= 0) return;
    d.surface = std::make_shared<Bitmap>();
    d.surface->width = t->surf_w;
    d.surface->height = t->surf_h;
    d.surface->external = t->surf;
    d.hwnd = w->hwnd;
    d.top_x = t->rect().left;
    d.top_y = t->rect().top;
    if (t->own_picture) return;
    d.clips = intersect_with(shifted(visible_region(w, whole, false), -d.top_x, -d.top_y),
                             Rect{0, 0, t->surf_w, t->surf_h});
    if (mirrored(w)) mirror(w->rect());
}

Painter::Painter(u32* pixels, i32 width, i32 height, const Rect& clip) {
    d.surface = std::make_shared<Bitmap>();
    d.surface->width = width;
    d.surface->height = height;
    d.surface->external = pixels;
    d.clips.push_back(clip);
}

u32 Painter::at(i32 x, i32 y) const {
    const Rect r = offset(place(Rect{x, y, x + 1, y + 1}), -d.top_x, -d.top_y);
    if (!d.surface || r.left < 0 || r.top < 0 || r.left >= d.surface->width || r.top >= d.surface->height) return 0;
    return d.surface->row(r.top)[r.left] & 0xFFFFFF;
}
void Painter::fill(const Rect& r, u32 pixel) { win32k::fill(d, offset(place(r), -d.top_x, -d.top_y), pixel); }
void Painter::fill(const Rect& r, u32 pixel, const Rect& clip) { fill(intersect(r, clip), pixel); }
void Painter::text(const Rect& clip, i32 x, i32 y, const std::u16string& s, u32 pixel, bool bold) {
    const std::u16string line = as_drawn(s, flip);
    auto f = font_instance(u"Segoe UI", dp(-12), bold ? 700 : 400, false, false, false, 1);
    if (!f || !d.surface) return;
    Rects saved = d.clips;
    d.clips = intersect_with(d.clips, offset(place(clip), -d.top_x, -d.top_y));
    if (flip) x = axis - x - text_width(*f, line.data(), line.size());
    draw_text(d, *f, x - d.top_x, y - d.top_y + f->ascent, line.data(), line.size(), pixel);
    d.clips = std::move(saved);
}
Rect Painter::letter(const std::u16string& s, i32 mark, bool bold) {
    auto f = font_instance(u"Segoe UI", dp(-12), bold ? 700 : 400, false, false, false, 1);
    return f ? letter_at(*f, s, mark, flip) : Rect{};
}
void Painter::line(i32 x0, i32 y0, i32 x1, i32 y1, u32 pixel) {
    const i32 a = flip ? axis - 1 - x0 : x0, b = flip ? axis - 1 - x1 : x1;
    draw_line(d, a - d.top_x, y0 - d.top_y, b - d.top_x, y1 - d.top_y, pixel);
    fill(Rect{x1, y1, x1 + 1, y1 + 1}, pixel);
}

// ---- services -----------------------------------------------------------------------------

static std::shared_ptr<Dc> dc_of(u64 h) { return dc_get(h); }

// NtGdiPatBlt(hdc, x, y, cx, cy, rop)
NTSYS(NtGdiPatBlt) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    i32 x = static_cast<i32>(c.arg32(1)), y = static_cast<i32>(c.arg32(2));
    i32 cx = static_cast<i32>(c.arg32(3)), cy = static_cast<i32>(c.arg32(4));
    u32 rop = c.arg32(5);
    if (cx < 0) { x += cx; cx = -cx; }
    if (cy < 0) { y += cy; cy = -cy; }
    Rect r = on_surface(*d, Rect{x, y, x + cx, y + cy});
    u32 code = rop >> 16 & 0xFF;
    if (code == 0x00) fill(*d, r, 0, 0xF00021);
    else if (code == 0xFF) fill(*d, r, 0xFFFFFF, 0xF00021);
    else fill_brush(*d, r, *gp<u64>(d->user + dca::hbrush), rop);
    return 1;
}

// NtGdiPolyPatBlt(hdc, rop, PATRECT*, count, mode): PATRECT {i32 x, y, cx, cy; HBRUSH}
NTSYS(NtGdiPolyPatBlt) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    u32 rop = c.arg32(1);
    u64 p = c.arg(2);
    u32 n = c.arg32(3);
    for (u32 i = 0; i < n; ++i, p += 0x18) {
        i32 x = *gp<i32>(p), y = *gp<i32>(p + 4), cx = *gp<i32>(p + 8), cy = *gp<i32>(p + 12);
        u64 hbr = *gp<u64>(p + 16);
        if (cx < 0) { x += cx; cx = -cx; }
        if (cy < 0) { y += cy; cy = -cy; }
        Rect r = on_surface(*d, Rect{x, y, x + cx, y + cy});
        fill_brush(*d, r, hbr ? hbr : *gp<u64>(d->user + dca::hbrush), rop);
    }
    return 1;
}

// A part of a bitmap made smaller, each pixel the average of those it stands for (HALFTONE).
static std::shared_ptr<Bitmap> shrink(Bitmap& from, const Rect& part, i32 cx, i32 cy) {
    struct Span { i32 first, last; u32 head, tail; };  // the ends count only in part, in 256ths
    auto spans = [](i32 n, i32 of) {
        std::vector<Span> v(n);
        for (i32 i = 0; i < n; ++i) {
            i64 a = i64(i) * of * 256 / n, b = std::max(i64(i + 1) * of * 256 / n, a + 1);
            v[i] = {static_cast<i32>(a >> 8), static_cast<i32>((b - 1) >> 8), 256 - static_cast<u32>(a & 255),
                    static_cast<u32>((b - 1) & 255) + 1};
        }
        return v;
    };
    auto columns = spans(cx, part.width()), rows = spans(cy, part.height());
    auto weight = [](const Span& s, i32 i) -> u32 {
        if (s.first == s.last) return s.head + s.tail - 256;
        return i == s.first ? s.head : i == s.last ? s.tail : 256;
    };
    std::vector<u64> wide(cx, 0);
    for (i32 x = 0; x < cx; ++x)
        for (i32 i = columns[x].first; i <= columns[x].last; ++i) wide[x] += weight(columns[x], i);
    auto out = std::make_shared<Bitmap>();
    out->width = cx;
    out->height = cy;
    out->bpp = 32;
    out->pixels = Pixels(size_t(cx) * cy);
    std::vector<u64> sum(size_t(cx) * 4);
    for (i32 y = 0; y < cy; ++y) {
        std::fill(sum.begin(), sum.end(), 0);
        u64 tall = 0;
        for (i32 j = rows[y].first; j <= rows[y].last; ++j) {
            const u32* in = from.row(part.top + j) + part.left;
            const u32 wy = weight(rows[y], j);
            tall += wy;
            for (i32 x = 0; x < cx; ++x)
                for (i32 i = columns[x].first; i <= columns[x].last; ++i) {
                    const u32 w = weight(columns[x], i) * wy, p = in[i];
                    u64* s = &sum[size_t(x) * 4];
                    s[0] += u64(p & 0xFF) * w;
                    s[1] += u64(p >> 8 & 0xFF) * w;
                    s[2] += u64(p >> 16 & 0xFF) * w;
                    s[3] += u64(p >> 24) * w;
                }
        }
        for (i32 x = 0; x < cx; ++x) {
            const u64 all = wide[x] * tall;
            const u64* s = &sum[size_t(x) * 4];
            out->pixels[size_t(y) * cx + x] = static_cast<u32>((s[0] + all / 2) / all | (s[1] + all / 2) / all << 8 |
                                                             (s[2] + all / 2) / all << 16 | (s[3] + all / 2) / all << 24);
        }
    }
    return out;
}

void blit(Dc& dst, i32 x, i32 y, i32 cx, i32 cy, Dc* src, i32 xs, i32 ys, i32 cxs, i32 cys, u32 rop,
          const PixelOp* op, RowOp row_op, u64 row_ctx) {
    if (!dst.surface || !cx || !cy) return;
    u32 code = rop >> 16 & 0xFF;
    bool null = false;
    u32 pat = brush_pixel(dst, *gp<u64>(dst.user + dca::hbrush), null);
    // Negative extents mirror.
    bool mx = (cx < 0) != (cxs < 0), my = (cy < 0) != (cys < 0);
    if (cx < 0) { x += cx; cx = -cx; }
    if (cy < 0) { y += cy; cy = -cy; }
    if (cxs < 0) { xs += cxs; cxs = -cxs; }
    if (cys < 0) { ys += cys; cys = -cys; }
    if (src && (!cxs || !cys)) return;
    const Rect to = on_surface(dst, Rect{x, y, x + cx, y + cy});
    const Rect part = src ? on_surface(*src, Rect{xs, ys, xs + cxs, ys + cys}) : Rect{};
    if (src && dst.mirrored() != src->mirrored() && !(dst.dir & 8 /*LAYOUT_BITMAPORIENTATIONPRESERVED*/)) mx = !mx;
    Bitmap* sb = src ? src->surface.get() : nullptr;
    // Monochrome sources map 0 to the destination's text colour and 1 to its background.
    u32 fg = to_pixel(plain_color(*gp<u32>(dst.user + dca::crForeground)));
    u32 bg = to_pixel(plain_color(*gp<u32>(dst.user + dca::crBackground)));
    Bitmap& db = *dst.surface;
    if (sb && sb == screen().get() && &db != sb) sb = shown_screen();
    bool mono = sb && sb->bpp == 1 && db.bpp != 1;
    bool to_mono = sb && sb->bpp != 1 && db.bpp == 1;  // the source's background becomes 1, the rest 0
    u32 src_bg = to_mono && src->user ? to_pixel(plain_color(*gp<u32>(src->user + dca::crBackground))) : 0;
    if (sb && code == 0xCC && !mono && !to_mono && !op && !mx && !my && *gp<u8>(dst.user + dca::jStretchBltMode) == 4 &&
        cxs >= cx && cys >= cy && (cxs > cx || cys > cy)) {
        if (part.left >= 0 && part.top >= 0 && part.right <= sb->width && part.bottom <= sb->height) {
            Dc small;
            small.dir = dst.dir;
            small.wide = cx;
            small.surface = shrink(*sb, part, cx, cy);
            return blit(dst, x, y, cx, cy, &small, 0, 0, cx, cy, rop);
        }
    }
    // A copy within one bitmap may overlap: read from a copy of the source.
    std::vector<u32> copy;
    i32 sx0 = part.left, sy0 = part.top;
    if (sb && sb->row(0) == db.row(0)) {
        copy.assign(size_t(cxs) * cys, 0);
        const i32 lo = std::max(0, -sx0), hi = std::min(cxs, sb->width - sx0);
        if (lo < hi) {
            const size_t bytes = size_t(hi - lo) * 4;
            for (i32 j = 0; j < cys; ++j)
                if (sy0 + j >= 0 && sy0 + j < sb->height)
                    std::memcpy(copy.data() + size_t(j) * cxs + lo, sb->row(sy0 + j) + sx0 + lo, bytes);
        }
    }
    Rect done;
    for (const Rect& k : dst.clips) {
        Rect r = intersect(to, k);
        if (r.empty()) continue;
        done = unite(done, r);
        for (i32 py = r.top; py < r.bottom; ++py) {
            u32* row = db.row(py);
            const u32* from = nullptr;
            if (sb) {
                i32 j = cys == cy ? py - to.top : static_cast<i32>(i64(py - to.top) * cys / cy);
                if (my) j = cys - 1 - j;
                if (sy0 + j < 0 || sy0 + j >= sb->height) continue;
                from = copy.empty() ? sb->row(sy0 + j) + sx0 : copy.data() + size_t(j) * cxs;
            }
            if (sb && !mono && !to_mono && cxs == cx && !mx && sx0 + (r.left - to.left) >= 0 &&
                sx0 + (r.right - to.left) <= sb->width) {
                const u32* srow = from + (r.left - to.left);
                if (!op) {
                    blit_rop_row(row + r.left, srow, r.width(), pat, code);
                    continue;
                }
                if (row_op && code == 0xCC) {
                    row_op(row + r.left, srow, r.width(), row_ctx);
                    continue;
                }
            }
            for (i32 px = r.left; px < r.right; ++px) {
                u32 s = 0;
                if (sb) {
                    i32 i = cxs == cx ? px - to.left : static_cast<i32>(i64(px - to.left) * cxs / cx);
                    if (mx) i = cxs - 1 - i;
                    if (sx0 + i < 0 || sx0 + i >= sb->width) continue;
                    s = from[i];
                    if (mono) s = (s & 0xFFFFFF) ? bg : fg;
                    if (to_mono) s = (s & 0xFFFFFF) == src_bg ? 0xFFFFFF : 0;
                }
                if (op) row[px] = (*op)(s, row[px]);
                else row[px] = code == 0xCC ? s : rop3(code, pat, s, row[px]);
            }
        }
    }
    touched(dst, done);
}

// NtGdiBitBlt(hdcDst, x, y, cx, cy, hdcSrc, xSrc, ySrc, rop, crBack, fl)
NTSYS(NtGdiBitBlt) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    auto s = dc_of(c.arg(5));
    i32 cx = static_cast<i32>(c.arg32(3)), cy = static_cast<i32>(c.arg32(4));
    blit(*d, static_cast<i32>(c.arg32(1)), static_cast<i32>(c.arg32(2)), cx, cy, s.get(),
         static_cast<i32>(c.arg32(6)), static_cast<i32>(c.arg32(7)), cx, cy, c.arg32(8));
    return 1;
}

void put_frame(Dc& dst, const Rect& to, Bitmap& frame, const Rect& from, bool rgba) {
    if (!dst.surface || to.empty() || from.empty()) return;
    if (from.left < 0 || from.top < 0 || from.right > frame.width || from.bottom > frame.height) return;
    Rect at = offset(to, dst.org_x, dst.org_y);
    bool same = to.width() == from.width();
    Window* shown = window(dst.hwnd);
    u32 opaque = shown && shown->top()->glass ? 0xFF000000 : 0;
    std::vector<i32> column;  // the source column of each destination column
    if (!same) {
        column.resize(at.width());
        for (i32 i = 0; i < at.width(); ++i) column[i] = static_cast<i32>(i64(i) * from.width() / at.width());
    }
    Rect done;
    for (const Rect& k : dst.clips) {
        Rect r = intersect(at, k);
        if (r.empty()) continue;
        done = unite(done, r);
        i32 n = r.width();
        for (i32 y = r.top; y < r.bottom; ++y) {
            u32* __restrict out = dst.surface->row(y) + r.left;
            const u32* __restrict in = frame.row(from.top + static_cast<i32>(i64(y - at.top) * from.height() / at.height())) + from.left;
            if (same) {
                in += r.left - at.left;
                if (!rgba && opaque) over_row(out, in, n, opaque);
                else if (!rgba) std::memcpy(out, in, size_t(n) * 4);
                else swap_rb_row(out, in, n, opaque);
                continue;
            }
            const i32* col = column.data() + (r.left - at.left);
            for (i32 i = 0; i < n; ++i) {
                u32 s = in[col[i]];
                out[i] = rgba ? (s & 0xFF00FF00) | (s >> 16 & 0xFF) | (s & 0xFF) << 16 | opaque : s | opaque;
            }
        }
    }
    touched(dst, done);
}

// NtGdiStretchBlt(hdcDst, x, y, cx, cy, hdcSrc, xSrc, ySrc, cxSrc, cySrc, rop, crBack)
NTSYS(NtGdiStretchBlt) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    auto s = dc_of(c.arg(5));
    i32 cx = static_cast<i32>(c.arg32(3)), cy = static_cast<i32>(c.arg32(4));
        blit(*d, static_cast<i32>(c.arg32(1)), static_cast<i32>(c.arg32(2)), cx, cy, s.get(),
         static_cast<i32>(c.arg32(6)), static_cast<i32>(c.arg32(7)), static_cast<i32>(c.arg32(8)),
         static_cast<i32>(c.arg32(9)), c.arg32(10));
    return 1;
}

// Text that is turned about the point x, y of the surface. left, top, width: its box from there, as if it were upright.
static void draw_turned(Dc& d, FontInstance& f, float x, float y, i32 left, i32 top, i32 width, const char16_t* s, size_t n, u32 fg,
                        const u32* bg, const i32* dx, bool glyphs, const i32* dy) {
    if (!d.surface) return;
    const float* m = f.turn;
    auto at = [&](i32 u, i32 v) {
        return Point{static_cast<i32>(std::lround(x + float(u) * m[0] + float(v) * m[2])), static_cast<i32>(std::lround(y + float(u) * m[1] + float(v) * m[3]))};
    };
    auto bar = [&](i32 u0, i32 v0, i32 u1, i32 v1, u32 pixel) {
        for (const Rect& r : polygon_rects({at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1)})) fill(d, r, pixel);
    };
    if (bg) bar(left, top, left + width, top + f.ascent + f.descent, *bg);
    const Rect all = dc_bounds(d);
    Rect done;
    i32 pen = left, base = top + f.ascent;
    for (size_t i = 0; i < n; ++i) {
        u32 cp = s[i];
        const size_t from = i;
        if (!glyphs && cp >= 0xD800 && cp < 0xDC00 && i + 1 < n) cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
        const Glyph& g = glyphs ? f.glyph_by_id(static_cast<u16>(cp)) : f.glyph(cp);
        const Point p = at(pen, base);
        done = unite(done, put_glyph(d, g, p.x + g.left, p.y - g.top, fg, all));
        pen += dx ? dx[from] : g.advance;
        if (dy) base -= dy[from];
    }
    touched(d, done);
    if (f.underline) bar(left, base + 1, pen, base + 2, fg);
    if (f.strikeout) bar(left, base - f.ascent / 3, pen, base - f.ascent / 3 + 1, fg);
}

// NtGdiExtTextOutW(hdc, x, y, flags, RECT*, str, count, dx, codepage)
NTSYS(NtGdiExtTextOutW) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    i32 x = static_cast<i32>(c.arg32(1)), y = static_cast<i32>(c.arg32(2));
    u32 flags = c.arg32(3);
    u64 prc = c.arg(4), str = c.arg(5);
    u32 n = c.arg32(6);
    u64 pdx = c.arg(7);
    float kx, ky;
    world_scale(*d, kx, ky);
    auto f = dc_font(*d, ky);
    if (!f) return 0;
    auto to_x = [&](i32 v) { return static_cast<i32>(std::lround(v * kx)); };
    auto to_y = [&](i32 v) { return static_cast<i32>(std::lround(v * ky)); };
    u32 align = *gp<u32>(d->user + dca::lTextAlign);
    if (align & 1) {  // TA_UPDATECP
        x = *gp<i32>(d->user + dca::ptlCurrent);
        y = *gp<i32>(d->user + dca::ptlCurrent + 4);
    }
    const i32 from = x, from_y = y;
    float turn[4];
    const bool turned = text_turn(*d, turn);
    if (turned) f = turned_font(f, turn);
    x = to_x(x), y = to_y(y);
    const char16_t* s = str ? gp<char16_t>(str) : u"";
    bool glyphs = (flags & 0x10) != 0;  // ETO_GLYPH_INDEX
    std::vector<i32> dx, dy;
    if (pdx && n) {
        dx.resize(n);
        if (flags & 0x2000) {
            dy.resize(n);
            for (u32 i = 0; i < n; ++i) dy[i] = to_y(gp<i32>(pdx)[2 * i + 1]);
        }
        bool pdy = (flags & 0x2000) != 0;  // ETO_PDY: x,y pairs
        i32 at = 0;  // rounded where each character stands, so that the error does not add up
        for (u32 i = 0; i < n; ++i) {
            i32 step = gp<i32>(pdx)[pdy ? 2 * i : i];
            dx[i] = to_x(at + step) - to_x(at);
            at += step;
        }
    }
    i32 width = 0;
    if (!dx.empty()) for (i32 v : dx) width += v;
    else width = text_width(*f, s, n, glyphs);
    i32 h = f->ascent + f->descent;
    i32 left = x, top = y;
    if ((align & 6) == 6) left = x - width / 2;   // TA_CENTER
    else if (align & 2) left = x - width;         // TA_RIGHT
    i32 baseline;
    if ((align & 24) == 24) { baseline = y; top = y - f->ascent; }  // TA_BASELINE
    else if (align & 8) { baseline = y - f->descent; top = y - h; }  // TA_BOTTOM
    else baseline = y + f->ascent;
    u32 fg = to_pixel(plain_color(*gp<u32>(d->user + dca::crForeground)));
    u32 bg = to_pixel(plain_color(*gp<u32>(d->user + dca::crBackground)));
    Rects saved = d->clips;
    if (prc) {
        Rect r = *gp<Rect>(prc);
        r = {to_x(r.left), to_y(r.top), to_x(r.right), to_y(r.bottom)};
        Rect dr = on_surface(*d, r);
        if (flags & 2) fill(*d, dr, bg);  // ETO_OPAQUE
        if (flags & 4) {                   // ETO_CLIPPED
            d->clips = intersect_with(d->clips, dr);
        }
    }
    if (n && turned) {
        const bool opaque = *gp<u32>(d->user + dca::lBkMode) == 2 && !(flags & 2);
        const float* m = d->world;
        const bool plain = kx != 1 || ky != 1;  // x and y are the device's already
        const float px = plain ? float(x) : float(x) * m[0] + float(y) * m[2], py = plain ? float(y) : float(x) * m[1] + float(y) * m[3];
        draw_turned(*d, *f, float(d->org_x) + px, float(d->org_y) + py, left - x, top - y, width, s, n, fg, opaque ? &bg : nullptr,
                    dx.empty() ? nullptr : dx.data(), glyphs, dy.empty() ? nullptr : dy.data());
    } else if (n) {
        const Rect box = on_surface(*d, Rect{left, top, left + width, top + h});  // from the right or not, text reads as ever
        if (*gp<u32>(d->user + dca::lBkMode) == 2 && !(flags & 2))
            fill(*d, box, bg);
        draw_text(*d, *f, box.left, d->org_y + baseline, s, n, fg, dx.empty() ? nullptr : dx.data(),
                  glyphs, dy.empty() ? nullptr : dy.data());
    }
    d->clips = std::move(saved);
    if (align & 1) {
        auto font = gdi_get_as<Font>(d->font, GDI_FONT);
        const float a = font ? static_cast<float>(font->escapement) * 3.14159265f / 1800 : 0, along = static_cast<float>(width) / kx;
        *gp<i32>(d->user + dca::ptlCurrent) = from + static_cast<i32>(std::lround(along * std::cos(a)));
        *gp<i32>(d->user + dca::ptlCurrent + 4) = from_y - static_cast<i32>(std::lround(along * std::sin(a)));
    }
    return 1;
}

// NtGdiGetTextMetricsW(hdc, TMW_INTERNAL*, size)
NTSYS(NtGdiGetTextMetricsW) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    auto f = dc_font(*d);
    if (!f) return 0;
    u64 tm = c.arg(1);
    u32 size = c.arg32(2);
    std::vector<u8> buf(std::max<u32>(size, 0x44), 0);
    u64 t = reinterpret_cast<u64>(buf.data());
    write_text_metrics(t, *f);
    PN_TRACE("    metrics: height %d", *gp<i32>(t));
    std::memcpy(gp<void>(tm), buf.data(), size);
    return 1;
}

// NtGdiGetTextExtentExW(hdc, str, count, maxExtent, *fit, *dx, SIZE*, flags)
NTSYS(NtGdiGetTextExtentExW) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    auto f = dc_font(*d);
    if (!f) return 0;
    const char16_t* s = c.arg(1) ? gp<char16_t>(c.arg(1)) : u"";
    u32 n = c.arg32(2);
    i32 max = static_cast<i32>(c.arg32(3));
    u64 pfit = c.arg(4), pdx = c.arg(5), psize = c.arg(6);
    i32 w = 0, fit = 0;
    i32 extra = static_cast<i32>(*gp<u32>(d->user + dca::lTextExtra));
    for (u32 i = 0; i < n; ++i) {
        w += (c.arg32(7) & 1 ? f->glyph_by_id(s[i]).advance : f->advance(s[i])) + extra;
        if (pdx) gp<i32>(pdx)[i] = w;
        if (w <= max) fit = static_cast<i32>(i + 1);
    }
    if (pfit) *gp<i32>(pfit) = fit;
    if (psize) {
        *gp<i32>(psize) = w;
        *gp<i32>(psize + 4) = f->ascent + f->descent;
        PN_TRACE("    extent: %d %d", w, f->ascent + f->descent);
    }
    return 1;
}

// NtGdiGetTextExtent(hdc, str, count, SIZE*, flags)
NTSYS(NtGdiGetTextExtent) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    auto f = dc_font(*d);
    if (!f) return 0;
    const char16_t* s = c.arg(1) ? gp<char16_t>(c.arg(1)) : u"";
    i32 w = text_width(*f, s, c.arg32(2), c.arg32(4) & 1);
    *gp<i32>(c.arg(3)) = w;
    *gp<i32>(c.arg(3) + 4) = f->ascent + f->descent;
    return 1;
}

// NtGdiGetTextFaceW(hdc, count, buffer, bAliasName) -> characters (with the terminator)
NTSYS(NtGdiGetTextFaceW) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    auto font = gdi_get_as<Font>(d->font ? d->font : stock_object(13), GDI_FONT);
    std::u16string face = font ? font->face : u"System";
    i32 n = static_cast<i32>(c.arg32(1));
    u64 buf = c.arg(2);
    if (!buf) return face.size() + 1;
    i32 k = std::min<i32>(static_cast<i32>(face.size()), n - 1);
    if (k < 0) return 0;
    std::memcpy(gp<void>(buf), face.data(), size_t(k) * 2);
    gp<char16_t>(buf)[k] = 0;
    return k + 1;
}

// ---- shapes -------------------------------------------------------------------------------

static i32 pen_width(Dc& d) {
    auto p = gdi_get_as<Pen>(*gp<u64>(d.user + dca::hpen), GDI_PEN);
    return p ? std::clamp(p->width, 1, 256) : 1;
}

static std::vector<Point> flatten_bezier(const std::vector<Point>& c) {
    std::vector<Point> v;
    if (c.empty()) return v;
    v.push_back(c[0]);
    for (size_t i = 0; i + 3 < c.size(); i += 3) {
        double len = 0;
        for (int k = 0; k < 3; ++k) len += std::hypot(c[i + k + 1].x - c[i + k].x, c[i + k + 1].y - c[i + k].y);
        int steps = std::clamp(static_cast<int>(len / 3), 4, 200);
        for (int s = 1; s <= steps; ++s) {
            double t = double(s) / steps, u = 1 - t;
            double a = u * u * u, b = 3 * u * u * t, e = 3 * u * t * t, f = t * t * t;
            v.push_back({static_cast<i32>(std::lround(a * c[i].x + b * c[i + 1].x + e * c[i + 2].x + f * c[i + 3].x)),
                         static_cast<i32>(std::lround(a * c[i].y + b * c[i + 1].y + e * c[i + 2].y + f * c[i + 3].y))});
        }
    }
    return v;
}

// A scan line at a time, sampling at pixel centres.
Rects polygon_rects(const Point* p, const u32* counts, u32 n, bool winding) {
    Rects out;
    i32 top = INT32_MAX, bottom = INT32_MIN;
    for (u32 k = 0, at = 0; k < n; ++k)
        for (const u32 end = at + counts[k]; at < end; ++at) top = std::min(top, p[at].y), bottom = std::max(bottom, p[at].y);
    if (top >= bottom) return out;
    bottom = std::min(bottom, top + 32768);
    size_t before = 0;  // first rectangle of the line above
    for (i32 y = top; y < bottom; ++y) {
        std::vector<std::pair<double, int>> edges;  // where one crosses the line, and whether it goes down or up
        double yc = y + 0.5;
        const Point* v = p;
        for (u32 k = 0; k < n; v += counts[k++])
            for (u32 i = 0; i < counts[k]; ++i) {
                Point a = v[i], b = v[(i + 1) % counts[k]];
                if ((a.y <= yc) == (b.y <= yc)) continue;
                edges.push_back({a.x + (yc - a.y) * (b.x - a.x) / (b.y - a.y), a.y < b.y ? 1 : -1});
            }
        std::sort(edges.begin(), edges.end());
        Rects line;
        double from = 0;
        int in = 0;
        for (auto& [x, way] : edges) {
            const int was = in;
            in = winding ? in + way : !in;
            if (!was) from = x;
            if (in) continue;
            Rect r{static_cast<i32>(std::ceil(from - 0.5)), y, static_cast<i32>(std::ceil(x - 0.5)), y + 1};
            if (!r.empty()) line.push_back(r);
        }
        bool same = !line.empty() && out.size() - before == line.size();
        for (size_t i = 0; same && i < line.size(); ++i)
            same = out[before + i].left == line[i].left && out[before + i].right == line[i].right && out[before + i].bottom == y;
        if (same) {
            for (size_t i = before; i < out.size(); ++i) out[i].bottom = y + 1;
        } else {
            before = out.size();
            out.insert(out.end(), line.begin(), line.end());
        }
    }
    return out;
}

Rects polygon_rects(const std::vector<Point>& v) {
    const u32 n = static_cast<u32>(v.size());
    return polygon_rects(v.data(), &n, 1, false);
}

static void fill_polygon(Dc& d, const std::vector<Point>& v, u64 hbrush) {
    for (const Rect& r : polygon_rects(v)) fill_brush(d, r, hbrush);
}

static void stroke(Dc& d, const std::vector<Point>& v, bool closed, u32 px, i32 width) {
    size_t n = v.size();
    for (size_t i = 0; i + 1 < n + (closed && n > 2 ? 1 : 0); ++i) {
        Point a = v[i], b = v[(i + 1) % n];
        if (width <= 1) {
            draw_line(d, a.x, a.y, b.x, b.y, px);
            continue;
        }
        double len = std::hypot(b.x - a.x, b.y - a.y), h = width / 2.0;
        double nx = len ? (b.y - a.y) / len * h : h, ny = len ? (a.x - b.x) / len * h : 0;
        double ex = len ? (b.x - a.x) / len * h : 0, ey = len ? (b.y - a.y) / len * h : h;
        auto pt = [](double x, double y) { return Point{static_cast<i32>(std::lround(x)), static_cast<i32>(std::lround(y))}; };
        for (const Rect& r : polygon_rects({pt(a.x - ex + nx, a.y - ey + ny), pt(b.x + ex + nx, b.y + ey + ny),
                                            pt(b.x + ex - nx, b.y + ey - ny), pt(a.x - ex - nx, a.y - ey - ny)}))
            fill(d, r, px);
    }
}

std::vector<Point> ellipse_points(const Rect& r, i32 round_w, i32 round_h) {
    std::vector<Point> v;
    double rx = std::min(round_w, r.width()) / 2.0, ry = std::min(round_h, r.height()) / 2.0;
    if (rx <= 0 || ry <= 0) return {{r.left, r.top}, {r.right, r.top}, {r.right, r.bottom}, {r.left, r.bottom}};
    int steps = std::clamp(static_cast<int>((rx + ry) / 2), 6, 90);
    const double cx[4] = {r.right - rx, r.left + rx, r.left + rx, r.right - rx};
    const double cy[4] = {r.bottom - ry, r.bottom - ry, r.top + ry, r.top + ry};
    for (int q = 0; q < 4; ++q)
        for (int i = 0; i <= steps; ++i) {
            double a = (q + double(i) / steps) * M_PI / 2;
            v.push_back({static_cast<i32>(std::lround(cx[q] + rx * std::cos(a))), static_cast<i32>(std::lround(cy[q] + ry * std::sin(a)))});
        }
    return v;
}

static u64 rounded(Dc& d, Rect r, i32 w, i32 h) {
    bool null = false;
    u32 px = pen_pixel(d, null);
    if (r.left > r.right) std::swap(r.left, r.right);
    if (r.top > r.bottom) std::swap(r.top, r.bottom);
    r = on_surface(d, r);
    if (w < 0) w = r.width();
    if (h < 0) h = r.height();
    fill_polygon(d, ellipse_points(r, w, h), *gp<u64>(d.user + dca::hbrush));
    if (!null) {
        i32 k = pen_width(d) / 2;
        Rect in{r.left + k, r.top + k, r.right - 1 - k, r.bottom - 1 - k};
        stroke(d, ellipse_points(in, w - 1, h - 1), true, px, pen_width(d));
    }
    return 1;
}

// NtGdiEllipse(hdc, l, t, r, b)
NTSYS(NtGdiEllipse) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    return rounded(*d, Rect{i32(c.arg32(1)), i32(c.arg32(2)), i32(c.arg32(3)), i32(c.arg32(4))}, -1, -1);
}

// NtGdiRoundRect(hdc, l, t, r, b, ellipse width, height)
NTSYS(NtGdiRoundRect) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    return rounded(*d, Rect{i32(c.arg32(1)), i32(c.arg32(2)), i32(c.arg32(3)), i32(c.arg32(4))},
                   std::abs(i32(c.arg32(5))), std::abs(i32(c.arg32(6))));
}

// NtGdiGradientFill(hdc, TRIVERTEX*, nVertex, mesh*, nMesh, mode): 0 across, 1 down, 2 triangles
NTSYS(NtGdiGradientFill) {
    auto d = dc_of(c.arg(0));
    u64 verts = c.arg(1), mesh = c.arg(3);
    u32 nv = c.arg32(2), nm = c.arg32(4), mode = c.arg32(5);
    if (!d || !verts || !mesh) return 0;
    struct V { i32 x, y; u16 r, g, b, a; };
    const V* v = gp<V>(verts);
    auto at = [](const V& a, const V& b, double t) {
        auto ch = [&](u16 p, u16 q) { return u32(std::clamp(p + (q - p) * t, 0.0, 65535.0)) >> 8; };
        return ch(a.r, b.r) << 16 | ch(a.g, b.g) << 8 | ch(a.b, b.b);
    };
    for (u32 m = 0; m < nm; ++m) {
        if (mode == 2) {
            const u32* t = gp<u32>(mesh) + m * 3;
            if (t[0] >= nv || t[1] >= nv || t[2] >= nv || !d->surface) return 0;
            const V &a = v[t[0]], &b = v[t[1]], &e = v[t[2]];
            double area = double(b.x - a.x) * (e.y - a.y) - double(e.x - a.x) * (b.y - a.y);
            if (!area) continue;
            for (const Rect& r : polygon_rects({{a.x, a.y}, {b.x, b.y}, {e.x, e.y}}))
                for (i32 y = r.top; y < r.bottom; ++y)
                    for (i32 x = r.left; x < r.right; ++x) {
                        double q = (double(x - a.x) * (e.y - a.y) - double(e.x - a.x) * (y - a.y)) / area;
                        double s = (double(b.x - a.x) * (y - a.y) - double(x - a.x) * (b.y - a.y)) / area;
                        auto ch = [&](u16 i, u16 j, u16 k) { return u32(std::clamp(i + (j - i) * q + (k - i) * s, 0.0, 65535.0)) >> 8; };
                        fill(*d, Rect{pixel_x(*d, x), y + d->org_y, pixel_x(*d, x) + 1, y + d->org_y + 1},
                             ch(a.r, b.r, e.r) << 16 | ch(a.g, b.g, e.g) << 8 | ch(a.b, b.b, e.b));
                    }
            continue;
        }
        const u32* g = gp<u32>(mesh) + m * 2;
        if (g[0] >= nv || g[1] >= nv) return 0;
        V a = v[g[0]], b = v[g[1]];
        if (mode == 0 ? a.x > b.x : a.y > b.y) std::swap(a, b);
        Rect r = on_surface(*d, Rect{std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)});
        if (mode == 0 && d->mirrored()) std::swap(a, b);
        i32 n = mode == 0 ? r.width() : r.height();
        for (i32 i = 0; i < n; ++i)
            fill(*d, mode == 0 ? Rect{r.left + i, r.top, r.left + i + 1, r.bottom} : Rect{r.left, r.top + i, r.right, r.top + i + 1},
                 at(a, b, double(i) / n));
    }
    return 1;
}

// NtGdiRectangle(hdc, l, t, r, b)
NTSYS(NtGdiRectangle) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    Rect r{static_cast<i32>(c.arg32(1)), static_cast<i32>(c.arg32(2)), static_cast<i32>(c.arg32(3)),
           static_cast<i32>(c.arg32(4))};
    r = on_surface(*d, r);
    bool pnull = false;
    u32 pen = pen_pixel(*d, pnull);
    i32 w = pnull ? 0 : pen_width(*d);
    fill_brush(*d, Rect{r.left + w, r.top + w, r.right - w, r.bottom - w}, *gp<u64>(d->user + dca::hbrush));
    if (!pnull) {
        fill(*d, Rect{r.left, r.top, r.right, r.top + w}, pen);
        fill(*d, Rect{r.left, r.bottom - w, r.right, r.bottom}, pen);
        fill(*d, Rect{r.left, r.top, r.left + w, r.bottom}, pen);
        fill(*d, Rect{r.right - w, r.top, r.right, r.bottom}, pen);
    }
    return 1;
}

// NtGdiLineTo(hdc, x, y)
NTSYS(NtGdiLineTo) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    i32 x = static_cast<i32>(c.arg32(1)), y = static_cast<i32>(c.arg32(2));
    i32 x0 = *gp<i32>(d->user + dca::ptlCurrent), y0 = *gp<i32>(d->user + dca::ptlCurrent + 4);
    bool null = false;
    u32 px = pen_pixel(*d, null);
    if (!null) draw_line(*d, pixel_x(*d, x0), d->org_y + y0, pixel_x(*d, x), d->org_y + y, px);
    *gp<i32>(d->user + dca::ptlCurrent) = x;
    *gp<i32>(d->user + dca::ptlCurrent + 4) = y;
    return 1;
}

// NtGdiPolyPolyDraw(hdc, POINT*, counts*, ncounts, type): 1 polygon, 2 polyline, 3 polybezier, 4 lineto, 6 a region (hdc: how it is filled)
NTSYS(NtGdiPolyPolyDraw) {
    if (c.arg32(4) == 6) return new_region(polygon_rects(gp<Point>(c.arg(1)), gp<u32>(c.arg(2)), c.arg32(3), c.arg32(0) == 2 /*WINDING*/));
    auto d = dc_of(c.arg(0));
    if (!d) return 0;
    u64 pts = c.arg(1), counts = c.arg(2);
    u32 nc = c.arg32(3), type = c.arg32(4);
    bool null = false;
    u32 px = pen_pixel(*d, null);
    u64 p = pts;
    for (u32 k = 0; k < nc; ++k) {
        u32 n = gp<u32>(counts)[k];
        std::vector<Point> v;
        for (u32 i = 0; i < n; ++i) v.push_back({pixel_x(*d, gp<i32>(p)[2 * i]), gp<i32>(p)[2 * i + 1] + d->org_y});
        if (type == 3) v = flatten_bezier(v);
        if (type == 1) fill_polygon(*d, v, *gp<u64>(d->user + dca::hbrush));
        if (!null) stroke(*d, v, type == 1, px, pen_width(*d));
        if (type == 4 && n) {
            *gp<i32>(d->user + dca::ptlCurrent) = gp<i32>(p)[2 * (n - 1)];
            *gp<i32>(d->user + dca::ptlCurrent + 4) = gp<i32>(p)[2 * (n - 1) + 1];
        }
        p += u64(n) * 8;
    }
    return 1;
}

// NtGdiGetPixel(hdc, x, y) / NtGdiSetPixel(hdc, x, y, color)
NTSYS(NtGdiGetPixel) {
    auto d = dc_of(c.arg(0));
    if (!d || !d->surface) return 0xFFFFFFFF;
    i32 x = pixel_x(*d, static_cast<i32>(c.arg32(1))), y = d->org_y + static_cast<i32>(c.arg32(2));
    if (clipped_out(*d, x, y)) return 0xFFFFFFFF;
    Bitmap* from = d->surface == screen() ? shown_screen() : d->surface.get();
    return to_colorref(from->row(y)[x]);
}

NTSYS(NtGdiSetPixel) {
    auto d = dc_of(c.arg(0));
    if (!d) return 0xFFFFFFFF;
    i32 x = pixel_x(*d, static_cast<i32>(c.arg32(1))), y = d->org_y + static_cast<i32>(c.arg32(2));
    fill(*d, Rect{x, y, x + 1, y + 1}, to_pixel(c.arg32(3) & 0xFFFFFF));
    return c.arg32(3) & 0xFFFFFF;
}

// NtGdiCreateCompatibleBitmap(hdc, cx, cy)
NTSYS(NtGdiCreateCompatibleBitmap) {
    i32 w = static_cast<i32>(c.arg32(1)), h = static_cast<i32>(c.arg32(2));
    if (w <= 0 || h <= 0) {
        w = h = 1;
    }
    if (!bitmap_fits(w, h)) return 0;
    auto d = dc_of(c.arg(0));
    // Compatible with a DIB section is another one, which programs count on to get at the pixels.
    if (d && d->memory && d->surface && d->surface->dib_bits) {
        auto dib = dib_like(*d->surface, w, h);
        return dib ? gdi_insert(dib) : 0;
    }
    auto b = std::make_shared<Bitmap>();
    b->width = w;
    b->height = h;
    b->bpp = (d && d->memory && d->surface && d->surface->bpp == 1) ? 1 : 32;
    b->pixels = Pixels(size_t(w) * h);
    return gdi_insert(b);
}

// NtGdiExtGetObjectW(h, size, buffer) -> bytes
NTSYS(NtGdiExtGetObjectW) {
    auto o = gdi_get(c.arg(0));
    if (!o) return 0;
    i32 size = static_cast<i32>(c.arg32(1));
    u64 buf = c.arg(2);
    switch (o->type) {
    case GDI_BITMAP: {
        auto b = std::static_pointer_cast<Bitmap>(o);
        if (!buf) return 0x20;
        u8 tmp[0x20] = {};
        *reinterpret_cast<i32*>(tmp + 4) = b->width;
        *reinterpret_cast<i32*>(tmp + 8) = b->height;
        *reinterpret_cast<i32*>(tmp + 12) = ((b->width * b->bpp + 15) / 16) * 2;
        *reinterpret_cast<u16*>(tmp + 16) = 1;
        *reinterpret_cast<u16*>(tmp + 18) = b->bpp;
        *reinterpret_cast<u64*>(tmp + 24) = b->dib_bits;
        if (b->dib_bits && size >= 0x68) {  // DIBSECTION: the BITMAPINFOHEADER and more
            u8 dib[0x68] = {};
            *reinterpret_cast<i32*>(tmp + 12) = static_cast<i32>(b->dib_stride);
            std::memcpy(dib, tmp, 0x20);
            auto put = [&](int at, u32 v) { std::memcpy(dib + at, &v, 4); };
            put(0x20, 40);
            put(0x24, static_cast<u32>(b->width));
            put(0x28, static_cast<u32>(b->height));  // positive from the top down, too
            put(0x2c, 1 | (u32(b->bpp) << 16));
            put(0x30, b->compression);
            put(0x34, b->dib_stride * static_cast<u32>(b->height));
            std::memcpy(dib + 0x38, b->per_meter, sizeof b->per_meter);
            if (b->bpp <= 8) put(0x40, 1u << b->bpp);  // all of them, however many the program gave
            if (b->compression) std::memcpy(dib + 0x48, b->masks, sizeof b->masks);  // without: zeros
            std::memcpy(dib + 0x58, &b->section, 8);
            put(0x60, b->section_offset);
            std::memcpy(gp<void>(buf), dib, 0x68);
            return 0x68;
        }
        if (b->dib_stride) *reinterpret_cast<i32*>(tmp + 12) = static_cast<i32>(b->dib_stride);
        if (size < 0x20) return 0;
        std::memcpy(gp<void>(buf), tmp, 0x20);
        return 0x20;
    }
    case GDI_FONT: {
        auto f = std::static_pointer_cast<Font>(o);
        if (!buf) return 0x5c;
        u8 tmp[0x5c] = {};
        *reinterpret_cast<i32*>(tmp) = f->height;
        *reinterpret_cast<i32*>(tmp + 4) = f->width;
        *reinterpret_cast<i32*>(tmp + 0x10) = f->weight;
        tmp[0x14] = f->italic; tmp[0x15] = f->underline; tmp[0x16] = f->strikeout; tmp[0x17] = f->charset;
        std::memcpy(tmp + 0x1c, f->face.data(), std::min<size_t>(f->face.size(), 31) * 2);
        i32 n = std::min(size, 0x5c);
        std::memcpy(gp<void>(buf), tmp, n);
        return n;
    }
    case GDI_BRUSH: {
        auto b = std::static_pointer_cast<Brush>(o);
        if (!buf) return 0x10;
        u8 tmp[0x10] = {};
        *reinterpret_cast<u32*>(tmp) = b->style;
        *reinterpret_cast<u32*>(tmp + 4) = b->color;
        i32 n = std::min(size, 0x10);
        std::memcpy(gp<void>(buf), tmp, n);
        return n;
    }
    case GDI_PEN: {
        auto p = std::static_pointer_cast<Pen>(o);
        if (!buf) return 0x10;
        u8 tmp[0x10] = {};
        *reinterpret_cast<u32*>(tmp) = p->style;
        *reinterpret_cast<i32*>(tmp + 4) = p->width;
        *reinterpret_cast<u32*>(tmp + 12) = p->color;
        i32 n = std::min(size, 0x10);
        std::memcpy(gp<void>(buf), tmp, n);
        return n;
    }
    default: return 0;
    }
}

}  // namespace pn::win32k
