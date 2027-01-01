// Device-independent bitmaps: DIB sections, conversion to and from them; pattern brushes and
// pens; and the blits that are not plain raster operations.
#include <cstring>
#include <utility>

#include <unistd.h>

#include "../image.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../object.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "blend.hpp"
#include "draw.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

// What a BITMAPINFO says.
struct Dib {
    i32 width = 0, height = 0;
    bool bottom_up = true;
    u32 bpp = 0, compression = 0, stride = 0;
    u64 colors = 0;  // the colour table
    u32 ncolors = 0, color_size = 4;
    u32 masks[3] = {0x7C00, 0x3E0, 0x1F};
    i32 per_meter[2] = {};
    std::vector<u32> palette;  // as pixels
};

bool parse(u64 info, u32 usage, Dib& d) {
    if (!info) return false;
    u32 size = *gp<u32>(info);
    if (size == 12) {  // BITMAPCOREHEADER
        d.width = *gp<u16>(info + 4);
        d.height = *gp<u16>(info + 6);
        d.bpp = *gp<u16>(info + 10);
        d.color_size = 3;
        d.colors = info + 12;
        d.ncolors = d.bpp <= 8 ? 1u << d.bpp : 0;
    } else if (size >= 40) {
        d.width = *gp<i32>(info + 4);
        d.height = *gp<i32>(info + 8);
        d.bpp = *gp<u16>(info + 14);
        d.compression = *gp<u32>(info + 16);
        std::memcpy(d.per_meter, gp<void>(info + 24), sizeof d.per_meter);
        d.colors = info + size;
        if (d.compression == 3) {  // BI_BITFIELDS
            std::memcpy(d.masks, gp<void>(info + 40), 12);
            if (size == 40) d.colors += 12;
        } else if (d.bpp == 32 || d.bpp == 24) {
            d.masks[0] = 0xFF0000;
            d.masks[1] = 0xFF00;
            d.masks[2] = 0xFF;
        }
        u32 used = *gp<u32>(info + 32);
        d.ncolors = d.bpp <= 8 ? (used && used <= (1u << d.bpp) ? used : 1u << d.bpp) : 0;
    } else {
        return false;
    }
    if (d.height < 0) {
        d.height = -d.height;
        d.bottom_up = false;
    }
    if (d.width <= 0 || d.height < 0 || d.width > 0x100000 || d.height > 0x100000 || !d.bpp) return false;
    if (u64(d.width) * u64(d.height) > u64(32768) * 32768) return false;
    d.stride = (u32(d.width) * d.bpp + 31) / 32 * 4;
    for (u32 i = 0; i < d.ncolors; ++i) {
        u32 px;
        if (usage == 1) {  // DIB_PAL_COLORS: indices into the DC's palette, which is the default one
            auto pal = gdi_get_as<Palette>(stock_object(15), GDI_PALETTE);
            u16 k = gp<u16>(d.colors)[i];
            px = pal && k < pal->entries.size() ? to_pixel(pal->entries[k]) : 0;
        } else {
            const u8* q = gp<u8>(d.colors + u64(i) * d.color_size);
            px = q[0] | q[1] << 8 | q[2] << 16;
        }
        d.palette.push_back(px);
    }
    return true;
}

u32 channel(u32 v, u32 mask) {
    if (!mask) return 0;
    int low = __builtin_ctz(mask), bits = 32 - __builtin_clz(mask) - low;
    v = (v & mask) >> low;
    if (bits >= 8) return v >> (bits - 8) & 0xFF;
    return v * 255 / ((1u << bits) - 1);
}
u32 to_channel(u32 v, u32 mask) {
    if (!mask) return 0;
    int low = __builtin_ctz(mask), bits = 32 - __builtin_clz(mask) - low;
    return (bits >= 8 ? v << (bits - 8) : v >> (8 - bits)) << low & mask;
}

// One row of a DIB to pixels, and back.
void read_row(const u8* r, i32 w, u32 bpp, const std::vector<u32>& pal, const u32* masks, u32* out) {
    if (w <= 0) return;
    auto color = [&](u32 i) { return i < pal.size() ? pal[i] : 0; };
    bool plain = masks[0] == 0xFF0000 && masks[1] == 0xFF00 && masks[2] == 0xFF;
    switch (bpp) {
    case 1:
        for (i32 x = 0; x < w; ++x) out[x] = color(r[x >> 3] >> (7 - (x & 7)) & 1);
        break;
    case 4:
        for (i32 x = 0; x < w; ++x) out[x] = color(x & 1 ? r[x >> 1] & 15 : r[x >> 1] >> 4);
        break;
    case 8:
        for (i32 x = 0; x < w; ++x) out[x] = color(r[x]);
        break;
    case 16:
        for (i32 x = 0; x < w; ++x) {
            u32 v = r[2 * x] | r[2 * x + 1] << 8;
            out[x] = channel(v, masks[0]) << 16 | channel(v, masks[1]) << 8 | channel(v, masks[2]);
        }
        break;
    case 24:
        for (i32 x = 0; x < w; ++x) out[x] = r[3 * x] | r[3 * x + 1] << 8 | r[3 * x + 2] << 16;
        break;
    case 32:
        if (plain) {
            std::memcpy(out, r, size_t(w) * 4);
        } else {
            for (i32 x = 0; x < w; ++x) {
                u32 v;
                std::memcpy(&v, r + 4 * x, 4);
                out[x] = channel(v, masks[0]) << 16 | channel(v, masks[1]) << 8 | channel(v, masks[2]);
            }
        }
        break;
    default:
        std::memset(out, 0, size_t(w) * 4);
        break;
    }
}

