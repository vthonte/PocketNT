// Rows of pixels with alpha on top of others: B8G8R8A8, colours multiplied by alpha.
#pragma once
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#include <algorithm>
#include "../nt.hpp"

namespace pn::win32k {

// Exact for 0 <= v <= 255 * 255: equals v / 255.
inline u8 div255_trunc(u32 v) { return static_cast<u8>((v + 1 + (v >> 8)) >> 8); }
// Exact for 0 <= v <= 255 * 255: equals (v + 127) / 255.
inline u8 div255_round(u32 v) {
    v += 128;
    return static_cast<u8>((v + (v >> 8)) >> 8);
}

inline u32 over_one(u32 s, u32 d) {
    u32 k = 256 - (s >> 24) - (s >> 31);
    return s + (((d & 0xFF00FF) * k >> 8 & 0xFF00FF) | ((d >> 8 & 0xFF00FF) * k & 0xFF00FF00));
}

// d = (s | solid) over d, for n pixels. The same to the bit as over_one for each.
inline void over_row(u32* d, const u32* s, i32 n, u32 solid = 0) {
    i32 x = 0;
    if (solid == 0xFF000000) {
#if defined(__ARM_NEON)
        const uint32x4_t v_solid = vdupq_n_u32(solid);
        for (; x + 16 <= n; x += 16) {
            vst1q_u32(d + x, vorrq_u32(vld1q_u32(s + x), v_solid));
            vst1q_u32(d + x + 4, vorrq_u32(vld1q_u32(s + x + 4), v_solid));
            vst1q_u32(d + x + 8, vorrq_u32(vld1q_u32(s + x + 8), v_solid));
            vst1q_u32(d + x + 12, vorrq_u32(vld1q_u32(s + x + 12), v_solid));
        }
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vorrq_u32(vld1q_u32(s + x), v_solid));
#endif
        for (; x < n; ++x) d[x] = s[x] | solid;
        return;
    }
#if defined(__ARM_NEON)
    for (; x + 16 <= n; x += 16) {
        uint32x4_t p0 = vld1q_u32(s + x), p1 = vld1q_u32(s + x + 4), p2 = vld1q_u32(s + x + 8), p3 = vld1q_u32(s + x + 12);
        uint32x4_t all_and = vandq_u32(vandq_u32(p0, p1), vandq_u32(p2, p3));
        if (vminvq_u32(vshrq_n_u32(all_and, 24)) == 255) {
            vst1q_u32(d + x, p0);
            vst1q_u32(d + x + 4, p1);
            vst1q_u32(d + x + 8, p2);
            vst1q_u32(d + x + 12, p3);
            continue;
        }
        uint32x4_t all_or = vorrq_u32(vorrq_u32(p0, p1), vorrq_u32(p2, p3));
        if (vmaxvq_u32(all_or) == 0) continue;
        const uint32x4_t low = vdupq_n_u32(0xFF00FF), hi = vdupq_n_u32(0xFF00FF00), v256 = vdupq_n_u32(256);
        auto blend4 = [&](uint32x4_t p, i32 off) {
            uint32x4_t a = vshrq_n_u32(p, 24);
            if (vminvq_u32(a) == 255) {
                vst1q_u32(d + off, p);
                return;
            }
            if (vmaxvq_u32(p) == 0) return;
            uint32x4_t k = vsubq_u32(vsubq_u32(v256, a), vshrq_n_u32(a, 7));
            k = vorrq_u32(k, vshlq_n_u32(k, 16));
            uint32x4_t q = vld1q_u32(d + off);
            uint16x8_t rb = vmulq_u16(vreinterpretq_u16_u32(vandq_u32(q, low)), vreinterpretq_u16_u32(k));
            uint16x8_t ag = vmulq_u16(vreinterpretq_u16_u32(vandq_u32(vshrq_n_u32(q, 8), low)), vreinterpretq_u16_u32(k));
            uint32x4_t r = vorrq_u32(vreinterpretq_u32_u16(vshrq_n_u16(rb, 8)), vandq_u32(vreinterpretq_u32_u16(ag), hi));
            vst1q_u32(d + off, vaddq_u32(p, r));
        };
        blend4(p0, x);
        blend4(p1, x + 4);
        blend4(p2, x + 8);
        blend4(p3, x + 12);
    }
    for (; x + 4 <= n; x += 4) {
        uint32x4_t p = vld1q_u32(s + x), a = vshrq_n_u32(p, 24);
        if (vminvq_u32(a) == 255) {
            vst1q_u32(d + x, p);
            continue;
        }
        if (vmaxvq_u32(p) == 0) continue;
        // 256 - a - a / 128, for each of the four channels
        uint32x4_t k = vsubq_u32(vsubq_u32(vdupq_n_u32(256), a), vshrq_n_u32(a, 7));
        k = vorrq_u32(k, vshlq_n_u32(k, 16));
        uint32x4_t q = vld1q_u32(d + x), low = vdupq_n_u32(0xFF00FF);
        uint16x8_t rb = vmulq_u16(vreinterpretq_u16_u32(vandq_u32(q, low)), vreinterpretq_u16_u32(k));
        uint16x8_t ag = vmulq_u16(vreinterpretq_u16_u32(vandq_u32(vshrq_n_u32(q, 8), low)), vreinterpretq_u16_u32(k));
        uint32x4_t r = vorrq_u32(vreinterpretq_u32_u16(vshrq_n_u16(rb, 8)), vandq_u32(vreinterpretq_u32_u16(ag), vdupq_n_u32(0xFF00FF00)));
        vst1q_u32(d + x, vaddq_u32(p, r));
    }
#endif
    for (; x < n; ++x) d[x] = over_one(s[x], d[x]);
}

