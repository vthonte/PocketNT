// The process that has the system's audio. It mixes what the session's programs play into one stream
// and hands the microphone to those that record. The kernel starts it when a stream starts to run
// (kernel/src/win32k/host.cpp), with the session's sound memory as descriptor 3; when nothing has
// run for a while it ends by itself. The system's part is behind device.hpp: aaudio.cpp for Android,
// sdl.cpp for Linux, vsock.cpp for the Linux in the virtual machine on a Mac.
//
// POCKETNT_SOUND=file.wav writes what would be heard into a file instead, at the same speed.
#include <errno.h>
#include <linux/futex.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <bit>
#include <memory>

#include "device.hpp"

using namespace sound;

Shared* g_shared;

namespace {

std::atomic<bool> g_failed{false};  // a stream broke off: open it anew

long futex(std::atomic<uint32_t>& w, int op, uint32_t val, const timespec* ts = nullptr) {
    return syscall(SYS_futex, reinterpret_cast<uint32_t*>(&w), op, val, ts, nullptr, 0);
}

float value(const std::atomic<uint32_t>& bits) { return std::bit_cast<float>(bits.load(std::memory_order_relaxed)); }

}  // namespace

void ticked() {
    g_shared->tick.fetch_add(1);
    futex(g_shared->tick, FUTEX_WAKE, 0x7FFFFFFF);
}

void broke() {
    g_failed = true;
    g_shared->wake.fetch_add(1);
    futex(g_shared->wake, FUTEX_WAKE, 1);
}

constexpr uint32_t kRamp = 64;  // ~1.3 ms fade: prevents clicks on start, stop, underrun, and gain steps

struct MixState {
    uint32_t pid = 0;
    bool active = false;
    bool priming = false;
    uint32_t preroll = 0;
    uint32_t waited = 0;
    uint32_t stale = 0;
    uint64_t last_avail = 0;
    uint32_t dry = 0;  // frames for which nothing has come, after something had
    uint32_t fade_in = 0;
    float last_l = 0, last_r = 0;
    float gain[2] = {1.0f, 1.0f};
};
MixState g_mix[kStreams];

constexpr uint32_t kMostCushion = kPeriod * 4;

// A stream begins with what earlier ones have taught.
void begin(MixState& st) {
    st.preroll = g_shared->cushion.load(std::memory_order_relaxed);
    st.priming = st.preroll > 0;
}

// Nothing came for a moment, and then it went on: the program was late, and did not end its sound.
void came_late(MixState& st) {
    if (st.dry && st.dry < kRate / 5) {
        const uint32_t now = g_shared->cushion.load(std::memory_order_relaxed);
        g_shared->cushion.store(std::min(kMostCushion, now + kPeriod), std::memory_order_relaxed);
        st.preroll = std::max(st.preroll, std::min(kMostCushion, now + kPeriod));
    }
    st.dry = 0;
}

void ran_dry(MixState& st, uint32_t missing) {
    st.active = false;
    st.last_l = st.last_r = 0;
    st.fade_in = kRamp;
    st.dry = std::max(1u, missing);
    st.priming = true;
    st.waited = 0;
    st.stale = 0;
    st.last_avail = 0;
}
float g_master_gain = 1.0f;

void fade_tail(Frame* out, uint32_t n, float l, float r) {
    if (l == 0 && r == 0) return;
    const uint32_t len = std::min(n, kRamp);
    for (uint32_t j = 0; j < len; ++j) {
        const float w = float(len - j) / float(len + 1);
        out[j].left += l * w;
        out[j].right += r * w;
    }
}

