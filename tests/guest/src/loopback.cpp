// Checks low-latency WASAPI buffer sizing (#970), WASAPI loopback capture (#352),
// click-free start/stop fade ramps (#841), and that memory a program never wrote is not played as sound.
#include <initguid.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <math.h>
#include <stdio.h>
#include <vector>

// mingw has no definition of it.
MIDL_INTERFACE("C02216F6-8C67-4B5B-9D00-D008E73E0064")
IAudioMeterInformation : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float* peak) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 count, float* peaks) = 0;
    virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* mask) = 0;
};
__CRT_UUID_DECL(IAudioMeterInformation, 0xC02216F6, 0x8C67, 0x4B5B, 0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64)

#define CK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("%s: %08lx\n", #x, h_); return; } } while (0)

static IMMDevice* device(EDataFlow flow) {
    IMMDeviceEnumerator* e = nullptr;
    IMMDevice* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&e))) {
        e->GetDefaultAudioEndpoint(flow, eConsole, &d);
        e->Release();
    }
    return d;
}

static void check_buffers() {
    IMMDevice* dev = device(eRender);
    IAudioClient *small_c = nullptr, *large_c = nullptr;
    WAVEFORMATEX* f = nullptr;
    CK(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&small_c));
    CK(small_c->GetMixFormat(&f));
    CK(small_c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 100000, 0, f, nullptr));
    UINT32 small_n = 0;
    CK(small_c->GetBufferSize(&small_n));
    printf("small buffer: %s\n", small_n <= 2400 ? "ok" : "too large");

    CK(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&large_c));
    CK(large_c->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, f, nullptr));
    UINT32 large_n = 0;
    CK(large_c->GetBufferSize(&large_n));
    printf("large buffer: %s\n", large_n == 4800 ? "ok" : "wrong");

    CoTaskMemFree(f);
    small_c->Release();
    large_c->Release();
    dev->Release();
}

static double tone_db(const std::vector<float>& s, double hz, double rate) {
    double re = 0, im = 0, wsum = 0;
    const size_t n = s.size();
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * cos(2.0 * M_PI * double(i) / double(n));
        const double a = 2.0 * M_PI * hz * double(i) / rate;
        re += s[i] * w * cos(a);
        im += s[i] * w * sin(a);
        wsum += w;
    }
    return 20.0 * log10(2.0 * hypot(re, im) / (wsum + 1e-12) + 1e-9);
}

