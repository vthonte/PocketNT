// Plays (too softly to be heard) and records by every way Windows has, and checks that it takes as
// long as the sound does.
#include <initguid.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <dsound.h>
#include <endpointvolume.h>
#include <mfapi.h>
#include <mfidl.h>
#include <math.h>
#include <stdio.h>
#include <xaudio2.h>

#define CK(x) do { HRESULT h_ = (x); if (FAILED(h_)) { printf("%s: %08lx\n", #x, h_); return; } } while (0)

static const GUID none{};
static short tone[24000];  // a second at 24 kHz

static void took(const char* what, DWORD since, int ms) {
    int t = static_cast<int>(GetTickCount() - since);
    if (t > ms - 60 && t < ms + 700) printf("%s: ok\n", what);
    else printf("%s: %d ms instead of %d\n", what, t, ms);
}

static IMMDevice* device(EDataFlow flow) {
    IMMDeviceEnumerator* e = nullptr;
    IMMDevice* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&e))) e->GetDefaultAudioEndpoint(flow, eConsole, &d);
    return d;
}

static void wasapi() {
    IAudioClient* c;
    WAVEFORMATEX* f;
    CK(device(eRender)->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&c));
    CK(c->GetMixFormat(&f));
    printf("mix format: %lu Hz, %u channels, %u bits\n", f->nSamplesPerSec, f->nChannels, f->wBitsPerSample);
    CK(c->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, f, nullptr));
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    CK(c->SetEventHandle(event));
    UINT32 size, pad, total = 0;
    CK(c->GetBufferSize(&size));
    IAudioRenderClient* r;
    IAudioClock* clock;
    CK(c->GetService(__uuidof(IAudioRenderClient), (void**)&r));
    CK(c->GetService(__uuidof(IAudioClock), (void**)&clock));
    CK(c->Start());
    DWORD t = GetTickCount();
    while (total < 48000) {
        if (WaitForSingleObject(event, 2000)) return (void)puts("WASAPI: no event");
        c->GetCurrentPadding(&pad);
        UINT32 n = size - pad < 48000 - total ? size - pad : 48000 - total;
        float* p;
        if (!n) continue;
        CK(r->GetBuffer(n, (BYTE**)&p));
        for (UINT32 i = 0; i < 2 * n; ++i) p[i] = 0.0005f * sinf((total + i / 2) * 0.05f);
        CK(r->ReleaseBuffer(n, 0));
        total += n;
    }
    while (c->GetCurrentPadding(&pad), pad) Sleep(2);
    took("WASAPI", t, 1000);
    UINT64 at, rate;
    c->Stop();
    clock->GetFrequency(&rate);
    clock->GetPosition(&at, nullptr);
    printf("position: %.1f s\n", double(at) / double(rate));
}

static void wave_out() {
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, 24000, 48000, 2, 16, 0};
    HWAVEOUT h;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (MMRESULT m = waveOutOpen(&h, WAVE_MAPPER, &f, (DWORD_PTR)event, 0, CALLBACK_EVENT)) return (void)printf("waveOutOpen: %u\n", m);
    WAVEHDR w[2]{};
    DWORD t = GetTickCount();
    for (WAVEHDR& x : w) {
        x.lpData = (char*)tone;
        x.dwBufferLength = 24000;
        waveOutPrepareHeader(h, &x, sizeof x);
        waveOutWrite(h, &x, sizeof x);
    }
    while (!(w[1].dwFlags & WHDR_DONE))
        if (WaitForSingleObject(event, 3000)) return (void)puts("waveOut: no event");
    took("waveOut", t, 1000);
    for (WAVEHDR& x : w) waveOutUnprepareHeader(h, &x, sizeof x);
    printf("close: %u\n", waveOutClose(h));
}

static void wave_in() {
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    HWAVEIN h;
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (MMRESULT m = waveInOpen(&h, WAVE_MAPPER, &f, (DWORD_PTR)event, 0, CALLBACK_EVENT)) return (void)printf("waveInOpen: %u\n", m);
    static short data[8000];
    WAVEHDR w{(char*)data, sizeof data};
    waveInPrepareHeader(h, &w, sizeof w);
    waveInAddBuffer(h, &w, sizeof w);
    DWORD t = GetTickCount();
    waveInStart(h);
    while (!(w.dwFlags & WHDR_DONE))
        if (WaitForSingleObject(event, 3000)) return (void)puts("waveIn: no event");
    took("waveIn", t, 500);
    printf("recorded: %lu bytes\n", w.dwBytesRecorded);
    waveInReset(h);
    waveInClose(h);
}

static void direct_sound() {
    IDirectSound8* d;
    IDirectSoundBuffer* b;
    CK(DirectSoundCreate8(nullptr, &d, nullptr));
    CK(d->SetCooperativeLevel(GetDesktopWindow(), DSSCL_PRIORITY));
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, 24000, 48000, 2, 16, 0};
    DSBUFFERDESC desc{sizeof desc, DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2, sizeof tone, 0, &f};
    CK(d->CreateSoundBuffer(&desc, &b, nullptr));
    void* p;
    DWORD n, state;
    CK(b->Lock(0, 0, &p, &n, nullptr, nullptr, DSBLOCK_ENTIREBUFFER));
    memcpy(p, tone, n);
    b->Unlock(p, n, nullptr, 0);
    DWORD t = GetTickCount();
    CK(b->Play(0, 0, 0));
    do Sleep(5), b->GetStatus(&state);
    while (state & DSBSTATUS_PLAYING && GetTickCount() - t < 4000);
    took("DirectSound", t, 1000);
}

