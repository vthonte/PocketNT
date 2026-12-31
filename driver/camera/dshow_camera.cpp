// DirectShow video capture shim inside pntcamera.dll, reached via the pntdevenum.dll forwarder
// (devenum.dll -> pntdevenum.dll -> pntcamera.dll / pntdevenum1.dll).
//
// Intercepts CLSID_SystemDeviceEnum for CLSID_VideoInputDeviceCategory and exposes the live
// Android Camera2 lenses via \Device\PntCamera as standard DirectShow capture source filters
// supporting RGB32 (bottom-up BGRA) and YUY2 output. All other categories delegate transparently
// to Windows' real devenum.dll (pntdevenum1.dll).
#include "../audio/com.hpp"
#include "../common/camera.hpp"

#include <dshow.h>
#include <oaidl.h>
#include <objbase.h>
#include <strmif.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <string>
#include <vector>

extern std::atomic<LONG> g_objects;

namespace {

constexpr GUID kNullGuid{};
constexpr GUID kClsidSystemDeviceEnum = {0x62BE5D10, 0x60EB, 0x11D0, {0xBD, 0x3B, 0x00, 0xA0, 0xC9, 0x11, 0xCE, 0x86}};
constexpr GUID kClsidVideoInputDeviceCategory = {0x860BB310, 0x5D01, 0x11D0, {0xBD, 0x3B, 0x00, 0xA0, 0xC9, 0x11, 0xCE, 0x86}};
constexpr GUID kClsidPntDsCameraFilter = {0x7A4F2C11, 0x8D3E, 0x4B21, {0x9F, 0x10, 0x50, 0x4E, 0x54, 0x43, 0x41, 0x4D}};
constexpr GUID kMajorTypeVideo = {0x73646976, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kSubTypeRgb32 = {0xE436EB7E, 0x524F, 0x11CE, {0x9F, 0x53, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kSubTypeYuy2 = {0x32595559, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
constexpr GUID kFormatVideoInfo = {0x05589F80, 0xC356, 0x11CE, {0xBF, 0x01, 0x00, 0xAA, 0x00, 0x55, 0x59, 0x5A}};
constexpr GUID kPropSetPin = {0x9B00F101, 0x1567, 0x11D1, {0xB3, 0xF1, 0x00, 0xAA, 0x00, 0x37, 0x61, 0xC5}};
constexpr GUID kPinCategoryCapture = {0xFB6C4281, 0x0353, 0x11D1, {0x90, 0x5F, 0x00, 0x00, 0xC0, 0xCC, 0x16, 0xBA}};
constexpr GUID kIidICreateDevEnum = {0x29840822, 0x5B84, 0x11D0, {0xBD, 0x3B, 0x00, 0xA0, 0xC9, 0x11, 0xCE, 0x86}};
constexpr GUID kIidIEnumMoniker = {0x00000102, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIidIMoniker = {0x0000000F, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIidIPersistStream = {0x00000109, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIidIPersist = {0x0000010C, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
constexpr GUID kIidIPropertyBag = {0x55272A00, 0x42CB, 0x11CE, {0x81, 0x35, 0x00, 0xAA, 0x00, 0x4B, 0xB8, 0x51}};
constexpr GUID kIidIBaseFilter = {0x56A86895, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIMediaFilter = {0x56A86899, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIEnumPins = {0x56A86892, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIEnumMediaTypes = {0x89C31040, 0x846B, 0x11CE, {0x97, 0xD3, 0x00, 0xAA, 0x00, 0x55, 0x59, 0x5A}};
constexpr GUID kIidIPin = {0x56A86891, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIMemInputPin = {0x56A8689D, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIMemAllocator = {0x56A8689C, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIMediaSample = {0x56A8689A, 0x0AD4, 0x11CE, {0xB0, 0x3A, 0x00, 0x20, 0xAF, 0x0B, 0xA7, 0x70}};
constexpr GUID kIidIAMStreamConfig = {0xC6E13340, 0x30AC, 0x11D0, {0xA1, 0x8C, 0x00, 0xA0, 0xC9, 0x11, 0x89, 0x56}};
constexpr GUID kIidIKsPropertySet = {0x31EFAC30, 0x515C, 0x11D0, {0xA9, 0xAA, 0x00, 0xAA, 0x00, 0x61, 0xBE, 0x93}};

std::wstring ds_utf8_to_wide(const char* s) {
    if (!s || !*s) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
    return out;
}

std::wstring ds_device_path(UINT32 idx) {
    wchar_t buf[128];
    swprintf(buf, sizeof buf / sizeof buf[0],
             L"\\\\?\\ROOT#CAMERA#%u#{e5323777-f976-4f5b-9b55-b94699c46e44}\\global", idx);
    return buf;
}

HANDLE ds_open_device() {
    return CreateFileW(L"\\\\.\\PntCamera", GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
}

bool ds_query_cameras(camera::EnumResult& out) {
    memset(&out, 0, sizeof out);
    HANDLE h = ds_open_device();
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD bytes = 0;
    BOOL ok = DeviceIoControl(h, camera::kEnum, nullptr, 0, &out, sizeof out, &bytes, nullptr);
    CloseHandle(h);
    return ok && bytes >= sizeof out;
}

HMODULE real_devenum() {
    static HMODULE mod = LoadLibraryW(L"pntdevenum1.dll");
    return mod;
}

void free_media_type(AM_MEDIA_TYPE& mt) {
    if (mt.cbFormat && mt.pbFormat) CoTaskMemFree(mt.pbFormat);
    if (mt.pUnk) mt.pUnk->Release();
    memset(&mt, 0, sizeof mt);
}

HRESULT copy_media_type(AM_MEDIA_TYPE* dst, const AM_MEDIA_TYPE* src) {
    if (!dst || !src) return E_POINTER;
    *dst = *src;
    dst->pbFormat = nullptr;
    dst->pUnk = nullptr;
    if (src->cbFormat && src->pbFormat) {
        dst->pbFormat = static_cast<BYTE*>(CoTaskMemAlloc(src->cbFormat));
        if (!dst->pbFormat) {
            dst->cbFormat = 0;
            return E_OUTOFMEMORY;
        }
        memcpy(dst->pbFormat, src->pbFormat, src->cbFormat);
    }
    if (src->pUnk) {
        dst->pUnk = src->pUnk;
        dst->pUnk->AddRef();
    }
    return S_OK;
}

void fill_video_mt(AM_MEDIA_TYPE& mt, bool yuy2, UINT32 w, UINT32 h, UINT32 fps) {
    memset(&mt, 0, sizeof mt);
    if (!w || !h) w = camera::kDefaultWidth, h = camera::kDefaultHeight;
    if (!fps) fps = camera::kDefaultFps;
    w &= ~1u;
    h &= ~1u;

    auto* vih = static_cast<VIDEOINFOHEADER*>(CoTaskMemAlloc(sizeof(VIDEOINFOHEADER)));
    if (!vih) return;
    memset(vih, 0, sizeof *vih);
    vih->rcSource = {0, 0, LONG(w), LONG(h)};
    vih->rcTarget = {0, 0, LONG(w), LONG(h)};
    vih->AvgTimePerFrame = LONGLONG(10000000ull / std::max<UINT32>(fps, 1));
    vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih->bmiHeader.biWidth = LONG(w);
    // Standard DirectShow RGB32 is bottom-up (+h); YUY2 is top-down (+h by convention).
    vih->bmiHeader.biHeight = LONG(h);
    vih->bmiHeader.biPlanes = 1;
    vih->bmiHeader.biBitCount = yuy2 ? 16 : 32;
    vih->bmiHeader.biCompression = yuy2 ? MAKEFOURCC('Y', 'U', 'Y', '2') : BI_RGB;
    vih->bmiHeader.biSizeImage = yuy2 ? w * h * 2 : w * h * 4;
    vih->dwBitRate = vih->bmiHeader.biSizeImage * fps * 8;

    mt.majortype = kMajorTypeVideo;
    mt.subtype = yuy2 ? kSubTypeYuy2 : kSubTypeRgb32;
    mt.bFixedSizeSamples = TRUE;
    mt.bTemporalCompression = FALSE;
    mt.lSampleSize = vih->bmiHeader.biSizeImage;
    mt.formattype = kFormatVideoInfo;
    mt.cbFormat = sizeof(VIDEOINFOHEADER);
    mt.pbFormat = reinterpret_cast<BYTE*>(vih);
}

inline BYTE clamp_u8(int v) { return static_cast<BYTE>(v < 0 ? 0 : v > 255 ? 255 : v); }

// Convert tightly-packed NV12 (w x h) to bottom-up BGRA32 (RGB32) or packed YUY2.
void convert_nv12(const BYTE* nv12, UINT32 w, UINT32 h, bool yuy2, BYTE* dst, UINT32 dst_cap) {
    const BYTE* y_plane = nv12;
    const BYTE* uv_plane = nv12 + size_t(w) * size_t(h);
    if (yuy2) {
        if (dst_cap < w * h * 2) return;
        for (UINT32 r = 0; r < h; ++r) {
            const BYTE* yp = y_plane + size_t(r) * w;
            const BYTE* uvp = uv_plane + size_t(r / 2) * w;
            BYTE* out = dst + size_t(r) * w * 2;
            for (UINT32 c = 0; c + 1 < w; c += 2) {
                out[c * 2 + 0] = yp[c];
                out[c * 2 + 1] = uvp[c];
                out[c * 2 + 2] = yp[c + 1];
                out[c * 2 + 3] = uvp[c + 1];
            }
        }
        return;
    }
    if (dst_cap < w * h * 4) return;
    for (UINT32 r = 0; r < h; ++r) {
        const BYTE* yp = y_plane + size_t(r) * w;
        const BYTE* uvp = uv_plane + size_t(r / 2) * w;
        // Bottom-up row order for positive biHeight BI_RGB.
        BYTE* out = dst + size_t(h - 1 - r) * w * 4;
        for (UINT32 c = 0; c < w; ++c) {
            int y = int(yp[c]) - 16;
            if (y < 0) y = 0;
            int u = int(uvp[(c & ~1u) + 0]) - 128;
            int v = int(uvp[(c & ~1u) + 1]) - 128;
            int c1 = 298 * y;
            out[c * 4 + 0] = clamp_u8((c1 + 516 * u + 128) >> 8);              // B
            out[c * 4 + 1] = clamp_u8((c1 - 100 * u - 208 * v + 128) >> 8);    // G
            out[c * 4 + 2] = clamp_u8((c1 + 409 * v + 128) >> 8);              // R
            out[c * 4 + 3] = 0xFF;
        }
    }
}

// ---- Fallback IMemAllocator / IMediaSample --------------------------------------------------

class SimpleSample final : public Object<IMediaSample> {
public:
    explicit SimpleSample(long size) : buf_(size > 0 ? size : 1) {}

    void* find(REFIID id) override {
        return IsEqualIID(id, kIidIMediaSample) ? static_cast<IMediaSample*>(this) : nullptr;
    }

    HRESULT STDMETHODCALLTYPE GetPointer(BYTE** out) override {
        if (!out) return E_POINTER;
        *out = buf_.data();
        return S_OK;
    }
    long STDMETHODCALLTYPE GetSize() override { return static_cast<long>(buf_.size()); }
    HRESULT STDMETHODCALLTYPE GetTime(REFERENCE_TIME* s, REFERENCE_TIME* e) override {
        if (s) *s = t_start_;
        if (e) *e = t_end_;
        return has_time_ ? S_OK : VFW_E_SAMPLE_TIME_NOT_SET;
    }
    HRESULT STDMETHODCALLTYPE SetTime(REFERENCE_TIME* s, REFERENCE_TIME* e) override {
        has_time_ = s != nullptr;
        t_start_ = s ? *s : 0;
        t_end_ = e ? *e : t_start_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE IsSyncPoint() override { return sync_ ? S_OK : S_FALSE; }
    HRESULT STDMETHODCALLTYPE SetSyncPoint(BOOL v) override { sync_ = v != FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE IsPreroll() override { return S_FALSE; }
    HRESULT STDMETHODCALLTYPE SetPreroll(BOOL) override { return S_OK; }
    long STDMETHODCALLTYPE GetActualDataLength() override { return actual_; }
    HRESULT STDMETHODCALLTYPE SetActualDataLength(long n) override {
        if (n < 0 || n > static_cast<long>(buf_.size())) return VFW_E_BUFFER_OVERFLOW;
        actual_ = n;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMediaType(AM_MEDIA_TYPE** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE SetMediaType(AM_MEDIA_TYPE*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE IsDiscontinuity() override { return discont_ ? S_OK : S_FALSE; }
    HRESULT STDMETHODCALLTYPE SetDiscontinuity(BOOL v) override { discont_ = v != FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetMediaTime(LONGLONG*, LONGLONG*) override { return VFW_E_MEDIA_TIME_NOT_SET; }
    HRESULT STDMETHODCALLTYPE SetMediaTime(LONGLONG*, LONGLONG*) override { return S_OK; }

private:
    std::vector<BYTE> buf_;
    long actual_ = 0;
    REFERENCE_TIME t_start_ = 0, t_end_ = 0;
    bool has_time_ = false;
    bool sync_ = true;
    bool discont_ = false;
};

class SimpleAllocator final : public Object<IMemAllocator> {
public:
    void* find(REFIID id) override {
        return IsEqualIID(id, kIidIMemAllocator) ? static_cast<IMemAllocator*>(this) : nullptr;
    }
    HRESULT STDMETHODCALLTYPE SetProperties(ALLOCATOR_PROPERTIES* req, ALLOCATOR_PROPERTIES* act) override {
        if (!req || !act) return E_POINTER;
        std::lock_guard lk(mu_);
        props_ = *req;
        if (props_.cBuffers < 1) props_.cBuffers = 2;
        if (props_.cbBuffer < 1) props_.cbBuffer = 1;
        if (props_.cbAlign < 1) props_.cbAlign = 1;
        *act = props_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetProperties(ALLOCATOR_PROPERTIES* out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        *out = props_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Commit() override {
        std::lock_guard lk(mu_);
        committed_ = true;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Decommit() override {
        std::lock_guard lk(mu_);
        committed_ = false;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetBuffer(IMediaSample** out, REFERENCE_TIME*, REFERENCE_TIME*, DWORD) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (!committed_) return VFW_E_NOT_COMMITTED;
        *out = new SimpleSample(props_.cbBuffer);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ReleaseBuffer(IMediaSample* s) override {
        if (s) s->Release();
        return S_OK;
    }

private:
    std::mutex mu_;
    ALLOCATOR_PROPERTIES props_{2, 640 * 480 * 4, 1, 0};
    bool committed_ = false;
};

// ---- EnumMediaTypes -------------------------------------------------------------------------

class DsEnumMediaTypes final : public Object<IEnumMediaTypes> {
public:
    DsEnumMediaTypes(UINT32 w, UINT32 h, UINT32 fps) : w_(w), h_(h), fps_(fps) {}
    void* find(REFIID id) override {
        return IsEqualIID(id, kIidIEnumMediaTypes) ? static_cast<IEnumMediaTypes*>(this) : nullptr;
    }
    HRESULT STDMETHODCALLTYPE Next(ULONG c, AM_MEDIA_TYPE** out, ULONG* fetched) override {
        if (!out) return E_POINTER;
        ULONG n = 0;
        while (n < c && idx_ < 2) {
            auto* mt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
            if (!mt) break;
            fill_video_mt(*mt, idx_ == 1, w_, h_, fps_);
            out[n++] = mt;
            ++idx_;
        }
        if (fetched) *fetched = n;
        return n == c ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG c) override { idx_ = std::min<ULONG>(idx_ + c, 2); return idx_ < 2 ? S_OK : S_FALSE; }
    HRESULT STDMETHODCALLTYPE Reset() override { idx_ = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(IEnumMediaTypes** out) override {
        if (!out) return E_POINTER;
        auto* e = new DsEnumMediaTypes(w_, h_, fps_);
        e->idx_ = idx_;
        *out = e;
        return S_OK;
    }

private:
    UINT32 w_, h_, fps_;
    ULONG idx_ = 0;
};

// ---- DirectShow Capture Filter & Output Pin -------------------------------------------------

class CameraDSFilter;

class CameraDSPin final : public Object<IPin> {
public:
    CameraDSPin(CameraDSFilter* filter, UINT32 index, const camera::Info& info)
        : filter_(filter), index_(index) {
        w_ = info.width ? info.width : camera::kDefaultWidth;
        h_ = info.height ? info.height : camera::kDefaultHeight;
        fps_ = info.fps ? info.fps : camera::kDefaultFps;
        fill_video_mt(cur_mt_, false, w_, h_, fps_);
        stream_cfg_.owner = this;
        ks_props_.owner = this;
    }

    ~CameraDSPin() override {
        stop_stream();
        Disconnect();
        free_media_type(cur_mt_);
    }

    void* find(REFIID id) override {
        if (IsEqualIID(id, kIidIPin)) return static_cast<IPin*>(this);
        if (IsEqualIID(id, kIidIAMStreamConfig)) return static_cast<IAMStreamConfig*>(&stream_cfg_);
        if (IsEqualIID(id, kIidIKsPropertySet)) return static_cast<IKsPropertySet*>(&ks_props_);
        return nullptr;
    }

    void detach_filter() {
        stop_stream();
        std::lock_guard lk(mu_);
        filter_ = nullptr;
    }

    // IPin
    HRESULT STDMETHODCALLTYPE Connect(IPin* recv, const AM_MEDIA_TYPE* pmt) override {
        if (!recv) return E_POINTER;
        {
            std::lock_guard lk(mu_);
            if (connected_) return VFW_E_ALREADY_CONNECTED;
        }
        AM_MEDIA_TYPE try_mt{};
        bool have_mt = false;
        if (pmt) {
            if (!IsEqualGUID(pmt->majortype, kMajorTypeVideo)) return VFW_E_TYPE_NOT_ACCEPTED;
            if (!IsEqualGUID(pmt->subtype, kSubTypeRgb32) && !IsEqualGUID(pmt->subtype, kSubTypeYuy2))
                return VFW_E_TYPE_NOT_ACCEPTED;
            copy_media_type(&try_mt, pmt);
            have_mt = true;
        }
        for (int pass = 0; pass < (have_mt ? 1 : 2); ++pass) {
            AM_MEDIA_TYPE mt{};
            if (have_mt) {
                copy_media_type(&mt, &try_mt);
            } else {
                fill_video_mt(mt, pass == 1, w_, h_, fps_);
            }
            HRESULT hr = recv->ReceiveConnection(this, &mt);
            if (SUCCEEDED(hr)) {
                IMemInputPin* mem_in = nullptr;
                hr = recv->QueryInterface(kIidIMemInputPin, reinterpret_cast<void**>(&mem_in));
                if (SUCCEEDED(hr) && mem_in) {
                    IMemAllocator* alloc = nullptr;
                    if (FAILED(mem_in->GetAllocator(&alloc)) || !alloc) alloc = new SimpleAllocator();
                    ALLOCATOR_PROPERTIES req{3, LONG(mt.lSampleSize ? mt.lSampleSize : w_ * h_ * 4), 1, 0};
                    ALLOCATOR_PROPERTIES act{};
                    alloc->SetProperties(&req, &act);
                    mem_in->NotifyAllocator(alloc, FALSE);
                    std::lock_guard lk(mu_);
                    connected_ = recv;
                    connected_->AddRef();
                    mem_in_ = mem_in;
                    alloc_ = alloc;
                    free_media_type(cur_mt_);
                    cur_mt_ = mt;
                    if (have_mt) free_media_type(try_mt);
                    return S_OK;
                }
                if (mem_in) mem_in->Release();
                recv->Disconnect();
            }
            free_media_type(mt);
        }
        if (have_mt) free_media_type(try_mt);
        return VFW_E_NO_ACCEPTABLE_TYPES;
    }

    HRESULT STDMETHODCALLTYPE ReceiveConnection(IPin*, const AM_MEDIA_TYPE*) override { return VFW_E_INVALID_DIRECTION; }

    HRESULT STDMETHODCALLTYPE Disconnect() override {
        stop_stream();
        std::lock_guard lk(mu_);
        if (alloc_) { alloc_->Release(); alloc_ = nullptr; }
        if (mem_in_) { mem_in_->Release(); mem_in_ = nullptr; }
        if (connected_) { connected_->Release(); connected_ = nullptr; }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ConnectedTo(IPin** out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (!connected_) { *out = nullptr; return VFW_E_NOT_CONNECTED; }
        *out = connected_;
        connected_->AddRef();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ConnectionMediaType(AM_MEDIA_TYPE* out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        if (!connected_) { memset(out, 0, sizeof *out); return VFW_E_NOT_CONNECTED; }
        return copy_media_type(out, &cur_mt_);
    }

    HRESULT STDMETHODCALLTYPE QueryPinInfo(PIN_INFO* out) override;

    HRESULT STDMETHODCALLTYPE QueryDirection(PIN_DIRECTION* out) override {
        if (!out) return E_POINTER;
        *out = PINDIR_OUTPUT;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryId(LPWSTR* out) override {
        if (!out) return E_POINTER;
        *out = static_cast<LPWSTR>(CoTaskMemAlloc(sizeof(wchar_t) * 2));
        if (!*out) return E_OUTOFMEMORY;
        wcscpy(*out, L"0");
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryAccept(const AM_MEDIA_TYPE* pmt) override {
        if (!pmt) return E_POINTER;
        if (!IsEqualGUID(pmt->majortype, kMajorTypeVideo)) return S_FALSE;
        return (IsEqualGUID(pmt->subtype, kSubTypeRgb32) || IsEqualGUID(pmt->subtype, kSubTypeYuy2)) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE EnumMediaTypes(IEnumMediaTypes** out) override {
        if (!out) return E_POINTER;
        *out = new DsEnumMediaTypes(w_, h_, fps_);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryInternalConnections(IPin**, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EndOfStream() override { return E_UNEXPECTED; }
    HRESULT STDMETHODCALLTYPE BeginFlush() override { return E_UNEXPECTED; }
    HRESULT STDMETHODCALLTYPE EndFlush() override { return E_UNEXPECTED; }
    HRESULT STDMETHODCALLTYPE NewSegment(REFERENCE_TIME, REFERENCE_TIME, double) override { return E_UNEXPECTED; }

    void start_stream() {
        std::lock_guard lk(mu_);
        if (worker_ || !connected_ || !mem_in_ || !alloc_) return;
        stop_ = false;
        alloc_->Commit();
        AddRef();
        worker_ = CreateThread(nullptr, 0, worker_entry, this, 0, nullptr);
        if (!worker_) Release();
    }

    void stop_stream() {
        HANDLE t = nullptr;
        IMemAllocator* alloc = nullptr;
        {
            std::lock_guard lk(mu_);
            stop_ = true;
            t = worker_;
            worker_ = nullptr;
            alloc = alloc_;
            if (alloc) alloc->AddRef();
        }
        if (alloc) {
            alloc->Decommit();
            alloc->Release();
        }
        if (t) {
            WaitForSingleObject(t, 3000);
            CloseHandle(t);
        }
    }

private:
    struct StreamConfig final : public IAMStreamConfig {
        CameraDSPin* owner = nullptr;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { return owner->QueryInterface(r, p); }
        ULONG STDMETHODCALLTYPE AddRef() override { return owner->AddRef(); }
        ULONG STDMETHODCALLTYPE Release() override { return owner->Release(); }
        HRESULT STDMETHODCALLTYPE SetFormat(AM_MEDIA_TYPE* pmt) override {
            if (!pmt) return E_POINTER;
            if (owner->QueryAccept(pmt) != S_OK) return VFW_E_TYPE_NOT_ACCEPTED;
            std::lock_guard lk(owner->mu_);
            if (pmt->cbFormat >= sizeof(VIDEOINFOHEADER) && pmt->pbFormat) {
                auto* vih = reinterpret_cast<VIDEOINFOHEADER*>(pmt->pbFormat);
                if (vih->bmiHeader.biWidth > 0 && vih->bmiHeader.biHeight != 0) {
                    owner->w_ = static_cast<UINT32>(vih->bmiHeader.biWidth) & ~1u;
                    owner->h_ = static_cast<UINT32>(std::abs(vih->bmiHeader.biHeight)) & ~1u;
                }
                if (vih->AvgTimePerFrame > 0)
                    owner->fps_ = std::max<UINT32>(1, static_cast<UINT32>(10000000ll / vih->AvgTimePerFrame));
            }
            free_media_type(owner->cur_mt_);
            return copy_media_type(&owner->cur_mt_, pmt);
        }
        HRESULT STDMETHODCALLTYPE GetFormat(AM_MEDIA_TYPE** out) override {
            if (!out) return E_POINTER;
            auto* mt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
            if (!mt) return E_OUTOFMEMORY;
            std::lock_guard lk(owner->mu_);
            HRESULT hr = copy_media_type(mt, &owner->cur_mt_);
            if (FAILED(hr)) { CoTaskMemFree(mt); return hr; }
            *out = mt;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE GetNumberOfCapabilities(int* count, int* size) override {
            if (!count || !size) return E_POINTER;
            *count = 2;
            *size = sizeof(VIDEO_STREAM_CONFIG_CAPS);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE GetStreamCaps(int idx, AM_MEDIA_TYPE** out_mt, BYTE* scc) override {
            if (!out_mt || !scc) return E_POINTER;
            if (idx < 0 || idx >= 2) return S_FALSE;
            auto* mt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
            if (!mt) return E_OUTOFMEMORY;
            fill_video_mt(*mt, idx == 1, owner->w_, owner->h_, owner->fps_);
            *out_mt = mt;
            auto* c = reinterpret_cast<VIDEO_STREAM_CONFIG_CAPS*>(scc);
            memset(c, 0, sizeof *c);
            c->guid = kFormatVideoInfo;
            c->InputSize = {LONG(owner->w_), LONG(owner->h_)};
            c->MinCroppingSize = {160, 120};
            c->MaxCroppingSize = {LONG(camera::kMaxWidth), LONG(camera::kMaxHeight)};
            c->CropGranularityX = 2;
            c->CropGranularityY = 2;
            c->MinOutputSize = {160, 120};
            c->MaxOutputSize = {LONG(camera::kMaxWidth), LONG(camera::kMaxHeight)};
            c->OutputGranularityX = 2;
            c->OutputGranularityY = 2;
            c->MinFrameInterval = 10000000ll / 30;
            c->MaxFrameInterval = 10000000ll / 10;
            c->MinBitsPerSecond = 160 * 120 * 10 * 16;
            c->MaxBitsPerSecond = camera::kMaxWidth * camera::kMaxHeight * 30 * 32;
            return S_OK;
        }
    };

    struct KsProps final : public IKsPropertySet {
        CameraDSPin* owner = nullptr;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { return owner->QueryInterface(r, p); }
        ULONG STDMETHODCALLTYPE AddRef() override { return owner->AddRef(); }
        ULONG STDMETHODCALLTYPE Release() override { return owner->Release(); }
        HRESULT STDMETHODCALLTYPE Set(REFGUID, DWORD, LPVOID, DWORD, LPVOID, DWORD) override { return E_NOTIMPL; }
        HRESULT STDMETHODCALLTYPE Get(REFGUID set, DWORD id, LPVOID, DWORD, LPVOID data, DWORD bytes, DWORD* ret) override {
            if (IsEqualGUID(set, kPropSetPin) && id == 0 /*AMPROPERTY_PIN_CATEGORY*/) {
                if (bytes < sizeof(GUID) || !data) return E_UNEXPECTED;
                memcpy(data, &kPinCategoryCapture, sizeof(GUID));
                if (ret) *ret = sizeof(GUID);
                return S_OK;
            }
            return E_PROP_SET_UNSUPPORTED;
        }
        HRESULT STDMETHODCALLTYPE QuerySupported(REFGUID set, DWORD id, DWORD* out) override {
            if (IsEqualGUID(set, kPropSetPin) && id == 0) {
                if (out) *out = KSPROPERTY_SUPPORT_GET;
                return S_OK;
            }
            return E_PROP_SET_UNSUPPORTED;
        }
    };

    static DWORD WINAPI worker_entry(void* p) {
        auto* self = static_cast<CameraDSPin*>(p);
        self->worker_loop();
        self->Release();
        return 0;
    }

    void worker_loop() {
        HANDLE dev = ds_open_device();
        if (dev == INVALID_HANDLE_VALUE) return;
        camera::Request open_req{};
        open_req.cam = index_;
        open_req.width = w_;
        open_req.height = h_;
        open_req.fps = fps_;
        DWORD bytes = 0;
        if (!DeviceIoControl(dev, camera::kOpen, &open_req, sizeof open_req, nullptr, 0, &bytes, nullptr)) {
            CloseHandle(dev);
            return;
        }

        const DWORD cap = static_cast<DWORD>(sizeof(camera::FrameHeader) + camera::kMaxFrameBytes);
        std::vector<BYTE> buf(cap);
        UINT64 last_seq = 0;
        UINT64 first_ts = 0;

        for (;;) {
            IMemInputPin* mem_in = nullptr;
            IMemAllocator* alloc = nullptr;
            bool yuy2 = false;
            UINT32 fps = fps_;
            {
                std::lock_guard lk(mu_);
                if (stop_ || !mem_in_ || !alloc_) break;
                mem_in = mem_in_;
                alloc = alloc_;
                mem_in->AddRef();
                alloc->AddRef();
                yuy2 = IsEqualGUID(cur_mt_.subtype, kSubTypeYuy2);
            }

            camera::Request req{};
            req.after_seq = last_seq;
            DWORD got = 0;
            BOOL ok = DeviceIoControl(dev, camera::kWaitFrame, &req, sizeof req, buf.data(), cap, &got, nullptr);
            if (ok && got >= sizeof(camera::FrameHeader)) {
                camera::FrameHeader h{};
                memcpy(&h, buf.data(), sizeof h);
                if (h.seq && h.bytes && got >= sizeof(camera::FrameHeader) + h.bytes && h.width && h.height) {
                    last_seq = h.seq;
                    if (!first_ts) first_ts = h.timestamp_ns;
                    IMediaSample* smp = nullptr;
                    if (SUCCEEDED(alloc->GetBuffer(&smp, nullptr, nullptr, 0)) && smp) {
                        BYTE* dst = nullptr;
                        if (SUCCEEDED(smp->GetPointer(&dst)) && dst) {
                            UINT32 sc = static_cast<UINT32>(smp->GetSize());
                            convert_nv12(buf.data() + sizeof(camera::FrameHeader), h.width, h.height, yuy2, dst, sc);
                            long out_bytes = static_cast<long>(std::min<UINT32>(sc, yuy2 ? h.width * h.height * 2 : h.width * h.height * 4));
                            smp->SetActualDataLength(out_bytes);
                            REFERENCE_TIME t0 = static_cast<REFERENCE_TIME>((h.timestamp_ns - first_ts) / 100);
                            REFERENCE_TIME t1 = t0 + static_cast<REFERENCE_TIME>(10000000ull / std::max<UINT32>(fps, 1));
                            smp->SetTime(&t0, &t1);
                            smp->SetSyncPoint(TRUE);
                            mem_in->Receive(smp);
                        }
                        smp->Release();
                    }
                }
            } else {
                Sleep(15);
            }
            alloc->Release();
            mem_in->Release();
        }

        DeviceIoControl(dev, camera::kStop, nullptr, 0, nullptr, 0, &bytes, nullptr);
        CloseHandle(dev);
    }

    std::mutex mu_;
    CameraDSFilter* filter_ = nullptr;
    UINT32 index_ = 0;
    UINT32 w_ = camera::kDefaultWidth;
    UINT32 h_ = camera::kDefaultHeight;
    UINT32 fps_ = camera::kDefaultFps;
    AM_MEDIA_TYPE cur_mt_{};
    IPin* connected_ = nullptr;
    IMemInputPin* mem_in_ = nullptr;
    IMemAllocator* alloc_ = nullptr;
    HANDLE worker_ = nullptr;
    bool stop_ = false;
    StreamConfig stream_cfg_{};
    KsProps ks_props_{};
};

class DsEnumPins final : public Object<IEnumPins> {
public:
    explicit DsEnumPins(IPin* pin) : pin_(pin) { if (pin_) pin_->AddRef(); }
    ~DsEnumPins() override { if (pin_) pin_->Release(); }
    void* find(REFIID id) override { return IsEqualIID(id, kIidIEnumPins) ? static_cast<IEnumPins*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE Next(ULONG c, IPin** out, ULONG* fetched) override {
        if (!out) return E_POINTER;
        ULONG n = 0;
        if (c > 0 && idx_ == 0 && pin_) {
            out[0] = pin_;
            pin_->AddRef();
            idx_ = 1;
            n = 1;
        }
        if (fetched) *fetched = n;
        return n == c ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG c) override { idx_ = std::min<ULONG>(idx_ + c, 1); return idx_ == 0 ? S_OK : S_FALSE; }
    HRESULT STDMETHODCALLTYPE Reset() override { idx_ = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(IEnumPins** out) override {
        if (!out) return E_POINTER;
        auto* e = new DsEnumPins(pin_);
        e->idx_ = idx_;
        *out = e;
        return S_OK;
    }

private:
    IPin* pin_ = nullptr;
    ULONG idx_ = 0;
};

class CameraDSFilter final : public Object<IBaseFilter> {
public:
    CameraDSFilter(UINT32 index, const camera::Info& info)
        : pin_(new CameraDSPin(this, index, info)) {}

    ~CameraDSFilter() override {
        if (pin_) {
            pin_->detach_filter();
            pin_->Release();
        }
        if (clock_) clock_->Release();
    }

    void* find(REFIID id) override {
        if (IsEqualIID(id, kIidIBaseFilter) || IsEqualIID(id, kIidIMediaFilter) || IsEqualIID(id, kIidIPersist))
            return static_cast<IBaseFilter*>(this);
        return nullptr;
    }

    // IPersist
    HRESULT STDMETHODCALLTYPE GetClassID(CLSID* out) override {
        if (!out) return E_POINTER;
        *out = kClsidPntDsCameraFilter;
        return S_OK;
    }

    // IMediaFilter
    HRESULT STDMETHODCALLTYPE Stop() override {
        if (pin_) pin_->stop_stream();
        std::lock_guard lk(mu_);
        state_ = State_Stopped;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Pause() override {
        std::lock_guard lk(mu_);
        state_ = State_Paused;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Run(REFERENCE_TIME) override {
        {
            std::lock_guard lk(mu_);
            state_ = State_Running;
        }
        if (pin_) pin_->start_stream();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetState(DWORD, FILTER_STATE* out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        *out = state_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSyncSource(IReferenceClock* clock) override {
        std::lock_guard lk(mu_);
        if (clock_) clock_->Release();
        clock_ = clock;
        if (clock_) clock_->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSyncSource(IReferenceClock** out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        *out = clock_;
        if (clock_) clock_->AddRef();
        return S_OK;
    }

    // IBaseFilter
    HRESULT STDMETHODCALLTYPE EnumPins(IEnumPins** out) override {
        if (!out) return E_POINTER;
        *out = new DsEnumPins(pin_);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE FindPin(LPCWSTR id, IPin** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id && wcscmp(id, L"0") == 0 && pin_) {
            *out = pin_;
            pin_->AddRef();
            return S_OK;
        }
        return VFW_E_NOT_FOUND;
    }
    HRESULT STDMETHODCALLTYPE QueryFilterInfo(FILTER_INFO* out) override {
        if (!out) return E_POINTER;
        std::lock_guard lk(mu_);
        wcsncpy(out->achName, name_.c_str(), MAX_FILTER_NAME - 1);
        out->achName[MAX_FILTER_NAME - 1] = 0;
        out->pGraph = graph_;
        if (graph_) graph_->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE JoinFilterGraph(IFilterGraph* graph, LPCWSTR name) override {
        std::lock_guard lk(mu_);
        graph_ = graph;  // not AddRef'd per DirectShow contract
        name_ = name ? name : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE QueryVendorInfo(LPWSTR* out) override {
        if (out) *out = nullptr;
        return E_NOTIMPL;
    }

private:
    std::mutex mu_;
    CameraDSPin* pin_ = nullptr;
    FILTER_STATE state_ = State_Stopped;
    IReferenceClock* clock_ = nullptr;
    IFilterGraph* graph_ = nullptr;
    std::wstring name_;
};

HRESULT STDMETHODCALLTYPE CameraDSPin::QueryPinInfo(PIN_INFO* out) {
    if (!out) return E_POINTER;
    out->pFilter = filter_;
    if (filter_) filter_->AddRef();
    out->dir = PINDIR_OUTPUT;
    wcscpy(out->achName, L"Capture");
    return S_OK;
}

// ---- PropertyBag, Moniker, EnumMoniker, DevEnum ---------------------------------------------

class CameraPropertyBag final : public Object<IPropertyBag> {
public:
    CameraPropertyBag(UINT32 idx, const camera::Info& info)
        : idx_(idx), name_(ds_utf8_to_wide(info.name)) {
        if (name_.empty()) name_ = L"Camera (Android)";
    }
    void* find(REFIID id) override { return IsEqualIID(id, kIidIPropertyBag) ? static_cast<IPropertyBag*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE Read(LPCOLESTR prop, VARIANT* var, IErrorLog*) override {
        if (!prop || !var) return E_POINTER;
        std::wstring val;
        if (_wcsicmp(prop, L"FriendlyName") == 0 || _wcsicmp(prop, L"Description") == 0) val = name_;
        else if (_wcsicmp(prop, L"DevicePath") == 0) val = ds_device_path(idx_);
        else return E_INVALIDARG;
        var->vt = VT_BSTR;
        var->bstrVal = SysAllocString(val.c_str());
        return var->bstrVal ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE Write(LPCOLESTR, VARIANT*) override { return E_NOTIMPL; }

private:
    UINT32 idx_;
    std::wstring name_;
};

class CameraMoniker final : public Object<IMoniker> {
public:
    CameraMoniker(UINT32 idx, const camera::Info& info) : idx_(idx), info_(info) {}
    void* find(REFIID id) override {
        return (IsEqualIID(id, kIidIMoniker) || IsEqualIID(id, kIidIPersistStream) || IsEqualIID(id, kIidIPersist))
                   ? static_cast<IMoniker*>(this)
                   : nullptr;
    }

    // IPersist / IPersistStream
    HRESULT STDMETHODCALLTYPE GetClassID(CLSID* out) override { if (out) *out = kNullGuid; return S_OK; }
    HRESULT STDMETHODCALLTYPE IsDirty() override { return S_FALSE; }
    HRESULT STDMETHODCALLTYPE Load(IStream*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Save(IStream*, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetSizeMax(ULARGE_INTEGER* out) override { if (out) out->QuadPart = 0; return S_OK; }

    // IMoniker
    HRESULT STDMETHODCALLTYPE BindToObject(IBindCtx*, IMoniker*, REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        auto* f = new CameraDSFilter(idx_, info_);
        HRESULT hr = f->QueryInterface(riid, out);
        f->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE BindToStorage(IBindCtx*, IMoniker*, REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        auto* pb = new CameraPropertyBag(idx_, info_);
        HRESULT hr = pb->QueryInterface(riid, out);
        pb->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Reduce(IBindCtx*, DWORD, IMoniker**, IMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ComposeWith(IMoniker*, BOOL, IMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Enum(BOOL, IEnumMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE IsEqual(IMoniker*) override { return S_FALSE; }
    HRESULT STDMETHODCALLTYPE Hash(DWORD* out) override { if (out) *out = idx_; return S_OK; }
    HRESULT STDMETHODCALLTYPE IsRunning(IBindCtx*, IMoniker*, IMoniker*) override { return S_FALSE; }
    HRESULT STDMETHODCALLTYPE GetTimeOfLastChange(IBindCtx*, IMoniker*, FILETIME*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Inverse(IMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CommonPrefixWith(IMoniker*, IMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RelativePathTo(IMoniker*, IMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDisplayName(IBindCtx*, IMoniker*, LPOLESTR* out) override {
        if (!out) return E_POINTER;
        std::wstring dn = L"@device:pnp:" + ds_device_path(idx_);
        *out = static_cast<LPOLESTR>(CoTaskMemAlloc((dn.size() + 1) * sizeof(wchar_t)));
        if (!*out) return E_OUTOFMEMORY;
        wcscpy(*out, dn.c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ParseDisplayName(IBindCtx*, IMoniker*, LPOLESTR, ULONG*, IMoniker**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE IsSystemMoniker(DWORD* out) override { if (out) *out = MKSYS_NONE; return S_OK; }

private:
    UINT32 idx_;
    camera::Info info_{};
};

class DsEnumMoniker final : public Object<IEnumMoniker> {
public:
    explicit DsEnumMoniker(const camera::EnumResult& res) {
        UINT32 n = std::min<UINT32>(res.count, camera::kMaxCameras);
        items_.reserve(n);
        for (UINT32 i = 0; i < n; ++i) items_.push_back(new CameraMoniker(i, res.cameras[i]));
    }
    ~DsEnumMoniker() override {
        for (auto* m : items_) m->Release();
    }
    void* find(REFIID id) override { return IsEqualIID(id, kIidIEnumMoniker) ? static_cast<IEnumMoniker*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE Next(ULONG c, IMoniker** out, ULONG* fetched) override {
        if (!out) return E_POINTER;
        ULONG n = 0;
        while (n < c && idx_ < items_.size()) {
            out[n] = items_[idx_];
            out[n]->AddRef();
            ++n;
            ++idx_;
        }
        if (fetched) *fetched = n;
        return n == c ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG c) override {
        idx_ = std::min<size_t>(idx_ + c, items_.size());
        return idx_ < items_.size() ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override { idx_ = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(IEnumMoniker** out) override {
        if (!out) return E_POINTER;
        camera::EnumResult empty{};
        auto* e = new DsEnumMoniker(empty);
        for (auto* m : items_) { m->AddRef(); e->items_.push_back(m); }
        e->idx_ = idx_;
        *out = e;
        return S_OK;
    }

private:
    std::vector<CameraMoniker*> items_;
    size_t idx_ = 0;
};

ICreateDevEnum* create_real_devenum() {
    HMODULE m = real_devenum();
    if (!m) return nullptr;
    using Fn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(m, "DllGetClassObject"));
    if (!fn) return nullptr;
    IClassFactory* cf = nullptr;
    if (FAILED(fn(kClsidSystemDeviceEnum, IID_PPV_ARGS(&cf))) || !cf) return nullptr;
    ICreateDevEnum* out = nullptr;
    cf->CreateInstance(nullptr, kIidICreateDevEnum, reinterpret_cast<void**>(&out));
    cf->Release();
    return out;
}

class DShowDevEnum final : public Object<ICreateDevEnum> {
public:
    DShowDevEnum() : inner_(create_real_devenum()) {}
    ~DShowDevEnum() override { if (inner_) inner_->Release(); }
    void* find(REFIID id) override { return IsEqualIID(id, kIidICreateDevEnum) ? static_cast<ICreateDevEnum*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE CreateClassEnumerator(REFCLSID cls, IEnumMoniker** out, DWORD flags) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (IsEqualGUID(cls, kClsidVideoInputDeviceCategory)) {
            camera::EnumResult res{};
            if (ds_query_cameras(res) && res.count > 0) {
                *out = new DsEnumMoniker(res);
                return S_OK;
            }
        }
        return inner_ ? inner_->CreateClassEnumerator(cls, out, flags) : S_FALSE;
    }

private:
    ICreateDevEnum* inner_ = nullptr;
};

class DShowFactory final : public Object<IClassFactory> {
public:
    void* find(REFIID id) override { return IsEqualIID(id, IID_IClassFactory) ? static_cast<IClassFactory*>(this) : nullptr; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* e = new DShowDevEnum();
        HRESULT hr = e->QueryInterface(riid, out);
        e->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) ++g_objects;
        else --g_objects;
        return S_OK;
    }
};

}  // namespace

extern "C" HRESULT WINAPI PntDShowGetClassObject(REFCLSID rclsid, REFIID riid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (IsEqualCLSID(rclsid, kClsidSystemDeviceEnum)) {
        auto* f = new DShowFactory();
        HRESULT hr = f->QueryInterface(riid, out);
        f->Release();
        return hr;
    }
    HMODULE m = real_devenum();
    if (m) {
        using Fn = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
        if (auto fn = reinterpret_cast<Fn>(GetProcAddress(m, "DllGetClassObject")))
            return fn(rclsid, riid, out);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

extern "C" HRESULT WINAPI PntDShowCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }
