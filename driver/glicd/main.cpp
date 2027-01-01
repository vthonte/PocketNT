// What opengl32.dll asks of a driver: pixel formats, contexts, and the way to the window.
#include "gl.hpp"

#include <d3dcompiler.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <unordered_map>

namespace gl {

void say(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f);
    vsnprintf(b, sizeof b, f, a);
    va_end(a);
    OutputDebugStringA(b);
}

static DWORD slot = TLS_OUT_OF_INDEXES;
Context* current() { return static_cast<Context*>(TlsGetValue(slot)); }

// ---- Direct3D ------------------------------------------------------------------------------

// Compiled shaders are kept on disk so that x64 and 32-bit programs do not wait for the translated compiler again.
namespace {

class CachedBlob final : public ID3DBlob {
public:
    CachedBlob(const void* data, size_t size) : data_(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size) {}
    explicit CachedBlob(std::vector<uint8_t>&& data) : data_(std::move(data)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(ID3D10Blob)) {
            *out = static_cast<ID3DBlob*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = InterlockedDecrement(&refs_);
        if (!r) delete this;
        return r;
    }
    LPVOID STDMETHODCALLTYPE GetBufferPointer() override { return data_.empty() ? nullptr : data_.data(); }
    SIZE_T STDMETHODCALLTYPE GetBufferSize() override { return data_.size(); }

private:
    std::vector<uint8_t> data_;
    LONG refs_ = 1;
};

struct Sha256 {
    uint32_t s[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    uint8_t buf[64]{};
    uint64_t bytes = 0;

    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void block(const uint8_t p[64]) {
        static constexpr uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfc,  0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(p[i * 4]) << 24) | (uint32_t(p[i * 4 + 1]) << 16) | (uint32_t(p[i * 4 + 2]) << 8) | uint32_t(p[i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5], g = s[6], h = s[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = h + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + maj;
            h = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
        }
        s[0] += a, s[1] += b, s[2] += c, s[3] += d, s[4] += e, s[5] += f, s[6] += g, s[7] += h;
    }

    void update(const void* data, size_t len) {
        const auto* p = static_cast<const uint8_t*>(data);
        size_t idx = size_t(bytes & 63);
        bytes += len;
        if (idx && idx + len >= 64) {
            const size_t take = 64 - idx;
            memcpy(buf + idx, p, take);
            block(buf);
            p += take, len -= take, idx = 0;
        }
        while (len >= 64) {
            block(p);
            p += 64, len -= 64;
        }
        if (len) memcpy(buf + idx, p, len);
    }

    void finish(uint8_t out[32]) {
        const uint64_t bits = bytes * 8;
        const uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while ((bytes & 63) != 56) update(&zero, 1);
        uint8_t tail[8];
        for (int i = 0; i < 8; ++i) tail[i] = uint8_t(bits >> (56 - i * 8));
        update(tail, 8);
        for (int i = 0; i < 8; ++i) {
            out[i * 4] = uint8_t(s[i] >> 24);
            out[i * 4 + 1] = uint8_t(s[i] >> 16);
            out[i * 4 + 2] = uint8_t(s[i] >> 8);
            out[i * 4 + 3] = uint8_t(s[i]);
        }
    }
};

struct Key256 {
    uint64_t w[4];
    bool operator==(const Key256& o) const { return w[0] == o.w[0] && w[1] == o.w[1] && w[2] == o.w[2] && w[3] == o.w[3]; }
};
struct Key256Hash {
    size_t operator()(const Key256& k) const noexcept { return size_t(k.w[0] ^ (k.w[1] * 0x9E3779B97F4A7C15ULL)); }
};

enum : uint8_t { kBytecode = 1, kNoGradients = 2 };

struct CacheEntry {
    uint8_t status = 0;
    std::vector<uint8_t> payload;
};

struct DiskHeader {
    uint32_t magic;
    uint8_t status;
    uint8_t pad[3];
    uint32_t size;
    uint32_t fnv32;
};
constexpr uint32_t kCacheMagic = 0x31434750u;  // "PGC1"
constexpr uint32_t kMaxCacheBlob = 16u << 20;

uint32_t fnv1a_32(const uint8_t* p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}

struct ShaderCacheState {
    bool enabled = false;
    std::wstring dir;
    SRWLOCK lock = SRWLOCK_INIT;
    std::unordered_map<Key256, CacheEntry, Key256Hash> mem, old;
};

bool prepare_cache_dir(const WCHAR* root, DWORD n, std::wstring& out) {
    if (!n || n >= MAX_PATH) return false;
    std::wstring dir(root, n);
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    dir += L"PocketNT\\shaders";
    if (dir.size() + 96 >= MAX_PATH) return false;  // room for <64-hex>.dxbc.<pid>.<tid>.tmp
    for (size_t at = 3; (at = dir.find_first_of(L"\\/", at)) != std::wstring::npos; ++at)
        CreateDirectoryW(dir.substr(0, at).c_str(), nullptr);
    if (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    const DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return false;
    out = dir + L'\\';
    return true;
}

BOOL WINAPI init_shader_cache(PINIT_ONCE, void* param, void**) {
    auto& st = *static_cast<ShaderCacheState*>(param);
    WCHAR off[8] = {};
    if (const DWORD k = GetEnvironmentVariableW(L"POCKETNT_NO_SHADER_CACHE", off, 8); k >= 8 || (k > 0 && off[0] != L'0'))
        return TRUE;

    WCHAR root[MAX_PATH] = {};
    if (prepare_cache_dir(root, GetEnvironmentVariableW(L"LOCALAPPDATA", root, MAX_PATH), st.dir) ||
        prepare_cache_dir(root, GetTempPathW(MAX_PATH, root), st.dir))
        st.enabled = true;
    return TRUE;
}

ShaderCacheState& cache_state() {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    static auto& st = *new ShaderCacheState;
    InitOnceExecuteOnce(&once, init_shader_cache, &st, nullptr);
    return st;
}

Key256 make_shader_key(UINT flags, const char* kind, const char* entry, const std::string& text, WCHAR hex[65]) {
    Sha256 h;
    const uint32_t schema = 1, compiler = D3D_COMPILER_VERSION;
    h.update(&schema, sizeof schema);
    h.update(&compiler, sizeof compiler);
    h.update(&flags, sizeof flags);
    h.update(kind, strlen(kind) + 1);
    h.update(entry, strlen(entry) + 1);
    const uint64_t len = text.size();
    h.update(&len, sizeof len);
    if (len) h.update(text.data(), text.size());
    uint8_t digest[32];
    h.finish(digest);
    static constexpr WCHAR kHex[] = L"0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        hex[i * 2] = kHex[digest[i] >> 4];
        hex[i * 2 + 1] = kHex[digest[i] & 15];
    }
    hex[64] = 0;
    Key256 k{};
    memcpy(&k, digest, 32);
    return k;
}

bool read_disk_cache(const std::wstring& path, CacheEntry& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= LONGLONG(sizeof(DiskHeader)) ||
        sz.QuadPart > LONGLONG(sizeof(DiskHeader) + kMaxCacheBlob)) {
        CloseHandle(f);
        return false;
    }
    const DWORD total = DWORD(sz.QuadPart);
    out.payload.resize(total);
    DWORD got = 0;
    const BOOL ok = ReadFile(f, out.payload.data(), total, &got, nullptr);
    CloseHandle(f);
    if (!ok || got != total) return false;