u32 nearest(const std::vector<u32>& pal, u32 px) {
    u32 best = 0, dist = ~0u;
    for (u32 i = 0; i < pal.size(); ++i) {
        i32 r = i32(pal[i] >> 16 & 255) - i32(px >> 16 & 255), g = i32(pal[i] >> 8 & 255) - i32(px >> 8 & 255),
            b = i32(pal[i] & 255) - i32(px & 255);
        u32 e = static_cast<u32>(r * r + g * g + b * b);
        if (e < dist) {
            dist = e;
            best = i;
            if (!e) break;
        }
    }
    return best;
}

void write_row(u8* r, i32 w, u32 bpp, const std::vector<u32>& pal, const u32* masks, const u32* in) {
    if (w <= 0) return;
    bool plain = masks[0] == 0xFF0000 && masks[1] == 0xFF00 && masks[2] == 0xFF;
    if (bpp == 32) {
        if (plain) {
            std::memcpy(r, in, size_t(w) * 4);
        } else {
            for (i32 x = 0; x < w; ++x) {
                u32 v = in[x];
                v = to_channel(v >> 16 & 255, masks[0]) | to_channel(v >> 8 & 255, masks[1]) | to_channel(v & 255, masks[2]);
                std::memcpy(r + 4 * x, &v, 4);
            }
        }
        return;
    }
    if (bpp == 24) {
        for (i32 x = 0; x < w; ++x) {
            u32 v = in[x];
            r[3 * x] = static_cast<u8>(v);
            r[3 * x + 1] = static_cast<u8>(v >> 8);
            r[3 * x + 2] = static_cast<u8>(v >> 16);
        }
        return;
    }
    if (bpp == 16) {
        for (i32 x = 0; x < w; ++x) {
            u32 v = in[x];
            u32 p = to_channel(v >> 16 & 255, masks[0]) | to_channel(v >> 8 & 255, masks[1]) | to_channel(v & 255, masks[2]);
            r[2 * x] = static_cast<u8>(p);
            r[2 * x + 1] = static_cast<u8>(p >> 8);
        }
        return;
    }
    u32 last = 0, index = pal.empty() ? 0 : nearest(pal, 0);
    auto find = [&](u32 px) {
        px &= 0xFFFFFF;
        if (px != last) {
            last = px;
            index = nearest(pal, px);
        }
        return index;
    };
    switch (bpp) {
    case 1:
        for (i32 x = 0; x < w; ++x) {
            u8 bit = static_cast<u8>(0x80 >> (x & 7));
            r[x >> 3] = static_cast<u8>(find(in[x]) ? r[x >> 3] | bit : r[x >> 3] & ~bit);
        }
        break;
    case 4:
        for (i32 x = 0; x < w; ++x)
            r[x >> 1] = static_cast<u8>(x & 1 ? (r[x >> 1] & 0xF0) | (find(in[x]) & 15) : (r[x >> 1] & 15) | find(in[x]) << 4);
        break;
    case 8:
        for (i32 x = 0; x < w; ++x) r[x] = static_cast<u8>(find(in[x]));
        break;
    }
}

// Run-length encoded bits, unpacked to 8 bits a pixel, bottom-up.
std::vector<u8> unpack_rle(const Dib& d, const u8* p, size_t size) {
    std::vector<u8> out(size_t(d.width) * d.height, 0);
    i32 x = 0, y = 0;
    size_t i = 0;
    auto put = [&](u8 v) {
        if (x < d.width && y < d.height) out[size_t(y) * d.width + x] = v;
        ++x;
    };
    bool four = d.bpp == 4;
    while (i + 1 < size) {
        u8 n = p[i], v = p[i + 1];
        i += 2;
        if (n) {
            for (int k = 0; k < n; ++k) put(four ? (k & 1 ? v & 15 : v >> 4) : v);
        } else if (v == 0) {
            x = 0;
            ++y;
        } else if (v == 1) {
            break;
        } else if (v == 2) {
            if (i + 1 >= size) break;
            x += p[i];
            y += p[i + 1];
            i += 2;
        } else {
            size_t bytes = four ? (v + 1) / 2 : v;
            if (i + bytes > size) break;
            for (int k = 0; k < v; ++k) put(four ? (k & 1 ? p[i + k / 2] & 15 : p[i + k / 2] >> 4) : p[i + k]);
            i += (bytes + 1) & ~size_t(1);
        }
    }
    return out;
}

