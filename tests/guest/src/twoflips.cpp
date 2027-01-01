// Two windows of one program, each with a swap chain of its own, present by turns. argv[1]: seconds; argv[2]: 1 the same size, 2 one
// over the other.
#include <d3d11.h>
#include <dxgi1_2.h>
#include <windows.h>
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    const int seconds = argc > 1 ? atoi(argv[1]) : 5;
    WNDCLASSW k{};
    k.lpfnWndProc = DefWindowProcW, k.hInstance = GetModuleHandleW(nullptr), k.lpszClassName = L"twoflips";
    RegisterClassW(&k);
    ID3D11Device* d; ID3D11DeviceContext* c; IDXGIFactory2* f;
    HRESULT h = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, nullptr, &c);
    if (h < 0) return printf("device %lx\n", h), 1;
    CreateDXGIFactory1(__uuidof(IDXGIFactory2), (void**)&f);
    HWND w[2]; IDXGISwapChain1* s[2];
    const int mode = argc > 2 ? atoi(argv[2]) : 0;
    const int wide[2] = {1000, mode == 1 ? 1000 : 420}, high[2] = {600, mode == 1 ? 600 : 300};
    for (int i = 0; i < 2; ++i) {
        w[i] = CreateWindowExW(0, L"twoflips", L"", WS_POPUP | WS_VISIBLE, i ? (mode == 2 ? 300 : 1060) : 20, i && mode == 2 ? 150 : 20, wide[i], high[i], nullptr, nullptr, k.hInstance, nullptr);
        DXGI_SWAP_CHAIN_DESC1 q{};
        q.Width = wide[i], q.Height = high[i], q.Format = DXGI_FORMAT_B8G8R8A8_UNORM, q.SampleDesc.Count = 1;
        q.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, q.BufferCount = 2, q.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        h = f->CreateSwapChainForHwnd(d, w[i], &q, nullptr, nullptr, &s[i]);
        if (h < 0) return printf("swap chain %lx\n", h), 1;
    }
    const DWORD end = GetTickCount() + seconds * 1000;
    int frames = 0;
    for (; GetTickCount() < end; ++frames) {
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        for (int i = 0; i < 2; ++i) {
            ID3D11Texture2D* t; ID3D11RenderTargetView* v;
            s[i]->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&t);
            d->CreateRenderTargetView(t, nullptr, &v);
            const float color[4] = {i ? 1.f : 0.f, (frames % 60) / 60.f, i ? 0.f : 1.f, 1};
            c->ClearRenderTargetView(v, color);
            v->Release(), t->Release();
            if (FAILED(h = s[i]->Present(0, 0))) return printf("present %lx\n", h), 1;
        }
        Sleep(16);
    }
    printf("frames: %s\n", frames > seconds * 5 ? "enough" : "few");
}
