// Font services: enumeration, metrics, character maps, table data, glyph bitmaps.
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../boot.hpp"
#include "../fs.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "draw.hpp"
#include "font.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

std::shared_ptr<FontInstance> font_of(Call& c) {
    auto d = dc_get(c.arg(0));
    return d ? dc_font(*d) : nullptr;
}

i32 px(i32 units, float scale) { return static_cast<i32>(std::lround(units * scale)); }

void write_string(u64 at, u32 chars, const std::u16string& s) {
    size_t n = std::min<size_t>(s.size(), chars - 1);
    std::memcpy(gp<void>(at), s.data(), n * 2);
    gp<char16_t>(at)[n] = 0;
}

u8 pitch_and_family(const FontFile& f) {
    u8 fam = 0x20;                                          // FF_SWISS
    if (f.panose[0] == 2 && f.panose[1] >= 2 && f.panose[1] <= 10) fam = 0x10;  // serifs: FF_ROMAN
    if (f.fixed) fam = 0x30;                                // FF_MODERN
    return static_cast<u8>((f.fixed ? 0 : 1) | 6 | fam);
}

// Scripts as EnumFontFamiliesEx names them. In its own language, a script is named in that
// language: a Japanese program looking for the fonts it can use looks for 日本語, not Japanese.
const char16_t* script_name(u8 charset) {
    const u32 lang = g_config.lcid & 0x3FF;  // the primary language, without the sort
    if (charset == 128 && lang == 0x11) return u"日本語";
    if (charset == 129 && lang == 0x12) return u"한글";
    if ((charset == 134 || charset == 136) && lang == 0x04) return u"中文";
    switch (charset) {
    case 0: return u"Western";
    case 2: return u"Symbol";
    case 128: return u"Japanese";
    case 129: return u"Hangul";
    case 134: return u"CHINESE_GB2312";
    case 136: return u"CHINESE_BIG5";
    case 161: return u"Greek";
    case 162: return u"Turkish";
    case 163: return u"Vietnamese";
    case 177: return u"Hebrew";
    case 178: return u"Arabic";
    case 186: return u"Baltic";
    case 204: return u"Cyrillic";
    case 222: return u"Thai";
    case 238: return u"Central European";
    }
    return u"Other";
}

// The code page a character set is read in.
u32 codepage_of(u8 charset) {
    switch (charset) {
    case 128: return 932;   // Japanese
    case 129: return 949;   // Hangul
    case 134: return 936;   // Chinese, simplified
    case 136: return 950;   // Chinese, traditional
    case 161: return 1253;  // Greek
    case 162: return 1254;  // Turkish
    case 163: return 1258;  // Vietnamese
    case 177: return 1255;  // Hebrew
    case 178: return 1256;  // Arabic
    case 186: return 1257;  // Baltic
    case 204: return 1251;  // Cyrillic
    case 222: return 874;   // Thai
    case 238: return 1250;  // Central European
    case 255: return g_config.oemcp;
    }
    return 1252;  // Western, and symbol
}

// The character set a font instance is in: the one it was asked for where the face covers it,
// else the one of the language programs run in, else the face's first. A program that converts
// its text by the answer (GetTextCharset and friends) must not be told Western for a Japanese
// face, or its Shift-JIS bytes are read one by one.
u8 charset_of(const FontInstance& f) {
    auto sets = font_charsets(*f.file);
    if (f.charset != 1 && std::find(sets.begin(), sets.end(), f.charset) != sets.end()) return f.charset;
    for (u8 cs : sets)
        if (codepage_of(cs) == g_config.acp) return cs;
    return sets[0];
}

// The character set a face is listed in when none was asked for: the one of the language
// programs run in, where the face covers it, else its first. Listed Western, a Japanese face
// is passed over by a program that takes only the fonts of its own script.
u8 charset_listed(const FontFile& f) {
    auto sets = font_charsets(f);
    for (u8 cs : sets)
        if (codepage_of(cs) == g_config.acp) return cs;
    return sets[0];
}

}  // namespace

