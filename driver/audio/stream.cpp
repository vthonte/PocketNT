#include "stream.hpp"

#include <initguid.h>

#include <ks.h>
#include <ksmedia.h>
#include <math.h>
#include <string.h>

#include <algorithm>

using sound::Frame;

bool Format::parse(const WAVEFORMATEX* f) {
    if (!f) return false;
    WORD tag = f->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (f->cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) return false;
        const GUID& sub = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat;
        if (IsEqualGUID(sub, KSDATAFORMAT_SUBTYPE_PCM)) tag = WAVE_FORMAT_PCM;
        else if (IsEqualGUID(sub, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) tag = WAVE_FORMAT_IEEE_FLOAT;
    }
    real = tag == WAVE_FORMAT_IEEE_FLOAT;
    if (!real && tag != WAVE_FORMAT_PCM) return false;
    channels = f->nChannels, bits = f->wBitsPerSample, rate = f->nSamplesPerSec;
    align = static_cast<WORD>(channels * bits / 8);
    if (real ? bits != 32 && bits != 64 : bits != 8 && bits != 16 && bits != 24 && bits != 32) return false;
    return channels >= 1 && channels <= 16 && f->nBlockAlign == align && rate >= 1000 && rate <= 768000;
}

// From this on, in times full scale, a value is no sound to Windows, whatever the volume.
constexpr float kAbsurd = 128;

static float sample(const BYTE* p, WORD bits, bool real) {
    switch (bits) {
        case 8: return (p[0] - 128) / 128.0f;
        case 16: {
            INT16 v;
            memcpy(&v, p, 2);
            return v / 32768.0f;
        }
        case 24: return static_cast<INT32>(static_cast<UINT32>(p[0]) << 8 | static_cast<UINT32>(p[1]) << 16 | static_cast<UINT32>(p[2]) << 24) / 2147483648.0f;
        case 32: {
            if (real) {
                float v;
                memcpy(&v, p, 4);
                return v;
            }
            INT32 v;
            memcpy(&v, p, 4);
            return v / 2147483648.0f;
        }
        default: {
            double v;
            memcpy(&v, p, 8);
            return static_cast<float>(v);
        }
    }
}

void Format::decode(const BYTE* p, UINT32 frames, Frame* to) const {
    const WORD size = bits / 8;
    for (UINT32 i = 0; i < frames; ++i, p += align) {
        if (channels == 1) {
            to[i].left = to[i].right = sample(p, bits, real);
            continue;
        }
        float left = sample(p, bits, real), right = sample(p + size, bits, real);
        // Front left, front right, centre, bass, then pairs.
        for (WORD c = 2; c < channels; ++c) {
            float v = sample(p + c * size, bits, real) * 0.7071f;
            if (channels == 4 || c >= 4) (c & 1 ? right : left) += v;
            else if (c == 2) left += v, right += v;
        }
        to[i] = {left, right};
    }
}

static void put(BYTE* p, float v, WORD bits, bool real) {
    if (real) {
        double d = v;
        bits == 32 ? memcpy(p, &v, 4) : memcpy(p, &d, 8);
        return;
    }
    v = std::clamp(v, -1.0f, 1.0f);
    INT32 k = static_cast<INT32>(std::clamp(v * 2147483648.0, -2147483648.0, 2147483647.0));
    if (bits == 8) p[0] = static_cast<BYTE>((k >> 24) + 128);
    else memcpy(p, reinterpret_cast<BYTE*>(&k) + 4 - bits / 8, bits / 8);
}

void Format::encode(const Frame* from, UINT32 frames, BYTE* p) const {
    const WORD size = bits / 8;
    for (UINT32 i = 0; i < frames; ++i, p += align) {
        if (channels == 1) {
            put(p, (from[i].left + from[i].right) / 2, bits, real);
            continue;
        }
        put(p, from[i].left, bits, real);
        put(p + size, from[i].right, bits, real);
        for (WORD c = 2; c < channels; ++c) put(p + c * size, 0, bits, real);
    }
}

constexpr int kPhases = 128;

