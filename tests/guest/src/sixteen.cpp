// What games ask for: to write text with GDI on a texture of 16 bits, through the DC that Direct3D makes of its memory, and the
// statistics of their pictures.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>

#include <cstdio>

struct FromMemory {
    void *memory;
    UINT format, width, height, pitch;
    HDC like;
    PALETTEENTRY *colors;
    HDC dc;
    HANDLE bitmap;
};
struct Destroy { HDC dc; HANDLE bitmap; };

static void text(const char *what, UINT format, WORD ground) {
    const HMODULE gdi = GetModuleHandleA("gdi32");
    const auto make = reinterpret_cast<LONG(WINAPI *)(FromMemory *)>(GetProcAddress(gdi, "D3DKMTCreateDCFromMemory"));
    const auto end = reinterpret_cast<LONG(WINAPI *)(const Destroy *)>(GetProcAddress(gdi, "D3DKMTDestroyDCFromMemory"));
    static WORD px[64 * 104];
    for (WORD &p : px) p = ground;
    const HDC like = CreateCompatibleDC(nullptr);
    FromMemory m{px, format, 100, 64, 208, like, nullptr, nullptr, nullptr};
    const LONG s = make(&m);
    if (s) {
        printf("%s: %08lx\n", what, s);
        return;
    }
    const RECT r{0, 32, 10, 64};
    const HBRUSH orange = CreateSolidBrush(RGB(255, 128, 0));
    FillRect(m.dc, &r, orange);
    SetBkMode(m.dc, TRANSPARENT);
    SetTextColor(m.dc, RGB(255, 255, 255));
    const int drawn = TextOutA(m.dc, 2, 2, "Text", 4);
    GdiFlush();
    int white = 0, other = 0;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 100; ++x) white += (px[y * 104 + x] & 0x7FFF) == 0x7FFF, other += px[y * 104 + x] == ground;
    printf("%s: text %d, seen %d, the ground around it stays %d, a colour %04x, read back %06lx\n", what, drawn, white > 10, other > 2000, px[40 * 104 + 5],
           GetPixel(m.dc, 5, 40));
    const Destroy d{m.dc, m.bitmap};
    printf("it ends: %08lx\n", end(&d));
    DeleteObject(orange);
    DeleteDC(like);
}

static void statistics(const char *what, DXGI_SWAP_EFFECT effect, D3D_DRIVER_TYPE type, bool full) {
    const HWND h = CreateWindowA("static", "statistics", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 340, 280, nullptr, nullptr, nullptr, nullptr);
    ID3D11Device *d;
    ID3D11DeviceContext *c;
    IDXGIDevice *dx;
    IDXGIAdapter *a;
    IDXGIFactory2 *f;
    IDXGISwapChain1 *sc;
    HRESULT hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &c);
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = 320, sd.Height = 240, sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM, sd.SampleDesc.Count = 1, sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = effect == DXGI_SWAP_EFFECT_DISCARD ? 1 : 3, sd.SwapEffect = effect;
    if (FAILED(hr) || FAILED(hr = d->QueryInterface(IID_PPV_ARGS(&dx))) || FAILED(hr = dx->GetAdapter(&a)) || FAILED(hr = a->GetParent(IID_PPV_ARGS(&f))) ||
        FAILED(hr = f->CreateSwapChainForHwnd(d, h, &sd, nullptr, nullptr, &sc))) {
        printf("%s: no swap chain: %08lx\n", what, hr);
        return;
    }
    if (full) sc->SetFullscreenState(TRUE, nullptr), sc->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
    IDXGIOutput *o = nullptr;
    IDXGISwapChainMedia *media = nullptr;
    sc->GetContainingOutput(&o);
    sc->QueryInterface(IID_PPV_ARGS(&media));
    int answers = 0;
    for (int i = 0; i < 10; ++i) {
        sc->Present(1, 0);
        DXGI_FRAME_STATISTICS s{};
        DXGI_FRAME_STATISTICS_MEDIA m{};
        answers += sc->GetFrameStatistics(&s) != E_INVALIDARG;
        if (o) o->GetFrameStatistics(&s);
        if (media) media->GetFrameStatisticsMedia(&m);
    }
    printf("%s: statistics are answered: %d, media %d, output %d\n", what, answers, media != nullptr, o != nullptr);
    fflush(stdout);
    if (full) sc->SetFullscreenState(FALSE, nullptr);
    DestroyWindow(h);
}

int main() {
    // DXGI takes the refresh rate, by which it divides, only where this is not 0.
    const auto changes = reinterpret_cast<ULONG(WINAPI *)()>(GetProcAddress(LoadLibraryA("gdi32"), "GdiEntry13"));
    printf("the display's changes are counted: %d\n", changes && changes());
    text("R5G6B5", 23, 0x0010);
    text("X1R5G5B5", 24, 0x0010);
    text("A1R5G5B5", 25, 0x8010);
    fflush(stdout);
    statistics("in turn", DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, D3D_DRIVER_TYPE_WARP, false);
    statistics("copied", DXGI_SWAP_EFFECT_DISCARD, D3D_DRIVER_TYPE_WARP, false);
    statistics("full screen", DXGI_SWAP_EFFECT_FLIP_DISCARD, D3D_DRIVER_TYPE_WARP, true);
    statistics("copied in full screen", DXGI_SWAP_EFFECT_DISCARD, D3D_DRIVER_TYPE_WARP, true);
}