void write_text_metrics(u64 t, const FontInstance& f) {
    std::memset(gp<void>(t), 0, 0x3C);
    *gp<i32>(t + 0x00) = f.ascent + f.descent;
    *gp<i32>(t + 0x04) = f.ascent;
    *gp<i32>(t + 0x08) = f.descent;
    *gp<i32>(t + 0x0c) = f.internal_leading;
    *gp<i32>(t + 0x10) = f.external_leading;
    *gp<i32>(t + 0x14) = f.ave_width;
    *gp<i32>(t + 0x18) = f.max_width;
    *gp<i32>(t + 0x1c) = f.weight;
    *gp<i32>(t + 0x24) = static_cast<i32>(system_dpi());
    *gp<i32>(t + 0x28) = static_cast<i32>(system_dpi());
    *gp<u16>(t + 0x2c) = f.file->symbol ? 0xF020 : 0x20;  // first, last, default, break
    *gp<u16>(t + 0x2e) = 0xFFFC;
    *gp<u16>(t + 0x30) = 0x1F;
    *gp<u16>(t + 0x32) = 0x20;
    *gp<u8>(t + 0x34) = f.italic ? 0xFF : 0;
    *gp<u8>(t + 0x35) = f.underline ? 0xFF : 0;
    *gp<u8>(t + 0x36) = f.strikeout ? 0xFF : 0;
    *gp<u8>(t + 0x37) = pitch_and_family(*f.file);
    *gp<u8>(t + 0x38) = charset_of(f);
}

// NtGdiGetCharWidthW(hdc, first, count, chars, flags, buffer): flags 2 = integers, else floats;
// 1 = the old GetCharWidth, 8 = glyph numbers
NTSYS(NtGdiGetCharWidthW) {
    auto f = font_of(c);
    if (!f) return 0;
    u32 first = c.arg32(1), n = c.arg32(2), flags = c.arg32(4);
    u64 chars = c.arg(3), out = c.arg(5);
    for (u32 i = 0; i < n; ++i) {
        u32 ch = chars ? gp<u16>(chars)[i] : first + i;
        i32 w = flags & 8 ? f->glyph_by_id(static_cast<u16>(ch)).advance : f->advance(ch);
        if (flags & 2) gp<i32>(out)[i] = w;
        else gp<float>(out)[i] = static_cast<float>(w);
    }
    return 1;
}

// NtGdiGetCharABCWidthsW(hdc, first, count, chars, flags, ABC*): flags 1 = integers, 2 = glyph numbers
NTSYS(NtGdiGetCharABCWidthsW) {
    auto f = font_of(c);
    if (!f) return 0;
    u32 first = c.arg32(1), n = c.arg32(2), flags = c.arg32(4);
    u64 chars = c.arg(3), out = c.arg(5);
    for (u32 i = 0; i < n; ++i) {
        u32 ch = chars ? gp<u16>(chars)[i] : first + i;
        const Glyph& g = flags & 2 ? f->glyph_by_id(static_cast<u16>(ch)) : f->glyph(ch);
        // The bitmap has a pixel of margin on each side.
        i32 a = g.width ? g.left + 1 : 0, b = g.width ? std::max(1, g.width - 2) : g.advance;
        i32 v[3] = {a, b, g.advance - a - b};
        for (int k = 0; k < 3; ++k) {
            if (flags & 1) gp<i32>(out)[3 * i + k] = v[k];
            else gp<float>(out)[3 * i + k] = static_cast<float>(v[k]);
        }
    }
    return 1;
}

// NtGdiGetGlyphIndicesW(hdc, str, count, WORD* out, mode) -> count
NTSYS(NtGdiGetGlyphIndicesW) {
    auto f = font_of(c);
    if (!f) return 0xFFFFFFFF;
    u64 str = c.arg(1), out = c.arg(3);
    u32 n = c.arg32(2);
    if (!str || !out) return f->file->num_glyphs;
    for (u32 i = 0; i < n; ++i) {
        u16 g = f->glyph_id(gp<char16_t>(str)[i], false);
        gp<u16>(out)[i] = !g && (c.arg32(4) & 1) ? 0xFFFF : g;  // GGI_MARK_NONEXISTING_GLYPHS
    }
    return n;
}

// NtGdiGetFontData(hdc, table, offset, buffer, size) -> bytes, or GDI_ERROR
NTSYS(NtGdiGetFontData) {
    auto f = font_of(c);
    u32 off = 0, len = 0, at = c.arg32(2), size = c.arg32(4);
    if (!f || !f->file->table(__builtin_bswap32(c.arg32(1)), off, len) || at > len) return 0xFFFFFFFF;
    u32 n = len - at;
    if (!c.arg(3) || !size) return n;
    n = std::min(n, size);
    std::memcpy(gp<void>(c.arg(3)), f->file->bytes() + off + at, n);
    return n;
}