std::shared_ptr<Bitmap> decode(const Dib& d, u64 bits, i32 rows, u32 bytes) {
    auto b = std::make_shared<Bitmap>();
    b->width = d.width;
    b->height = rows;
    b->bpp = static_cast<u16>(d.bpp);
    b->pixels = Pixels(size_t(d.width) * rows);
    if (!bits) return b;
    if (d.compression == 1 || d.compression == 2) {
        std::vector<u8> raw = unpack_rle(d, gp<u8>(bits), bytes ? bytes : ~0u);
        for (i32 y = 0; y < rows; ++y)
            read_row(raw.data() + size_t(rows - 1 - y) * d.width, d.width, 8, d.palette, d.masks, b->row(y));
        return b;
    }
    for (i32 y = 0; y < rows; ++y)
        read_row(gp<u8>(bits + u64(d.bottom_up ? rows - 1 - y : y) * d.stride), d.width, d.bpp, d.palette, d.masks, b->row(y));
    return b;
}

// A memory DC around a bitmap, for one blit; not in the handle table.
void around(Dc& d, const std::shared_ptr<Bitmap>& b) {
    d.surface = b;
    d.memory = true;
    d.clips.push_back(Rect{0, 0, b->width, b->height});
}

}  // namespace

std::shared_ptr<Bitmap> dib_decode(u64 info, u64 bits, u32 usage, i32 rows) {
    Dib d;
    if (!parse(info, usage, d) || d.compression > 3) return nullptr;
    return decode(d, bits, rows < 0 ? d.height : std::min(rows, d.height), 0);
}

void Bitmap::load() {
    for (i32 y = 0; y < height; ++y)
        read_row(dib_row(y), width, bpp, colors, masks, pixels.data() + size_t(y) * width);
}

void Bitmap::store(i32 top, i32 bottom) {
    std::vector<u16> old(keeps ? size_t(width) : 0);
    for (i32 y = std::max(top, 0); y < std::min(bottom, height); ++y) {
        u16* row = reinterpret_cast<u16*>(dib_row(y));
        if (keeps) std::memcpy(old.data(), row, old.size() * 2);
        write_row(dib_row(y), width, bpp, colors, masks, pixels.data() + size_t(y) * width);
        for (size_t x = 0; x < old.size(); ++x)
            if (row[x] == (old[x] & 0x7FFF)) row[x] = old[x];
    }
}

namespace {
// A bitmap that has its pixels in the program's memory.
struct DibBitmap : Bitmap {
    u64 view = 0;  // of the program's section, if that is where the pixels are
    ~DibBitmap() override {
        u64 b = dib_bits, z = 0;
        if (view) AddressSpace::get().unmap_view(view);
        else AddressSpace::get().free(b, z, MEM_RELEASE);
    }
};
}  // namespace

std::shared_ptr<Bitmap> dib_like(const Bitmap& from, i32 width, i32 height) {
    u64 stride = (u64(width) * from.bpp + 31) / 32 * 4, size = stride * height, base = 0;
    if (!nt_success(AddressSpace::get().allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))) return nullptr;
    auto b = std::make_shared<DibBitmap>();
    b->width = width;
    b->height = height;
    b->bpp = from.bpp;
    b->dib_bits = base;
    b->dib_stride = static_cast<u32>(stride);
    b->bottom_up = true;
    b->colors = from.colors;
    std::memcpy(b->masks, from.masks, sizeof b->masks);
    b->compression = from.compression;
    b->shadow = from.shadow;
    if (b->shadow) b->pixels = Pixels(size_t(width) * height);
    return b;
}

// NtGdiCreateDIBSection(hdc, hSection, offset, BITMAPINFO*, usage, cjHeader, fl, colorspace, void** bits)
NTSYS(NtGdiCreateDIBSection) {
    Dib d;
    if (!parse(c.arg(3), c.arg32(4), d) || !d.height || (d.compression != 0 && d.compression != 3)) return 0;
    if (u64 out = c.arg(8)) *gp<u64>(out) = 0;
    u64 size = u64(d.stride) * d.height, base = 0;
    auto b = std::make_shared<DibBitmap>();
    if (c.arg(1)) {
        NTSTATUS s;
        auto sec = ref_as<Section>(c.arg(1), pn::ObjType::Section, s);
        u64 offset = c.arg32(2), from = align_down(offset, kAllocationGranularity);
        if (!sec || sec->image || offset > sec->size || size > sec->size - offset) return 0;
        if (!nt_success(AddressSpace::get().map_view(b->view, offset - from + size, MEM_MAPPED, PAGE_READWRITE, sec->fd,
                                                     sec->fd_base + from, true, sec)))
            return 0;
        base = b->view + (offset - from);
        b->section = c.arg(1);
        b->section_offset = static_cast<u32>(offset);
    } else if (!nt_success(AddressSpace::get().allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))) {
        return 0;
    }
    b->width = d.width;
    b->height = d.height;
    b->bpp = static_cast<u16>(d.bpp);
    b->dib_bits = base;
    b->dib_stride = d.stride;
    b->bottom_up = d.bottom_up;
    b->colors = d.palette;
    std::memcpy(b->masks, d.masks, sizeof b->masks);
    b->compression = d.compression;
    std::memcpy(b->per_meter, d.per_meter, sizeof b->per_meter);
    b->shadow = !(d.bpp == 32 && d.masks[0] == 0xFF0000 && d.masks[1] == 0xFF00 && d.masks[2] == 0xFF);
    if (b->shadow) b->pixels = Pixels(size_t(d.width) * d.height);
    if (u64 out = c.arg(8)) *gp<u64>(out) = base;
    return gdi_insert(b);
}

