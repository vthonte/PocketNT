// WASAPI: the devices, and the clients that play and record on them. There are two devices, the
// phone's speaker (or whatever Android plays on) and its microphone.
#include <initguid.h>

#include "com.hpp"
#include "stream.hpp"

#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <ks.h>
#include <ksmedia.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <functiondiscoverykeys_devpkey.h>

#include <algorithm>
#include <mutex>
#include <string>

// The headers name this one only.
MIDL_INTERFACE("C02216F6-8C67-4B5B-9D00-D008E73E0064")
IAudioMeterInformation : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetPeakValue(float* peak) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 count, float* peaks) = 0;
    virtual HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* mask) = 0;
};
__CRT_UUID_DECL(IAudioMeterInformation, 0xC02216F6, 0x8C67, 0x4B5B, 0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64)

std::atomic<LONG> g_objects{0};

namespace {

constexpr REFERENCE_TIME kPeriod100ns = 100000;  // 10 ms
constexpr wchar_t kSpeakerId[] = L"{0.0.0.00000000}.{5e1f7a10-6d4c-4b0e-9a35-706e74730001}";
constexpr wchar_t kMicrophoneId[] = L"{0.0.1.00000000}.{5e1f7a10-6d4c-4b0e-9a35-706e74730002}";
constexpr GUID kNoGuid{};

WAVEFORMATEXTENSIBLE mix_format() {
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    f.Format.nChannels = 2;
    f.Format.nSamplesPerSec = sound::kRate;
    f.Format.wBitsPerSample = 32;
    f.Format.nBlockAlign = 8;
    f.Format.nAvgBytesPerSec = sound::kRate * 8;
    f.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    f.Samples.wValidBitsPerSample = 32;
    f.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    f.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    return f;
}

HRESULT copy_mix_format(WAVEFORMATEX** out) {
    auto* f = static_cast<WAVEFORMATEXTENSIBLE*>(CoTaskMemAlloc(sizeof(WAVEFORMATEXTENSIBLE)));
    if (!f) return E_OUTOFMEMORY;
    *f = mix_format();
    *out = &f->Format;
    return S_OK;
}

UINT64 now_100ns() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return static_cast<UINT64>(static_cast<double>(t.QuadPart) * 1e7 / static_cast<double>(f.QuadPart));
}

// ---- a session: the streams of this process that share a volume ------------------------------

struct Client;
struct Session {
    GUID id{};
    float volume = 1;
    bool mute = false;
    std::vector<Client*> clients;
    std::wstring name, icon;
    GUID group{};
};
std::recursive_mutex g_sessions_mu;
std::vector<Session*> g_sessions;  // they stay until the process ends

Session* session_of(LPCGUID id) {
    std::lock_guard lk(g_sessions_mu);
    const GUID& want = id ? *id : kNoGuid;
    for (Session* s : g_sessions)
        if (IsEqualGUID(s->id, want)) return s;
    auto* s = new Session;
    s->id = want;
    g_sessions.push_back(s);
    return s;
}

// ---- a client --------------------------------------------------------------------------------

struct Render;
struct Capture;