// NtGdiFontIsLinked(hdc): glyphs of the linked font already come with the numbers we give out.
NTSYS(NtGdiFontIsLinked) { return 0; }

// NtGdiGetFontUnicodeRanges(hdc, GLYPHSET*) -> bytes
NTSYS(NtGdiGetFontUnicodeRanges) {
    auto f = font_of(c);
    if (!f) return 0;
    auto runs = f->file->coverage();
    std::erase_if(runs, [](auto& r) { return r.first > 0xFFFF; });
    u32 bytes = 16 + 4 * static_cast<u32>(runs.size());
    if (u64 p = c.arg(1)) {
        u32 glyphs = 0;
        for (size_t i = 0; i < runs.size(); ++i) {
            gp<u16>(p + 16)[2 * i] = static_cast<u16>(runs[i].first);
            gp<u16>(p + 16)[2 * i + 1] = static_cast<u16>(runs[i].second);
            glyphs += runs[i].second;
        }
        gp<u32>(p)[0] = bytes;
        gp<u32>(p)[1] = 0;
        gp<u32>(p)[2] = glyphs;
        gp<u32>(p)[3] = static_cast<u32>(runs.size());
    }
    return bytes;
}

// NtGdiGetTextCharsetInfo(hdc, FONTSIGNATURE*, flags) -> charset
NTSYS(NtGdiGetTextCharsetInfo) {
    auto f = font_of(c);
    if (!f) return 1;
    if (u64 sig = c.arg(1)) std::memcpy(gp<void>(sig), &f->file->sig, sizeof(FontSignature));
    return charset_of(*f);
}

// NtGdiGetCharSet(hdc) -> code page in the low word, charset in the high word. gdi32 asks this
// for the code page it converts ANSI text with, so a Japanese font answering 932 is what makes
// Shift-JIS text convert as pairs of bytes instead of one by one.
NTSYS(NtGdiGetCharSet) {
    auto f = font_of(c);
    u8 cs = f ? charset_of(*f) : 0;
    return (u32(cs) << 16) | codepage_of(cs);
}

// NtGdiGetRealizationInfo(hdc, FONT_REALIZATION_INFO*): {size, flags, cache number, instance, files,
// u16 face, u16 simulations}; callers with the old, shorter structure pass its size.
NTSYS(NtGdiGetRealizationInfo) {
    auto f = font_of(c);
    u64 p = c.arg(1);
    if (!f || !p) return 0;
    auto& all = all_fonts();
    u32 id = static_cast<u32>(std::find(all.begin(), all.end(), f->file) - all.begin()) + 1;
    *gp<u32>(p + 4) = 3;  // TrueType, scalable
    *gp<u32>(p + 8) = f->id;
    *gp<u32>(p + 0xC) = id;
    if (const u32 size = *gp<u32>(p); size >= 0x18) {
        std::memset(gp<void>(p + 0x18), 0, std::min(size, 0x32Cu) - 0x18);  // the longest one goes on: nothing of that here
        *gp<u32>(p + 0x10) = 1;
        *gp<u16>(p + 0x14) = static_cast<u16>(f->file->index);
        *gp<u16>(p + 0x16) = static_cast<u16>((f->bold_synth ? 1 : 0) | (f->italic && !f->file->italic ? 2 : 0));
    }
    return 1;
}

// NtGdiGetFontFileInfo(instance, file index, FONT_FILE_INFO* {FILETIME, u64 size, WCHAR path[]}, size, *needed) -> error, 0 for none
NTSYS(NtGdiGetFontFileInfo) {
    auto& all = all_fonts();
    u32 id = c.arg32(0) - 1;
    if (id >= all.size() || c.arg32(1)) return 87;  // ERROR_INVALID_PARAMETER
    const std::u16string path = all[id]->path.starts_with(kFontInMemory) ? u"" : host_to_dos(all[id]->path);  // one in memory has no name
    u64 need = 16 + path.size() * 2 + 2;
    if (c.arg(4)) *gp<u64>(c.arg(4)) = need;
    if (!c.arg(2) || c.arg(3) < need) return 122;  // ERROR_INSUFFICIENT_BUFFER
    *gp<u64>(c.arg(2)) = all[id]->written;  // DirectWrite finds no file with another time
    *gp<u64>(c.arg(2) + 8) = all[id]->size();
    write_string(c.arg(2) + 16, static_cast<u32>(path.size() + 1), path);
    return 0;
}