void capture_loopback(const Frame* mixed, uint32_t n) {
    for (uint32_t i = 0; i < kStreams; ++i) {
        Stream& s = g_shared->streams[i];
        if (!s.pid || !s.running || s.recording != 2) continue;
        s.restart.exchange(0, std::memory_order_acq_rel);
        uint64_t at = s.written;
        Frame* ring = sound::ring(g_shared, i);
        float left = value(s.gain[0]), right = value(s.gain[1]), peak[2] = {};
        uint32_t k = static_cast<uint32_t>(std::min<uint64_t>(n, kRingFrames - std::min<uint64_t>(at - s.read, kRingFrames)));
        for (uint32_t j = 0; j < k; ++j) {
            Frame f{mixed[j].left * left, mixed[j].right * right};
            peak[0] = std::max(peak[0], fabsf(f.left));
            peak[1] = std::max(peak[1], fabsf(f.right));
            ring[(at + j) % kRingFrames] = f;
        }
        for (int c = 0; c < 2; ++c) s.peak[c] = std::bit_cast<uint32_t>(peak[c]);
        s.written.compare_exchange_strong(at, at + k);
    }
}

void mix(Frame* out, uint32_t n) {
    memset(out, 0, n * sizeof(Frame));
    for (uint32_t i = 0; i < kStreams; ++i) {
        Stream& s = g_shared->streams[i];
        MixState& st = g_mix[i];
        const uint32_t pid = s.pid.load(std::memory_order_acquire);
        const bool restarted = s.restart.exchange(0, std::memory_order_acq_rel) != 0;
        if (!pid || s.recording != 0) {
            if (st.active) fade_tail(out, n, st.last_l, st.last_r);
            st = {};
            continue;
        }
        if (pid != st.pid || restarted) {
            if (st.active) fade_tail(out, n, st.last_l, st.last_r);
            st = {};
            st.pid = pid;
            begin(st);
            st.gain[0] = value(s.gain[0]);
            st.gain[1] = value(s.gain[1]);
            st.fade_in = kRamp;
        }
        if (!s.running.load(std::memory_order_acquire)) {
            if (st.active) fade_tail(out, n, st.last_l, st.last_r);
            st.active = false;
            st.priming = st.preroll > 0;
            st.dry = 0;
            st.waited = 0;
            st.stale = 0;
            st.last_avail = 0;
            st.last_l = st.last_r = 0;
            st.fade_in = kRamp;
            continue;
        }
        const uint64_t at = s.read.load(std::memory_order_acquire);
        const uint64_t there = s.written.load(std::memory_order_acquire);
        const uint64_t avail = there > at ? there - at : 0;
        // A stream that fell behind rebuilds a small cushion before resuming; release once the client
        // stops adding frames for >1.5 periods (buffer full or short sound).
        if (avail) came_late(st);
        else if (st.dry) st.dry = std::min(st.dry + n, kRate);
        if (st.priming) {
            if (avail == 0) {
                for (int c = 0; c < 2; ++c) s.peak[c] = 0;
                continue;
            }
            if (st.waited > 0 && avail <= st.last_avail) st.stale += n;
            else st.stale = 0;
            const bool stuck = st.stale >= kPeriod + kPeriod / 2;
            if (avail < st.preroll && !stuck && st.waited < st.preroll + kPeriod * 2) {
                st.last_avail = avail;
                st.waited += n;
                for (int c = 0; c < 2; ++c) s.peak[c] = 0;
                continue;
            }
            st.priming = false;
            st.waited = 0;
            st.stale = 0;
            st.last_avail = 0;
        }
        if (avail == 0) {
            if (st.active) {
                fade_tail(out, n, st.last_l, st.last_r);
                ran_dry(st, n);
            }
            for (int c = 0; c < 2; ++c) s.peak[c] = 0;
            continue;
        }
        const uint32_t k = static_cast<uint32_t>(std::min<uint64_t>(n, avail));
        const Frame* ring = sound::ring(g_shared, i);
        const float target_l = value(s.gain[0]), target_r = value(s.gain[1]);
        const float start_l = st.gain[0], start_r = st.gain[1];
        const uint32_t gain_ramp = (target_l != start_l || target_r != start_r) ? std::min(k, kRamp) : 0;
        float peak[2] = {};
        float last_l = st.last_l, last_r = st.last_r;
        for (uint32_t j = 0; j < k; ++j) {
            const Frame& f = ring[(at + j) % kRingFrames];
            peak[0] = std::max(peak[0], fabsf(f.left));
            peak[1] = std::max(peak[1], fabsf(f.right));
            float gl = target_l, gr = target_r;
            if (gain_ramp && j < gain_ramp) {
                const float t = float(j + 1) / float(gain_ramp);
                gl = start_l + (target_l - start_l) * t;
                gr = start_r + (target_r - start_r) * t;
            }
            float env = 1.0f;
            if (st.fade_in > 0) {
                env = float(kRamp - st.fade_in + 1) / float(kRamp);
                --st.fade_in;
            }
            last_l = f.left * gl * env;
            last_r = f.right * gr * env;
            out[j].left += last_l;
            out[j].right += last_r;
        }
        st.gain[0] = target_l;
        st.gain[1] = target_r;
        st.last_l = last_l;
        st.last_r = last_r;
        st.active = true;
        if (k < n) {
            fade_tail(out + k, n - k, last_l, last_r);
            ran_dry(st, n - k);
        }
        for (int c = 0; c < 2; ++c) s.peak[c] = std::bit_cast<uint32_t>(peak[c]);
        uint64_t expected = at;
        s.read.compare_exchange_strong(expected, at + k);  // not if it was reset meanwhile
    }
    Shared::Level& all = g_shared->level[0];
    const float target_gain = all.mute ? 0 : value(all.gain);
    const float start_gain = g_master_gain;
    const uint32_t master_ramp = target_gain != start_gain ? std::min(n, kRamp) : 0;
    float peak[2] = {};
    for (uint32_t j = 0; j < n; ++j) {
        float gain = target_gain;
        if (master_ramp && j < master_ramp) gain = start_gain + (target_gain - start_gain) * (float(j + 1) / float(master_ramp));
        out[j].left = std::clamp(out[j].left * gain, -1.0f, 1.0f);
        out[j].right = std::clamp(out[j].right * gain, -1.0f, 1.0f);
        peak[0] = std::max(peak[0], fabsf(out[j].left));
        peak[1] = std::max(peak[1], fabsf(out[j].right));
    }
    g_master_gain = target_gain;
    for (int c = 0; c < 2; ++c) all.peak[c] = std::bit_cast<uint32_t>(peak[c]);
    capture_loopback(out, n);
}