// Bit-exact GDI AlphaBlend row: p * sca / 255 + (q * (255 - a) + 127) / 255, clamped to 255.
inline void alpha_blend_row(u32* d, const u32* s, i32 n, u8 sca, bool per_pixel) {
    i32 x = 0;
#if defined(__ARM_NEON)
    const uint8x8_t v_sca = vdup_n_u8(sca);
    const uint8x8_t v_255 = vdup_n_u8(255);
    const uint16x8_t v_1 = vdupq_n_u16(1);
    const uint16x8_t v_128 = vdupq_n_u16(128);
    if (!per_pixel) {
        const uint8x8_t v_inv = vdup_n_u8(uint8_t(255 - sca));
        for (; x + 8 <= n; x += 8) {
            uint8x8x4_t p = vld4_u8(reinterpret_cast<const uint8_t*>(s + x));
            uint8x8x4_t q = vld4_u8(reinterpret_cast<const uint8_t*>(d + x));
            for (int c = 0; c < 4; ++c) {
                uint16x8_t ps = vmull_u8(p.val[c], v_sca);
                uint16x8_t qs = vmull_u8(q.val[c], v_inv);
                ps = vaddq_u16(ps, v_1);
                ps = vshrq_n_u16(vaddq_u16(ps, vshrq_n_u16(ps, 8)), 8);
                qs = vaddq_u16(qs, v_128);
                qs = vshrq_n_u16(vaddq_u16(qs, vshrq_n_u16(qs, 8)), 8);
                q.val[c] = vqmovn_u16(vaddq_u16(ps, qs));
            }
            vst4_u8(reinterpret_cast<uint8_t*>(d + x), q);
        }
    } else {
        for (; x + 8 <= n; x += 8) {
            uint8x8x4_t p = vld4_u8(reinterpret_cast<const uint8_t*>(s + x));
            uint8x8x4_t q = vld4_u8(reinterpret_cast<const uint8_t*>(d + x));
            uint16x8_t a16 = vmull_u8(p.val[3], v_sca);
            a16 = vaddq_u16(a16, v_1);
            a16 = vaddq_u16(a16, vshrq_n_u16(a16, 8));
            uint8x8_t inv = vsub_u8(v_255, vshrn_n_u16(a16, 8));
            for (int c = 0; c < 4; ++c) {
                uint16x8_t ps = vmull_u8(p.val[c], v_sca);
                uint16x8_t qs = vmull_u8(q.val[c], inv);
                ps = vaddq_u16(ps, v_1);
                ps = vshrq_n_u16(vaddq_u16(ps, vshrq_n_u16(ps, 8)), 8);
                qs = vaddq_u16(qs, v_128);
                qs = vshrq_n_u16(vaddq_u16(qs, vshrq_n_u16(qs, 8)), 8);
                q.val[c] = vqmovn_u16(vaddq_u16(ps, qs));
            }
            vst4_u8(reinterpret_cast<uint8_t*>(d + x), q);
        }
    }
#endif
    for (; x < n; ++x) {
        u32 p = s[x], q = d[x];
        u32 a = per_pixel ? div255_trunc((p >> 24) * sca) : sca;
        u32 inv = 255 - a;
        u32 out = 0;
        for (int sh = 0; sh < 32; sh += 8) {
            u32 v = div255_trunc((p >> sh & 255) * sca) + div255_round((q >> sh & 255) * inv);
            out |= std::min(v, 255u) << sh;
        }
        d[x] = out;
    }
}