// NtGdiGetFontFileData(instance, file index, u64* offset, buffer, size) -> error, 0 for none
NTSYS(NtGdiGetFontFileData) {
    auto& all = all_fonts();
    u32 id = c.arg32(0) - 1;
    if (id >= all.size() || c.arg32(1)) return 87;  // ERROR_INVALID_PARAMETER
    u64 off = *gp<u64>(c.arg(2)), n = c.arg(4);
    if (off > all[id]->size() || n > all[id]->size() - off) return 87;  // ERROR_INVALID_PARAMETER
    std::memcpy(gp<void>(c.arg(3)), all[id]->bytes() + off, n);
    return 0;
}

// NtGdiGetOutlineTextMetricsInternalW(hdc, size, OUTLINETEXTMETRICW*, TMDIFF*) -> bytes
NTSYS(NtGdiGetOutlineTextMetricsInternalW) {
    auto f = font_of(c);
    if (!f) return 0;
    const FontFile& ff = *f->file;
    u32 family = 0xE8;  // the fixed part, before its strings
    std::u16string names[4] = {ff.family, ff.family, ff.style, ff.full};
    u32 total = family;
    for (auto& s : names) total += static_cast<u32>(s.size() * 2 + 2);
    u32 size = c.arg32(1);
    if (u64 diff = c.arg(3)) *gp<u32>(diff) = 0x201F1F20;
    if (!c.arg(2) || !size) return total;
    std::vector<u8> buf(std::max(total, size), 0);
    u64 o = reinterpret_cast<u64>(buf.data());
    float k = f->scale;
    auto i16u = [&](u32 off) { return px(ff.i16_(off), k); };
    *gp<u32>(o) = total;
    write_text_metrics(o + 4, *f);
    std::memcpy(gp<void>(o + 0x41), ff.panose, 10);
    *gp<u32>(o + 0x4C) = ff.os2 ? ff.u16_(ff.os2 + 62) : 0;      // otmfsSelection
    *gp<u32>(o + 0x50) = ff.os2 ? ff.u16_(ff.os2 + 8) : 0;       // otmfsType
    *gp<i32>(o + 0x54) = ff.i16_(ff.hhea + 18);                  // caret slope rise, run
    *gp<i32>(o + 0x58) = ff.i16_(ff.hhea + 20);
    *gp<i32>(o + 0x5C) = f->italic ? -112 : 0;
    *gp<u32>(o + 0x60) = ff.units_per_em;
    if (ff.os2) {
        *gp<i32>(o + 0x64) = i16u(ff.os2 + 68);                  // typographic ascent, descent, gap
        *gp<i32>(o + 0x68) = i16u(ff.os2 + 70);
        *gp<u32>(o + 0x6C) = static_cast<u32>(i16u(ff.os2 + 72));
        u16 v = ff.u16_(ff.os2);
        *gp<i32>(o + 0x70) = v >= 2 ? i16u(ff.os2 + 88) : f->ascent * 7 / 10;   // cap height, x height
        *gp<i32>(o + 0x74) = v >= 2 ? i16u(ff.os2 + 86) : f->ascent / 2;
    }
    *gp<i32>(o + 0x78) = i16u(ff.head + 36);                     // the font's box: left, top, right, bottom
    *gp<i32>(o + 0x7C) = i16u(ff.head + 42);
    *gp<i32>(o + 0x80) = i16u(ff.head + 40);
    *gp<i32>(o + 0x84) = i16u(ff.head + 38);
    *gp<i32>(o + 0x88) = i16u(ff.hhea + 4);                      // Mac ascent, descent, gap
    *gp<i32>(o + 0x8C) = i16u(ff.hhea + 6);
    *gp<u32>(o + 0x90) = static_cast<u32>(i16u(ff.hhea + 8));
    *gp<u32>(o + 0x94) = ff.u16_(ff.head + 46);                  // smallest readable size
    if (ff.os2) {
        for (u32 i = 0; i < 8; ++i) *gp<i32>(o + 0x98 + 4 * i) = i16u(ff.os2 + 10 + 2 * i);  // sub, superscript
        *gp<u32>(o + 0xB8) = static_cast<u32>(std::max(1, i16u(ff.os2 + 26)));  // strikeout
        *gp<i32>(o + 0xBC) = i16u(ff.os2 + 28);
    }
    *gp<i32>(o + 0xC0) = std::max(1, i16u(ff.post + 10));        // underline
    *gp<i32>(o + 0xC4) = i16u(ff.post + 8);
    u32 at = family;
    for (u32 i = 0; i < 4; ++i) {
        *gp<u64>(o + 0xC8 + 8 * i - 0) = at;                     // offsets from the start
        std::memcpy(buf.data() + at, names[i].data(), names[i].size() * 2);
        at += static_cast<u32>(names[i].size() * 2 + 2);
    }
    std::memcpy(gp<void>(c.arg(2)), buf.data(), std::min(size, total));
    return std::min(size, total);
}