    DiskHeader hdr{};
    memcpy(&hdr, out.payload.data(), sizeof hdr);
    const uint32_t payload_len = total - uint32_t(sizeof hdr);
    const uint8_t* payload = out.payload.data() + sizeof hdr;
    if (hdr.magic != kCacheMagic || (hdr.status != kBytecode && hdr.status != kNoGradients) || hdr.size != payload_len ||
        fnv1a_32(payload, payload_len) != hdr.fnv32)
        return false;

    out.status = hdr.status;
    out.payload.erase(out.payload.begin(), out.payload.begin() + sizeof hdr);
    return true;
}

void write_disk_cache(const std::wstring& final_path, uint8_t status, const void* data, size_t len) {
    if (!len || len > kMaxCacheBlob) return;
    WCHAR suffix[48];
    swprintf(suffix, 48, L".%lu.%lu.tmp", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmp_path = final_path + suffix;
    HANDLE f = CreateFileW(tmp_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;

    const auto* bytes = static_cast<const uint8_t*>(data);
    DiskHeader hdr{kCacheMagic, status, {0, 0, 0}, uint32_t(len), fnv1a_32(bytes, len)};
    DWORD w1 = 0, w2 = 0;
    const BOOL ok = WriteFile(f, &hdr, sizeof hdr, &w1, nullptr) && w1 == sizeof hdr &&
                    WriteFile(f, bytes, DWORD(len), &w2, nullptr) && w2 == DWORD(len);
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp_path.c_str(), final_path.c_str(), MOVEFILE_REPLACE_EXISTING))
        DeleteFileW(tmp_path.c_str());
}

void store_l1(ShaderCacheState& st, const Key256& key, uint8_t status, const void* data, size_t len) {
    AcquireSRWLockExclusive(&st.lock);
    if (st.mem.size() >= 2048) st.old = std::move(st.mem), st.mem.clear();
    auto& e = st.mem[key];
    e.status = status;
    e.payload.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + len);
    ReleaseSRWLockExclusive(&st.lock);
}

}  // namespace

