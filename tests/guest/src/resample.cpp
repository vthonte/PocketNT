// The library that programs play and record with changes the rate of their sound. A tone has to come out as loud as it went in, and
// nothing else with it: what the lower rate cannot hold has to be gone. Needs no speaker: it is the library's own code.
#include "../../../driver/audio/stream.cpp"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Whatever is read behind the end of something is not a number, and is heard.
void* operator new(size_t n) { return memset(malloc(n + 4096), 0xff, n + 4096); }
void operator delete(void* p) noexcept { free(p); }
void operator delete(void* p, size_t) noexcept { free(p); }

static double level(const std::vector<Frame> &v, double turns) {  // of one tone, in dB
    double re = 0, im = 0, sum = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const double w = 0.5 - 0.5 * cos(2 * M_PI * double(i) / double(v.size()));
        re += v[i].left * w * cos(2 * M_PI * turns * double(i)), im += v[i].left * w * sin(2 * M_PI * turns * double(i)), sum += w;
    }
    return 20 * log10(2 * hypot(re, im) / sum + 1e-9);
}

static std::vector<Frame> through(int from, int to, int tone, size_t piece) {
    Resampler r;
    std::vector<Frame> in(static_cast<size_t>(from / 5)), out;
    for (size_t i = 0; i < in.size(); ++i) in[i].left = in[i].right = static_cast<float>(sin(2 * M_PI * tone * double(i) / from));
    r.set(from, to);
    for (size_t i = 0; i < in.size(); i += piece) r.run(&in[i], std::min(piece, in.size() - i), out);
    return out;
}

static void tone(int from, int to, int hz) {
    std::vector<Frame> out = through(from, to, hz, 480), same = through(from, to, hz, 7);
    bool pieces = out.size() == same.size();
    for (size_t i = 0; pieces && i < out.size(); ++i) pieces = fabsf(out[i].left - same[i].left) < 1e-5f && fabsf(out[i].right - same[i].right) < 1e-5f;
    const long missing = lround(double(to) / 5 - double(out.size()));
    out.erase(out.begin(), out.begin() + to / 100);
    double own = hz * 2 < to ? level(out, double(hz) / to) : 0, other = -200;
    for (int f = 100; f * 2 < to; f += 100)
        if (abs(f - hz) > 100) other = std::max(other, level(out, double(f) / to));
    printf("%d to %d Hz, a tone of %d: %s, anything else %s, in other pieces %s, all but its end %s\n", from, to, hz,
           hz * 2 >= to ? "gone" : fabs(own) < 0.5 ? "as loud" : "not as loud", other < -60 ? "no" : "yes", pieces ? "the same" : "different",
           missing >= 0 && missing < to / 200 ? "there" : "missing");
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    tone(48000, 16000, 3000);
    tone(48000, 16000, 9000);
    tone(48000, 16000, 12000);
    tone(48000, 8000, 5000);
    tone(16000, 48000, 5000);
    tone(24000, 48000, 9000);
    tone(44100, 48000, 15000);
    tone(48000, 44100, 23000);
    // While it runs: the wave goes on without a step.
    Resampler r;
    std::vector<Frame> in(48000), out;
    for (size_t i = 0; i < in.size(); ++i) in[i].left = in[i].right = static_cast<float>(sin(2 * M_PI * 440 * double(i) / 48000));
    r.set(48000, 48000);
    const double rates[] = {48000, 47900, 48100, 96000, 24000, 48000};
    for (size_t i = 0; i < 6; ++i) {
        if (i) r.change(rates[i], 48000);
        r.run(&in[i * 8000], 8000, out);
    }
    float most = 0;
    for (size_t i = 100; i < out.size(); ++i) most = std::max(most, fabsf(out[i].left - out[i - 1].left));
    printf("the rate changes while it runs: %s\n", most < 0.13f ? "smooth" : "a step");
    return 0;
}