// Copies every pixel from s to d whose low 24 bits do not match key.
inline void transparent_blit_row(u32* d, const u32* s, i32 n, u32 key) {
    i32 x = 0;
#if defined(__ARM_NEON)
    const uint32x4_t v_key = vdupq_n_u32(key);
    const uint32x4_t v_mask = vdupq_n_u32(0xFFFFFF);
    for (; x + 4 <= n; x += 4) {
        uint32x4_t p = vld1q_u32(s + x);
        uint32x4_t q = vld1q_u32(d + x);
        uint32x4_t eq = vceqq_u32(vandq_u32(p, v_mask), v_key);
        vst1q_u32(d + x, vbslq_u32(eq, q, p));
    }
#endif
    for (; x < n; ++x) {
        const u32 p = s[x];
        if ((p & 0xFFFFFF) != key) d[x] = p;
    }
}

// Constant-alpha blend matching host.cpp's mix(s, d, a) channel formula.
inline void mix_row(u32* d, const u32* s, i32 n, u8 alpha) {
    if (n <= 0) return;
    i32 x = 0;
#if defined(__ARM_NEON)
    const uint8x8_t va = vdup_n_u8(alpha);
    const uint8x8_t vi = vdup_n_u8(uint8_t(255 - alpha));
    const uint16x8_t v128 = vdupq_n_u16(128);
    for (; x + 8 <= n; x += 8) {
        uint8x8x4_t p = vld4_u8(reinterpret_cast<const uint8_t*>(s + x));
        uint8x8x4_t q = vld4_u8(reinterpret_cast<const uint8_t*>(d + x));
        for (int c = 0; c < 3; ++c) {
            uint16x8_t sum = vmlal_u8(vmull_u8(p.val[c], va), q.val[c], vi);
            sum = vaddq_u16(sum, v128);
            q.val[c] = vshrn_n_u16(vaddq_u16(sum, vshrq_n_u16(sum, 8)), 8);
        }
        q.val[3] = vdup_n_u8(0);  // as below
        vst4_u8(reinterpret_cast<uint8_t*>(d + x), q);
    }
#endif
    const u32 a = alpha, inv = 255 - a;
    for (; x < n; ++x) {
        const u32 p = s[x], q = d[x];
        auto two = [&](u32 u, u32 v) {
            const u32 w = u * a + v * inv + 0x800080;
            return (w + (w >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF;
        };
        d[x] = two(p & 0xFF00FF, q & 0xFF00FF) | two(p >> 8 & 0xFF, q >> 8 & 0xFF) << 8;
    }
}

// Swaps red and blue channels (safe in-place or out-of-place), optionally forcing opaque alpha (0xFF000000).
inline void swap_rb_row(u32* out, const u32* in, i32 n, u32 opaque) {
    i32 i = 0;
#if defined(__ARM_NEON)
    static constexpr uint8_t kSwizzle[16] = {2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15};
    const uint8x16_t idx = vld1q_u8(kSwizzle);
    const u8* src = reinterpret_cast<const u8*>(in);
    u8* dst = reinterpret_cast<u8*>(out);
    if (opaque) {
        const uint32x4_t v_op = vdupq_n_u32(opaque);
        for (; i + 16 <= n; i += 16) {
            uint8x16_t p0 = vqtbl1q_u8(vld1q_u8(src + i * 4), idx);
            uint8x16_t p1 = vqtbl1q_u8(vld1q_u8(src + i * 4 + 16), idx);
            uint8x16_t p2 = vqtbl1q_u8(vld1q_u8(src + i * 4 + 32), idx);
            uint8x16_t p3 = vqtbl1q_u8(vld1q_u8(src + i * 4 + 48), idx);
            vst1q_u32(out + i, vorrq_u32(vreinterpretq_u32_u8(p0), v_op));
            vst1q_u32(out + i + 4, vorrq_u32(vreinterpretq_u32_u8(p1), v_op));
            vst1q_u32(out + i + 8, vorrq_u32(vreinterpretq_u32_u8(p2), v_op));
            vst1q_u32(out + i + 12, vorrq_u32(vreinterpretq_u32_u8(p3), v_op));
        }
        for (; i + 4 <= n; i += 4) {
            uint8x16_t p = vqtbl1q_u8(vld1q_u8(src + i * 4), idx);
            vst1q_u32(out + i, vorrq_u32(vreinterpretq_u32_u8(p), v_op));
        }
    } else {
        for (; i + 16 <= n; i += 16) {
            uint8x16_t p0 = vqtbl1q_u8(vld1q_u8(src + i * 4), idx);
            uint8x16_t p1 = vqtbl1q_u8(vld1q_u8(src + i * 4 + 16), idx);
            uint8x16_t p2 = vqtbl1q_u8(vld1q_u8(src + i * 4 + 32), idx);
            uint8x16_t p3 = vqtbl1q_u8(vld1q_u8(src + i * 4 + 48), idx);
            vst1q_u8(dst + i * 4, p0);
            vst1q_u8(dst + i * 4 + 16, p1);
            vst1q_u8(dst + i * 4 + 32, p2);
            vst1q_u8(dst + i * 4 + 48, p3);
        }
        for (; i + 4 <= n; i += 4) {
            vst1q_u8(dst + i * 4, vqtbl1q_u8(vld1q_u8(src + i * 4), idx));
        }
    }
#endif
    for (; i < n; ++i) {
        const u32 p = in[i];
        out[i] = (p & 0xFF00FF00) | (p >> 16 & 0xFF) | (p & 0xFF) << 16 | opaque;
    }
}

// Branchless ternary raster operation (bit-exact across all 256 ROP3 codes).
inline u32 rop3_fast(u32 code, u32 p, u32 s, u32 d) {
    const u32 np = ~p, ns = ~s, nd = ~d;
    u32 r = 0;
    r |= (code & 0x01 ? ~0u : 0u) & (np & ns & nd);
    r |= (code & 0x02 ? ~0u : 0u) & (np & ns & d);
    r |= (code & 0x04 ? ~0u : 0u) & (np & s & nd);
    r |= (code & 0x08 ? ~0u : 0u) & (np & s & d);
    r |= (code & 0x10 ? ~0u : 0u) & (p & ns & nd);
    r |= (code & 0x20 ? ~0u : 0u) & (p & ns & d);
    r |= (code & 0x40 ? ~0u : 0u) & (p & s & nd);
    r |= (code & 0x80 ? ~0u : 0u) & (p & s & d);
    return r;
}

// Applies any ROP3 with source=0 (PatBlt/fill) to n destination pixels.
// Reduces every (code, pat) pair to a single per-bit affine op: d[x] = (d[x] & a) ^ b.
inline void fill_rop_row(u32* d, i32 n, u32 pat, u32 code) {
    if (n <= 0) return;
    const u32 c00 = (code & 0x01) ? ~0u : 0u;
    const u32 c01 = (code & 0x02) ? ~0u : 0u;
    const u32 c10 = (code & 0x10) ? ~0u : 0u;
    const u32 c11 = (code & 0x20) ? ~0u : 0u;
    const u32 b = (pat & c10) | (~pat & c00);
    const u32 a = ((pat & c11) | (~pat & c01)) ^ b;
    i32 x = 0;
#if defined(__ARM_NEON)
    const uint32x4_t vb = vdupq_n_u32(b);
    if (a == 0) {
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vb);
    } else if (a == ~0u) {
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, veorq_u32(vld1q_u32(d + x), vb));
    } else {
        const uint32x4_t va = vdupq_n_u32(a);
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, veorq_u32(vandq_u32(vld1q_u32(d + x), va), vb));
    }