static Com<ID3DBlob> compiled(const std::string& text, const char* entry, const char* kind, std::string* errors) {
    if (errors) errors->clear();
    const UINT flags = *kind == 'g' ? D3DCOMPILE_AVOID_FLOW_CONTROL : 0;
    ShaderCacheState& st = cache_state();
    WCHAR hex[65];
    Key256 key{};
    std::wstring disk_path;

    if (st.enabled) {
        key = make_shader_key(flags, kind, entry, text, hex);
        AcquireSRWLockShared(&st.lock);
        const CacheEntry* found = nullptr;
        if (auto it = st.mem.find(key); it != st.mem.end()) found = &it->second;
        else if (auto it2 = st.old.find(key); it2 != st.old.end()) found = &it2->second;
        if (found) {
            Com<ID3DBlob> hit;
            if (found->status == kBytecode) {
                *hit.put() = new CachedBlob(found->payload.data(), found->payload.size());
            } else if (errors) {
                errors->assign(reinterpret_cast<const char*>(found->payload.data()), found->payload.size());
            }
            ReleaseSRWLockShared(&st.lock);
            return hit;
        }
        ReleaseSRWLockShared(&st.lock);

        disk_path = st.dir;
        disk_path.append(hex, 64);
        disk_path += L".dxbc";
        CacheEntry disk_hit;
        if (read_disk_cache(disk_path, disk_hit)) {
            store_l1(st, key, disk_hit.status, disk_hit.payload.data(), disk_hit.payload.size());
            Com<ID3DBlob> hit;
            if (disk_hit.status == kBytecode) {
                *hit.put() = new CachedBlob(std::move(disk_hit.payload));
            } else if (errors) {
                errors->assign(reinterpret_cast<const char*>(disk_hit.payload.data()), disk_hit.payload.size());
            }
            return hit;
        }
    }

    Com<ID3DBlob> code, said;
    HRESULT r = D3DCompile(text.data(), text.size(), nullptr, nullptr, nullptr, entry, kind, flags, 0, code.put(), said.put());
    // The compiler's optimizer gives up on some large shaders, without a word about them. Without it they are fine.
    if (FAILED(r) && said && strstr(static_cast<const char*>(said->GetBufferPointer()), "internal error"))
        code.reset(), said.reset(), r = D3DCompile(text.data(), text.size(), nullptr, nullptr, nullptr, entry, kind, flags | D3DCOMPILE_SKIP_OPTIMIZATION, 0, code.put(), said.put());
    if (FAILED(r)) {
        std::string err = "does not compile";
        if (said && said->GetBufferPointer() && said->GetBufferSize() > 0) {
            err.assign(static_cast<const char*>(said->GetBufferPointer()), said->GetBufferSize());
            while (!err.empty() && !err.back()) err.pop_back();
        }
        code.reset();
        if (st.enabled && !err.empty() && err.find("gradient") != std::string::npos) {
            store_l1(st, key, kNoGradients, err.data(), err.size());
            write_disk_cache(disk_path, kNoGradients, err.data(), err.size());
        }
        if (errors) *errors = std::move(err);
        return code;
    }

    if (st.enabled && code && code->GetBufferSize() > 0) {
        store_l1(st, key, kBytecode, code->GetBufferPointer(), code->GetBufferSize());
        write_disk_cache(disk_path, kBytecode, code->GetBufferPointer(), code->GetBufferSize());
    }
    return code;
}
void compile(Com<ID3DBlob>& made, const std::string& text, const char* entry, const char* kind, std::string* errors) { made = compiled(text, entry, kind, errors); }

