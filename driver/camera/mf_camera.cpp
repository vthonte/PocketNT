// pntcamera.dll: Media Foundation video capture shim backed by Android's Camera2 daemon
// via \Device\PntCamera (driver/common/camera.hpp).
//
// Intercepts MFEnumDeviceSources, MFCreateDeviceSource, and MFCreateDeviceSourceActivate
// for video capture (MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID). All other source
// types (e.g. audio capture) are forwarded transparently to pntmf1.dll (Windows' mf.dll).
#include <initguid.h>

#include "../audio/com.hpp"
#include "../common/camera.hpp"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfobjects.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwchar>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

std::atomic<LONG> g_objects{0};

namespace {

// Standard Media Foundation GUIDs kept local so Zig and arm64ec-w64-mingw32 link identically.
constexpr GUID kNullGuid{};
constexpr GUID kDevSourceType = {0xC60AC5FE, 0x252A, 0x478F, {0xA0, 0xEF, 0xBC, 0x8F, 0xA5, 0xF7, 0xCA, 0xD3}};
constexpr GUID kDevSourceTypeVidCap = {0x8AC3587A, 0x4AE7, 0x42D8, {0x99, 0xE0, 0x0A, 0x60, 0x13, 0xEE, 0xF9, 0x0F}};
constexpr GUID kDevSourceFriendlyName = {0x60D0E559, 0x52F8, 0x4FA2, {0xBB, 0xCE, 0xAC, 0xDB, 0x34, 0xA8, 0xEC, 0x01}};
constexpr GUID kDevSourceVidCapSymLink = {0x58F0AAD8, 0x22BF, 0x4F8A, {0xBB, 0x3D, 0xD2, 0xC4, 0x97, 0x8C, 0x6E, 0x2F}};
constexpr GUID kDevSourceVidCapCategory = {0x77F0AE69, 0xC3BD, 0x4509, {0x94, 0x1D, 0x46, 0x7E, 0x4D, 0x24, 0x89, 0x9E}};
constexpr GUID kKsCategoryVideoCamera = {0xE5323777, 0xF976, 0x4F5B, {0x9B, 0x55, 0xB9, 0x46, 0x99, 0xC4, 0x6E, 0x44}};
constexpr GUID kSampleExtToken = {0x8294DA66, 0xF328, 0x4805, {0xB5, 0x51, 0x00, 0xDE, 0xB4, 0xC5, 0x7A, 0x61}};

// Fallback helpers for MinGW headers that may omit inline attribute helpers.
inline UINT64 pack_u32_pair(UINT32 hi, UINT32 lo) { return (UINT64(hi) << 32) | lo; }

std::wstring utf8_to_wide(const char* s) {
    if (!s || !*s) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
    return out;
}

std::wstring camera_symlink(UINT32 index) {
    wchar_t buf[128];
    swprintf(buf, sizeof buf / sizeof buf[0],
             L"\\\\?\\ROOT#CAMERA#%u#{e5323777-f976-4f5b-9b55-b94699c46e44}\\global", index);
    return buf;
}

bool parse_camera_symlink(const wchar_t* link, UINT32& out_index) {
    if (!link) return false;
    const wchar_t* prefix = L"\\\\?\\ROOT#CAMERA#";
    size_t plen = wcslen(prefix);
    if (_wcsnicmp(link, prefix, plen) != 0) return false;
    const wchar_t* p = link + plen;
    if (*p < L'0' || *p > L'9') return false;
    UINT32 idx = 0;
    while (*p >= L'0' && *p <= L'9') {
        idx = idx * 10 + static_cast<UINT32>(*p - L'0');
        ++p;
    }
    if (*p != L'#') return false;
    out_index = idx;
    return true;
}

HANDLE open_camera_device() {
    return CreateFileW(L"\\\\.\\PntCamera", GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
}

bool query_cameras(camera::EnumResult& out) {
    memset(&out, 0, sizeof out);
    HANDLE h = open_camera_device();
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD bytes = 0;
    BOOL ok = DeviceIoControl(h, camera::kEnum, nullptr, 0, &out, sizeof out, &bytes, nullptr);
    CloseHandle(h);
    return ok && bytes >= sizeof out;
}

HMODULE real_mf() {
    static HMODULE mod = LoadLibraryW(L"pntmf1.dll");
    return mod;
}

template <typename Fn>
Fn real_mf_proc(const char* name) {
    HMODULE m = real_mf();
    return m ? reinterpret_cast<Fn>(GetProcAddress(m, name)) : nullptr;
}

bool is_vidcap_request(IMFAttributes* attrs) {
    if (!attrs) return false;
    GUID type{};
    if (FAILED(attrs->GetGUID(kDevSourceType, &type))) return false;
    return IsEqualGUID(type, kDevSourceTypeVidCap);
}

HRESULT make_nv12_media_type(UINT32 w, UINT32 h, UINT32 fps, IMFMediaType** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    IMFMediaType* mt = nullptr;
    HRESULT hr = MFCreateMediaType(&mt);
    if (FAILED(hr)) return hr;
    if (!w || !h) w = camera::kDefaultWidth, h = camera::kDefaultHeight;
    if (!fps) fps = camera::kDefaultFps;
    w &= ~1u;
    h &= ~1u;
    mt->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    mt->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    mt->SetUINT64(MF_MT_FRAME_SIZE, pack_u32_pair(w, h));
    mt->SetUINT64(MF_MT_FRAME_RATE, pack_u32_pair(fps, 1));
    mt->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, pack_u32_pair(1, 1));
    mt->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    mt->SetUINT32(MF_MT_DEFAULT_STRIDE, w);
    mt->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE);
    mt->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    mt->SetUINT32(MF_MT_SAMPLE_SIZE, w * h * 3 / 2);
    *out = mt;
    return S_OK;
}