static void check_loopback() {
    IMMDevice* mic = device(eCapture);
    IMMDevice* spk = device(eRender);
    IAudioClient *bad = nullptr, *loop = nullptr, *play = nullptr, *keep = nullptr;
    WAVEFORMATEX* f = nullptr;

    CK(mic->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&bad));
    CK(bad->GetMixFormat(&f));
    HRESULT hr = bad->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 0, 0, f, nullptr);
    printf("capture loopback rejected: %s\n", hr == AUDCLNT_E_WRONG_ENDPOINT_TYPE ? "ok" : "no");
    bad->Release();

    CK(spk->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&loop));
    CK(loop->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, f, nullptr));
    IAudioRenderClient* wrong_r = nullptr;
    hr = loop->GetService(__uuidof(IAudioRenderClient), (void**)&wrong_r);
    printf("loopback render rejected: %s\n", hr == AUDCLNT_E_WRONG_ENDPOINT_TYPE ? "ok" : "no");

    HANDLE loop_ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CK(loop->SetEventHandle(loop_ev));
    IAudioCaptureClient* cap = nullptr;
    CK(loop->GetService(__uuidof(IAudioCaptureClient), (void**)&cap));

    // A silent render stream keeps the mixer advancing briefly after `play` stops so we observe the fade-out tail.
    CK(spk->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&keep));
    CK(keep->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, f, nullptr));
    IAudioRenderClient* keep_r = nullptr;
    CK(keep->GetService(__uuidof(IAudioRenderClient), (void**)&keep_r));
    BYTE* kp = nullptr;
    CK(keep_r->GetBuffer(4800, &kp));
    CK(keep_r->ReleaseBuffer(4800, AUDCLNT_BUFFERFLAGS_SILENT));

    CK(spk->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&play));
    CK(play->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, f, nullptr));
    IAudioRenderClient* play_r = nullptr;
    CK(play->GetService(__uuidof(IAudioRenderClient), (void**)&play_r));
    // 1000 Hz stereo tone, louder on left (0.02) than right (0.01), intentionally starting at peak cosine (+1)
    // to prove the mixer's start/stop ramp prevents a cliff-edge click.
    constexpr UINT32 kToneFrames = 24000;  // 500 ms
    float* pp = nullptr;
    CK(play_r->GetBuffer(4800, (BYTE**)&pp));
    for (UINT32 i = 0; i < 4800; ++i) {
        const float v = cosf(float(2.0 * M_PI * 1000.0 * i / 48000.0));
        pp[2 * i] = 0.02f * v;
        pp[2 * i + 1] = 0.01f * v;
    }
    CK(play_r->ReleaseBuffer(4800, 0));

    CK(loop->Start());
    CK(keep->Start());
    CK(play->Start());

    UINT32 sent = 4800;
    UINT32 keep_sent = 4800;
    bool stopped = false;
    std::vector<float> left, right;
    const DWORD begin = GetTickCount();

    while (left.size() < 28800 && GetTickCount() - begin < 5000) {
        if (WaitForSingleObject(loop_ev, 200) == WAIT_TIMEOUT && left.empty()) continue;

        if (!stopped) {
            UINT32 pad = 0;
            play->GetCurrentPadding(&pad);
            UINT32 room = 4800 - pad;
            if (sent < kToneFrames && room >= 480) {
                UINT32 n = room < kToneFrames - sent ? room : kToneFrames - sent;
                if (SUCCEEDED(play_r->GetBuffer(n, (BYTE**)&pp))) {
                    for (UINT32 i = 0; i < n; ++i) {
                        const float v = cosf(float(2.0 * M_PI * 1000.0 * (sent + i) / 48000.0));
                        pp[2 * i] = 0.02f * v;
                        pp[2 * i + 1] = 0.01f * v;
                    }
                    play_r->ReleaseBuffer(n, 0);
                    sent += n;
                }
            } else if (sent >= kToneFrames && left.size() >= 19200) {
                play->Stop();
                stopped = true;
            }
        }
        {
            UINT32 pad = 0;
            keep->GetCurrentPadding(&pad);
            if (4800 - pad >= 480 && keep_sent < 48000) {
                UINT32 n = 4800 - pad;
                if (SUCCEEDED(keep_r->GetBuffer(n, &kp))) {
                    keep_r->ReleaseBuffer(n, AUDCLNT_BUFFERFLAGS_SILENT);
                    keep_sent += n;
                }
            }
        }
        for (;;) {
            UINT32 avail = 0;
            if (FAILED(cap->GetNextPacketSize(&avail)) || !avail) break;
            BYTE* data = nullptr;
            UINT32 got = 0;
            DWORD flags = 0;
            if (cap->GetBuffer(&data, &got, &flags, nullptr, nullptr) != S_OK) break;
            const auto* s = reinterpret_cast<const float*>(data);
            for (UINT32 i = 0; i < got; ++i) {
                left.push_back(s[2 * i]);
                right.push_back(s[2 * i + 1]);
            }
            cap->ReleaseBuffer(got);
        }
    }

    if (!stopped) play->Stop();
    keep->Stop();
    loop->Stop();

    float peak_l = 0, peak_r = 0, max_step = 0;
    for (size_t i = 0; i < left.size(); ++i) {
        peak_l = fmaxf(peak_l, fabsf(left[i]));
        peak_r = fmaxf(peak_r, fabsf(right[i]));
        if (i) max_step = fmaxf(max_step, fabsf(left[i] - left[i - 1]));
    }
    const double db_1k = tone_db(left, 1000.0, 48000.0);
    const double db_3k = tone_db(left, 3000.0, 48000.0);
    printf("loopback stereo: %s\n", (peak_l > 0.012f && peak_r > 0.006f && peak_l > peak_r * 1.5f) ? "ok" : "wrong");
    printf("loopback tone: %s\n", (db_1k - db_3k > 20.0) ? "ok" : "wrong");
    printf("click-free ramp: %s\n", (max_step > 0.0f && max_step < 0.006f) ? "ok" : "step");

    CloseHandle(loop_ev);
    CoTaskMemFree(f);
    play_r->Release();
    keep_r->Release();
    cap->Release();
    play->Release();
    keep->Release();
    loop->Release();
    mic->Release();
    spk->Release();
}