static bool start(Device& d) {
    const D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    HRESULT r = E_FAIL;
    for (D3D_DRIVER_TYPE kind : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        r = D3D11CreateDevice(nullptr, kind, nullptr, 0, want, 2, D3D11_SDK_VERSION, d.device.put(), nullptr, d.context.put());
        if (SUCCEEDED(r)) break;
    }
    if (FAILED(r)) return say("[pntgl] no Direct3D: %08lx", r), false;
    d.context->QueryInterface(__uuidof(ID3D11DeviceContext1), reinterpret_cast<void**>(d.context1.put()));
    Com<IDXGIDevice> dxgi;
    Com<IDXGIAdapter> adapter;
    if (FAILED(d.device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(dxgi.put()))) || FAILED(dxgi->GetAdapter(adapter.put())) ||
        FAILED(adapter->GetParent(__uuidof(IDXGIFactory), reinterpret_cast<void**>(d.factory.put()))))
        return false;
    DXGI_ADAPTER_DESC about{};
    adapter->GetDesc(&about);
    char name[256] = "";
    WideCharToMultiByte(CP_UTF8, 0, about.Description, -1, name, sizeof name, nullptr, nullptr);
    d.name = name;

    static const char text[] =
        "float4 over_all(uint i : SV_VertexID) : SV_Position { return float4(i == 2 ? 3 : -1, i == 1 ? 3 : -1, 0, 1); }\n"
        "Texture2D<float4> picture : register(t0);\n"
        "float4 turned(float4 at : SV_Position) : SV_Target { uint w, h; picture.GetDimensions(w, h);\n"
        "  return float4(picture.Load(int3(at.x, h - 1 - int(at.y), 0)).rgb, 1); }\n"
        "cbuffer Place : register(b0) { float4 place; } SamplerState how : register(s0);\n"
        "float4 part(float4 at : SV_Position) : SV_Target { uint w, h; picture.GetDimensions(w, h);\n"
        "  return picture.SampleLevel(how, (at.xy * place.xy + place.zw) / float2(w, h), 0); }\n"
        "float part_of_depth(float4 at : SV_Position) : SV_Depth { return picture.Load(int3(at.xy * place.xy + place.zw, 0)).r; }\n"
        "Texture2DMS<float4> many : register(t0);\n"
        "float part_of_many(float4 at : SV_Position) : SV_Depth { return many.Load(int2(at.xy * place.xy + place.zw), 0).r; }\n";
    std::string errors;
    const Com<ID3DBlob> v = compile(text, "over_all", "vs_4_0", &errors), p = compile(text, "turned", "ps_4_0", &errors),
                         q = compile(text, "part", "ps_4_0", &errors), z = compile(text, "part_of_depth", "ps_4_0", &errors), m = compile(text, "part_of_many", "ps_4_1", &errors);
    return v && p && q && z && m && SUCCEEDED(d.device->CreatePixelShader(m->GetBufferPointer(), m->GetBufferSize(), nullptr, d.part_of_many.put())) && SUCCEEDED(d.device->CreatePixelShader(q->GetBufferPointer(), q->GetBufferSize(), nullptr, d.part.put())) &&
           SUCCEEDED(d.device->CreatePixelShader(z->GetBufferPointer(), z->GetBufferSize(), nullptr, d.part_of_depth.put())) && SUCCEEDED(d.device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, d.over_all.put())) &&
           SUCCEEDED(d.device->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, d.turned.put()));
}

static Device the_device;
static bool works = false;
static BOOL WINAPI first(PINIT_ONCE, void*, void**) {
    InitializeCriticalSection(&the_device.lock);
    works = start(the_device);
    return TRUE;
}

Device* Device::get() {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, first, nullptr, nullptr);
    return works ? &the_device : nullptr;
}

// ---- windows -------------------------------------------------------------------------------

const Format formats[] = {{true, 24, 8}, {true, 0, 0}, {false, 24, 8}, {false, 0, 0}};
const int format_count = sizeof formats / sizeof *formats;

static SRWLOCK windows_lock = SRWLOCK_INIT;
static auto& windows = *new std::map<HWND, std::shared_ptr<Surface>>;  // never freed: when a process ends, it is too late for Direct3D