struct Client final : Object<IAudioClient3> {
    explicit Client(bool recording) : recording(recording) {}
    ~Client() override;
    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IAudioClient)) || IsEqualIID(id, __uuidof(IAudioClient2)) || IsEqualIID(id, __uuidof(IAudioClient3)))
            return static_cast<IAudioClient3*>(this);
        return nullptr;
    }

    HRESULT STDMETHODCALLTYPE Initialize(AUDCLNT_SHAREMODE mode, DWORD flags, REFERENCE_TIME duration, REFERENCE_TIME period,
                                         const WAVEFORMATEX* f, LPCGUID session_id) override {
        if (!f) return E_POINTER;
        std::lock_guard lk(mu);
        if (stream.is_open()) return AUDCLNT_E_ALREADY_INITIALIZED;
        if (mode != AUDCLNT_SHAREMODE_SHARED && mode != AUDCLNT_SHAREMODE_EXCLUSIVE) return E_INVALIDARG;
        if (mode == AUDCLNT_SHAREMODE_EXCLUSIVE) return AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED;
        const bool want_loopback = (flags & AUDCLNT_STREAMFLAGS_LOOPBACK) != 0;
        if (want_loopback && recording) return AUDCLNT_E_WRONG_ENDPOINT_TYPE;
        Format parsed;
        if (!parsed.parse(f)) return AUDCLNT_E_UNSUPPORTED_FORMAT;
        if (parsed.rate != sound::kRate && !(flags & (AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_RATEADJUST)))
            return AUDCLNT_E_UNSUPPORTED_FORMAT;
        if (!stream.open(recording, parsed, want_loopback)) return AUDCLNT_E_ENDPOINT_CREATE_FAILED;
        loopback = want_loopback;
        // Three periods at least, and more where that has turned out to be too little; at most what the ring holds.
        const REFERENCE_TIME least = 300000 + REFERENCE_TIME(stream.cushion()) * 10000000 / sound::kRate;
        duration = std::clamp<REFERENCE_TIME>(duration, least, 20000000);
        frames = static_cast<UINT32>((duration * parsed.rate + 9999999) / 10000000);
        this->flags = flags;
        piece.resize(size_t(frames) * parsed.align);
        session = session_of(session_id);
        std::lock_guard sessions(g_sessions_mu);
        session->clients.push_back(this);
        set_gain();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBufferSize(UINT32* n) override {
        if (!n) return E_POINTER;
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        *n = frames;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStreamLatency(REFERENCE_TIME* t) override {
        if (!t) return E_POINTER;
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        *t = kPeriod100ns;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentPadding(UINT32* n) override {
        if (!n) return E_POINTER;
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        *n = padding();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsFormatSupported(AUDCLNT_SHAREMODE mode, const WAVEFORMATEX* f, WAVEFORMATEX** closest) override {
        if (closest) *closest = nullptr;
        if (!f || (mode == AUDCLNT_SHAREMODE_SHARED && !closest)) return E_POINTER;
        if (mode == AUDCLNT_SHAREMODE_EXCLUSIVE) return AUDCLNT_E_UNSUPPORTED_FORMAT;
        Format parsed;
        if (parsed.parse(f) && parsed.rate == sound::kRate && parsed.channels <= 2) return S_OK;
        HRESULT hr = copy_mix_format(closest);
        return FAILED(hr) ? hr : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE GetMixFormat(WAVEFORMATEX** f) override { return f ? copy_mix_format(f) : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetDevicePeriod(REFERENCE_TIME* usual, REFERENCE_TIME* least) override {
        if (!usual && !least) return E_POINTER;
        if (usual) *usual = kPeriod100ns;
        if (least) *least = kPeriod100ns;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Start() override {
        std::lock_guard lk(mu);
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        if (running) return AUDCLNT_E_NOT_STOPPED;
        if ((flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK) && !event) return AUDCLNT_E_EVENTHANDLE_NOT_SET;
        stream.start();
        running = true;
        if (event) {
            quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            thread = CreateThread(nullptr, 0, pump, this, 0, nullptr);
            SetThreadPriority(thread, THREAD_PRIORITY_TIME_CRITICAL);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        std::lock_guard lk(mu);
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        if (!running) return S_FALSE;
        halt();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        std::lock_guard lk(mu);
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        if (running) return AUDCLNT_E_NOT_STOPPED;
        if (asked) return AUDCLNT_E_BUFFER_OPERATION_PENDING;
        stream.reset();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetEventHandle(HANDLE h) override {
        if (!h) return E_INVALIDARG;
        if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
        if (!(flags & AUDCLNT_STREAMFLAGS_EVENTCALLBACK)) return AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED;
        event = h;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetService(REFIID id, void** out) override;

    HRESULT STDMETHODCALLTYPE IsOffloadCapable(AUDIO_STREAM_CATEGORY, WINBOOL* yes) override {
        if (!yes) return E_POINTER;
        *yes = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetClientProperties(const AudioClientProperties* p) override {
        if (!p) return E_POINTER;
        return p->bIsOffload ? AUDCLNT_E_ENDPOINT_OFFLOAD_NOT_CAPABLE : S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBufferSizeLimits(const WAVEFORMATEX*, WINBOOL, REFERENCE_TIME*, REFERENCE_TIME*) override {
        return AUDCLNT_E_OFFLOAD_MODE_ONLY;
    }
    HRESULT STDMETHODCALLTYPE GetSharedModeEnginePeriod(const WAVEFORMATEX* f, UINT32* usual, UINT32* step, UINT32* least, UINT32* most) override {
        if (!f || !usual || !step || !least || !most) return E_POINTER;
        *usual = *step = *least = *most = f->nSamplesPerSec / 100;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentSharedModeEnginePeriod(WAVEFORMATEX** f, UINT32* period) override {
        if (!f || !period) return E_POINTER;
        *period = sound::kPeriod;
        return copy_mix_format(f);
    }
    HRESULT STDMETHODCALLTYPE InitializeSharedAudioStream(DWORD flags, UINT32 period, const WAVEFORMATEX* f, LPCGUID session_id) override {
        if (!f) return E_POINTER;
        if (period != f->nSamplesPerSec / 100) return AUDCLNT_E_INVALID_DEVICE_PERIOD;
        return Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, f, session_id);
    }

    bool capturing() const { return recording || loopback; }
    UINT32 padding() {
        if (capturing()) return std::min(stream.recorded(), frames);
        // First what was played: it only grows, up to what was written.
        UINT64 played = stream.played(), written = stream.written();
        return static_cast<UINT32>(std::min<UINT64>(written - std::min(played, written), frames));
    }
    void halt() {  // mu held
        stream.stop();
        running = false;
        if (!thread) return;
        SetEvent(quit);
        if (GetThreadId(thread) != GetCurrentThreadId()) WaitForSingleObject(thread, 1000);
        CloseHandle(thread);
        CloseHandle(quit);
        thread = quit = nullptr;
    }
    static DWORD WINAPI pump(void* p) {
        auto* c = static_cast<Client*>(p);
        HANDLE quit = c->quit, event = c->event;
        const UINT32 period = std::max<UINT32>(1, c->stream.format().rate / 100);
        if (!c->capturing()) SetEvent(event);
        while (WaitForSingleObject(quit, 0) == WAIT_TIMEOUT) {
            c->stream.wait();
            if (!c->capturing() || c->stream.recorded() >= period) SetEvent(event);
        }
        return 0;
    }
    void set_gain() {
        float all = session->mute ? 0 : session->volume;
        stream.gain(all * volume[0], all * volume[1]);
    }

    const bool recording;
    bool loopback = false;
    std::recursive_mutex mu;
    Stream stream;
    DWORD flags = 0;
    UINT32 frames = 0;           // the buffer
    std::vector<BYTE> piece;     // what GetBuffer gives out
    UINT32 asked = 0;            // frames of it
    bool running = false;
    HANDLE event = nullptr, thread = nullptr, quit = nullptr;
    Session* session = nullptr;
    float volume[2] = {1, 1};
};

Client::~Client() {
    std::lock_guard lk(mu);
    if (running) halt();
    if (session) {
        std::lock_guard sessions(g_sessions_mu);
        std::erase(session->clients, this);
    }
}

// The services of a client keep it alive.
template <typename... Is>
struct Service : Object<Is...> {
    explicit Service(Client* c) : client(c) { c->AddRef(); }
    ~Service() override { client->Release(); }
    Client* client;
};

struct Render final : Service<IAudioRenderClient> {
    using Service::Service;
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IAudioRenderClient)) ? static_cast<IAudioRenderClient*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE GetBuffer(UINT32 n, BYTE** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (client->asked) return AUDCLNT_E_OUT_OF_ORDER;
        if (n > client->frames - client->padding()) return AUDCLNT_E_BUFFER_TOO_LARGE;
        client->asked = n;
        *out = client->piece.data();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 n, DWORD flags) override {
        if (!n) {
            client->asked = 0;
            return S_OK;
        }
        if (!client->asked) return AUDCLNT_E_OUT_OF_ORDER;
        if (n > client->asked) return AUDCLNT_E_INVALID_SIZE;
        client->stream.write(flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : client->piece.data(), n);
        client->asked = 0;
        return S_OK;
    }
};

struct Capture final : Service<IAudioCaptureClient> {
    using Service::Service;
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IAudioCaptureClient)) ? static_cast<IAudioCaptureClient*>(this) : nullptr; }
    UINT32 packet() {
        UINT32 there = client->stream.recorded(), period = client->stream.format().rate / 100;
        return there >= period ? period : 0;
    }
    HRESULT STDMETHODCALLTYPE GetBuffer(BYTE** out, UINT32* n, DWORD* flags, UINT64* position, UINT64* when) override {
        if (!out || !n || !flags) return E_POINTER;
        *out = nullptr, *n = 0, *flags = 0;
        if (held) return AUDCLNT_E_OUT_OF_ORDER;
        UINT32 k = packet();
        if (!k) return AUDCLNT_S_BUFFER_EMPTY;
        if (position) *position = client->stream.taken();
        if (when) *when = now_100ns();
        // A packet that is given back unread comes again.
        if (!kept) kept = client->stream.read(client->piece.data(), k);
        held = kept;
        *out = client->piece.data();
        *n = held;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 n) override {
        if (!held) return n ? AUDCLNT_E_OUT_OF_ORDER : S_OK;
        if (n && n != held) return AUDCLNT_E_INVALID_SIZE;
        if (n) kept = 0;
        held = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNextPacketSize(UINT32* n) override {
        if (!n) return E_POINTER;
        *n = kept ? kept : packet();
        return S_OK;
    }
    UINT32 held = 0, kept = 0;
};

struct Clock final : Service<IAudioClock, IAudioClock2> {
    using Service::Service;
    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IAudioClock))) return static_cast<IAudioClock*>(this);
        if (IsEqualIID(id, __uuidof(IAudioClock2))) return static_cast<IAudioClock2*>(this);
        return nullptr;
    }
    UINT64 position() {
        if (client->capturing()) return client->stream.taken();
        UINT64 played = client->stream.played();
        UINT32 late = client->running ? client->stream.latency() : 0;
        // Never back: when the stream stops, what is on its way is still heard.
        UINT64 now = played > late ? played - late : 0;
        if (played < last) last = 0;
        return last = std::max(last, now);
    }
    HRESULT STDMETHODCALLTYPE GetFrequency(UINT64* f) override {
        if (!f) return E_POINTER;
        *f = client->stream.format().rate;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPosition(UINT64* at, UINT64* when) override {
        if (!at) return E_POINTER;
        *at = position();
        if (when) *when = now_100ns();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* c) override {
        if (!c) return E_POINTER;
        *c = AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDevicePosition(UINT64* at, UINT64* when) override { return GetPosition(at, when); }
    UINT64 last = 0;
};

struct ClockAdjustment final : Service<IAudioClockAdjustment> {
    using Service::Service;
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IAudioClockAdjustment)) ? static_cast<IAudioClockAdjustment*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE SetSampleRate(float hz) override {
        if (!(hz >= 100 && hz <= 1000000)) return E_INVALIDARG;
        client->stream.rate(hz);
        return S_OK;
    }
};

struct StreamVolume final : Service<IAudioStreamVolume> {
    using Service::Service;
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IAudioStreamVolume)) ? static_cast<IAudioStreamVolume*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE GetChannelCount(UINT32* n) override {
        if (!n) return E_POINTER;
        *n = client->stream.format().channels;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetChannelVolume(UINT32 c, const float v) override {
        if (c >= client->stream.format().channels || !(v >= 0 && v <= 1)) return E_INVALIDARG;
        if (c < 2) client->volume[c] = v;
        if (client->stream.format().channels == 1) client->volume[1] = v;
        client->set_gain();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetChannelVolume(UINT32 c, float* v) override {
        if (!v) return E_POINTER;
        if (c >= client->stream.format().channels) return E_INVALIDARG;
        *v = client->volume[c & 1];
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetAllVolumes(UINT32 n, const float* v) override {
        if (!v) return E_POINTER;
        if (n != client->stream.format().channels) return E_INVALIDARG;
        for (UINT32 c = 0; c < n; ++c)
            if (HRESULT hr = SetChannelVolume(c, v[c]); FAILED(hr)) return hr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAllVolumes(UINT32 n, float* v) override {
        if (!v) return E_POINTER;
        if (n != client->stream.format().channels) return E_INVALIDARG;
        for (UINT32 c = 0; c < n; ++c) v[c] = client->volume[c & 1];
        return S_OK;
    }
};

// ---- sessions --------------------------------------------------------------------------------

struct SessionObject final : Object<IAudioSessionControl2, ISimpleAudioVolume, IChannelAudioVolume, IAudioMeterInformation> {
    explicit SessionObject(Session* s) : session(s) {}
    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IAudioSessionControl)) || IsEqualIID(id, __uuidof(IAudioSessionControl2))) return static_cast<IAudioSessionControl2*>(this);
        if (IsEqualIID(id, __uuidof(ISimpleAudioVolume))) return static_cast<ISimpleAudioVolume*>(this);
        if (IsEqualIID(id, __uuidof(IChannelAudioVolume))) return static_cast<IChannelAudioVolume*>(this);
        if (IsEqualIID(id, __uuidof(IAudioMeterInformation))) return static_cast<IAudioMeterInformation*>(this);
        return nullptr;
    }
    static HRESULT give(const std::wstring& s, LPWSTR* out) {
        if (!out) return E_POINTER;
        return (*out = copy_string(s.c_str())) ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetState(AudioSessionState* s) override {
        if (!s) return E_POINTER;
        std::lock_guard lk(g_sessions_mu);
        *s = std::any_of(session->clients.begin(), session->clients.end(), [](Client* c) { return c->running; }) ? AudioSessionStateActive : AudioSessionStateInactive;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDisplayName(LPWSTR* s) override { return give(session->name, s); }
    HRESULT STDMETHODCALLTYPE SetDisplayName(LPCWSTR s, LPCGUID) override { return session->name = s ? s : L"", S_OK; }
    HRESULT STDMETHODCALLTYPE GetIconPath(LPWSTR* s) override { return give(session->icon, s); }
    HRESULT STDMETHODCALLTYPE SetIconPath(LPCWSTR s, LPCGUID) override { return session->icon = s ? s : L"", S_OK; }
    HRESULT STDMETHODCALLTYPE GetGroupingParam(GUID* g) override { return g ? *g = session->group, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE SetGroupingParam(LPCGUID g, LPCGUID) override { return g ? session->group = *g, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE RegisterAudioSessionNotification(IAudioSessionEvents* e) override { return e ? S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE UnregisterAudioSessionNotification(IAudioSessionEvents* e) override { return e ? S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetSessionIdentifier(LPWSTR* s) override { return GetSessionInstanceIdentifier(s); }
    HRESULT STDMETHODCALLTYPE GetSessionInstanceIdentifier(LPWSTR* s) override {
        wchar_t id[64], text[200];
        StringFromGUID2(session->id, id, 64);
        wsprintfW(text, L"%s|%u%s", kSpeakerId, GetCurrentProcessId(), id);
        return give(text, s);
    }
    HRESULT STDMETHODCALLTYPE GetProcessId(DWORD* pid) override { return pid ? *pid = GetCurrentProcessId(), S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE IsSystemSoundsSession() override { return S_FALSE; }
    HRESULT STDMETHODCALLTYPE SetDuckingPreference(WINBOOL) override { return S_OK; }

    void changed() {
        std::lock_guard lk(g_sessions_mu);
        for (Client* c : session->clients) c->set_gain();
    }
    HRESULT STDMETHODCALLTYPE SetMasterVolume(float v, LPCGUID) override {
        if (!(v >= 0 && v <= 1)) return E_INVALIDARG;
        session->volume = v;
        changed();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMasterVolume(float* v) override { return v ? *v = session->volume, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE SetMute(const WINBOOL m, LPCGUID) override {
        session->mute = m;
        changed();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* m) override { return m ? *m = session->mute, S_OK : E_POINTER; }

    HRESULT STDMETHODCALLTYPE GetChannelCount(UINT32* n) override { return n ? *n = 2, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE SetChannelVolume(UINT32 c, const float v, LPCGUID) override {
        if (c > 1 || !(v >= 0 && v <= 1)) return E_INVALIDARG;
        std::lock_guard lk(g_sessions_mu);
        channel[c] = v;
        for (Client* one : session->clients) one->volume[c] = v;
        changed();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetChannelVolume(UINT32 c, float* v) override { return !v ? E_POINTER : c > 1 ? E_INVALIDARG : (*v = channel[c], S_OK); }
    HRESULT STDMETHODCALLTYPE SetAllVolumes(UINT32 n, const float* v, LPCGUID g) override {
        if (!v) return E_POINTER;
        if (n != 2) return E_INVALIDARG;
        HRESULT hr = SetChannelVolume(0, v[0], g);
        return FAILED(hr) ? hr : SetChannelVolume(1, v[1], g);
    }
    HRESULT STDMETHODCALLTYPE GetAllVolumes(UINT32 n, float* v) override { return !v ? E_POINTER : n != 2 ? E_INVALIDARG : (v[0] = channel[0], v[1] = channel[1], S_OK); }

    HRESULT STDMETHODCALLTYPE GetPeakValue(float* v) override {
        if (!v) return E_POINTER;
        float both[2];
        GetChannelsPeakValues(2, both);
        *v = std::max(both[0], both[1]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* n) override { return n ? *n = 2, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 n, float* v) override {
        if (!v) return E_POINTER;
        std::lock_guard lk(g_sessions_mu);
        for (UINT32 c = 0; c < n; ++c) {
            v[c] = 0;
            if (c < 2)
                for (Client* one : session->clients) v[c] = std::max(v[c], one->stream.peak(static_cast<int>(c)));
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* m) override { return m ? *m = 0, S_OK : E_POINTER; }

    Session* session;
    float channel[2] = {1, 1};
};

struct SessionList final : Object<IAudioSessionEnumerator> {
    SessionList() {
        std::lock_guard lk(g_sessions_mu);
        all = g_sessions;
    }
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IAudioSessionEnumerator)) ? static_cast<IAudioSessionEnumerator*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE GetCount(int* n) override { return n ? *n = static_cast<int>(all.size()), S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetSession(int i, IAudioSessionControl** out) override {
        if (!out) return E_POINTER;
        if (i < 0 || i >= static_cast<int>(all.size())) return E_INVALIDARG;
        *out = new SessionObject(all[i]);
        return S_OK;
    }
    std::vector<Session*> all;
};

struct SessionManager final : Object<IAudioSessionManager2> {
    void* find(REFIID id) override {
        return IsEqualIID(id, __uuidof(IAudioSessionManager)) || IsEqualIID(id, __uuidof(IAudioSessionManager2)) ? static_cast<IAudioSessionManager2*>(this) : nullptr;
    }
    HRESULT STDMETHODCALLTYPE GetAudioSessionControl(LPCGUID id, DWORD, IAudioSessionControl** out) override {
        return out ? *out = new SessionObject(session_of(id)), S_OK : E_POINTER;
    }
    HRESULT STDMETHODCALLTYPE GetSimpleAudioVolume(LPCGUID id, DWORD, ISimpleAudioVolume** out) override {
        return out ? *out = new SessionObject(session_of(id)), S_OK : E_POINTER;
    }
    HRESULT STDMETHODCALLTYPE GetSessionEnumerator(IAudioSessionEnumerator** out) override { return out ? *out = new SessionList, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE RegisterSessionNotification(IAudioSessionNotification*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UnregisterSessionNotification(IAudioSessionNotification*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE RegisterDuckNotification(LPCWSTR, IAudioVolumeDuckNotification*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UnregisterDuckNotification(IAudioVolumeDuckNotification*) override { return S_OK; }
};

template <typename T>
HRESULT hand_out(T* object, REFIID id, void** out) {
    HRESULT hr = object->QueryInterface(id, out);
    object->Release();
    return hr;
}

}  // namespace

HRESULT Client::GetService(REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (!stream.is_open()) return AUDCLNT_E_NOT_INITIALIZED;
    if (IsEqualIID(id, __uuidof(IAudioRenderClient))) return capturing() ? AUDCLNT_E_WRONG_ENDPOINT_TYPE : hand_out(new Render(this), id, out);
    if (IsEqualIID(id, __uuidof(IAudioCaptureClient))) return !capturing() ? AUDCLNT_E_WRONG_ENDPOINT_TYPE : hand_out(new Capture(this), id, out);
    if (IsEqualIID(id, __uuidof(IAudioClock))) return hand_out(new Clock(this), id, out);
    if (IsEqualIID(id, __uuidof(IAudioClockAdjustment)))
        return flags & AUDCLNT_STREAMFLAGS_RATEADJUST ? hand_out(new ClockAdjustment(this), id, out) : E_INVALIDARG;
    if (IsEqualIID(id, __uuidof(IAudioStreamVolume))) return hand_out(new StreamVolume(this), id, out);
    if (IsEqualIID(id, __uuidof(IAudioSessionControl)) || IsEqualIID(id, __uuidof(ISimpleAudioVolume)) || IsEqualIID(id, __uuidof(IChannelAudioVolume)))
        return hand_out(new SessionObject(session), id, out);
    return E_NOINTERFACE;
}

namespace {

// ---- the volume of the device ----------------------------------------------------------------

struct EndpointVolume final : Object<IAudioEndpointVolumeEx, IAudioMeterInformation> {
    explicit EndpointVolume(bool recording) : recording(recording) {}
    static constexpr float kLeast = -65.25f;
    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IAudioEndpointVolume)) || IsEqualIID(id, __uuidof(IAudioEndpointVolumeEx))) return static_cast<IAudioEndpointVolumeEx*>(this);
        if (IsEqualIID(id, __uuidof(IAudioMeterInformation))) return static_cast<IAudioMeterInformation*>(this);
        return nullptr;
    }
    // The slider goes by loudness: half way is a tenth of the power.
    static float gain_of(float scalar) { return scalar * scalar; }
    static float scalar_of(float gain) { return sqrtf(gain); }
    static float level_of(float gain) { return gain > 0 ? std::max(kLeast, 20 * log10f(gain)) : kLeast; }
    HRESULT set(float scalar) {
        if (!(scalar >= 0 && scalar <= 1)) return E_INVALIDARG;
        master(recording, {1, 0, {gain_of(scalar), 0}});
        return S_OK;
    }
    float get() { return scalar_of(master(recording).gain); }

    HRESULT STDMETHODCALLTYPE RegisterControlChangeNotify(IAudioEndpointVolumeCallback* p) override { return p ? S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE UnregisterControlChangeNotify(IAudioEndpointVolumeCallback* p) override { return p ? S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetChannelCount(UINT* n) override { return n ? *n = 2, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE SetMasterVolumeLevel(float db, LPCGUID) override {
        if (!(db >= kLeast && db <= 0)) return E_INVALIDARG;
        return set(db <= kLeast ? 0 : scalar_of(powf(10, db / 20)));
    }
    HRESULT STDMETHODCALLTYPE SetMasterVolumeLevelScalar(float v, LPCGUID) override { return set(v); }
    HRESULT STDMETHODCALLTYPE GetMasterVolumeLevel(float* v) override { return v ? *v = level_of(master(recording).gain), S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetMasterVolumeLevelScalar(float* v) override { return v ? *v = get(), S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE SetChannelVolumeLevel(UINT c, float v, LPCGUID g) override { return c > 1 ? E_INVALIDARG : SetMasterVolumeLevel(v, g); }
    HRESULT STDMETHODCALLTYPE SetChannelVolumeLevelScalar(UINT c, float v, LPCGUID) override { return c > 1 ? E_INVALIDARG : set(v); }
    HRESULT STDMETHODCALLTYPE GetChannelVolumeLevel(UINT c, float* v) override { return c > 1 ? E_INVALIDARG : GetMasterVolumeLevel(v); }
    HRESULT STDMETHODCALLTYPE GetChannelVolumeLevelScalar(UINT c, float* v) override { return c > 1 ? E_INVALIDARG : GetMasterVolumeLevelScalar(v); }
    HRESULT STDMETHODCALLTYPE SetMute(WINBOOL m, LPCGUID) override {
        if (!!master(recording).mute == !!m) return S_FALSE;
        master(recording, {2, m ? 1ull : 0ull, {}});
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMute(WINBOOL* m) override { return m ? *m = master(recording).mute != 0, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetVolumeStepInfo(UINT* step, UINT* count) override {
        if (step) *step = static_cast<UINT>(lroundf(get() * 50));
        if (count) *count = 51;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE VolumeStepUp(LPCGUID) override { return set(std::min(1.0f, get() + 0.02f)); }
    HRESULT STDMETHODCALLTYPE VolumeStepDown(LPCGUID) override { return set(std::max(0.0f, get() - 0.02f)); }
    HRESULT STDMETHODCALLTYPE QueryHardwareSupport(DWORD* m) override { return m ? *m = 0, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetVolumeRange(float* least, float* most, float* step) override {
        if (!least || !most || !step) return E_POINTER;
        *least = kLeast, *most = 0, *step = 0.03125f;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVolumeRangeChannel(UINT c, float* least, float* most, float* step) override {
        return c > 1 ? E_INVALIDARG : GetVolumeRange(least, most, step);
    }

    HRESULT STDMETHODCALLTYPE GetPeakValue(float* v) override {
        if (!v) return E_POINTER;
        sound::Master m = master(recording);
        *v = std::max(m.peak[0], m.peak[1]);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMeteringChannelCount(UINT* n) override { return n ? *n = 2, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetChannelsPeakValues(UINT32 n, float* v) override {
        if (!v) return E_POINTER;
        sound::Master m = master(recording);
        for (UINT32 c = 0; c < n; ++c) v[c] = c < 2 ? m.peak[c] : 0;
        return S_OK;
    }

    const bool recording;
};

// ---- devices ---------------------------------------------------------------------------------

struct Properties final : Object<IPropertyStore> {
    explicit Properties(bool recording) : recording(recording) {}
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IPropertyStore)) ? static_cast<IPropertyStore*>(this) : nullptr; }
    static const PROPERTYKEY* keys(DWORD& n) {
        static const PROPERTYKEY all[] = {
            PKEY_Device_FriendlyName, PKEY_Device_DeviceDesc, PKEY_DeviceInterface_FriendlyName, PKEY_AudioEngine_DeviceFormat,
            PKEY_AudioEngine_OEMFormat, PKEY_AudioEndpoint_FormFactor, PKEY_AudioEndpoint_GUID, PKEY_AudioEndpoint_PhysicalSpeakers,
        };
        n = sizeof all / sizeof all[0];
        return all;
    }
    HRESULT STDMETHODCALLTYPE GetCount(DWORD* n) override {
        if (!n) return E_POINTER;
        keys(*n);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAt(DWORD i, PROPERTYKEY* key) override {
        if (!key) return E_POINTER;
        DWORD n;
        const PROPERTYKEY* all = keys(n);
        if (i >= n) return E_INVALIDARG;
        *key = all[i];
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetValue(REFPROPERTYKEY key, PROPVARIANT* v) override {
        if (!v) return E_POINTER;
        PropVariantInit(v);
        auto text = [&](const wchar_t* s) {
            v->vt = VT_LPWSTR;
            return (v->pwszVal = copy_string(s)) ? S_OK : E_OUTOFMEMORY;
        };
        auto number = [&](ULONG k) {
            v->vt = VT_UI4;
            v->ulVal = k;
            return S_OK;
        };
        auto is = [&](const PROPERTYKEY& k) { return IsEqualGUID(k.fmtid, key.fmtid) && k.pid == key.pid; };
        if (is(PKEY_Device_FriendlyName)) return text(recording ? L"Microphone (Android)" : L"Speakers (Android)");
        if (is(PKEY_Device_DeviceDesc)) return text(recording ? L"Microphone" : L"Speakers");
        if (is(PKEY_DeviceInterface_FriendlyName)) return text(L"Android");
        if (is(PKEY_AudioEndpoint_FormFactor)) return number(recording ? Microphone : Speakers);
        if (is(PKEY_AudioEndpoint_PhysicalSpeakers)) return number(SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT);
        if (is(PKEY_AudioEndpoint_GUID)) return text((recording ? kMicrophoneId : kSpeakerId) + 17);
        if (is(PKEY_AudioEngine_DeviceFormat) || is(PKEY_AudioEngine_OEMFormat)) {
            WAVEFORMATEX* f;
            if (HRESULT hr = copy_mix_format(&f); FAILED(hr)) return hr;
            v->vt = VT_BLOB;
            v->blob.cbSize = sizeof(WAVEFORMATEXTENSIBLE);
            v->blob.pBlobData = reinterpret_cast<BYTE*>(f);
            return S_OK;
        }
        return S_OK;  // empty
    }
    HRESULT STDMETHODCALLTYPE SetValue(REFPROPERTYKEY, REFPROPVARIANT) override { return E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE Commit() override { return S_OK; }
    const bool recording;
};

struct Device final : Object<IMMDevice, IMMEndpoint> {
    explicit Device(bool recording) : recording(recording) {}
    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IMMDevice))) return static_cast<IMMDevice*>(this);
        if (IsEqualIID(id, __uuidof(IMMEndpoint))) return static_cast<IMMEndpoint*>(this);
        return nullptr;
    }
    HRESULT STDMETHODCALLTYPE Activate(REFIID id, DWORD, PROPVARIANT*, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (IsEqualIID(id, __uuidof(IAudioClient)) || IsEqualIID(id, __uuidof(IAudioClient2)) || IsEqualIID(id, __uuidof(IAudioClient3)))
            return hand_out(new Client(recording), id, out);
        if (IsEqualIID(id, __uuidof(IAudioEndpointVolume)) || IsEqualIID(id, __uuidof(IAudioEndpointVolumeEx)) || IsEqualIID(id, __uuidof(IAudioMeterInformation)))
            return hand_out(new EndpointVolume(recording), id, out);
        if (IsEqualIID(id, __uuidof(IAudioSessionManager)) || IsEqualIID(id, __uuidof(IAudioSessionManager2))) return hand_out(new SessionManager, id, out);
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD, IPropertyStore** out) override { return out ? *out = new Properties(recording), S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetId(LPWSTR* id) override {
        if (!id) return E_POINTER;
        return (*id = copy_string(recording ? kMicrophoneId : kSpeakerId)) ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetState(DWORD* s) override { return s ? *s = DEVICE_STATE_ACTIVE, S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE GetDataFlow(EDataFlow* f) override { return f ? *f = recording ? eCapture : eRender, S_OK : E_POINTER; }
    const bool recording;
};

struct Collection final : Object<IMMDeviceCollection> {
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IMMDeviceCollection)) ? static_cast<IMMDeviceCollection*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE GetCount(UINT* n) override { return n ? *n = static_cast<UINT>(devices.size()), S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE Item(UINT i, IMMDevice** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (i >= devices.size()) return E_INVALIDARG;
        *out = new Device(devices[i]);
        return S_OK;
    }
    std::vector<bool> devices;  // whether each records
};

struct Enumerator final : Object<IMMDeviceEnumerator> {
    void* find(REFIID id) override { return IsEqualIID(id, __uuidof(IMMDeviceEnumerator)) ? static_cast<IMMDeviceEnumerator*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE EnumAudioEndpoints(EDataFlow flow, DWORD states, IMMDeviceCollection** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (flow > eAll || !states || states & ~DEVICE_STATEMASK_ALL) return E_INVALIDARG;
        auto* c = new Collection;
        if (states & DEVICE_STATE_ACTIVE) {
            if (flow != eCapture) c->devices.push_back(false);
            if (flow != eRender) c->devices.push_back(true);
        }
        *out = c;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDefaultAudioEndpoint(EDataFlow flow, ERole role, IMMDevice** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if ((flow != eRender && flow != eCapture) || role > eCommunications) return E_INVALIDARG;
        *out = new Device(flow == eCapture);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDevice(LPCWSTR id, IMMDevice** out) override {
        if (!id || !out) return E_POINTER;
        *out = nullptr;
        bool microphone = !lstrcmpiW(id, kMicrophoneId);
        if (!microphone && lstrcmpiW(id, kSpeakerId)) return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        *out = new Device(microphone);
        return S_OK;
    }
    // The devices never change; what Android plays on is Android's business.
    HRESULT STDMETHODCALLTYPE RegisterEndpointNotificationCallback(IMMNotificationClient* c) override { return c ? S_OK : E_POINTER; }
    HRESULT STDMETHODCALLTYPE UnregisterEndpointNotificationCallback(IMMNotificationClient* c) override { return c ? S_OK : E_POINTER; }
};

struct Factory final : Object<IClassFactory> {
    void* find(REFIID id) override { return IsEqualIID(id, IID_IClassFactory) ? static_cast<IClassFactory*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return outer ? CLASS_E_NOAGGREGATION : hand_out(new Enumerator, id, out);
    }
    HRESULT STDMETHODCALLTYPE LockServer(WINBOOL lock) override {
        lock ? ++g_objects : --g_objects;
        return S_OK;
    }
};

// Two functions without a name, by which Windows' speech library asks for a part of a microphone that hears a word while the computer
// sleeps. There is none. The library could not be loaded without them, and no program could speak.
extern "C" HRESULT WINAPI PntDevicePart(IMMDevice*, void** out) {
    if (out) *out = nullptr;
    return E_NOTIMPL;
}

extern "C" HRESULT WINAPI PntMMDevApi25(void*, void** out) {
    if (out) *out = nullptr;
    return E_NOTIMPL;
}

extern "C" HRESULT WINAPI PntDevicePartInterface(void*, GUID, void** out) {
    if (out) *out = nullptr;
    return E_NOTIMPL;
}

// ActivateAudioInterfaceAsync: the object is there at once, but the program hears of it from
// another thread, as it expects.
struct Activation final : Object<IActivateAudioInterfaceAsyncOperation> {
    void* find(REFIID id) override {
        return IsEqualIID(id, __uuidof(IActivateAudioInterfaceAsyncOperation)) ? static_cast<IActivateAudioInterfaceAsyncOperation*>(this) : nullptr;
    }
    ~Activation() override {
        if (object) object->Release();
        if (handler) handler->Release();
    }
    HRESULT STDMETHODCALLTYPE GetActivateResult(HRESULT* hr, IUnknown** out) override {
        if (!hr || !out) return E_POINTER;
        *hr = result;
        *out = object;
        if (object) object->AddRef();
        return S_OK;
    }
    static DWORD WINAPI tell(void* p) {
        auto* a = static_cast<Activation*>(p);
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        a->handler->ActivateCompleted(a);
        a->Release();
        CoUninitialize();
        return 0;
    }
    HRESULT result = E_FAIL;
    IUnknown* object = nullptr;
    IActivateAudioInterfaceCompletionHandler* handler = nullptr;
};

}  // namespace

extern "C" HRESULT WINAPI PntActivateAudioInterfaceAsync(LPCWSTR path, REFIID id, PROPVARIANT* params, IActivateAudioInterfaceCompletionHandler* handler,
                                                         IActivateAudioInterfaceAsyncOperation** out) {
    if (!path || !handler || !out) return E_POINTER;
    // The path names a device, or says which kind: the class of the interfaces that record or play.
    bool recording = !lstrcmpiW(path, kMicrophoneId) || !lstrcmpiW(path, L"{2EEF81BE-33FA-4800-9670-1CD474972C3F}");
    auto* a = new Activation;
    auto* device = new Device(recording);
    a->result = device->Activate(id, CLSCTX_INPROC_SERVER, params, reinterpret_cast<void**>(&a->object));
    device->Release();
    a->handler = handler;
    handler->AddRef();
    a->AddRef();
    HANDLE t = CreateThread(nullptr, 0, Activation::tell, a, 0, nullptr);
    if (t) CloseHandle(t);
    else a->Release();
    *out = a;
    return S_OK;
}

extern "C" HRESULT WINAPI PntGetClassObject(REFCLSID cls, REFIID id, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return IsEqualCLSID(cls, __uuidof(MMDeviceEnumerator)) ? hand_out(new Factory, id, out) : CLASS_E_CLASSNOTAVAILABLE;
}
extern "C" HRESULT WINAPI PntCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