// ---- CameraStream & CameraSource ------------------------------------------------------------

class CameraSource;

class CameraStream final : public Object<IMFMediaStream> {
public:
    CameraStream(CameraSource* source, IMFStreamDescriptor* sd, UINT32 w, UINT32 h, UINT32 fps)
        : source_(source), sd_(sd), width_(w), height_(h), fps_(fps ? fps : camera::kDefaultFps) {
        if (sd_) sd_->AddRef();
        MFCreateEventQueue(&events_);
    }

    ~CameraStream() override {
        stop_worker();
        if (events_) {
            events_->Shutdown();
            events_->Release();
        }
        if (sd_) sd_->Release();
    }

    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IMFMediaStream)) || IsEqualIID(id, __uuidof(IMFMediaEventGenerator)))
            return static_cast<IMFMediaStream*>(this);
        return nullptr;
    }

    void start(HANDLE dev, const PROPVARIANT* start_pos) {
        {
            std::lock_guard lk(mu_);
            if (shutdown_) return;
            dev_ = dev;
            stop_ = false;
        }
        if (events_) events_->QueueEventParamVar(MEStreamStarted, kNullGuid, S_OK, start_pos);
        ensure_worker();
    }

    void stop() {
        stop_worker();
        std::lock_guard lk(mu_);
        dev_ = INVALID_HANDLE_VALUE;
        if (!shutdown_ && events_) events_->QueueEventParamVar(MEStreamStopped, kNullGuid, S_OK, nullptr);
    }

    void shutdown() {
        stop_worker();
        std::lock_guard lk(mu_);
        shutdown_ = true;
        source_ = nullptr;
        dev_ = INVALID_HANDLE_VALUE;
        if (events_) events_->Shutdown();
    }

    void set_format(UINT32 w, UINT32 h, UINT32 fps) {
        std::lock_guard lk(mu_);
        if (w) width_ = w;
        if (h) height_ = h;
        if (fps) fps_ = fps;
    }

    // IMFMediaEventGenerator
    HRESULT STDMETHODCALLTYPE GetEvent(DWORD flags, IMFMediaEvent** ev) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->GetEvent(flags, ev);
    }
    HRESULT STDMETHODCALLTYPE BeginGetEvent(IMFAsyncCallback* cb, IUnknown* state) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->BeginGetEvent(cb, state);
    }
    HRESULT STDMETHODCALLTYPE EndGetEvent(IMFAsyncResult* res, IMFMediaEvent** ev) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->EndGetEvent(res, ev);
    }
    HRESULT STDMETHODCALLTYPE QueueEvent(MediaEventType type, REFGUID ext, HRESULT hr, const PROPVARIANT* val) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->QueueEventParamVar(type, ext, hr, val);
    }

    // IMFMediaStream
    HRESULT STDMETHODCALLTYPE GetMediaSource(IMFMediaSource** out) override;
    HRESULT STDMETHODCALLTYPE GetStreamDescriptor(IMFStreamDescriptor** out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (shutdown_ || !sd_) return MF_E_SHUTDOWN;
        *out = sd_;
        sd_->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE RequestSample(IUnknown* token) override {
        std::lock_guard lk(mu_);
        if (shutdown_) return MF_E_SHUTDOWN;
        if (token) token->AddRef();
        tokens_.push_back(token);
        if (wake_ev_) SetEvent(wake_ev_);
        return S_OK;
    }

private:
    void ensure_worker() {
        std::lock_guard lk(mu_);
        if (worker_) return;
        if (!wake_ev_) wake_ev_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        stop_ = false;
        AddRef();
        worker_ = CreateThread(nullptr, 0, worker_entry, this, 0, nullptr);
        if (!worker_) Release();
    }

    void stop_worker() {
        HANDLE t = nullptr;
        {
            std::lock_guard lk(mu_);
            stop_ = true;
            t = worker_;
            worker_ = nullptr;
            if (wake_ev_) SetEvent(wake_ev_);
        }
        if (t) {
            WaitForSingleObject(t, 3000);
            CloseHandle(t);
        }
        std::lock_guard lk(mu_);
        while (!tokens_.empty()) {
            if (tokens_.front()) tokens_.front()->Release();
            tokens_.pop_front();
        }
        if (wake_ev_) {
            CloseHandle(wake_ev_);
            wake_ev_ = nullptr;
        }
    }

    static DWORD WINAPI worker_entry(void* p) {
        auto* self = static_cast<CameraStream*>(p);
        self->worker_loop();
        self->Release();
        return 0;
    }

    void worker_loop() {
        const DWORD cap = static_cast<DWORD>(sizeof(camera::FrameHeader) + camera::kMaxFrameBytes);
        std::vector<BYTE> buf(cap);
        UINT64 last_seq = 0;

        for (;;) {
            IUnknown* token = nullptr;
            bool have_token = false;
            HANDLE dev = INVALID_HANDLE_VALUE;
            UINT32 fps = camera::kDefaultFps;
            HANDLE wake = nullptr;
            {
                std::lock_guard lk(mu_);
                if (stop_ || shutdown_) break;
                dev = dev_;
                fps = fps_;
                wake = wake_ev_;
                if (!tokens_.empty()) {
                    token = tokens_.front();
                    tokens_.pop_front();
                    have_token = true;
                }
            }
            if (!have_token) {
                if (wake) WaitForSingleObject(wake, 100);
                else Sleep(10);
                continue;
            }
            if (dev == INVALID_HANDLE_VALUE) {
                if (token) token->Release();
                Sleep(20);
                continue;
            }

            // Wait until a fresh frame arrives or we are stopped.
            bool delivered = false;
            while (!delivered) {
                {
                    std::lock_guard lk(mu_);
                    if (stop_ || shutdown_) break;
                }
                camera::Request req{};
                req.after_seq = last_seq;
                DWORD got = 0;
                if (!DeviceIoControl(dev, camera::kWaitFrame, &req, sizeof req, buf.data(), cap, &got, nullptr)) {
                    Sleep(20);
                    continue;
                }
                if (got < sizeof(camera::FrameHeader)) continue;
                camera::FrameHeader h{};
                memcpy(&h, buf.data(), sizeof h);
                if (!h.seq || !h.bytes || got < sizeof(camera::FrameHeader) + h.bytes) continue;
                last_seq = h.seq;

                IMFSample* sample = nullptr;
                IMFMediaBuffer* mbuf = nullptr;
                if (SUCCEEDED(MFCreateSample(&sample)) && SUCCEEDED(MFCreateMemoryBuffer(h.bytes, &mbuf))) {
                    BYTE* dst = nullptr;
                    if (SUCCEEDED(mbuf->Lock(&dst, nullptr, nullptr))) {
                        memcpy(dst, buf.data() + sizeof(camera::FrameHeader), h.bytes);
                        mbuf->Unlock();
                        mbuf->SetCurrentLength(h.bytes);
                        sample->AddBuffer(mbuf);
                        sample->SetSampleTime(static_cast<LONGLONG>(h.timestamp_ns / 100));
                        sample->SetSampleDuration(static_cast<LONGLONG>(10000000ull / std::max<UINT32>(fps, 1)));
                        if (token) sample->SetUnknown(kSampleExtToken, token);
                        std::lock_guard lk(mu_);
                        if (!shutdown_ && !stop_ && events_)
                            events_->QueueEventParamUnk(MEMediaSample, kNullGuid, S_OK, sample);
                        delivered = true;
                    }
                }
                if (mbuf) mbuf->Release();
                if (sample) sample->Release();
            }
            if (token) token->Release();
        }
    }

    std::mutex mu_;
    CameraSource* source_ = nullptr;  // not AddRef'd; cleared on source shutdown
    IMFStreamDescriptor* sd_ = nullptr;
    IMFMediaEventQueue* events_ = nullptr;
    HANDLE dev_ = INVALID_HANDLE_VALUE;
    HANDLE worker_ = nullptr;
    HANDLE wake_ev_ = nullptr;
    std::deque<IUnknown*> tokens_;
    UINT32 width_ = camera::kDefaultWidth;
    UINT32 height_ = camera::kDefaultHeight;
    UINT32 fps_ = camera::kDefaultFps;
    bool stop_ = false;
    bool shutdown_ = false;
};