// Bitmaps whose pixels are in a section and whose handle works in every process: a visual style's
// pictures. The section's memory has to be the session's, which named sections' is.
namespace {
struct SessionDib {
    u64 handle, bits;
    i32 width, height;
    u32 bpp, stride, masks[3], compression;
    bool bottom_up;
    svector<u32> colors;
};
struct SessionDibs {
    smap<u32, SessionDib> all;
    u32 next = 0xC000;
};
SessionDibs& session_dibs() { return shared_state<SessionDibs>(SLOT_SESSION_DIBS); }
}  // namespace

void session_dib(u64 h) {
    thread_local bool busy = false;
    static std::mutex mu;
    static std::map<u32, u64> known;
    if (busy) return;
    {
        std::lock_guard lk(mu);
        auto it = known.find(h & 0xFFFF);
        if (it != known.end() && it->second == (h & 0xFFFFFFFF)) return;
    }
    auto& t = session_dibs();
    auto it = t.all.find(h & 0xFFFF);
    if (it == t.all.end() || it->second.handle != (h & 0xFFFFFFFF)) return;
    const SessionDib& d = it->second;
    auto b = std::make_shared<Bitmap>();
    b->width = d.width;
    b->height = d.height;
    b->bpp = static_cast<u16>(d.bpp);
    b->dib_bits = d.bits;
    b->dib_stride = d.stride;
    b->bottom_up = d.bottom_up;
    b->colors.assign(d.colors.begin(), d.colors.end());
    std::memcpy(b->masks, d.masks, sizeof b->masks);
    b->compression = d.compression;
    b->shadow = !(d.bpp == 32 && d.masks[0] == 0xFF0000 && d.masks[1] == 0xFF00 && d.masks[2] == 0xFF);
    if (b->shadow) b->pixels = Pixels(size_t(d.width) * d.height);
    busy = true;
    gdi_adopt(b, d.handle);
    busy = false;
    std::lock_guard lk(mu);
    known[h & 0xFFFF] = d.handle;
}

// NtGdiCreateSessionMappedDIBSection(hdc, hSection, offset, BITMAPINFO*, usage, cjHeader, fl, colorspace)
NTSYS(NtGdiCreateSessionMappedDIBSection) {
    Dib d;
    if (!parse(c.arg(3), c.arg32(4), d) || !d.height || (d.compression != 0 && d.compression != 3)) return 0;
    NTSTATUS s;
    auto sec = ref_as<Section>(c.arg(1), pn::ObjType::Section, s);
    if (!sec) return 0;
    u64 at = c.arg32(2), size = u64(d.stride) * d.height;
    if (size > sec->size || at > sec->size - size) return 0;
    auto& t = session_dibs();
    if (t.next >= 0x10000) return 0;
    u64 bits;
    if (sec->cell && sec->cell->mem) {
        bits = sec->cell->mem + at;
        ke::Guard g;
        ++sec->cell->in_flight;  // for as long as the session lives
    } else {
        bits = shm_alloc(size);
        if (pread(sec->fd, gp<void>(bits), size, static_cast<off_t>(sec->fd_base + at)) != static_cast<ssize_t>(size)) {
            shm_free(bits);
            return 0;
        }
    }
    u32 i = t.next++;
    SessionDib e{};
    e.handle = i | u64(0x100 | GDI_BITMAP) << 16;
    e.bits = bits;
    e.width = d.width;
    e.height = d.height;
    e.bpp = d.bpp;
    e.stride = d.stride;
    e.bottom_up = d.bottom_up;
    std::memcpy(e.masks, d.masks, sizeof e.masks);
    e.compression = d.compression;
    e.colors.assign(d.palette.begin(), d.palette.end());
    u64 h = e.handle;
    t.all.emplace(i, std::move(e));
    PN_TRACE("    session bitmap %llx: %dx%d, %u bits, %s", (unsigned long long)h, d.width, d.height, d.bpp,
             sec->cell ? "in its section" : "copied");
    return h;
}
NTSYS(NtGdiSetBitmapAttributes) { return c.arg(0); }
NTSYS(NtGdiClearBitmapAttributes) { return c.arg(0); }