void record(const float* mono, uint32_t n) {
    Shared::Level& all = g_shared->level[1];
    const float gain_all = all.mute ? 0 : value(all.gain);
    float peak_all = 0;
    for (uint32_t j = 0; mono && j < n; ++j) peak_all = std::max(peak_all, fabsf(mono[j] * gain_all));
    for (auto& p : all.peak) p = std::bit_cast<uint32_t>(peak_all);
    for (uint32_t i = 0; i < kStreams; ++i) {
        Stream& s = g_shared->streams[i];
        if (!s.pid || !s.running || s.recording != 1) continue;
        uint64_t at = s.written;
        Frame* ring = sound::ring(g_shared, i);
        float gain = value(s.gain[0]) * gain_all, peak = 0;
        // Who does not fetch what was recorded loses the newest.
        uint32_t k = static_cast<uint32_t>(std::min<uint64_t>(n, kRingFrames - std::min<uint64_t>(at - s.read, kRingFrames)));
        for (uint32_t j = 0; j < k; ++j) {
            float v = mono ? mono[j] * gain : 0;
            peak = std::max(peak, fabsf(v));
            ring[(at + j) % kRingFrames] = {v, v};
        }
        for (int c = 0; c < 2; ++c) s.peak[c] = std::bit_cast<uint32_t>(peak);
        s.written = at + k;
    }
}

namespace {

uint64_t now_ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ull + t.tv_nsec;
}

