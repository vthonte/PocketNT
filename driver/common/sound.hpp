// How sound gets from Windows programs to the phone and back. Three parts share this file:
// the audio library Windows programs load (driver/audio, a Windows DLL), the kernel, and the
// process that has Android's audio (driver/sound).
//
// Every open stream has a ring of frames in memory the whole session shares. The library talks to
// the kernel's device \Device\PntSound, one handle for a stream; the kernel copies frames into and
// out of the ring; the sound process mixes what plays, and hands out what it records.
#pragma once
#include <stdint.h>

namespace sound {

constexpr uint32_t kRate = 48000;       // of everything in the rings: stereo, 32-bit float
constexpr uint32_t kPeriod = 480;       // frames the sound process takes at once: 10 ms
constexpr uint32_t kStreams = 48;
constexpr uint32_t kRingFrames = 131072;  // 2.7 seconds; a power of two

struct Frame {
    float left, right;
};

#ifndef _WIN32
}
#include <atomic>
namespace sound {

struct Stream {
    std::atomic<uint32_t> pid;  // whose it is; 0: free
    std::atomic<uint32_t> recording;   // 0: play, 1: record (microphone), 2: loopback (what plays)
    std::atomic<uint32_t> running;
    std::atomic<uint32_t> restart;     // the sound process is to forget what it has: set by Reset
    std::atomic<uint32_t> gain[2];     // the bits of a float
    std::atomic<uint32_t> peak[2];     // of the last period, before the gain
    std::atomic<uint64_t> written;     // frames ever put into the ring
    std::atomic<uint64_t> read;        // frames ever taken out of it
};

struct Shared {
    std::atomic<uint32_t> tick;        // changes with every period; what waiters wait on
    std::atomic<uint32_t> wake;        // changes when a stream starts; what the sound process waits on
    std::atomic<uint32_t> alive;       // the sound process runs
    std::atomic<uint32_t> wanted;      // it is to be started
    std::atomic<uint32_t> latency;     // frames between a ring and the ear
    struct Level {
        std::atomic<uint32_t> gain, mute;  // (the bits of a float)
        std::atomic<uint32_t> peak[2];
    } level[2];                        // of everything that plays, and of the microphone
    std::atomic<uint32_t> silent;      // the sound process was waited for, and did not come
    // What this phone turned out to need, in frames. Kept while Windows runs, so that nothing is late for the same reason twice.
    std::atomic<uint32_t> cushion;     // more than usual between a program and the sound process
    std::atomic<uint32_t> device;      // in the device's own buffer
    Stream streams[kStreams];
};
constexpr uint64_t kHeader = 16384;
static_assert(sizeof(Shared) <= kHeader);
constexpr uint64_t kSize = kHeader + uint64_t(kStreams) * kRingFrames * sizeof(Frame);
inline Frame* ring(Shared* s, uint32_t stream) {
    return reinterpret_cast<Frame*>(reinterpret_cast<char*>(s) + kHeader) + uint64_t(stream) * kRingFrames;
}
#endif

// Requests to the device, as control codes: {Request} in, and frames or a Status out.
constexpr uint32_t code(uint32_t n) { return 0x00228000 | n << 2; }
constexpr uint32_t kOpen = code(1);    // Request.value: 0 to play, 1 to record, 2 for loopback capture
constexpr uint32_t kStart = code(2);
constexpr uint32_t kStop = code(3);
constexpr uint32_t kReset = code(4);
constexpr uint32_t kWrite = code(5);   // frames in; how many fitted is the length returned
constexpr uint32_t kRead = code(6);    // frames out
constexpr uint32_t kStatus = code(7);  // Status out
constexpr uint32_t kWait = code(8);    // until `position` (Status) is at least Request.value, or some time passed
constexpr uint32_t kGain = code(9);    // Request.gain of the stream
constexpr uint32_t kMaster = code(10); // Request.value: 1 sets the gain, 2 the mute (value2), 4: of the microphone; Master out

struct Request {
    uint64_t value;
    uint64_t value2;
    float gain[2];
};
struct Status {
    uint64_t written, read;  // frames
    uint32_t running, latency;
    float peak[2];
    uint32_t cushion, reserved;
};
struct Master {
    float gain;
    uint32_t mute;
    float peak[2];
};

}  // namespace sound