// NtGdiCreateDIBitmapInternal(hdc, cx, cy, fInit, bits, BITMAPINFO*, usage, cjInfo, cjBits, f, xform)
NTSYS(NtGdiCreateDIBitmapInternal) {
    i32 w = i32(c.arg32(1)), h = i32(c.arg32(2));
    std::shared_ptr<Bitmap> b;
    if ((c.arg32(3) & 4 /*CBM_INIT*/) && c.arg(4) && c.arg(5)) {
        Dib d;
        if (parse(c.arg(5), c.arg32(6), d)) b = decode(d, c.arg(4), d.height, c.arg32(8));
    }
    if (!b) {
        h = std::abs(h);
        if (!bitmap_fits(w, h)) return 0;
        b = std::make_shared<Bitmap>();
        b->width = w;
        b->height = h;
        b->pixels = Pixels(size_t(w) * h);
    }
    b->bpp = 32;
    return gdi_insert(b);
}

// NtGdiSetDIBitsToDeviceInternal(hdc, x, y, cx, cy, xSrc, ySrc, start, scans, bits, info, usage, cjBits, ...)
NTSYS(NtGdiSetDIBitsToDeviceInternal) {
    auto d = dc_get(c.arg(0));
    Dib f;
    if (!d || !parse(c.arg(10), c.arg32(11), f)) return 0;
    i32 start = i32(c.arg32(7)), scans = std::min(i32(c.arg32(8)), f.height);
    auto b = decode(f, c.arg(9), scans, c.arg32(12));
    Dc src;
    around(src, b);
    i32 cx = i32(c.arg32(3)), cy = i32(c.arg32(4));
    // ySrc counts from the bottom of a bottom-up image; `start` is the first line given.
    i32 top = f.bottom_up ? f.height - i32(c.arg32(6)) - cy : i32(c.arg32(6));
    i32 have = f.bottom_up ? f.height - start - scans : start;
    blit(*d, i32(c.arg32(1)), i32(c.arg32(2)), cx, cy, &src, i32(c.arg32(5)), top - have, cx, cy, 0xCC0020);
    return static_cast<u64>(scans);
}

// NtGdiStretchDIBitsInternal(hdc, x, y, cx, cy, xs, ys, cxs, cys, bits, info, usage, rop, cjInfo, cjBits, xform)
NTSYS(NtGdiStretchDIBitsInternal) {
    auto d = dc_get(c.arg(0));
    Dib f;
    if (!d || !parse(c.arg(10), c.arg32(11), f)) return 0;
    i32 cys = i32(c.arg32(8)), ys = i32(c.arg32(6));
    auto b = decode(f, c.arg(9), f.height, c.arg32(14));
    Dc src;
    around(src, b);
    if (f.bottom_up && cys > 0) ys = f.height - ys - cys;
    blit(*d, i32(c.arg32(1)), i32(c.arg32(2)), i32(c.arg32(3)), i32(c.arg32(4)), &src, i32(c.arg32(5)), ys,
         i32(c.arg32(7)), cys, c.arg32(12));
    return static_cast<u64>(f.height);
}

// NtGdiGetDIBitsInternal(hdc, hbm, start, scans, bits, info, usage, cjBits, cjInfo) -> scans
NTSYS(NtGdiGetDIBitsInternal) {
    auto b = gdi_get_as<Bitmap>(c.arg(1), GDI_BITMAP);
    u64 info = c.arg(5), bits = c.arg(4);
    if (!b || !info || *gp<u32>(info) < 40) return 0;
    if (*gp<u16>(info + 14) == 0) {  // just asks what there is
        *gp<i32>(info + 4) = b->width;
        *gp<i32>(info + 8) = b->height;
        *gp<u16>(info + 12) = 1;
        *gp<u16>(info + 14) = b->bpp;
        *gp<u32>(info + 16) = b->bpp == 16 || b->bpp == 32 ? 3 : 0;  // BI_BITFIELDS
        *gp<u32>(info + 20) = (u32(b->width) * b->bpp + 31) / 32 * 4 * u32(b->height);
        for (u64 at = 24; at < 40; at += 4) *gp<u32>(info + at) = 0;
        return static_cast<u64>(b->height);
    }
    if (*gp<u32>(info + 16) == 3) {  // the masks too are ours to give
        bool small = *gp<u16>(info + 14) == 16;
        const u32 masks[3] = {small ? 0x7C00u : 0xFF0000u, small ? 0x3E0u : 0xFF00u, small ? 0x1Fu : 0xFFu};
        std::memcpy(gp<void>(info + 40), masks, sizeof masks);
    }
    Dib d;
    if (!parse(info, 0, d)) return 0;
    if (b->shadow) b->load();
    if (d.bpp <= 8) {  // the colour table is ours to give
        std::vector<u32> pal = b->colors;
        if (b->bpp != d.bpp || pal.empty()) {
            pal.assign(1u << d.bpp, 0);
            if (d.bpp == 1) pal[1] = 0xFFFFFF;
            else if (d.bpp == 4) {
                static const u32 vga[16] = {0, 0x800000, 0x8000, 0x808000, 0x80, 0x800080, 0x8080, 0xC0C0C0,
                                            0x808080, 0xFF0000, 0xFF00, 0xFFFF00, 0xFF, 0xFF00FF, 0xFFFF, 0xFFFFFF};
                pal.assign(vga, vga + 16);
            } else {
                for (u32 i = 0; i < 256; ++i) pal[i] = i < 216 ? (i / 36 * 51) << 16 | (i / 6 % 6 * 51) << 8 | (i % 6 * 51) : (i - 216) * 6 * 0x10101;
            }
        }
        for (u32 i = 0; i < pal.size() && i < (1u << d.bpp); ++i) {
            if (c.arg32(6) == 1) gp<u16>(d.colors)[i] = static_cast<u16>(i);
            else gp<u32>(d.colors)[i] = pal[i] & 0xFFFFFF;
        }
        d.palette = pal;
    }
    *gp<u32>(info + 20) = d.stride * u32(d.height);
    u32 start = c.arg32(2), scans = c.arg32(3), n = 0;
    if (!bits) return static_cast<u64>(b->height);
    // No more than the program says it has room for, whatever it asks for: its heap comes behind that.
    const u32 room = static_cast<u32>(d.height) > start ? static_cast<u32>(d.height) - start : 0;
    scans = std::min(scans, room);
    if (const u32 most = c.arg32(7); most && d.stride) scans = std::min(scans, most / d.stride);
    std::vector<u32> line(static_cast<size_t>(std::max(d.width, b->width)), 0);
    for (; n < scans && start + n < static_cast<u32>(b->height); ++n) {
        i32 y = d.bottom_up ? b->height - 1 - i32(start + n) : i32(start + n);
        std::memcpy(line.data(), b->row(y), size_t(b->width) * 4);
        write_row(gp<u8>(bits + u64(n) * d.stride), d.width, d.bpp, d.palette, d.masks, line.data());
    }
    return n;
}

