// Blocks of BC1 as blocks of ASTC 4x4, for GPUs that have these and not those (Mali). After the Khronos Data Format Specification,
// "ASTC compressed texture image formats". A block of BC1 fits into one of ASTC nearly as it is: two end points, and a weight for each texel.
#include "bptc.hpp"

#include <array>
#include <bit>
#include <cstring>
#include <utility>

namespace bptc {
namespace {

constexpr uint32_t kWeights3 = 0x51, kWeights4 = 0x42;  // block modes: 4x4 weights that are 0, 32 and 64, or 0, 21, 43 and 64
constexpr uint32_t kGrey = 4, kRgb = 8, kRgba = 12;     // what the end points of a partition are: grey with alpha, RGB, RGBA

struct Rgb {
    int c[3];
    int sum() const { return c[0] + c[1] + c[2]; }
};
Rgb rgb_of(uint32_t c) {
    const int r = c >> 11 & 31, g = c >> 5 & 63, b = c & 31;
    return {{r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2}};
}

struct Bits {
    uint64_t lo = 0, hi = 0;
    int at = 0;
    void put(uint32_t v, int bits) {
        if (at < 64) lo |= uint64_t(v) << at;
        if (at + bits > 64) hi |= at < 64 ? uint64_t(v) >> (64 - at) : uint64_t(v) << (at - 64);
        at += bits;
    }
    // The weights begin at the last bit of the block and go backwards.
    void finish(uint32_t weights, uint8_t out[16]) {
        uint32_t w = weights;
        w = (w & 0x55555555) << 1 | (w >> 1 & 0x55555555);
        w = (w & 0x33333333) << 2 | (w >> 2 & 0x33333333);
        w = (w & 0x0F0F0F0F) << 4 | (w >> 4 & 0x0F0F0F0F);
        w = (w & 0x00FF00FF) << 8 | (w >> 8 & 0x00FF00FF);
        hi |= uint64_t(w << 16 | w >> 16) << 32;
        memcpy(out, &lo, 8), memcpy(out + 8, &hi, 8);
    }
};

// Five numbers from 0 to 2 are in 8 bits.
constexpr auto kTrits = [] {
    std::array<uint8_t, 243> all{};
    for (int t = 255; t >= 0; --t) {
        auto bit = [&](int v, int i) { return v >> i & 1; };
        int c, n[5];
        if ((t >> 2 & 7) == 7) c = (t >> 5 & 7) << 2 | (t & 3), n[4] = n[3] = 2;
        else {
            c = t & 31;
            if ((t >> 5 & 3) == 3) n[4] = 2, n[3] = bit(t, 7);
            else n[4] = bit(t, 7), n[3] = t >> 5 & 3;
        }
        if ((c & 3) == 3) n[2] = 2, n[1] = bit(c, 4), n[0] = bit(c, 3) << 1 | (bit(c, 2) & ~bit(c, 3));
        else if ((c >> 2 & 3) == 3) n[2] = 2, n[1] = 2, n[0] = c & 3;
        else n[2] = bit(c, 4), n[1] = c >> 2 & 3, n[0] = bit(c, 1) << 1 | (bit(c, 0) & ~bit(c, 1));
        all[n[0] + 3 * n[1] + 9 * n[2] + 27 * n[3] + 81 * n[4]] = uint8_t(t);
    }
    return all;
}();
uint32_t pack_trits(const uint8_t w[16]) {
    uint32_t all = uint32_t(w[15]) << 24;
    for (int i = 0; i < 3; ++i, w += 5) all |= uint32_t(kTrits[w[0] + 3 * w[1] + 9 * w[2] + 27 * w[3] + 81 * w[4]]) << (8 * i);
    return all;
}

// How ASTC can divide 16 texels into two partitions: only in the ways that this function of a number of 10 bits gives.
uint16_t second_partition(uint32_t seed) {
    uint32_t r = seed + 1024;
    r ^= r >> 15, r *= 0xEEDE0891, r ^= r >> 5, r += r << 16, r ^= r >> 7, r ^= r >> 3, r ^= r << 6, r ^= r >> 17;
    const int one = seed & 2 ? 4 : 5, a = seed & 1 ? one : 5, b = seed & 1 ? 5 : one;
    auto factor = [&](int at, int shift) { return (r >> at & 15) * (r >> at & 15) >> shift; };
    const uint32_t ax = factor(0, a), ay = factor(4, b), bx = factor(8, a), by = factor(12, b);
    uint16_t mask = 0;
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t x = i % 4 * 2, y = i / 4 * 2;  // small blocks count in twos
        if (((ax * x + ay * y + (r >> 14)) & 63) < ((bx * x + by * y + (r >> 10)) & 63)) mask |= uint16_t(1 << i);
    }
    return mask;
}
struct Split {
    uint16_t mask, seed;
    bool second;  // the texels of the mask are in the second partition
};
struct Splits {
    Split all[2048];
    int count = 0;
    uint16_t of[65536] = {};  // by the mask, from 1
    Splits() {
        for (uint16_t seed = 0; seed < 1024; ++seed)
            for (const uint16_t mask = second_partition(seed); bool second : {true, false}) {
                const uint16_t m = second ? mask : uint16_t(~mask);
                if (!m || m == 0xFFFF || of[m]) continue;
                all[count] = {m, seed, second};
                of[m] = uint16_t(++count);
            }
    }