// A glyph's contours as programs get them: for each a TTPOLYGONHEADER {bytes, 24, start}, then TTPOLYCURVEs {type, points, point...}:
// lines (1), and the font's quadratic splines (2) or Bezier curves (3). Coordinates are 16.16, with y up, through the MAT2 at `mat`.
static std::string native_outline(FontInstance& f, u16 id, u64 mat, bool bezier) {
    using P = FontFile::Point;
    std::vector<std::vector<P>> contours;
    const bool linked = f.is_linked(id);
    const LinkedGlyph other = linked ? linked_glyph(id) : LinkedGlyph{f.file.get(), id};
    const FontFile& file = *other.file;
    const float scale = linked ? static_cast<float>(f.em) / file.units_per_em : f.scale, slant = f.italic && !file.italic ? 0.2f : 0;
    file.outline(other.glyph, contours);
    float m[4] = {1, 0, 0, 1};
    if (mat)
        for (u32 i = 0; i < 4; ++i) m[i] = static_cast<float>(*gp<i32>(mat + 4 * i)) / 65536;
    std::string out;
    auto put16 = [&](u32 v) { out.append(reinterpret_cast<const char*>(&v), 2); };
    auto put32 = [&](u32 v) { out.append(reinterpret_cast<const char*>(&v), 4); };
    auto put = [&](const P& p) {
        const float x = (p.x + p.y * slant) * scale, y = p.y * scale;
        put32(static_cast<u32>(std::lround((x * m[0] + y * m[2]) * 65536)));
        put32(static_cast<u32>(std::lround((x * m[1] + y * m[3]) * 65536)));
    };
    auto middle = [](const P& a, const P& b) { return P{(a.x + b.x) / 2, (a.y + b.y) / 2, true}; };
    for (auto& ct : contours) {
        const size_t n = ct.size();
        if (n < 2) continue;
        // From a point on the curve round to it again; where there is none, from between two others.
        size_t s = 0;
        while (s < n && !ct[s].on) ++s;
        const P start = s == n ? middle(ct[n - 1], ct[0]) : ct[s];
        std::vector<P> way;
        for (size_t i = s == n ? 0 : 1; i < n; ++i) way.push_back(ct[(s + i) % n]);
        way.push_back(start);
        const size_t header = out.size();
        put32(0);
        put32(24);
        put(start);
        P at = start;
        for (size_t i = 0; i < way.size();) {
            size_t e = i;
            if (way[i].on) {
                while (e < way.size() && way[e].on) ++e;
                if (e == way.size() && e - i == 1 && way[i].x == at.x && way[i].y == at.y) break;  // it is there already
                put16(1);
                put16(static_cast<u32>(e - i));
                for (size_t k = i; k < e; ++k) put(way[k]);
            } else {
                while (!way[e].on) ++e;  // the last one is
                ++e;
                if (!bezier) {
                    put16(2);
                    put16(static_cast<u32>(e - i));
                    for (size_t k = i; k < e; ++k) put(way[k]);
                } else {
                    put16(3);
                    put16(static_cast<u32>((e - i - 1) * 3));
                    P from = at;
                    for (size_t k = i; k + 1 < e; ++k) {
                        const P c = way[k], to = way[k + 1].on ? way[k + 1] : middle(c, way[k + 1]);
                        put({from.x + (c.x - from.x) * 2 / 3, from.y + (c.y - from.y) * 2 / 3, false});
                        put({to.x + (c.x - to.x) * 2 / 3, to.y + (c.y - to.y) * 2 / 3, false});
                        put(to);
                        from = to;
                    }
                }
            }
            at = way[e - 1];
            i = e;
        }
        const u32 bytes = static_cast<u32>(out.size() - header);
        std::memcpy(out.data() + header, &bytes, 4);
    }
    return out;
}