// NtGdiGetBitmapBits(hbm, size, buffer) and NtGdiSetBitmapBits: rows from the top, padded to 16 bits. A size that ends within a row
// is as good: GDI+ writes one pixel, to see from where it lands in memory which way up a DIB section is.
static u64 raw_bits(Call& c, bool set) {
    auto b = gdi_get_as<Bitmap>(c.arg(0), GDI_BITMAP);
    if (!b) return 0;
    u32 stride = (u32(b->width) * b->bpp + 15) / 16 * 2, size = stride * u32(b->height);
    u64 p = c.arg(2);
    if (!p) return size;
    static const std::vector<u32> two = {0, 0xFFFFFF};
    static constexpr u32 k555[3] = {0x7C00, 0x3E0, 0x1F}, k888[3] = {0xFF0000, 0xFF00, 0xFF};
    std::vector<u8> line(stride);
    u32 n = std::min(size, c.arg32(1));
    const u32* masks = b->bpp == 16 ? k555 : k888;
    const auto& pal = b->bpp == 1 && b->colors.empty() ? two : b->colors;
    for (u32 at = 0; at < n; at += stride) {
        const i32 y = i32(at / stride);
        const u32 k = std::min(stride, n - at);
        u8* raw = b->dib_bits ? b->dib_row(y) : line.data();  // a DIB section has them as they are
        if (!b->dib_bits && (!set || k < stride)) write_row(raw, b->width, b->bpp, pal, masks, b->row(y));
        if (set) std::memcpy(raw, gp<void>(p + at), k);
        else std::memcpy(gp<void>(p + at), raw, k);
        if (!b->dib_bits && set) read_row(raw, b->width, b->bpp, pal, masks, b->row(y));
    }
    return n;
}
NTSYS(NtGdiGetBitmapBits) { return raw_bits(c, false); }
NTSYS(NtGdiSetBitmapBits) { return raw_bits(c, true); }

// The screen has a palette for a program that has asked for a mode of 8 bits: the one it realized last. That one can change
// afterwards, with AnimatePalette. All others have a screen of 32 bits, where a palette does nothing.
static std::shared_ptr<Palette> g_realized;
bool has_palette() { return display().mode_bits == 8 && display().mode_pid == current_pid(); }
std::array<u32, 256> screen_palette() {
    std::array<u32, 256> out;
    for (u32 i = 0; i < 256; ++i) {
        const u32 v = g_realized && i < g_realized->entries.size() ? g_realized->entries[i] : g_realized ? 0 : i * 0x10101;
        out[i] = 0xFF000000 | (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF);
    }
    return out;
}

// NtGdiDoPalette(h, start, count, PALETTEENTRY*, what, inbound)
NTSYS(NtGdiDoPalette) {
    u32 start = c.arg32(1), n = c.arg32(2), what = c.arg32(4);
    u64 p = c.arg(3);
    auto swap = [](u32 v) { return (v & 0xFF00) | (v & 0xFF) << 16 | (v >> 16 & 0xFF); };
    if (what == 4 || what == 5) {  // a DC's DIB colour table, as RGBQUADs
        auto d = gdi_get_as<Dc>(c.arg(0), GDI_DC);
        if (!d || !d->surface || !p) return 0;
        auto& t = d->surface->colors;
        u32 k = 0;
        for (; k < n && start + k < t.size(); ++k) {
            if (what == 5) t[start + k] = gp<u32>(p)[k] & 0xFFFFFF;
            else gp<u32>(p)[k] = t[start + k];
        }
        return k;
    }
    (void)swap;
    auto pal = gdi_get_as<Palette>(what == 3 ? stock_object(15) : c.arg(0), GDI_PALETTE);
    if (what == 3 && has_palette() && g_realized) pal = g_realized;
    if (!pal) return 0;
    if (!p) return pal->entries.size();
    u32 k = 0;
    for (; k < n && start + k < pal->entries.size(); ++k) {
        if (what <= 1) pal->entries[start + k] = gp<u32>(p)[k];
        else gp<u32>(p)[k] = pal->entries[start + k];
    }
    return k;
}