std::shared_ptr<Surface> surface_of(HWND window, bool make) {
    AcquireSRWLockExclusive(&windows_lock);
    for (auto i = windows.begin(); i != windows.end();) i = IsWindow(i->first) ? std::next(i) : windows.erase(i);
    std::shared_ptr<Surface> s;
    if (auto i = windows.find(window); i != windows.end()) s = i->second;
    else if (make && window) {
        s = windows[window] = std::make_shared<Surface>();
        s->window = window;
    }
    ReleaseSRWLockExclusive(&windows_lock);
    return s;
}

bool Surface::fit(Device& d) {
    RECT r{};
    GetClientRect(window, &r);
    const int w = r.right > 0 ? r.right : 1, h = r.bottom > 0 ? r.bottom : 1;
    if (color && w == width && h == height) return true;
    if (IsIconic(window) && color) return true;  // it comes back with the size it had
    d.context->OMSetRenderTargets(0, nullptr, nullptr);
    forget(d);
    back_target.reset(), target.reset(), view.reset(), depth_view.reset(), depth_seen.reset(), color.reset(), depth.reset();
    width = w, height = h;
    D3D11_TEXTURE2D_DESC t{};
    t.Width = w, t.Height = h, t.MipLevels = t.ArraySize = 1, t.SampleDesc.Count = 1;
    t.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    t.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(d.device->CreateTexture2D(&t, nullptr, color.put())) || FAILED(d.device->CreateRenderTargetView(color.get(), nullptr, target.put())) ||
        FAILED(d.device->CreateShaderResourceView(color.get(), nullptr, view.put())))
        return false;
    if (format > 0 && formats[format - 1].depth) {
        t.Format = DXGI_FORMAT_R24G8_TYPELESS;
        t.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        D3D11_DEPTH_STENCIL_VIEW_DESC z{DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_DSV_DIMENSION_TEXTURE2D};
        D3D11_SHADER_RESOURCE_VIEW_DESC v{DXGI_FORMAT_R24_UNORM_X8_TYPELESS, D3D11_SRV_DIMENSION_TEXTURE2D};
        v.Texture2D.MipLevels = 1;
        if (FAILED(d.device->CreateTexture2D(&t, nullptr, depth.put())) || FAILED(d.device->CreateDepthStencilView(depth.get(), &z, depth_view.put())) ||
            FAILED(d.device->CreateShaderResourceView(depth.get(), &v, depth_seen.put())))
            return false;
    }
    if (chain) return SUCCEEDED(chain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0));
    DXGI_SWAP_CHAIN_DESC c{};
    c.BufferDesc.Width = w, c.BufferDesc.Height = h, c.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    c.SampleDesc.Count = 1, c.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, c.BufferCount = 1;
    c.OutputWindow = window, c.Windowed = TRUE;
    if (FAILED(d.factory->CreateSwapChain(d.device.get(), &c, chain.put()))) return false;
    d.factory->MakeWindowAssociation(window, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
    return true;
}

void Surface::present(Device& d) {
    if (!chain || !view) return;
    if (!back_target) {
        Com<ID3D11Texture2D> back;
        if (FAILED(chain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(back.put()))) ||
            FAILED(d.device->CreateRenderTargetView(back.get(), nullptr, back_target.put())))
            return;
    }
    ID3D11DeviceContext& c = *d.context.get();
    ID3D11RenderTargetView* targets[] = {back_target.get()};
    ID3D11ShaderResourceView *views[] = {view.get()}, *none = nullptr;
    const D3D11_VIEWPORT port{0, 0, float(width), float(height), 0, 1};
    c.OMSetRenderTargets(1, targets, nullptr);
    c.OMSetBlendState(nullptr, nullptr, ~0u);
    c.OMSetDepthStencilState(nullptr, 0);
    c.RSSetState(nullptr);
    c.RSSetViewports(1, &port);
    c.IASetInputLayout(nullptr);
    c.IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c.VSSetShader(d.over_all.get(), nullptr, 0);
    c.GSSetShader(nullptr, nullptr, 0);
    c.PSSetShader(d.turned.get(), nullptr, 0);
    c.PSSetShaderResources(0, 1, views);
    c.Draw(3, 0);
    c.PSSetShaderResources(0, 1, &none);
    c.OMSetRenderTargets(0, nullptr, nullptr);
    forget(d);
    chain->Present(interval, 0);
}