struct Wav {
    FILE* f = nullptr;
    uint32_t bytes = 0;
    explicit Wav(const char* path) : f(path ? fopen(path, "wb") : nullptr) { header(); }
    void header() {
        if (!f) return;
        struct {
            char riff[4] = {'R', 'I', 'F', 'F'};
            uint32_t size;
            char wave[8] = {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '};
            uint32_t fmt = 16;
            uint16_t tag = 1, channels = 2;
            uint32_t rate = kRate, per_second = kRate * 4;
            uint16_t align = 4, bits = 16;
            char data[4] = {'d', 'a', 't', 'a'};
            uint32_t length;
        } h;
        h.size = 36 + bytes;
        h.length = bytes;
        fseek(f, 0, SEEK_SET);
        fwrite(&h, sizeof h, 1, f);
        fseek(f, 0, SEEK_END);
        fflush(f);
    }
    void add(const Frame* p, uint32_t n) {
        for (uint32_t i = 0; f && i < n; ++i) {
            int16_t v[2] = {static_cast<int16_t>(p[i].left * 32767), static_cast<int16_t>(p[i].right * 32767)};
            bytes += static_cast<uint32_t>(fwrite(v, 1, 4, f));
        }
    }
};

}  // namespace

int sound_main() {
    void* p = mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_SHARED, 3, 0);
    if (p == MAP_FAILED) return 1;
    g_shared = static_cast<Shared*>(p);
    signal(SIGPIPE, SIG_IGN);
    const char* file = getenv("POCKETNT_SOUND");
    Wav wav(file);
    g_shared->latency = 0;
    g_shared->wanted = 0;
    g_shared->alive = 1;
    std::unique_ptr<Device> out, in;
    uint64_t last_out = now_ns(), last_in = 0, last_look = 0, clock_at = now_ns(), retry_out = 0, retry_in = 0;
    for (;;) {
        uint32_t seen = g_shared->wake;
        uint64_t now = now_ns();
        bool plays = false, records = false, loopbacks = false;
        for (Stream& s : g_shared->streams) {
            uint32_t pid = s.pid;
            if (!pid) continue;
            if (now - last_look > 1000000000ull && kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH) {
                s.running = 0;
                s.pid.compare_exchange_strong(pid, 0);
                continue;
            }
            if (s.running) {
                if (s.recording == 0) plays = true;
                else if (s.recording == 1) records = true;
                else if (s.recording == 2) loopbacks = true;
            }
        }
        if (now - last_look > 1000000000ull) last_look = now;
        if (plays) last_out = now;
        if (records) last_in = now;
        if (g_failed.exchange(false)) out.reset(), in.reset();
        // The system's audio sleeps when nothing has played for some seconds.
        if (out && now - last_out > 3000000000ull) out.reset();
        if (in && now - last_in > 1000000000ull) {
            in.reset();
            for (auto& p : g_shared->level[1].peak) p = 0;
        }
        if (!file && plays && !out && now >= retry_out && !(out = open_device(false))) retry_out = now + 2000000000ull;
        if (!file && records && !in && now >= retry_in && !(in = open_device(true))) retry_in = now + 2000000000ull;
        if (!plays && !records && !loopbacks && now - std::max(last_out, last_in) > 10000000000ull) {
            wav.header();
            g_shared->alive = 0;
            // Something may have started just now, and found this process alive.
            bool runs = false;
            for (Stream& s : g_shared->streams) runs |= s.pid && s.running;
            if (!runs) return 0;
            g_shared->alive = 1;
        }
        // Without a device the time still passes, for whoever plays or records.
        bool pace_out = plays && !out, pace_in = records && !in;
        if (pace_out || pace_in) {
            if (now > clock_at + 200000000ull) clock_at = now;
            while (clock_at <= now) {
                clock_at += uint64_t(kPeriod) * 1000000000 / kRate;
                Frame period[kPeriod];
                if (pace_out) mix(period, kPeriod), wav.add(period, kPeriod);
                if (pace_in) record(nullptr, kPeriod);
                ticked();
            }
            if (file) wav.header();
            timespec ts{0, static_cast<long>(clock_at - now_ns() < 20000000 ? clock_at - now_ns() : 1000000)};
            futex(g_shared->wake, FUTEX_WAIT, seen, &ts);
            continue;
        }
        timespec ts{0, 250000000};
        futex(g_shared->wake, FUTEX_WAIT, seen, &ts);
    }
}
