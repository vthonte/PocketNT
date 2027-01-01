// The sound device. A handle is a stream: a ring of frames in memory that every process of the
// session shares with the one that has Android's audio (driver/sound), which the session's host
// starts when a stream first runs.
#include "sound.hpp"

#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>

#include "../../../driver/common/sound.hpp"
#include "../log.hpp"
#include "../win32k/session.hpp"
#include "../win32k/window.hpp"

namespace pn {
namespace {

using sound::Frame, sound::Shared, sound::Stream;

Shared* shared() {
    static Shared* s = [] {
        void* p = mmap(nullptr, sound::kSize, PROT_READ | PROT_WRITE, MAP_SHARED, win32k::kSoundFd, 0);
        return p == MAP_FAILED ? nullptr : static_cast<Shared*>(p);
    }();
    return s;
}

u64 clock_us() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return u64(ts.tv_sec) * 1'000'000 + u64(ts.tv_nsec) / 1000;
}

struct Open {
    int stream = -1;
    std::atomic<u64> silent_since{0};  // us: up to then the stream went on by itself; 0 while somebody plays it
    ~Open() {
        if (stream < 0) return;
        Stream& s = shared()->streams[stream];
        s.running = 0;
        s.pid = 0;
    }
};

// Where nobody plays sound, as on a computer without it, streams go on in silence, in their own time: games and players take
// it from them, and would stand still. The one that plays gets a second to come.
void go_on(Shared* all, Open& o) {
    Stream& s = all->streams[o.stream];
    if (all->alive) all->silent = 0;
    if (all->alive || !s.running) {
        o.silent_since = 0;
        return;
    }
    const u64 now = clock_us();
    u64 since = o.silent_since;
    if (!since) return void(o.silent_since.compare_exchange_strong(since, all->silent ? now : now + 1'000'000));
    if (now < since + 10'000) return;
    all->silent = 1;
    const u64 periods = (now - since) / 10'000;
    if (!o.silent_since.compare_exchange_strong(since, since + periods * 10'000)) return;  // another thread has done it
    const u64 frames = periods * sound::kPeriod, at = s.read, end = s.written;
    if (!s.recording) {
        s.read = at + std::min(frames, end - at);
        return;
    }
    const u64 n = std::min<u64>(frames, sound::kRingFrames - std::min<u64>(end - at, sound::kRingFrames));
    Frame* ring = sound::ring(all, static_cast<u32>(o.stream));
    for (u64 i = 0; i < n; ++i) ring[(end + i) % sound::kRingFrames] = {};
    s.written = end + n;
}

long futex(std::atomic<u32>& w, int op, u32 val, const timespec* ts = nullptr) {
    return syscall(SYS_futex, reinterpret_cast<u32*>(&w), op, val, ts, nullptr, 0);
}

void copy(Frame* ring, u64 at, Frame* frames, u32 n, bool into) {
    while (n) {
        u32 start = static_cast<u32>(at % sound::kRingFrames), k = std::min(n, sound::kRingFrames - start);
        if (into) std::memcpy(ring + start, frames, k * sizeof(Frame));
        else std::memcpy(frames, ring + start, k * sizeof(Frame));
        at += k, frames += k, n -= k;
    }
}

int take_stream(u32 mode) {
    Shared* s = shared();
    for (u32 i = 0; i < sound::kStreams; ++i) {
        Stream& t = s->streams[i];
        u32 nobody = 0;
        if (!t.pid.compare_exchange_strong(nobody, static_cast<u32>(getpid()))) continue;
        t.running = 0;
        t.recording = mode;
        t.written = t.read = 0;
        t.restart = 0;
        for (int c = 0; c < 2; ++c) t.gain[c] = std::bit_cast<u32>(1.0f), t.peak[c] = 0;
        return static_cast<int>(i);
    }
    return -1;
}

}  // namespace

void sound_open(File& f) { f.state = std::make_shared<Open>(); }

NTSTATUS sound_ioctl(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info) {
    Shared* all = shared();
    auto* open = static_cast<Open*>(f.state.get());
    if (!all || !open) return st::OBJECT_NAME_NOT_FOUND;
    sound::Request r{};
    if (code != sound::kWrite) std::memcpy(&r, gp<void>(in), std::min<u32>(in_len, sizeof r));
    if (code == sound::kMaster) {
        auto& level = all->level[r.value & 4 ? 1 : 0];
        if (r.value & 1) level.gain = std::bit_cast<u32>(r.gain[0]);
        if (r.value & 2) level.mute = r.value2 != 0;
        if (out_len < sizeof(sound::Master)) return st::SUCCESS;
        auto peak = [&](int c) { return all->alive ? std::bit_cast<float>(level.peak[c].load()) : 0; };
        *gp<sound::Master>(out) = {std::bit_cast<float>(level.gain.load()), level.mute, {peak(0), peak(1)}};
        info = sizeof(sound::Master);
        return st::SUCCESS;
    }
    if (code == sound::kOpen) {
        if (open->stream >= 0 || r.value > 2) return st::INVALID_PARAMETER;
        open->stream = take_stream(static_cast<u32>(r.value));
        return open->stream < 0 ? st::NO_MEMORY : st::SUCCESS;
    }
    if (open->stream < 0) return st::INVALID_PARAMETER;
    Stream& s = all->streams[open->stream];
    Frame* ring = sound::ring(all, open->stream);
    switch (code) {
        case sound::kStart:
            s.running = 1;
            all->wake.fetch_add(1);
            futex(all->wake, FUTEX_WAKE, 1);
            if (!all->alive && !all->wanted.exchange(1)) win32k::display().ev.notify_all();
            return st::SUCCESS;
        case sound::kStop:
            s.running = 0;
            return st::SUCCESS;
        case sound::kReset:
            if (s.running) return st::INVALID_PARAMETER;
            s.written = s.read = 0;
            s.restart.fetch_add(1);
            return st::SUCCESS;
        case sound::kWrite: {
            u64 at = s.written;
            u64 room = sound::kRingFrames - std::min<u64>(at - s.read, sound::kRingFrames);
            u32 n = static_cast<u32>(std::min<u64>(in_len / sizeof(Frame), room));
            copy(ring, at, gp<Frame>(in), n, true);
            s.written = at + n;
            info = n * sizeof(Frame);
            return st::SUCCESS;
        }
        case sound::kRead: {
            u64 at = s.read;
            u32 n = static_cast<u32>(std::min<u64>(out_len / sizeof(Frame), s.written - at));
            copy(ring, at, gp<Frame>(out), n, false);
            s.read = at + n;
            info = n * sizeof(Frame);
            return st::SUCCESS;
        }
        case sound::kWait: {
            // Waits are short, so that a thread that is to end does.
            u32 seen = all->tick;
            if ((s.recording ? s.written : s.read) < r.value) {
                timespec ts{0, all->alive ? 20'000'000 : 10'000'000};
                futex(all->tick, FUTEX_WAIT, seen, &ts);
            }
            [[fallthrough]];
        }
        case sound::kStatus: {
            if (out_len < sizeof(sound::Status)) return st::BUFFER_TOO_SMALL;
            go_on(all, *open);
            auto peak = [&](int c) { return s.running ? std::bit_cast<float>(s.peak[c].load()) : 0; };
            u64 read = s.read;  // first: it never passes `written`
            *gp<sound::Status>(out) = {s.written, read, s.running, all->latency, {peak(0), peak(1)}, all->cushion, 0};
            info = sizeof(sound::Status);
            return st::SUCCESS;
        }
        case sound::kGain:
            for (int c = 0; c < 2; ++c) s.gain[c] = std::bit_cast<u32>(r.gain[c]);
            return st::SUCCESS;
    }
    return st::INVALID_DEVICE_REQUEST;
}

}  // namespace pn