static bool swap(HDC dc) {
    Device* d = Device::get();
    const auto s = surface_of(WindowFromDC(dc), false);
    if (!d || !s) return false;
    Lock l(*d);
    if (s->format > 0 && formats[s->format - 1].twice) s->present(*d);
    return s->fit(*d);
}

// ---- functions -----------------------------------------------------------------------------

template <typename T>
static T none(const char* name) {
    say("[pntgl] gl%s is not there yet", name);
    if (Context* c = current()) c->fail(GL_INVALID_OPERATION);
    return T();
}
#define GL(n, r, name, p) static r APIENTRY none_##name p { return none<r>(#name); }
#include "table.inc"
#undef GL

static struct Table { int count; PROC f[336]; } table;

static void fill() {
    table.count = 336;
#define GL(n, r, name, p) { PROC f = find("gl" #name); table.f[n] = f ? f : reinterpret_cast<PROC>(none_##name); }
#include "table.inc"
#undef GL
}

}  // namespace gl

using namespace gl;
using DHGLRC = ULONG_PTR;  // a driver's own number for a context

static const char kWgl[] = "WGL_ARB_extensions_string WGL_EXT_extensions_string WGL_ARB_pixel_format WGL_ARB_create_context "
                           "WGL_ARB_create_context_profile WGL_EXT_swap_control";

// What a new context is to be, for DrvCreateLayerContext: opengl32.dll makes the program's number for it, so it is asked for one.
struct Wish { int major, minor; bool core; };
static DWORD wish_slot = TLS_OUT_OF_INDEXES;
static HGLRC WINAPI create_context(HDC dc, HGLRC share, const int* what) {
    Wish w{1, 0, false};
    int profile = 1;  // core
    for (; what && *what; what += 2) switch (*what) {
        case 0x2091: w.major = what[1]; break;
        case 0x2092: w.minor = what[1]; break;
        case 0x9126: profile = what[1]; break;
        case 0x2093: case 0x2094: case 0x2097: case 0x31B3: case 0x8256: break;  // LAYER_PLANE, FLAGS and hints
        default: return SetLastError(ERROR_INVALID_PARAMETER), nullptr;
        }
    if (w.major > 4 || (w.major == 4 && w.minor > 3) || (w.major == 3 && w.minor > 3)) {
        say("[pntgl] OpenGL %d.%d is asked for and not there", w.major, w.minor);
        return SetLastError(0xC0070000 | 0x2095 /*ERROR_INVALID_VERSION_ARB*/), nullptr;
    }
    w.core = (w.major > 3 || (w.major == 3 && w.minor >= 2)) && profile & 1;
    const HMODULE gl = GetModuleHandleW(L"opengl32.dll");
    const auto make = reinterpret_cast<HGLRC(WINAPI*)(HDC)>(GetProcAddress(gl, "wglCreateContext"));
    const auto drop = reinterpret_cast<BOOL(WINAPI*)(HGLRC)>(GetProcAddress(gl, "wglDeleteContext"));
    const auto join = reinterpret_cast<BOOL(WINAPI*)(HGLRC, HGLRC)>(GetProcAddress(gl, "wglShareLists"));
    if (!make || !drop || !join) return nullptr;
    TlsSetValue(wish_slot, &w);
    HGLRC r = make(dc);
    TlsSetValue(wish_slot, nullptr);
    if (r && share && !join(share, r)) drop(r), r = nullptr;
    return r;
}

static const char* WINAPI extensions_arb(HDC) { return kWgl; }
static const char* WINAPI extensions_ext() { return kWgl; }
static BOOL WINAPI swap_interval(int n) {
    Context* c = current();
    if (!c || !c->surface || n < 0) return FALSE;
    c->surface->interval = n > 4 ? 4 : n;
    return TRUE;
}
static int WINAPI get_swap_interval() { return current() && current()->surface ? current()->surface->interval : 0; }

