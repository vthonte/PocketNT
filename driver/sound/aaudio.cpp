// Android's audio for the sound process.
#include <aaudio/AAudio.h>
#include <stdio.h>

#include <algorithm>

#include "device.hpp"

namespace {

using namespace sound;

// The buffer between this process and the device: 20 ms to begin with. It grows when Android says that something came too late,
// and what it has grown to is kept for the streams to come (Shared::device).
constexpr int32_t kLeast = kPeriod * 2, kMost = kPeriod * 6;

struct StreamState {
    uint32_t since_tick = 0;
    int32_t burst = 0;
    int32_t capacity = 0;
    int32_t last_xruns = 0;
    uint32_t xrun_cooldown = 0;
};

void maybe_tick(StreamState& st, uint32_t n) {
    st.since_tick += n;
    if (st.since_tick >= kPeriod) {
        st.since_tick %= kPeriod;
        ticked();
    }
}

aaudio_data_callback_result_t play_callback(AAudioStream* s, void* user, void* data, int32_t n) {
    auto& st = *static_cast<StreamState*>(user);
    const uint32_t frames = static_cast<uint32_t>(std::max(n, 0));
    mix(static_cast<Frame*>(data), frames);
    maybe_tick(st, frames);
    if (st.xrun_cooldown > 0) {
        st.xrun_cooldown -= std::min(st.xrun_cooldown, frames);
    } else if (st.burst > 0 && st.capacity > st.burst) {
        const int32_t xruns = AAudioStream_getXRunCount(s);
        if (xruns > st.last_xruns) {
            st.last_xruns = xruns;
            const int32_t cur = AAudioStream_getBufferSizeInFrames(s);
            const int32_t next = std::min({st.capacity, std::max(kMost, st.burst * 4), cur + std::max(cur / 2, st.burst)});
            if (next > cur) {
                const int32_t got = AAudioStream_setBufferSizeInFrames(s, next);
                if (got > 0) g_shared->latency = g_shared->device = static_cast<uint32_t>(got);
            }
            st.xrun_cooldown = kRate / 5;  // wait 200 ms before bumping again
        }
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

aaudio_data_callback_result_t record_callback(AAudioStream*, void* user, void* data, int32_t n) {
    auto& st = *static_cast<StreamState*>(user);
    const uint32_t frames = static_cast<uint32_t>(std::max(n, 0));
    record(static_cast<const float*>(data), frames);
    maybe_tick(st, frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void error_callback(AAudioStream*, void*, aaudio_result_t) { broke(); }  // headphones came or went

struct Open : Device {
    StreamState st;
    AAudioStream* s = nullptr;
    ~Open() override {
        if (!s) return;
        AAudioStream_requestStop(s);
        AAudioStream_close(s);
    }
};

std::unique_ptr<Open> try_stream(bool recording, bool low_latency) {
    AAudioStreamBuilder* b = nullptr;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return nullptr;
    auto open = std::make_unique<Open>();
    AAudioStreamBuilder_setDirection(b, recording ? AAUDIO_DIRECTION_INPUT : AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSampleRate(b, kRate);
    AAudioStreamBuilder_setChannelCount(b, recording ? 1 : 2);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    if (low_latency) AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    // Let AAudio use the hardware's native framesPerBurst instead of forcing kPeriod (480),
    // which avoids burst-size mismatches (e.g. 192-frame bursts) and keeps the fast path enabled.
    AAudioStreamBuilder_setDataCallback(b, recording ? record_callback : play_callback, &open->st);
    AAudioStreamBuilder_setErrorCallback(b, error_callback, nullptr);
    if (!recording) {
        AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
        AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
    }
    AAudioStream* s = nullptr;
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &s);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK) {
        fprintf(stderr, "[sound] open %s (%s): %s\n", recording ? "microphone" : "speaker",
                low_latency ? "low latency" : "default", AAudio_convertResultToText(r));
        if (s) AAudioStream_close(s);
        return nullptr;
    }
    open->s = s;
    if (!recording) {
        const int32_t burst = std::max(1, AAudioStream_getFramesPerBurst(s));
        const int32_t cap = std::max(burst, AAudioStream_getBufferCapacityInFrames(s));
        open->st.burst = burst;
        open->st.capacity = cap;
        const int32_t learned = static_cast<int32_t>(g_shared->device.load(std::memory_order_relaxed));
        const int32_t want = std::min(cap, std::max({kLeast, burst * 2, learned}));
        AAudioStream_setBufferSizeInFrames(s, want);
        open->st.last_xruns = AAudioStream_getXRunCount(s);
        g_shared->latency = static_cast<uint32_t>(std::max(0, AAudioStream_getBufferSizeInFrames(s)));
    }
    r = AAudioStream_requestStart(s);
    if (r != AAUDIO_OK) {
        fprintf(stderr, "[sound] start %s (%s): %s\n", recording ? "microphone" : "speaker",
                low_latency ? "low latency" : "default", AAudio_convertResultToText(r));
        return nullptr;
    }
    return open;
}

}  // namespace

std::unique_ptr<Device> open_device(bool recording) {
    // Keep the mixer's sample format when the fast path is unavailable.
    for (bool low_latency : {true, false})
        if (auto open = try_stream(recording, low_latency)) return open;
    return nullptr;
}

int main() { return sound_main(); }