// NtGdiCreatePaletteInternal(LOGPALETTE*, count)
NTSYS(NtGdiCreatePaletteInternal) {
    auto pal = std::make_shared<Palette>();
    u32 n = c.arg32(1);
    if (!c.arg(0) || !n || n > 1024) return 0;
    pal->entries.assign(gp<u32>(c.arg(0) + 4), gp<u32>(c.arg(0) + 4) + n);
    return gdi_insert(pal);
}

// NtGdiResizePalette(hpal, count): new entries are black
NTSYS(NtGdiResizePalette) {
    auto pal = gdi_get_as<Palette>(c.arg(0), GDI_PALETTE);
    const u32 n = c.arg32(1);
    if (!pal || !n || n > 1024) return 0;
    pal->entries.resize(n);
    return 1;
}

// NtGdiCreateHalftonePalette(hdc): the colours of the web, in place of the ones of the device
NTSYS(NtGdiCreateHalftonePalette) {
    auto pal = std::make_shared<Palette>();
    for (u32 i = 0; i < 216; ++i) pal->entries.push_back(i % 6 * 51 | (i / 6 % 6 * 51) << 8 | (i / 36 * 51) << 16);
    return gdi_insert(pal);
}

// NtUserSelectPalette(hdc, hpal, background) -> the palette before; NtUserRealizePalette(hdc)
NTSYS(NtGdiSetSystemPaletteUse) { return 1; }  // SYSPAL_STATIC, until now: no program shares the colours with another here
NTSYS(NtUserSelectPalette) {
    auto d = gdi_get_as<Dc>(c.arg(0), GDI_DC);
    if (!d || !gdi_get_as<Palette>(c.arg(1), GDI_PALETTE)) return 0;
    if (!has_palette()) return stock_object(15);
    const u64 before = std::exchange(d->palette, c.arg(1));
    return before ? before : stock_object(15);
}
NTSYS(NtUserRealizePalette) {
    if (!has_palette()) return 0;
    auto d = gdi_get_as<Dc>(c.arg(0), GDI_DC);
    auto pal = d ? gdi_get_as<Palette>(d->palette ? d->palette : stock_object(15), GDI_PALETTE) : nullptr;
    if (!pal) return static_cast<u64>(-1);
    return pal == std::exchange(g_realized, pal) ? 0 : pal->entries.size();
}

// ---- brushes and pens ---------------------------------------------------------------------

static u64 pattern_brush(std::shared_ptr<Bitmap> from) {
    if (!from) return 0;
    if (from->shadow) from->load();
    auto p = std::make_shared<Bitmap>();
    p->width = from->width;
    p->height = from->height;
    p->bpp = from->bpp;
    p->pixels = Pixels(size_t(p->width) * p->height);
    for (i32 y = 0; y < p->height; ++y) std::memcpy(p->pixels.data() + size_t(y) * p->width, from->row(y), size_t(p->width) * 4);
    auto b = std::make_shared<Brush>();
    b->style = 3;
    b->pattern = p;
    return gdi_insert(b);
}

// NtGdiCreatePatternBrushInternal(hbm, bPen, b8X8)
NTSYS(NtGdiCreatePatternBrushInternal) { return pattern_brush(gdi_get_as<Bitmap>(c.arg(0), GDI_BITMAP)); }

// NtGdiCreateDIBBrush(BITMAPINFO*, usage, size, b8X8, bPen, client)
NTSYS(NtGdiCreateDIBBrush) {
    Dib d;
    if (!parse(c.arg(0), c.arg32(1), d)) return 0;
    u64 bits = d.colors + u64(d.ncolors) * (c.arg32(1) == 1 ? 2 : d.color_size);
    auto b = decode(d, bits, d.height, 0);
    if (d.bpp == 1) b->bpp = 32;  // it has its own two colours
    return pattern_brush(b);
}

// NtGdiCreateHatchBrushInternal(style, color, bPen)
NTSYS(NtGdiCreateHatchBrushInternal) {
    auto b = std::make_shared<Brush>();
    b->style = 2;
    b->hatch = c.arg32(0);
    b->color = c.arg32(1) & 0xFFFFFF;
    return gdi_insert(b);
}