class CameraSource final : public Object<IMFMediaSourceEx> {
public:
    CameraSource(UINT32 index, const camera::Info& info) : index_(index) {
        width_ = info.width ? info.width : camera::kDefaultWidth;
        height_ = info.height ? info.height : camera::kDefaultHeight;
        fps_ = info.fps ? info.fps : camera::kDefaultFps;
        MFCreateEventQueue(&events_);
        MFCreateAttributes(&source_attrs_, 4);
        if (source_attrs_) {
            source_attrs_->SetGUID(kDevSourceType, kDevSourceTypeVidCap);
            source_attrs_->SetGUID(kDevSourceVidCapCategory, kKsCategoryVideoCamera);
            source_attrs_->SetString(kDevSourceVidCapSymLink, camera_symlink(index).c_str());
        }
        MFCreateAttributes(&stream_attrs_, 4);
        build_descriptor();
    }

    ~CameraSource() override {
        Shutdown();
        if (stream_) stream_->Release();
        if (pd_) pd_->Release();
        if (sd_) sd_->Release();
        if (stream_attrs_) stream_attrs_->Release();
        if (source_attrs_) source_attrs_->Release();
        if (events_) events_->Release();
    }

    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IMFMediaSourceEx)) || IsEqualIID(id, __uuidof(IMFMediaSource)) ||
            IsEqualIID(id, __uuidof(IMFMediaEventGenerator)))
            return static_cast<IMFMediaSourceEx*>(this);
        return nullptr;
    }

    // IMFMediaSourceEx
    HRESULT STDMETHODCALLTYPE GetSourceAttributes(IMFAttributes** out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (shutdown_ || !source_attrs_) return MF_E_SHUTDOWN;
        *out = source_attrs_;
        source_attrs_->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStreamAttributes(DWORD, IMFAttributes** out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (shutdown_ || !stream_attrs_) return MF_E_SHUTDOWN;
        *out = stream_attrs_;
        stream_attrs_->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetD3DManager(IUnknown*) override { return E_NOTIMPL; }

    // IMFMediaEventGenerator
    HRESULT STDMETHODCALLTYPE GetEvent(DWORD flags, IMFMediaEvent** ev) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->GetEvent(flags, ev);
    }
    HRESULT STDMETHODCALLTYPE BeginGetEvent(IMFAsyncCallback* cb, IUnknown* state) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->BeginGetEvent(cb, state);
    }
    HRESULT STDMETHODCALLTYPE EndGetEvent(IMFAsyncResult* res, IMFMediaEvent** ev) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->EndGetEvent(res, ev);
    }
    HRESULT STDMETHODCALLTYPE QueueEvent(MediaEventType type, REFGUID ext, HRESULT hr, const PROPVARIANT* val) override {
        std::lock_guard lk(mu_);
        return shutdown_ || !events_ ? MF_E_SHUTDOWN : events_->QueueEventParamVar(type, ext, hr, val);
    }

    // IMFMediaSource
    HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (shutdown_) return MF_E_SHUTDOWN;
        *out = MFMEDIASOURCE_IS_LIVE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreatePresentationDescriptor(IMFPresentationDescriptor** out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (shutdown_ || !pd_) return MF_E_SHUTDOWN;
        return pd_->Clone(out);
    }
    HRESULT STDMETHODCALLTYPE Start(IMFPresentationDescriptor* pd, const GUID* time_fmt, const PROPVARIANT* start_pos) override {
        if (time_fmt && !IsEqualGUID(*time_fmt, kNullGuid)) return MF_E_UNSUPPORTED_TIME_FORMAT;
        std::lock_guard lk(mu_);
        if (shutdown_) return MF_E_SHUTDOWN;
        if (dev_ == INVALID_HANDLE_VALUE) {
            dev_ = open_camera_device();
            if (dev_ == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
        }
        bool selected = true;
        if (pd) {
            BOOL is_sel = TRUE;
            IMFStreamDescriptor* desc = nullptr;
            if (SUCCEEDED(pd->GetStreamDescriptorByIndex(0, &is_sel, &desc)) && desc) {
                selected = is_sel != FALSE;
                IMFMediaTypeHandler* handler = nullptr;
                IMFMediaType* cur = nullptr;
                if (SUCCEEDED(desc->GetMediaTypeHandler(&handler)) && handler) {
                    if (SUCCEEDED(handler->GetCurrentMediaType(&cur)) && cur) {
                        UINT64 fs = 0, fr = 0;
                        if (SUCCEEDED(cur->GetUINT64(MF_MT_FRAME_SIZE, &fs))) {
                            UINT32 w = static_cast<UINT32>(fs >> 32), h = static_cast<UINT32>(fs & 0xFFFFFFFFu);
                            if (w && h) width_ = w, height_ = h;
                        }
                        if (SUCCEEDED(cur->GetUINT64(MF_MT_FRAME_RATE, &fr))) {
                            UINT32 num = static_cast<UINT32>(fr >> 32), den = static_cast<UINT32>(fr & 0xFFFFFFFFu);
                            if (num && den) fps_ = std::max<UINT32>(1, num / den);
                        }
                        cur->Release();
                    }
                    handler->Release();
                }
                desc->Release();
            }
        }
        camera::Request req{};
        req.cam = index_;
        req.width = width_;
        req.height = height_;
        req.fps = fps_;
        DWORD bytes = 0;
        if (!DeviceIoControl(dev_, camera::kOpen, &req, sizeof req, nullptr, 0, &bytes, nullptr))
            return HRESULT_FROM_WIN32(GetLastError());

        if (selected) {
            if (!stream_) stream_ = new CameraStream(this, sd_, width_, height_, fps_);
            else stream_->set_format(width_, height_, fps_);
            MediaEventType ev_type = started_before_ ? MEUpdatedStream : MENewStream;
            started_before_ = true;
            if (events_) events_->QueueEventParamUnk(ev_type, kNullGuid, S_OK, static_cast<IMFMediaStream*>(stream_));
            stream_->start(dev_, start_pos);
        }
        if (events_) events_->QueueEventParamVar(MESourceStarted, kNullGuid, S_OK, start_pos);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        std::lock_guard lk(mu_);
        if (shutdown_) return MF_E_SHUTDOWN;
        if (stream_) stream_->stop();
        if (dev_ != INVALID_HANDLE_VALUE) {
            DWORD bytes = 0;
            DeviceIoControl(dev_, camera::kStop, nullptr, 0, nullptr, 0, &bytes, nullptr);
        }
        if (events_) events_->QueueEventParamVar(MESourceStopped, kNullGuid, S_OK, nullptr);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Pause() override {
        std::lock_guard lk(mu_);
        return shutdown_ ? MF_E_SHUTDOWN : MF_E_INVALID_STATE_TRANSITION;
    }
    HRESULT STDMETHODCALLTYPE Shutdown() override {
        CameraStream* st = nullptr;
        HANDLE dev = INVALID_HANDLE_VALUE;
        {
            std::lock_guard lk(mu_);
            if (shutdown_) return S_OK;
            shutdown_ = true;
            st = stream_;
            dev = dev_;
            dev_ = INVALID_HANDLE_VALUE;
        }
        if (st) st->shutdown();
        if (dev != INVALID_HANDLE_VALUE) {
            DWORD bytes = 0;
            DeviceIoControl(dev, camera::kStop, nullptr, 0, nullptr, 0, &bytes, nullptr);
            CloseHandle(dev);
        }
        std::lock_guard lk(mu_);
        if (events_) events_->Shutdown();
        return S_OK;
    }

    bool is_shutdown() {
        std::lock_guard lk(mu_);
        return shutdown_;
    }

private:
    void build_descriptor() {
        IMFMediaType* mt = nullptr;
        if (FAILED(make_nv12_media_type(width_, height_, fps_, &mt))) return;
        IMFMediaType* types[1] = {mt};
        if (SUCCEEDED(MFCreateStreamDescriptor(0, 1, types, &sd_)) && sd_) {
            IMFMediaTypeHandler* handler = nullptr;
            if (SUCCEEDED(sd_->GetMediaTypeHandler(&handler)) && handler) {
                handler->SetCurrentMediaType(mt);
                handler->Release();
            }
            IMFStreamDescriptor* sds[1] = {sd_};
            if (SUCCEEDED(MFCreatePresentationDescriptor(1, sds, &pd_)) && pd_) pd_->SelectStream(0);
        }
        mt->Release();
    }

    std::mutex mu_;
    UINT32 index_ = 0;
    UINT32 width_ = camera::kDefaultWidth;
    UINT32 height_ = camera::kDefaultHeight;
    UINT32 fps_ = camera::kDefaultFps;
    HANDLE dev_ = INVALID_HANDLE_VALUE;
    IMFMediaEventQueue* events_ = nullptr;
    IMFAttributes* source_attrs_ = nullptr;
    IMFAttributes* stream_attrs_ = nullptr;
    IMFStreamDescriptor* sd_ = nullptr;
    IMFPresentationDescriptor* pd_ = nullptr;
    CameraStream* stream_ = nullptr;
    bool started_before_ = false;
    bool shutdown_ = false;
};

HRESULT STDMETHODCALLTYPE CameraStream::GetMediaSource(IMFMediaSource** out) {
    if (!out) return E_POINTER;
    std::lock_guard lk(mu_);
    if (shutdown_ || !source_) return MF_E_SHUTDOWN;
    *out = source_;
    source_->AddRef();
    return S_OK;
}

// ---- CameraActivate -------------------------------------------------------------------------

class CameraActivate final : public Object<IMFActivate> {
public:
    CameraActivate(UINT32 index, const camera::Info& info) : index_(index), info_(info) {
        MFCreateAttributes(&attrs_, 8);
        if (attrs_) {
            attrs_->SetGUID(kDevSourceType, kDevSourceTypeVidCap);
            attrs_->SetGUID(kDevSourceVidCapCategory, kKsCategoryVideoCamera);
            std::wstring name = utf8_to_wide(info.name);
            if (name.empty()) name = L"Camera (Android)";
            attrs_->SetString(kDevSourceFriendlyName, name.c_str());
            attrs_->SetString(kDevSourceVidCapSymLink, camera_symlink(index).c_str());
        }
    }

    ~CameraActivate() override {
        if (source_) {
            source_->Release();
            source_ = nullptr;
        }
        if (attrs_) attrs_->Release();
    }

    void* find(REFIID id) override {
        if (IsEqualIID(id, __uuidof(IMFActivate)) || IsEqualIID(id, __uuidof(IMFAttributes)))
            return static_cast<IMFActivate*>(this);
        return nullptr;
    }

    // IMFActivate
    HRESULT STDMETHODCALLTYPE ActivateObject(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        std::lock_guard lk(mu_);
        if (source_ && source_->is_shutdown()) {
            source_->Release();
            source_ = nullptr;
        }
        if (!source_) source_ = new CameraSource(index_, info_);
        return source_->QueryInterface(riid, out);
    }
    HRESULT STDMETHODCALLTYPE ShutdownObject() override {
        CameraSource* s = nullptr;
        {
            std::lock_guard lk(mu_);
            s = source_;
            source_ = nullptr;
        }
        if (s) {
            s->Shutdown();
            s->Release();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DetachObject() override {
        std::lock_guard lk(mu_);
        if (source_) {
            source_->Release();
            source_ = nullptr;
        }
        return S_OK;
    }

    // IMFAttributes (delegated to Microsoft's MFCreateAttributes store)
    HRESULT STDMETHODCALLTYPE GetItem(REFGUID k, PROPVARIANT* v) override { return attrs_ ? attrs_->GetItem(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetItemType(REFGUID k, MF_ATTRIBUTE_TYPE* t) override { return attrs_ ? attrs_->GetItemType(k, t) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE CompareItem(REFGUID k, REFPROPVARIANT v, BOOL* r) override { return attrs_ ? attrs_->CompareItem(k, v, r) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE Compare(IMFAttributes* o, MF_ATTRIBUTES_MATCH_TYPE t, BOOL* r) override { return attrs_ ? attrs_->Compare(o, t, r) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetUINT32(REFGUID k, UINT32* v) override { return attrs_ ? attrs_->GetUINT32(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetUINT64(REFGUID k, UINT64* v) override { return attrs_ ? attrs_->GetUINT64(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetDouble(REFGUID k, double* v) override { return attrs_ ? attrs_->GetDouble(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetGUID(REFGUID k, GUID* v) override { return attrs_ ? attrs_->GetGUID(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetStringLength(REFGUID k, UINT32* l) override { return attrs_ ? attrs_->GetStringLength(k, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetString(REFGUID k, LPWSTR s, UINT32 c, UINT32* l) override { return attrs_ ? attrs_->GetString(k, s, c, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetAllocatedString(REFGUID k, LPWSTR* s, UINT32* l) override { return attrs_ ? attrs_->GetAllocatedString(k, s, l) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetBlobSize(REFGUID k, UINT32* n) override { return attrs_ ? attrs_->GetBlobSize(k, n) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetBlob(REFGUID k, UINT8* b, UINT32 c, UINT32* n) override { return attrs_ ? attrs_->GetBlob(k, b, c, n) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetAllocatedBlob(REFGUID k, UINT8** b, UINT32* n) override { return attrs_ ? attrs_->GetAllocatedBlob(k, b, n) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetUnknown(REFGUID k, REFIID riid, LPVOID* p) override { return attrs_ ? attrs_->GetUnknown(k, riid, p) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetItem(REFGUID k, REFPROPVARIANT v) override { return attrs_ ? attrs_->SetItem(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE DeleteItem(REFGUID k) override { return attrs_ ? attrs_->DeleteItem(k) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE DeleteAllItems() override { return attrs_ ? attrs_->DeleteAllItems() : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetUINT32(REFGUID k, UINT32 v) override { return attrs_ ? attrs_->SetUINT32(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetUINT64(REFGUID k, UINT64 v) override { return attrs_ ? attrs_->SetUINT64(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetDouble(REFGUID k, double v) override { return attrs_ ? attrs_->SetDouble(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetGUID(REFGUID k, REFGUID v) override { return attrs_ ? attrs_->SetGUID(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetString(REFGUID k, LPCWSTR v) override { return attrs_ ? attrs_->SetString(k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetBlob(REFGUID k, const UINT8* b, UINT32 n) override { return attrs_ ? attrs_->SetBlob(k, b, n) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE SetUnknown(REFGUID k, IUnknown* p) override { return attrs_ ? attrs_->SetUnknown(k, p) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE LockStore() override { return attrs_ ? attrs_->LockStore() : E_FAIL; }
    HRESULT STDMETHODCALLTYPE UnlockStore() override { return attrs_ ? attrs_->UnlockStore() : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetCount(UINT32* c) override { return attrs_ ? attrs_->GetCount(c) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE GetItemByIndex(UINT32 i, GUID* k, PROPVARIANT* v) override { return attrs_ ? attrs_->GetItemByIndex(i, k, v) : E_FAIL; }
    HRESULT STDMETHODCALLTYPE CopyAllItems(IMFAttributes* dest) override { return attrs_ ? attrs_->CopyAllItems(dest) : E_FAIL; }

private:
    std::mutex mu_;
    UINT32 index_ = 0;
    camera::Info info_{};
    IMFAttributes* attrs_ = nullptr;
    CameraSource* source_ = nullptr;
};

bool resolve_requested_camera(IMFAttributes* attrs, UINT32& out_idx, camera::Info& out_info) {
    if (!attrs) return false;
    bool vidcap = is_vidcap_request(attrs);
    LPWSTR sym = nullptr;
    UINT32 want_idx = 0;
    bool has_sym = SUCCEEDED(attrs->GetAllocatedString(kDevSourceVidCapSymLink, &sym, nullptr)) && sym;
    bool is_ours = has_sym && parse_camera_symlink(sym, want_idx);
    if (sym) CoTaskMemFree(sym);
    if (!is_ours && !vidcap) return false;

    camera::EnumResult res{};
    if (!query_cameras(res) || res.count == 0) return false;
    if (want_idx >= res.count) want_idx = 0;
    out_idx = want_idx;
    out_info = res.cameras[want_idx];
    return true;
}

}  // namespace

extern "C" HRESULT WINAPI PntMFEnumDeviceSources(IMFAttributes* attrs, IMFActivate*** out_sources, UINT32* out_count) {
    if (!attrs || !out_sources || !out_count) return E_POINTER;
    *out_sources = nullptr;
    *out_count = 0;
    if (!is_vidcap_request(attrs)) {
        using Fn = HRESULT(WINAPI*)(IMFAttributes*, IMFActivate***, UINT32*);
        if (Fn fn = real_mf_proc<Fn>("MFEnumDeviceSources")) return fn(attrs, out_sources, out_count);
        return E_NOTIMPL;
    }

    camera::EnumResult res{};
    if (!query_cameras(res) || res.count == 0) return S_OK;

    UINT32 n = std::min<UINT32>(res.count, camera::kMaxCameras);
    auto** arr = static_cast<IMFActivate**>(CoTaskMemAlloc(sizeof(IMFActivate*) * n));
    if (!arr) return E_OUTOFMEMORY;
    for (UINT32 i = 0; i < n; ++i) arr[i] = new CameraActivate(i, res.cameras[i]);
    *out_sources = arr;
    *out_count = n;
    return S_OK;
}

extern "C" HRESULT WINAPI PntMFCreateDeviceSource(IMFAttributes* attrs, IMFMediaSource** out_source) {
    if (!attrs || !out_source) return E_POINTER;
    *out_source = nullptr;
    UINT32 idx = 0;
    camera::Info info{};
    if (resolve_requested_camera(attrs, idx, info)) {
        *out_source = new CameraSource(idx, info);
        return S_OK;
    }
    using Fn = HRESULT(WINAPI*)(IMFAttributes*, IMFMediaSource**);
    if (Fn fn = real_mf_proc<Fn>("MFCreateDeviceSource")) return fn(attrs, out_source);
    return MF_E_NOT_FOUND;
}

extern "C" HRESULT WINAPI PntMFCreateDeviceSourceActivate(IMFAttributes* attrs, IMFActivate** out_activate) {
    if (!attrs || !out_activate) return E_POINTER;
    *out_activate = nullptr;
    UINT32 idx = 0;
    camera::Info info{};
    if (resolve_requested_camera(attrs, idx, info)) {
        *out_activate = new CameraActivate(idx, info);
        return S_OK;
    }
    using Fn = HRESULT(WINAPI*)(IMFAttributes*, IMFActivate**);
    if (Fn fn = real_mf_proc<Fn>("MFCreateDeviceSourceActivate")) return fn(attrs, out_activate);
    return MF_E_NOT_FOUND;
}

extern "C" HRESULT WINAPI PntCameraGetClassObject(REFCLSID, REFIID, void** out) {
    if (out) *out = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}

extern "C" HRESULT WINAPI PntCameraCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