// Plays 200 ms of pieces with one value in the middle of each, and tells how loud the stream's meter got.
static float peak_of(IAudioClient* client, IAudioRenderClient* render, IAudioMeterInformation* meter, float value, UINT32 kPiece = 480) {
    float peak = 0;
    for (int sent = 0, tries = 0; sent < 20 && tries < 1000; ++tries) {
        UINT32 pad = 0;
        client->GetCurrentPadding(&pad);
        float* p = nullptr;
        if (pad <= kPiece && SUCCEEDED(render->GetBuffer(kPiece, (BYTE**)&p))) {
            for (UINT32 i = 0; i < 2 * kPiece; ++i) p[i] = 0.02f;
            p[480] = value;  // of the first 10 ms
            render->ReleaseBuffer(kPiece, 0);
            ++sent;
        }
        Sleep(1);
        float now = 0;
        if (sent > 4 && SUCCEEDED(meter->GetPeakValue(&now))) peak = fmaxf(peak, now);  // no longer what came before
    }
    return peak;
}

static void check_unwritten() {
    IMMDevice* spk = device(eRender);
    IAudioClient* client = nullptr;
    IAudioSessionControl* control = nullptr;
    ISimpleAudioVolume* volume = nullptr;
    IAudioMeterInformation* meter = nullptr;
    IAudioRenderClient* render = nullptr;
    const GUID session = {0x5b1c6d1e, 0x3c1f, 0x4f0e, {0x9a, 0x51, 0x2d, 0x7e, 0x60, 0x11, 0x84, 0x3c}};
    WAVEFORMATEX f = {WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 48000 * 8, 8, 32, 0};
    CK(spk->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client));
    CK(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, &f, &session));
    CK(client->GetService(__uuidof(IAudioSessionControl), (void**)&control));
    CK(control->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&volume));
    CK(control->QueryInterface(__uuidof(IAudioMeterInformation), (void**)&meter));
    CK(client->GetService(__uuidof(IAudioRenderClient), (void**)&render));
    CK(volume->SetMasterVolume(0, nullptr));  // nobody hears this test; the meter is before the volume
    CK(client->Start());
    const float quiet = peak_of(client, render, meter, 0.02f);
    const float loud = peak_of(client, render, meter, 5.0f);
    const float most = peak_of(client, render, meter, 127.9f);
    const float absurd = peak_of(client, render, meter, 128.0f);
    const float huge = peak_of(client, render, meter, -1.0e8f);
    const float not_a_number = peak_of(client, render, meter, NAN);
    const float longer = peak_of(client, render, meter, 128.0f, 1440);
    const float after = peak_of(client, render, meter, 0.02f);
    client->Stop();
    printf("quiet piece: %s\n", quiet > 0.01f && quiet < 0.03f ? "played" : "wrong");
    printf("piece louder than full scale: %s\n", loud > 4.9f && loud < 5.1f ? "played" : "wrong");
    printf("piece up to 127.9 times full scale: %s\n", most > 127 && most < 128 ? "played" : "wrong");
    printf("piece with 128 times full scale: %s\n", absurd == 0 ? "silent" : "played");
    printf("piece of leftover memory: %s\n", huge == 0 && not_a_number == 0 ? "silent" : "played");
    printf("the 20 ms after such 10 ms of a piece: %s\n", longer > 0.01f && longer < 0.03f ? "played" : "wrong");
    printf("quiet piece after it: %s\n", after > 0.01f && after < 0.03f ? "played" : "wrong");
    render->Release();
    meter->Release();
    volume->Release();
    control->Release();
    client->Release();
    spk->Release();
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    check_buffers();
    check_loopback();
    check_unwritten();
    fflush(stdout);
    ExitProcess(0);
}