#endif
    for (; x < n; ++x) d[x] = (d[x] & a) ^ b;
}

// Applies a ROP3 row blit from s to d (safe in-place or out-of-place).
inline void blit_rop_row(u32* d, const u32* s, i32 n, u32 pat, u32 code) {
    if (n <= 0) return;
    i32 x = 0;
    switch (code) {
    case 0x00:  // BLACKNESS
        std::memset(d, 0, size_t(n) * 4);
        return;
    case 0xFF:  // WHITENESS
        std::memset(d, 0xFF, size_t(n) * 4);
        return;
    case 0xCC:  // SRCCOPY
        if (d != s) std::memcpy(d, s, size_t(n) * 4);
        return;
    case 0xF0:  // PATCOPY
        std::fill(d, d + n, pat);
        return;
    case 0x55:  // DSTINVERT: ~d
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vmvnq_u32(vld1q_u32(d + x)));
#endif
        for (; x < n; ++x) d[x] = ~d[x];
        return;
    case 0x33:  // NOTSRCCOPY: ~s
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vmvnq_u32(vld1q_u32(s + x)));
#endif
        for (; x < n; ++x) d[x] = ~s[x];
        return;
    case 0xEE:  // SRCPAINT: s | d
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vorrq_u32(vld1q_u32(s + x), vld1q_u32(d + x)));
#endif
        for (; x < n; ++x) d[x] |= s[x];
        return;
    case 0x88:  // SRCAND: s & d
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vandq_u32(vld1q_u32(s + x), vld1q_u32(d + x)));
#endif
        for (; x < n; ++x) d[x] &= s[x];
        return;
    case 0x66:  // SRCINVERT: s ^ d
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, veorq_u32(vld1q_u32(s + x), vld1q_u32(d + x)));
#endif
        for (; x < n; ++x) d[x] ^= s[x];
        return;
    case 0x44:  // SRCERASE: s & ~d
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vbicq_u32(vld1q_u32(s + x), vld1q_u32(d + x)));
#endif
        for (; x < n; ++x) d[x] = s[x] & ~d[x];
        return;
    case 0xC0:  // MERGECOPY: p & s
