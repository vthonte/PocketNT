// A stream of the kernel's sound device (driver/common/sound.hpp) in a program's own format.
#pragma once
#include <windows.h>

#include <mmreg.h>

#include <vector>

#include "../common/sound.hpp"

// A wave format this library can play and record: PCM of 8 to 32 bits or 32- and 64-bit float, any
// number of channels, any rate.
struct Format {
    WORD channels = 0, bits = 0, align = 0;
    DWORD rate = 0;
    bool real = false;
    bool parse(const WAVEFORMATEX* f);  // false: not one of these
    void decode(const BYTE* from, UINT32 frames, sound::Frame* to) const;  // any channels to two
    void encode(const sound::Frame* from, UINT32 frames, BYTE* to) const;
};

// Changes the rate, by a sinc with a window. What the lower of the two rates cannot hold is filtered out: it would come back as
// other tones, as loud as it was.
class Resampler {
public:
    void set(double from, double to);
    void change(double from, double to);  // while it runs
    void reset();
    void run(const sound::Frame* in, size_t n, std::vector<sound::Frame>& out);  // appends

private:
    void shape(double cutoff);
    double step_ = 1, at_ = 0, cutoff_ = 0;
    bool same_ = true;
    size_t reach_ = 0;                // frames on each side of a place that count for it
    std::vector<float> table_;        // kPhases + 1 rows of 2 * reach_ weights: for the places between two frames
    std::vector<sound::Frame> last_;  // the end of what came before
};

class Stream {
public:
    ~Stream() { close(); }
    bool open(bool recording, const Format& format, bool loopback = false);
    void close();
    bool is_open() const { return device_ != INVALID_HANDLE_VALUE; }
    const Format& format() const { return format_; }

    void start() { control(sound::kStart); }
    void stop() { control(sound::kStop); }
    void reset();
    void gain(float left, float right);
    float peak(int channel);
    void rate(float hz);  // plays from here on as if the format had this rate

    // Playing, all in frames of the program's format.
    void write(const BYTE* data, UINT32 frames);  // null: silence
    UINT64 written() const { return written_; }
    UINT64 played();                              // of these, how many the phone has taken
    UINT32 latency();                             // and how many of those are not heard yet
    UINT32 cushion() { return status().cushion; }  // in the device's frames

    // Recording.
    UINT32 recorded();                            // frames there to be read
    UINT32 read(BYTE* data, UINT32 frames);
    UINT64 taken() const { return taken_; }       // ever read

    // Until the phone takes or gives the next piece, or some time has passed.
    void wait();

private:
    bool control(uint32_t code, const sound::Request* r = nullptr, void* out = nullptr, DWORD out_len = 0, DWORD* done = nullptr);
    sound::Status status();
    HANDLE device_ = INVALID_HANDLE_VALUE;
    Format format_;
    bool recording_ = false;
    SRWLOCK lock_ = SRWLOCK_INIT;
    Resampler resampler_;
    std::vector<sound::Frame> decoded_, ready_;
    UINT64 written_ = 0, taken_ = 0;
    double rate_ = 0;  // of the program's frames, since the ones at these places
    UINT64 rate_written_ = 0, rate_device_ = 0;
};

sound::Master master(bool recording, sound::Request change = {});  // the volume of everything that plays, or of the microphone