    // Those with the fewest texels besides the ones asked for, from 1, then nought. Leaves have the same few shapes over and over.
    static constexpr int kClose = 8;
    const uint16_t* close_to(uint16_t mask) {
        uint16_t* const have = close[mask];
        if (known[mask]) return have;
        int extra[kClose], n = 0;
        for (int i = 0; i < count; ++i) {
            if (mask & ~all[i].mask) continue;
            const int more = std::popcount(uint16_t(all[i].mask & ~mask));
            if (n == kClose && more >= extra[n - 1]) continue;
            int at = n < kClose ? n++ : n - 1;
            for (; at && extra[at - 1] > more; --at) extra[at] = extra[at - 1], have[at] = have[at - 1];
            extra[at] = more, have[at] = uint16_t(i + 1);
        }
        known[mask] = true;
        return have;
    }

private:
    uint16_t close[65536][kClose] = {};
    bool known[65536] = {};
};

void one_color(const Rgb& c, int alpha, uint8_t out[16]) {
    const uint16_t all[8] = {0xFDFC, 0xFFFF, 0xFFFF, 0xFFFF, uint16_t(c.c[0] * 257), uint16_t(c.c[1] * 257), uint16_t(c.c[2] * 257), uint16_t(alpha * 257)};
    memcpy(out, all, 16);
}

// One color, or black and transparent.
void color_or_nothing(const Rgb& c, uint32_t nothing, uint8_t out[16]) {
    Bits b;
    b.put(kWeights4 | kRgba << 13, 17);
    for (int v : c.c) b.put(uint32_t(v) << 8, 16);
    b.put(255 << 8, 16);
    uint32_t w = 0;
    for (int i = 0; i < 16; ++i)
        if (!(nothing >> i & 1)) w |= 3u << (2 * i);
    b.finish(w, out);
}

// Colors between two, whose sum must not be less in the second: that would mean something else.
void between(uint32_t mode, const Rgb& a, const Rgb& z, uint32_t weights, uint8_t out[16]) {
    Bits b;
    b.put(mode | kRgb << 13, 17);
    for (int i = 0; i < 3; ++i) b.put(uint32_t(a.c[i] | z.c[i] << 8), 16);
    b.finish(weights, out);
}
}  // namespace