#if defined(__ARM_NEON)
        {
            const uint32x4_t vp = vdupq_n_u32(pat);
            for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vandq_u32(vp, vld1q_u32(s + x)));
        }
#endif
        for (; x < n; ++x) d[x] = pat & s[x];
        return;
    case 0xBB:  // MERGEPAINT: ~s | d
#if defined(__ARM_NEON)
        for (; x + 4 <= n; x += 4) vst1q_u32(d + x, vornq_u32(vld1q_u32(d + x), vld1q_u32(s + x)));
#endif
        for (; x < n; ++x) d[x] = ~s[x] | d[x];
        return;
    case 0x5A:  // PATINVERT: p ^ d
        fill_rop_row(d, n, pat, code);
        return;
    default:
        for (; x < n; ++x) d[x] = rop3_fast(code, pat, s[x], d[x]);
        return;
    }
}

// Bit-exact glyph alpha blend row: matches (src * al + dst * (255 - al)) / 255 with al >= 250 opaque.
inline void text_alpha_row(u32* row, const u8* a, i32 n, u32 pixel) {
    if (n <= 0) return;
    const u32 sr = pixel >> 16 & 0xFF, sg = pixel >> 8 & 0xFF, sb = pixel & 0xFF;
    i32 xx = 0;
#if defined(__ARM_NEON)
    const uint8x8_t v_sr = vdup_n_u8(uint8_t(sr));
    const uint8x8_t v_sg = vdup_n_u8(uint8_t(sg));
    const uint8x8_t v_sb = vdup_n_u8(uint8_t(sb));
    const uint8x8_t v_255 = vdup_n_u8(255);
    const uint8x8_t v_250 = vdup_n_u8(250);
    const uint16x8_t v_1 = vdupq_n_u16(1);
    const uint32x4_t v_px = vdupq_n_u32(pixel);
    for (; xx + 8 <= n; xx += 8) {
        const uint8x8_t al = vld1_u8(a + xx);
        if (vmaxv_u8(al) == 0) continue;
        if (vminv_u8(al) >= 250) {
            vst1q_u32(row + xx, v_px);
            vst1q_u32(row + xx + 4, v_px);
            continue;
        }
        const uint8x8_t inv = vsub_u8(v_255, al);
        const uint8x8x4_t q = vld4_u8(reinterpret_cast<const uint8_t*>(row + xx));
        uint16x8_t b = vmlal_u8(vmull_u8(v_sb, al), q.val[0], inv);
        uint16x8_t g = vmlal_u8(vmull_u8(v_sg, al), q.val[1], inv);
        uint16x8_t r = vmlal_u8(vmull_u8(v_sr, al), q.val[2], inv);
        b = vaddq_u16(b, v_1);
        b = vaddq_u16(b, vshrq_n_u16(b, 8));
        g = vaddq_u16(g, v_1);
        g = vaddq_u16(g, vshrq_n_u16(g, 8));
        r = vaddq_u16(r, v_1);
        r = vaddq_u16(r, vshrq_n_u16(r, 8));
        const uint8x8_t m_zero = vceq_u8(al, vdup_n_u8(0));
        const uint8x8_t m_solid = vcge_u8(al, v_250);
        const uint8x8_t ob = vbsl_u8(m_solid, v_sb, vbsl_u8(m_zero, q.val[0], vshrn_n_u16(b, 8)));
        const uint8x8_t og = vbsl_u8(m_solid, v_sg, vbsl_u8(m_zero, q.val[1], vshrn_n_u16(g, 8)));
        const uint8x8_t or_ = vbsl_u8(m_solid, v_sr, vbsl_u8(m_zero, q.val[2], vshrn_n_u16(r, 8)));
        const uint8x8_t oa = vbsl_u8(m_zero, q.val[3], vdup_n_u8(0));
        const uint8x8x4_t out = {{ob, og, or_, oa}};
        vst4_u8(reinterpret_cast<uint8_t*>(row + xx), out);
    }
#endif
    for (; xx < n; ++xx) {
        const u32 al = a[xx];
        if (!al) continue;
        if (al >= 250) {
            row[xx] = pixel;
            continue;
        }
        const u32 dst = row[xx], inv = 255 - al;
        const u32 dr = div255_trunc(sr * al + (dst >> 16 & 0xFF) * inv);
        const u32 dg = div255_trunc(sg * al + (dst >> 8 & 0xFF) * inv);
        const u32 db = div255_trunc(sb * al + (dst & 0xFF) * inv);
        row[xx] = (dr << 16) | (dg << 8) | db;
    }
}