// The weights for a filter that lets pass what is below `cutoff`, a part of the highest that the incoming rate can hold.
void Resampler::shape(double cutoff) {
    if (fabs(cutoff - cutoff_) < 0.01 * cutoff) return;  // a player that keeps to its clock changes the rate all the time
    constexpr double kCrossings = 24, kBeta = 8, kPi = 3.14159265358979323846;  // Kaiser's window: 80 dB
    auto bessel = [](double x) {
        double sum = 1, term = 1;
        for (int k = 1; term > sum * 1e-12; ++k) term *= x * x / (4.0 * k * k), sum += term;
        return sum;
    };
    cutoff_ = cutoff;
    const size_t before = reach_;
    reach_ = static_cast<size_t>(ceil(kCrossings / cutoff));
    table_.assign((kPhases + 1) * 2 * reach_, 0);
    for (int p = 0; p <= kPhases; ++p) {
        float* row = &table_[p * 2 * reach_];
        double sum = 0;
        for (size_t k = 0; k < 2 * reach_; ++k) {
            double x = double(k) - double(reach_ - 1) - double(p) / kPhases, w = x / double(reach_);
            double sinc = x == 0 ? cutoff : sin(kPi * cutoff * x) / (kPi * x);
            row[k] = static_cast<float>(fabs(w) < 1 ? sinc * bessel(kBeta * sqrt(1 - w * w)) : 0);
            sum += row[k];
        }
        for (size_t k = 0; k < 2 * reach_; ++k) row[k] = static_cast<float>(row[k] / sum);
    }
    // The place stays the same one, with more or fewer frames before it.
    if (reach_ > before) {
        last_.insert(last_.begin(), reach_ - before, Frame{});
        at_ += double(reach_ - before);
    } else {
        const size_t gone = std::min(last_.size(), before - reach_);
        last_.erase(last_.begin(), last_.begin() + static_cast<ptrdiff_t>(gone));
        at_ -= double(gone);
    }
}

void Resampler::set(double from, double to) {
    same_ = from == to;
    step_ = from / to;
    shape(0.92 * std::min(1.0, to / from));
    reset();
}

void Resampler::change(double from, double to) {
    same_ = false;
    step_ = from / to;
    shape(0.92 * std::min(1.0, to / from));
}

void Resampler::reset() {
    at_ = double(reach_);
    last_.assign(reach_, Frame{});
}

void Resampler::run(const Frame* in, size_t n, std::vector<Frame>& out) {
    // The frames are those left over, then `in`; at_ counts from the first of them, and has reach_ before it.
    last_.insert(last_.end(), in, in + n);
    if (same_) {  // the end is kept for a change of the rate
        out.insert(out.end(), in, in + n);
        last_.erase(last_.begin(), last_.end() - static_cast<ptrdiff_t>(reach_));
        return;
    }
    while (at_ + double(reach_) < double(last_.size())) {
        const size_t i = static_cast<size_t>(at_);
        const float phase = static_cast<float>((at_ - double(i)) * kPhases);
        const int p = std::min(static_cast<int>(phase), kPhases - 1);  // just before the next frame it is rounded up to that
        const float t = phase - static_cast<float>(p);
        const float *a = &table_[p * 2 * reach_], *b = a + 2 * reach_;
        const Frame* f = &last_[i + 1 - reach_];
        Frame sum{};
        for (size_t k = 0; k < 2 * reach_; ++k) {
            const float w = a[k] + t * (b[k] - a[k]);
            sum.left += f[k].left * w;
            sum.right += f[k].right * w;
        }
        out.push_back(sum);
        at_ += step_;
    }
    const size_t gone = std::min(last_.size(), static_cast<size_t>(at_) - reach_);
    last_.erase(last_.begin(), last_.begin() + static_cast<ptrdiff_t>(gone));
    at_ -= double(gone);
}

bool Stream::control(uint32_t code, const sound::Request* r, void* out, DWORD out_len, DWORD* done) {
    static const sound::Request none{};
    DWORD n = 0;
    BOOL ok = DeviceIoControl(device_, code, const_cast<sound::Request*>(r ? r : &none), sizeof none, out, out_len, &n, nullptr);
    if (done) *done = n;
    return ok;
}