static int attribute(int format, int what) {
    const Format& f = formats[format - 1];
    switch (what) {
    case 0x2000: return format_count;            // NUMBER_PIXEL_FORMATS
    case 0x2001: case 0x2010: return 1;          // DRAW_TO_WINDOW, SUPPORT_OPENGL
    case 0x2003: return 0x2027;                  // ACCELERATION: FULL
    case 0x2007: return f.twice ? 0x2029 : 0x202A;  // SWAP_METHOD: COPY, UNDEFINED
    case 0x2011: return f.twice;                 // DOUBLE_BUFFER
    case 0x2013: return 0x202B;                  // PIXEL_TYPE: RGBA
    case 0x2014: return 32;                      // COLOR_BITS
    case 0x2015: case 0x2017: case 0x2019: case 0x201B: return 8;
    case 0x2018: return 8;                       // where green begins; red is at 0
    case 0x201A: return 16;
    case 0x201C: return 24;
    case 0x2022: return f.depth;
    case 0x2023: return f.stencil;
    default: return 0;
    }
}
// Windows' own formats come after ours in DescribePixelFormat's count, and programs ask about each of them: nothing of it can be used.
// An error instead ends the search, and with it the program (older GLFW).
static bool of_gdi(HDC dc, int format) {
    return format > format_count && format <= DescribePixelFormat(dc, 1, 0, nullptr);
}
static int foreign(int what) { return what == 0x2000 ? format_count : what == 0x2003 ? 0x2025 /*no acceleration*/ : 0; }
static BOOL WINAPI format_numbers(HDC dc, int format, int, UINT n, const int* what, int* out) {
    if (!format && n == 1 && *what == 0x2000) return *out = format_count, TRUE;  // how many there are is asked of none
    const bool other = of_gdi(dc, format);
    if (format < 1 || (format > format_count && !other)) return FALSE;
    for (UINT i = 0; i < n; ++i) out[i] = other ? foreign(what[i]) : attribute(format, what[i]);
    return TRUE;
}
static BOOL WINAPI format_floats(HDC dc, int format, int, UINT n, const int* what, FLOAT* out) {
    const bool other = of_gdi(dc, format);
    if (format < 1 || (format > format_count && !other)) return FALSE;
    for (UINT i = 0; i < n; ++i) out[i] = float(other ? foreign(what[i]) : attribute(format, what[i]));
    return TRUE;
}
static BOOL WINAPI choose_format(HDC, const int* want, const FLOAT*, UINT room, int* out, UINT* count) {
    UINT n = 0;
    for (int f = 1; f <= format_count; ++f) {
        bool fits = true;
        for (const int* w = want; w && *w; w += 2) {
            const int has = attribute(f, w[0]);
            const bool least = w[0] >= 0x2014 && w[0] <= 0x2024 && w[0] != 0x2016 && w[0] != 0x2018 && w[0] != 0x201A && w[0] != 0x201C;
            if (w[0] == 0x2007 || w[0] == 0x202D) continue;  // SWAP_METHOD, DRAW_TO_PBUFFER: hints here
            if (least || w[0] == 0x2041 || w[0] == 0x2042 ? has < w[1] : has != w[1]) fits = false;
        }
        if (fits && n < room) out[n++] = f;
    }
    *count = n;
    return TRUE;
}

extern "C" {

BOOL WINAPI DrvValidateVersion(ULONG version) { return version == 1; }
void WINAPI DrvSetCallbackProcs(INT, PROC*) {}

LONG WINAPI DrvDescribePixelFormat(HDC, INT format, ULONG size, PIXELFORMATDESCRIPTOR* to) {
    if (!to) return format_count;
    if (format < 1 || format > format_count || size < sizeof *to) return 0;
    const Format& f = formats[format - 1];
    *to = {};
    to->nSize = sizeof *to;
    to->nVersion = 1;
    to->dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | 0x8000 /*PFD_SUPPORT_COMPOSITION; without it no context is made*/ |
                  (f.twice ? PFD_DOUBLEBUFFER | PFD_SWAP_COPY : 0);
    to->cColorBits = 32;
    to->cRedBits = to->cGreenBits = to->cBlueBits = to->cAlphaBits = 8;
    to->cGreenShift = 8, to->cBlueShift = 16, to->cAlphaShift = 24;
    to->cDepthBits = f.depth, to->cStencilBits = f.stencil;
    return format_count;
}

BOOL WINAPI DrvSetPixelFormat(HDC dc, LONG format) {
    if (format < 1 || format > format_count) return FALSE;
    const auto s = surface_of(WindowFromDC(dc), true);
    if (!s || (s->format && s->format != format)) return FALSE;
    s->format = format;
    // GDI loads opengl32.dll for this call alone if the program has not done so yet, and with it goes what it knows of the window's format.
    HMODULE stays;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN, L"opengl32.dll", &stays);
    return TRUE;
}