// NtGdiGetGlyphOutline(hdc, char, format, GLYPHMETRICS*, size, buffer, MAT2*, ignoreRotation)
NTSYS(NtGdiGetGlyphOutline) {
    auto d = dc_get(c.arg(0));
    if (!d) return 0xFFFFFFFF;
    float kx, ky;
    world_scale(*d, kx, ky);
    auto f = dc_font(*d, ky);  // in the device's units
    if (!f) return 0xFFFFFFFF;
    u32 ch = c.arg32(1), fmt = c.arg32(2);
    const u16 glyph = fmt & 0x80 ? static_cast<u16>(ch) : f->glyph_id(ch);
    const Glyph& g = f->glyph_by_id(glyph);
    fmt &= 0x7F;
    u32 w = static_cast<u32>(std::max(1, g.width)), h = static_cast<u32>(std::max(1, g.height));
    if (u64 gm = c.arg(3)) {
        *gp<u32>(gm) = w;
        *gp<u32>(gm + 4) = h;
        *gp<i32>(gm + 8) = g.left;
        *gp<i32>(gm + 0xC) = g.top;
        *gp<u16>(gm + 0x10) = static_cast<u16>(g.advance);
        *gp<u16>(gm + 0x12) = 0;
    }
    if (fmt == 0) return 1;  // GGO_METRICS
    if (fmt == 2 || fmt == 3) {  // GGO_NATIVE, GGO_BEZIER
        const std::string data = native_outline(*f, glyph, c.arg(6), fmt == 3);
        if (!c.arg(5) || !c.arg32(4)) return data.size();
        if (c.arg32(4) < data.size()) return 0xFFFFFFFF;
        std::memcpy(gp<void>(c.arg(5)), data.data(), data.size());
        return data.size();
    }
    u32 levels = fmt == 4 ? 4 : fmt == 5 ? 16 : fmt == 6 ? 64 : 0;
    if (fmt != 1 && !levels) {
        PN_INFO("[win32k] glyph outline format %u is not implemented", fmt);
        return 0xFFFFFFFF;
    }
    if (g.alpha.empty()) return 0;
    u32 stride = fmt == 1 ? (w + 31) / 32 * 4 : (w + 3) & ~3u, bytes = stride * h;
    if (!c.arg(5) || !c.arg32(4)) return bytes;
    if (c.arg32(4) < bytes) return 0xFFFFFFFF;
    u8* out = gp<u8>(c.arg(5));
    std::memset(out, 0, bytes);
    for (u32 y = 0; y < h; ++y)
        for (u32 x = 0; x < w; ++x) {
            u32 a = g.alpha[size_t(y) * w + x];
            if (levels) out[y * stride + x] = static_cast<u8>((a * levels + 127) / 255);
            else if (a >= 128) out[y * stride + x / 8] |= static_cast<u8>(0x80 >> (x & 7));
        }
    return bytes;
}