void transcode_bc1(const uint8_t block[8], uint8_t out[16]) {
    const uint32_t c0 = block[0] | block[1] << 8, c1 = block[2] | block[3] << 8;
    const uint32_t index = block[4] | block[5] << 8 | block[6] << 16 | uint32_t(block[7]) << 24;
    Rgb a = rgb_of(c0), z = rgb_of(c1);
    if (c0 > c1) {
        if (!index) return one_color(a, 255, out);
        if (index == 0x55555555) return one_color(z, 255, out);
        // The weights are 21 and 43 of 64, not thirds: with colors far apart that is one too much, which their ends make good.
        if (index & 0xAAAAAAAA)
            for (int i = 0; i < 3; ++i) {
                const int d = z.c[i] - a.c[i], by = d >= 165 ? 1 : d <= -165 ? -1 : 0;
                a.c[i] += by, z.c[i] -= by;
            }
        const uint32_t low = index & 0x55555555, high = index >> 1 & 0x55555555;
        uint32_t w = low << 1 | (low ^ high);  // 0, 1, 2, 3 are 0, 3, 1, 2
        if (a.sum() > z.sum()) std::swap(a, z), w = ~w;
        return between(kWeights4, a, z, w, out);
    }

    // The two colors, the one in the middle, and nothing: black and transparent.
    uint16_t of[4] = {};
    for (int i = 0; i < 16; ++i) of[index >> (2 * i) & 3] |= uint16_t(1 << i);
    const Rgb middle{{(a.c[0] + z.c[0]) / 2, (a.c[1] + z.c[1]) / 2, (a.c[2] + z.c[2]) / 2}};
    const uint16_t nothing = of[3];
    if (nothing == 0xFFFF) return one_color({}, 0, out);
    const Rgb* only = c0 == c1 || !(of[1] | of[2]) ? &a : !(of[0] | of[2]) ? &z : !(of[0] | of[1]) ? &middle : nullptr;
    if (only) return nothing ? color_or_nothing(*only, nothing, out) : one_color(*only, 255, out);

    const bool turned = a.sum() > z.sum();
    if (turned) std::swap(a, z), std::swap(of[0], of[1]);
    uint8_t w[16];
    for (int i = 0; i < 16; ++i) w[i] = of[1] >> i & 1 ? 2 : of[2] >> i & 1;
    if (!nothing) return between(kWeights3, a, z, pack_trits(w), out);

    // What is nothing gets a partition of its own. If there is none of its shape, one that has more: these texels are all of one color then,
    // so the best is where they are most alike. What is transparent stays so and black, and nothing else does.
    static Splits splits;  // only the thread that uploads is here
    const Split* best = nullptr;
    Rgb mean{};
    if (const uint16_t at = splits.of[nothing]) {
        best = &splits.all[at - 1];
    } else {
        auto spread = [&](uint16_t mask, Rgb* mean) {
            const int n0 = std::popcount(uint16_t(mask & of[0])), n1 = std::popcount(uint16_t(mask & of[1])), n2 = std::popcount(uint16_t(mask & of[2]));
            const int n = n0 + n1 + n2, sum = 2 * n1 + n2;
            if (mean)
                for (int i = 0; i < 3; ++i) mean->c[i] = (a.c[i] * (2 * n - sum) + z.c[i] * sum + n) / (2 * n);
            return float(4 * n1 + n2) - float(sum * sum) / float(n);
        };
        float least = spread(0xFFFF, &mean);
        const uint16_t* close = splits.close_to(nothing);
        for (int i = 0; i < Splits::kClose && close[i] && least > 0; ++i) {
            const Split& s = splits.all[close[i] - 1];
            if (const float v = spread(s.mask, nullptr); v < least) least = v, best = &s;
        }
        if (!best) return color_or_nothing(mean, nothing, out);
        spread(best->mask, &mean);
    }
    const bool exact = best->mask == nothing;
    for (int i = 0; i < 16; ++i)
        if (best->mask >> i & 1) w[i] = nothing >> i & 1 ? 0 : 2;
    // Which kinds of end points the partitions have: the lesser of the two, and which of them has the greater.
    const uint32_t kinds = exact ? (kGrey / 4 + 1) | (best->second ? 1 : 2) << 2 : (kRgb / 4 + 1) | (best->second ? 2 : 1) << 2;
    const int bits = exact ? 7 : 5;
    auto near = [&](int v) { return uint32_t(v * ((1 << bits) - 1) + 127) / 255; };
    uint32_t ends[2][3], sum[2] = {};
    for (int i = 0; i < 3; ++i) ends[0][i] = near(a.c[i]), ends[1][i] = near(z.c[i]);
    for (int k = 0; k < 2; ++k)
        for (uint32_t v : ends[k]) sum[k] += v << (8 - bits) | v >> (2 * bits - 8);
    if (sum[0] > sum[1]) {  // rounding can turn them
        std::swap(ends[0], ends[1]);
        for (int i = 0; i < 16; ++i)
            if (!(best->mask >> i & 1)) w[i] = 2 - w[i];
    }
    Bits b;
    b.put(kWeights3 | 1 << 11 | uint32_t(best->seed) << 13 | kinds << 23, 29);
    for (bool second : {false, true}) {
        if (second != best->second) {
            for (int i = 0; i < 3; ++i) b.put(ends[0][i], bits), b.put(ends[1][i], bits);
        } else if (exact) {
            b.put(0, 4 * bits);
        } else {
            for (int v : mean.c) b.put(0, bits), b.put(near(v), bits);
            b.put(0, bits), b.put(31, bits);
        }
    }
    b.finish(pack_trits(w), out);
}

}  // namespace bptc