DHGLRC WINAPI DrvCreateLayerContext(HDC dc, INT layer) {
    const auto s = surface_of(WindowFromDC(dc), false);
    if (layer || !s || !s->format || !Device::get()) return 0;
    auto c = new Context;
    c->format = s->format;
    if (const Wish* w = static_cast<Wish*>(TlsGetValue(wish_slot))) {
        c->core = w->core;
        if (w->major > 3) c->major = 4, c->minor = 3;
    }
    return reinterpret_cast<DHGLRC>(c);
}
DHGLRC WINAPI DrvCreateContext(HDC dc) { return DrvCreateLayerContext(dc, 0); }
BOOL WINAPI DrvDeleteContext(DHGLRC h) {
    auto c = reinterpret_cast<Context*>(h);
    if (current() == c) TlsSetValue(slot, nullptr);
    if (Device* d = Device::get()) {
        Lock l(*d);
        if (d->last == c) d->last = nullptr;
    }
    delete c;
    return TRUE;
}

Table* WINAPI DrvSetContext(HDC dc, DHGLRC h, PROC) {
    auto c = reinterpret_cast<Context*>(h);
    Device* d = Device::get();
    const auto s = surface_of(WindowFromDC(dc), false);
    if (!c || !d || !s || s->format != c->format) return nullptr;
    Lock l(*d);
    if (!s->fit(*d)) return nullptr;
    c->dc = dc;
    c->surface = s;
    if (!c->placed) {
        c->viewport[2] = c->scissor[2] = s->width, c->viewport[3] = c->scissor[3] = s->height;
        c->placed = true;
    }
    TlsSetValue(slot, c);
    if (!table.count) fill();
    return &table;
}
BOOL WINAPI DrvReleaseContext(DHGLRC) {
    TlsSetValue(slot, nullptr);
    return TRUE;
}
BOOL WINAPI DrvShareLists(DHGLRC a, DHGLRC b) {
    if (!a || !b) return FALSE;
    reinterpret_cast<Context*>(b)->share = reinterpret_cast<Context*>(a)->share;
    return TRUE;
}
BOOL WINAPI DrvCopyContext(DHGLRC, DHGLRC, UINT) { return FALSE; }

BOOL WINAPI DrvSwapBuffers(HDC dc) { return swap(dc); }
BOOL WINAPI DrvSwapLayerBuffers(HDC dc, UINT planes) { return planes & 1 ? swap(dc) : TRUE; }

PROC WINAPI DrvGetProcAddress(LPCSTR name) {
    static const struct { const char* name; PROC f; } own[] = {
        {"wglGetExtensionsStringARB", PROC(extensions_arb)},   {"wglGetExtensionsStringEXT", PROC(extensions_ext)},
        {"wglSwapIntervalEXT", PROC(swap_interval)},           {"wglGetSwapIntervalEXT", PROC(get_swap_interval)},
        {"wglGetPixelFormatAttribivARB", PROC(format_numbers)}, {"wglGetPixelFormatAttribfvARB", PROC(format_floats)},
        {"wglChoosePixelFormatARB", PROC(choose_format)},      {"wglCreateContextAttribsARB", PROC(create_context)},
    };
    for (auto& o : own)
        if (!strcmp(o.name, name)) return o.f;
    if (PROC f = find(name)) return f;
    say("[pntgl] %s is asked for and not there", name);
    return nullptr;
}

BOOL WINAPI DrvDescribeLayerPlane(HDC, INT, INT, UINT, void*) { return FALSE; }
int WINAPI DrvSetLayerPaletteEntries(HDC, int, int, int, const COLORREF*) { return 0; }
int WINAPI DrvGetLayerPaletteEntries(HDC, int, int, int, COLORREF*) { return 0; }
BOOL WINAPI DrvRealizeLayerPalette(HDC, int, BOOL) { return FALSE; }

BOOL WINAPI DllMain(HINSTANCE, DWORD why, void*) {
    if (why == DLL_PROCESS_ATTACH) slot = TlsAlloc(), wish_slot = TlsAlloc();
    return slot != TLS_OUT_OF_INDEXES && wish_slot != TLS_OUT_OF_INDEXES;
}
}