static void xaudio2() {
    auto create = (HRESULT(WINAPI*)(IXAudio2**, UINT32, UINT32))GetProcAddress(LoadLibraryW(L"XAudio2_9.dll"), "XAudio2Create");
    IXAudio2* x;
    IXAudio2MasteringVoice* master;
    IXAudio2SourceVoice* v;
    CK(create(&x, 0, 1));
    CK(x->CreateMasteringVoice(&master));
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 1, 24000, 48000, 2, 16, 0};
    CK(x->CreateSourceVoice(&v, &f));
    XAUDIO2_BUFFER b{};
    b.Flags = XAUDIO2_END_OF_STREAM;
    b.AudioBytes = sizeof tone;
    b.pAudioData = (BYTE*)tone;
    CK(v->SubmitSourceBuffer(&b));
    DWORD t = GetTickCount();
    CK(v->Start(0));
    XAUDIO2_VOICE_STATE s;
    do Sleep(5), v->GetState(&s);
    while (s.BuffersQueued && GetTickCount() - t < 4000);
    took("XAudio2", t, 1000);
    x->Release();
}

static void media_foundation(const wchar_t* path) {
    CK(MFStartup(MF_VERSION, 0));
    IMFMediaSession* s;
    IMFSourceResolver* resolver;
    MF_OBJECT_TYPE type;
    IUnknown* u;
    IMFMediaSource* source;
    IMFPresentationDescriptor* pd;
    IMFStreamDescriptor* sd;
    IMFTopology* topology;
    IMFTopologyNode *from, *to;
    IMFActivate* renderer;
    BOOL selected;
    CK(MFCreateMediaSession(nullptr, &s));
    CK(MFCreateSourceResolver(&resolver));
    CK(resolver->CreateObjectFromURL(path, MF_RESOLUTION_MEDIASOURCE, nullptr, &type, &u));
    CK(u->QueryInterface(__uuidof(IMFMediaSource), (void**)&source));
    CK(source->CreatePresentationDescriptor(&pd));
    CK(pd->GetStreamDescriptorByIndex(0, &selected, &sd));
    CK(MFCreateTopology(&topology));
    CK(MFCreateTopologyNode(MF_TOPOLOGY_SOURCESTREAM_NODE, &from));
    from->SetUnknown(MF_TOPONODE_SOURCE, source);
    from->SetUnknown(MF_TOPONODE_PRESENTATION_DESCRIPTOR, pd);
    from->SetUnknown(MF_TOPONODE_STREAM_DESCRIPTOR, sd);
    CK(MFCreateAudioRendererActivate(&renderer));
    CK(MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, &to));
    to->SetObject(renderer);
    topology->AddNode(from);
    topology->AddNode(to);
    from->ConnectOutput(0, to, 0);
    CK(s->SetTopology(0, topology));
    PROPVARIANT start{};
    CK(s->Start(&none, &start));
    DWORD t = 0;
    for (;;) {
        IMFMediaEvent* e;
        MediaEventType what;
        HRESULT hr;
        CK(s->GetEvent(0, &e));
        e->GetType(&what);
        CK(e->GetStatus(&hr));
        CK(hr);
        e->Release();
        if (what == MESessionStarted) t = GetTickCount();
        if (what == MESessionEnded) break;
    }
    took("Media Foundation", t, 1000);
    s->Close();
    s->Shutdown();
    MFShutdown();
}

static void volume() {
    IAudioEndpointVolume *v, *m;
    CK(device(eRender)->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&v));
    CK(device(eCapture)->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&m));
    float before, before_m, now, now_m;
    BOOL mute, mute_m;
    CK(v->GetMasterVolumeLevelScalar(&before));
    CK(m->GetMasterVolumeLevelScalar(&before_m));
    CK(v->SetMasterVolumeLevelScalar(0.5f, nullptr));
    CK(m->SetMasterVolumeLevelScalar(0.25f, nullptr));
    CK(m->SetMute(TRUE, nullptr));
    CK(v->GetMasterVolumeLevelScalar(&now));
    CK(m->GetMasterVolumeLevelScalar(&now_m));
    CK(v->GetMute(&mute));
    CK(m->GetMute(&mute_m));
    printf("volume: %.2f, mute %d; the microphone's: %.2f, mute %d\n", now, mute, now_m, mute_m);
    CK(m->SetMute(FALSE, nullptr));
    CK(m->SetMasterVolumeLevelScalar(before_m, nullptr));
    CK(v->SetMasterVolumeLevelScalar(before, nullptr));
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (int i = 0; i < 24000; ++i) tone[i] = short(16 * sin(i * 0.1));
    struct { char riff[4]; DWORD size; char wave[8]; DWORD fmt; WORD tag, channels; DWORD rate, bytes; WORD align, bits; char data[4]; DWORD length; } header = {
        {'R', 'I', 'F', 'F'}, 36 + sizeof tone, {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '}, 16, 1, 1, 24000, 48000, 2, 16, {'d', 'a', 't', 'a'}, sizeof tone};
    HANDLE f = CreateFileW(L"C:\\t\\tone.wav", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n;
    WriteFile(f, &header, sizeof header, &n, nullptr);
    WriteFile(f, tone, sizeof tone, &n, nullptr);
    CloseHandle(f);
    wasapi();
    wave_out();
    DWORD t = GetTickCount();
    BOOL ok = PlaySoundW(L"C:\\t\\tone.wav", nullptr, SND_FILENAME | SND_SYNC | SND_NODEFAULT);
    ok ? took("PlaySound", t, 1000) : (void)puts("PlaySound failed");
    direct_sound();
    xaudio2();
    media_foundation(L"C:\\t\\tone.wav");
    wave_in();
    volume();
    DeleteFileW(L"C:\\t\\tone.wav");
    fflush(stdout);
    ExitProcess(0);
}