// Copies n B8G8R8A8 pixels to R8G8B8A8 with opaque alpha (0xFF) for direct Android Bitmap uploads.
inline void swap_rb_row(u32* dst, const u32* src, i32 n) {
    i32 x = 0;
#if defined(__ARM_NEON) && defined(__aarch64__)
    static constexpr uint8_t kIdx[16] = {
        2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15,
    };
    const uint8x16_t idx = vld1q_u8(kIdx);
    const uint32x4_t alpha = vdupq_n_u32(0xFF000000u);
    for (; x + 16 <= n; x += 16) {
        uint8x16_t p0 = vqtbl1q_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(src + x)), idx);
        uint8x16_t p1 = vqtbl1q_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(src + x + 4)), idx);
        uint8x16_t p2 = vqtbl1q_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(src + x + 8)), idx);
        uint8x16_t p3 = vqtbl1q_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(src + x + 12)), idx);
        vst1q_u32(dst + x, vorrq_u32(vreinterpretq_u32_u8(p0), alpha));
        vst1q_u32(dst + x + 4, vorrq_u32(vreinterpretq_u32_u8(p1), alpha));
        vst1q_u32(dst + x + 8, vorrq_u32(vreinterpretq_u32_u8(p2), alpha));
        vst1q_u32(dst + x + 12, vorrq_u32(vreinterpretq_u32_u8(p3), alpha));
    }
    for (; x + 4 <= n; x += 4) {
        uint8x16_t p = vqtbl1q_u8(vld1q_u8(reinterpret_cast<const uint8_t*>(src + x)), idx);
        vst1q_u32(dst + x, vorrq_u32(vreinterpretq_u32_u8(p), alpha));
    }
#endif
    for (; x < n; ++x) {
        const u32 p = src[x];
        dst[x] = 0xFF000000u | ((p & 0x00FF0000u) >> 16) | (p & 0x0000FF00u) | ((p & 0x000000FFu) << 16);
    }
}

}  // namespace pn::win32k