// NtGdiEnumFonts(hdc, type, compat, cch, name, charset, *bytes, buffer): records of {u32 size, u32 offset
// of the metrics, u32 type, ENUMLOGFONTEXDVW}, then 8 bytes and a NEWTEXTMETRICEXW.
NTSYS(NtGdiEnumFonts) {
    u32 cch = c.arg32(3);
    u8 charset = static_cast<u8>(c.arg32(5));
    std::u16string want;
    if (c.arg(4) && cch) {
        want.assign(gp<char16_t>(c.arg(4)), cch);
        want = upcase(want.substr(0, want.find(u'\0')));
    }
    constexpr u32 kLogfont = 0xC, kMetrics = 0xC + 0x5C + 0x80 + 0x40 + 0x40 + 0x48, kAxes = kMetrics + 8 + 0x64;
    constexpr u32 kSize = (kAxes + 8 + 7) & ~7u;  // the axes of a font: {reserved, 0}
    struct Entry {
        const FontFile* f;
        u8 charset;
    };
    std::vector<Entry> list;
    std::vector<std::pair<std::u16string, u8>> seen;
    bool ex = c.arg32(1) == 3;  // EnumFontFamiliesEx tells of every character set
    for (auto& f : all_fonts()) {
        if (f->removed) continue;
        if (!want.empty()) {
            bool match = upcase(f->full) == want;
            for (auto& n : f->families) match = match || upcase(n) == want;
            if (!match) continue;
        }
        auto sets = font_charsets(*f);
        std::vector<u8> listed;
        if (charset != 1) {
            if (std::find(sets.begin(), sets.end(), charset) != sets.end()) listed.push_back(charset);
        } else if (ex) {
            listed = sets;
        } else {
            listed.push_back(charset_listed(*f));
        }
        // A family is told of once in a character set, and only once it is told of at all: a
        // face passed over for its character set must not hide the next face of its family.
        const std::u16string fam = upcase(f->family);
        for (u8 cs : listed) {
            if (want.empty()) {
                if (std::find(seen.begin(), seen.end(), std::pair(fam, cs)) != seen.end()) continue;
                seen.emplace_back(fam, cs);
            }
            list.push_back({f.get(), cs});
        }
    }
    u32 bytes = static_cast<u32>(list.size()) * kSize;
    u64 pn = c.arg(6), buf = c.arg(7);
    if (!buf) {
        *gp<u32>(pn) = bytes;
        return 1;
    }
    if (*gp<u32>(pn) < bytes) {
        *gp<u32>(pn) = bytes;
        set_last_error(c, 111);  // ERROR_BUFFER_OVERFLOW
        return 0;
    }
    *gp<u32>(pn) = bytes;
    std::memset(gp<void>(buf), 0, bytes);
    u64 p = buf;
    for (auto& e : list) {
        const FontFile& f = *e.f;
        float k = 32.0f / static_cast<float>(f.win_ascent + f.win_descent);
        FontInstance in;  // the metrics at a 32-pixel cell
        in.ascent = px(f.win_ascent, k);
        in.descent = 32 - in.ascent;
        in.em = px(f.units_per_em, k);
        in.internal_leading = 32 - in.em;
        in.external_leading = std::max(0, px(f.line_gap, k));
        in.ave_width = px(f.avg_width, k);
        in.max_width = px(f.max_advance, k);
        in.weight = f.weight_class;
        in.italic = f.italic;
        in.charset = e.charset;
        in.file = std::shared_ptr<FontFile>(std::shared_ptr<FontFile>(), const_cast<FontFile*>(e.f));
        gp<u32>(p)[0] = kSize;
        gp<u32>(p)[1] = kMetrics;
        gp<u32>(p)[2] = 4;  // TRUETYPE_FONTTYPE
        u64 lf = p + kLogfont;
        *gp<i32>(lf) = 32;
        *gp<i32>(lf + 4) = in.ave_width;
        *gp<i32>(lf + 0x10) = f.weight_class;
        *gp<u8>(lf + 0x14) = f.italic ? 0xFF : 0;
        *gp<u8>(lf + 0x17) = e.charset;
        *gp<u8>(lf + 0x18) = 3;  // OUT_STROKE_PRECIS
        *gp<u8>(lf + 0x19) = 2;  // CLIP_STROKE_PRECIS
        *gp<u8>(lf + 0x1A) = 1;  // PROOF_QUALITY
        *gp<u8>(lf + 0x1B) = static_cast<u8>((pitch_and_family(f) & 0xF0) | (f.fixed ? 1 : 2));
        write_string(lf + 0x1C, 32, f.family);
        write_string(lf + 0x5C, 64, f.full);
        write_string(lf + 0xDC, 32, f.style);
        write_string(lf + 0x11C, 32, script_name(e.charset));
        *gp<u32>(lf + 0x15C) = 0x08007664;  // STAMP_DESIGNVECTOR
        u64 tm = p + kMetrics + 8;
        write_text_metrics(tm, in);
        bool bold = f.weight_class >= 600;
        *gp<u32>(tm + 0x3C) = (f.italic ? 1 : 0) | (bold ? 0x20 : 0) | (!bold && !f.italic ? 0x40 : 0);
        *gp<u32>(tm + 0x40) = f.units_per_em;
        *gp<u32>(tm + 0x44) = static_cast<u32>(f.win_ascent + f.win_descent);
        *gp<u32>(tm + 0x48) = static_cast<u32>(f.avg_width);
        std::memcpy(gp<void>(tm + 0x4C), &f.sig, sizeof(FontSignature));
        p += kSize;
    }
    return 1;
}

NTSYS(NtGdiAnyLinkedFonts) { return 0; }
NTSYS(NtGdiGetKerningPairs) { return 0; }

// ---- a program's own fonts ----