static HANDLE open_device() {
    return CreateFileW(L"\\\\.\\PntSound", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
}

bool Stream::open(bool recording, const Format& format, bool loopback) {
    close();
    device_ = open_device();
    if (device_ == INVALID_HANDLE_VALUE) return false;
    const bool capture = recording || loopback;
    sound::Request r{loopback ? 2ull : recording ? 1ull : 0ull, 0, {}};
    if (!control(sound::kOpen, &r)) {
        close();
        return false;
    }
    recording_ = capture;
    format_ = format;
    if (capture) resampler_.set(sound::kRate, format.rate);
    else resampler_.set(format.rate, sound::kRate);
    written_ = taken_ = rate_written_ = rate_device_ = 0;
    rate_ = format.rate;
    ready_.clear();
    return true;
}

void Stream::close() {
    if (device_ != INVALID_HANDLE_VALUE) CloseHandle(device_);
    device_ = INVALID_HANDLE_VALUE;
}

void Stream::reset() {
    AcquireSRWLockExclusive(&lock_);
    control(sound::kReset);
    resampler_.reset();
    ready_.clear();
    written_ = taken_ = rate_written_ = rate_device_ = 0;
    ReleaseSRWLockExclusive(&lock_);
}

void Stream::rate(float hz) {
    AcquireSRWLockExclusive(&lock_);
    rate_written_ = written_;
    rate_device_ = status().written;
    rate_ = hz;
    resampler_.change(hz, sound::kRate);
    ReleaseSRWLockExclusive(&lock_);
}

void Stream::gain(float left, float right) {
    sound::Request r{0, 0, {left, right}};
    control(sound::kGain, &r);
}

sound::Status Stream::status() {
    sound::Status s{};
    control(sound::kStatus, nullptr, &s, sizeof s);
    return s;
}

float Stream::peak(int channel) { return status().peak[channel & 1]; }

void Stream::write(const BYTE* data, UINT32 frames) {
    AcquireSRWLockExclusive(&lock_);
    decoded_.assign(frames, Frame{});
    if (data) format_.decode(data, frames, decoded_.data());
    // As in Windows, 10 ms of a stream are silent if a value in them is absurd. LINE hands over such in some of its calls until they are
    // answered; cut to what a speaker can play, it is the loudest noise there is.
    auto absurd = [](const Frame& f) { return !(fabsf(f.left) < kAbsurd && fabsf(f.right) < kAbsurd); };  // or not a number
    const size_t period = format_.rate / 100;
    for (size_t at = 0; at < frames; at += period) {
        const auto from = decoded_.begin() + at, to = from + std::min<size_t>(period, frames - at);
        if (std::any_of(from, to, absurd)) std::fill(from, to, Frame{});
    }
    ready_.clear();
    resampler_.run(decoded_.data(), frames, ready_);
    size_t off = 0;
    const size_t total = ready_.size();
    for (int tries = 0; off < total && tries < 200; ++tries) {
        DWORD n = 0;
        const DWORD want = static_cast<DWORD>((total - off) * sizeof(Frame));
        if (!DeviceIoControl(device_, sound::kWrite, ready_.data() + off, want, nullptr, 0, &n, nullptr)) break;
        if (n) {
            off += n / sizeof(Frame);
            continue;
        }
        if (!status().running) break;
        ReleaseSRWLockExclusive(&lock_);
        wait();
        AcquireSRWLockExclusive(&lock_);
    }
    ready_.clear();
    if (off == total) written_ += frames;
    else if (total) written_ += static_cast<UINT64>(frames) * off / total;
    ReleaseSRWLockExclusive(&lock_);
}

UINT64 Stream::played() {
    AcquireSRWLockShared(&lock_);
    sound::Status s = status();
    // What the resampler holds back counts as played with the rest.
    double at = double(rate_written_) + (double(s.read) - double(rate_device_)) * rate_ / sound::kRate;
    UINT64 n = s.read >= s.written ? written_ : std::min<UINT64>(written_, static_cast<UINT64>(std::max(at, 0.0)));
    ReleaseSRWLockShared(&lock_);
    return n;
}

UINT32 Stream::latency() { return static_cast<UINT32>(UINT64(status().latency) * format_.rate / sound::kRate); }

UINT32 Stream::recorded() {
    AcquireSRWLockExclusive(&lock_);
    Frame piece[1024];
    DWORD n;
    while (DeviceIoControl(device_, sound::kRead, nullptr, 0, piece, sizeof piece, &n, nullptr) && n)
        resampler_.run(piece, n / sizeof(Frame), ready_);
    UINT32 there = static_cast<UINT32>(ready_.size());
    ReleaseSRWLockExclusive(&lock_);
    return there;
}

UINT32 Stream::read(BYTE* data, UINT32 frames) {
    AcquireSRWLockExclusive(&lock_);
    frames = std::min<UINT32>(frames, static_cast<UINT32>(ready_.size()));
    if (data) format_.encode(ready_.data(), frames, data);
    ready_.erase(ready_.begin(), ready_.begin() + frames);
    taken_ += frames;
    ReleaseSRWLockExclusive(&lock_);
    return frames;
}

void Stream::wait() {
    sound::Request r{~0ull, 0, {}};
    sound::Status s;
    if (!control(sound::kWait, &r, &s, sizeof s)) Sleep(10);
}

sound::Master master(bool recording, sound::Request change) {
    static HANDLE device = open_device();
    if (recording) change.value |= 4;
    sound::Master m{1, 0, {}};
    DWORD n;
    DeviceIoControl(device, sound::kMaster, &change, sizeof change, &m, sizeof m, &n, nullptr);
    return m;
}