// NtGdiCreatePen(style, width, color, hbr)
NTSYS(NtGdiCreatePen) {
    auto p = std::make_shared<Pen>();
    p->style = c.arg32(0);
    p->width = std::max(i32(c.arg32(1)), 1);
    p->color = c.arg32(2) & 0xFFFFFF;
    return gdi_insert(p);
}

// NtGdiExtCreatePen(style, width, brush style, color, ..., bOldStylePen, hbrush)
NTSYS(NtGdiExtCreatePen) {
    auto p = std::make_shared<Pen>();
    p->style = c.arg32(2) == 1 ? 5 : c.arg32(0) & 0xF;
    p->width = std::max(i32(c.arg32(1)), 1);
    p->color = c.arg32(3) & 0xFFFFFF;
    return gdi_insert(p);
}

// ---- other blits --------------------------------------------------------------------------

static void alpha_row_op(u32* d, const u32* s, i32 n, u64 ctx) {
    alpha_blend_row(d, s, n, static_cast<u8>(ctx & 255), (ctx >> 8) != 0);
}

static void transparent_row_op(u32* d, const u32* s, i32 n, u64 ctx) {
    transparent_blit_row(d, s, n, static_cast<u32>(ctx));
}

// NtGdiAlphaBlend(hdc, x, y, cx, cy, hdcSrc, xs, ys, cxs, cys, BLENDFUNCTION, xform)
NTSYS(NtGdiAlphaBlend) {
    auto d = dc_get(c.arg(0)), s = dc_get(c.arg(5));
    if (!d || !s) return 0;
    u32 bf = c.arg32(10), sca = bf >> 16 & 255;
    bool per_pixel = bf >> 24 & 1;
    PixelOp op = [=](u32 p, u32 q) {
        u32 a = per_pixel ? div255_trunc((p >> 24) * sca) : sca, inv = 255 - a, out = 0;
        for (int sh = 0; sh < 32; sh += 8) {
            u32 v = div255_trunc((p >> sh & 255) * sca) + div255_round((q >> sh & 255) * inv);
            out |= std::min(v, 255u) << sh;
        }
        return out;
    };
    const u64 row_ctx = u64(sca) | (u64(per_pixel ? 1 : 0) << 8);
    blit(*d, i32(c.arg32(1)), i32(c.arg32(2)), i32(c.arg32(3)), i32(c.arg32(4)), s.get(), i32(c.arg32(6)), i32(c.arg32(7)),
         i32(c.arg32(8)), i32(c.arg32(9)), 0xCC0020, &op, alpha_row_op, row_ctx);
    return 1;
}

// NtGdiTransparentBlt(hdc, x, y, cx, cy, hdcSrc, xs, ys, cxs, cys, color)
NTSYS(NtGdiTransparentBlt) {
    auto d = dc_get(c.arg(0)), s = dc_get(c.arg(5));
    if (!d || !s) return 0;
    u32 key = to_pixel(c.arg32(10) & 0xFFFFFF);
    PixelOp op = [=](u32 p, u32 q) { return (p & 0xFFFFFF) == key ? q : p; };
    blit(*d, i32(c.arg32(1)), i32(c.arg32(2)), i32(c.arg32(3)), i32(c.arg32(4)), s.get(), i32(c.arg32(6)), i32(c.arg32(7)),
         i32(c.arg32(8)), i32(c.arg32(9)), 0xCC0020, &op, transparent_row_op, key);
    return 1;
}

// NtGdiMaskBlt(hdc, x, y, cx, cy, hdcSrc, xs, ys, hbmMask, xm, ym, rop4, crBack)
NTSYS(NtGdiMaskBlt) {
    auto d = dc_get(c.arg(0)), s = dc_get(c.arg(5));
    if (!d) return 0;
    i32 x = i32(c.arg32(1)), y = i32(c.arg32(2)), cx = i32(c.arg32(3)), cy = i32(c.arg32(4));
    i32 xs = i32(c.arg32(6)), ys = i32(c.arg32(7)), xm = i32(c.arg32(9)), ym = i32(c.arg32(10));
    u32 rop = c.arg32(11);
    auto mask = gdi_get_as<Bitmap>(c.arg(8), GDI_BITMAP);
    if (!mask) {
        blit(*d, x, y, cx, cy, s.get(), xs, ys, cx, cy, rop);
        return 1;
    }
    if (mask->shadow) mask->load();
    // Split the area by the mask, a run at a time.
    u32 fore = rop & 0xFFFFFF, back = (rop >> 8 & 0xFF0000);
    for (i32 j = 0; j < cy; ++j)
        for (i32 i = 0; i < cx;) {
            auto on = [&](i32 k) { return ym + j < mask->height && xm + k < mask->width && (mask->row(ym + j)[xm + k] & 0xFFFFFF); };
            bool v = on(i);
            i32 e = i + 1;
            while (e < cx && on(e) == v) ++e;
            u32 r = v ? fore : back;
            if ((r >> 16 & 255) != 0xAA) blit(*d, x + i, y + j, e - i, 1, s.get(), xs + i, ys + j, e - i, 1, r);
            i = e;
        }
    return 1;
}

}  // namespace pn::win32k