// Files as the services have them: NT paths with a zero after each.
static std::vector<std::string> font_files(u64 names, u32 chars, u32 count) {
    std::vector<std::string> out;
    const char16_t* s = names ? gp<char16_t>(names) : nullptr;
    for (u32 at = 0; s && at < chars && out.size() < count;) {
        std::u16string one;
        while (at < chars && s[at]) one += s[at++];
        ++at;
        ResolvedPath rp;
        if (nt_success(resolve_nt_path(one.starts_with(u"\\") ? one : dos_to_nt(one), rp)) && rp.exists) out.push_back(rp.host);
    }
    return out;
}

// (names, characters, files, flags, thread, design vector). They are for this process only, also without FR_PRIVATE.
NTSYS(NtGdiAddFontResourceW) {
    int n = 0;
    for (auto& f : font_files(c.arg(0), c.arg32(1), c.arg32(2))) n += add_fonts(f);
    return static_cast<u64>(n);
}
NTSYS(NtGdiRemoveFontResourceW) {
    bool any = false;
    for (auto& f : font_files(c.arg(0), c.arg32(1), c.arg32(2))) any |= remove_fonts(f);
    return any;
}

// (memory, bytes, design vector, its size, how many*) -> a handle: here the descriptor of a file in memory, which stays, as
// the font's name in the lists.
NTSYS(NtGdiAddFontMemResourceEx) {
    const u64 from = c.arg(0), size = c.arg32(1);
    if (!size || !AddressSpace::get().readable(from, size)) return 0;
    const int fd = static_cast<int>(syscall(SYS_memfd_create, "font", MFD_CLOEXEC));
    if (fd < 0) return 0;
    int n = pwrite(fd, gp<void>(from), size, 0) == static_cast<ssize_t>(size) ? add_fonts(std::string(kFontInMemory) + std::to_string(fd)) : 0;
    if (c.arg(4)) *gp<u32>(c.arg(4)) = static_cast<u32>(n);
    if (!n) return ::close(fd), 0;
    return static_cast<u64>(fd) + 0x10000;
}
NTSYS(NtGdiRemoveFontMemResourceEx) { return remove_fonts(std::string(kFontInMemory) + std::to_string(static_cast<i64>(c.arg(0)) - 0x10000)); }

// What GetFontResourceInfoW asks: (names, characters, files, bytes there are, bytes there would be*, buffer, what).
NTSYS(NtGdiGetFontResourceInfoInternalW) {
    const u32 room = c.arg32(3), what = c.arg32(6);
    const u64 buf = c.arg(5);
    std::vector<std::shared_ptr<FontFile>> faces;
    for (auto& path : font_files(c.arg(0), c.arg32(1), c.arg32(2)))
        for (auto& f : all_fonts())
            if (f->path == path && !f->removed) faces.push_back(f);
    if (faces.empty()) return 0;
    std::vector<u8> out;
    auto put = [&](const void* p, size_t n) { out.insert(out.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + n); };
    if (what == 0) {
        const u32 n = static_cast<u32>(faces.size());
        put(&n, 4);
    } else if (what == 1) {  // their full names
        std::u16string s;
        for (auto& f : faces) s += (s.empty() ? u"" : u" & ") + f->full;
        put(s.c_str(), s.size() * 2 + 2);
    } else if (what == 2) {  // LOGFONTW of each
        for (auto& f : faces) {
            u8 lf[92] = {};
            const i32 weight = f->weight_class;
            std::memcpy(lf + 16, &weight, 4);
            lf[20] = f->italic ? 0xFF : 0;
            lf[23] = charset_listed(*f);
            lf[27] = static_cast<u8>((pitch_and_family(*f) & 0xF0) | (f->fixed ? 1 : 2));
            write_string(reinterpret_cast<u64>(lf + 28), 32, f->family);
            put(lf, sizeof lf);
        }
    } else {
        return 0;
    }
    if (c.arg(4)) *gp<u32>(c.arg(4)) = static_cast<u32>(out.size());
    if (buf && room) std::memcpy(gp<void>(buf), out.data(), std::min<size_t>(room, out.size()));
    return 1;
}
NTSYS(NtGdiGetPublicFontTableChangeCookie) { return 1; }  // the fonts of Windows stay the same
NTSYS(NtGdiGetRasterizerCaps) {  // {size, flags: available and enabled, language}
    if (c.arg(0)) {
        *gp<u16>(c.arg(0)) = 6;
        *gp<u16>(c.arg(0) + 2) = 3;
        *gp<u16>(c.arg(0) + 4) = static_cast<u16>(g_config.lcid);
    }
    return 1;
}

}  // namespace pn::win32k
