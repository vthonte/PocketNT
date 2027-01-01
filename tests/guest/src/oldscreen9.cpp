// The Direct3D 9 part of oldscreen.cpp: the headers of 8 and 9 do not go together.
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>

void direct3d9(HWND w) {
    IDirect3D9* d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d) return (void)printf("no Direct3D 9\n");
    D3DADAPTER_IDENTIFIER9 id{};
    d->GetAdapterIdentifier(0, 0, &id);
    printf("the card has a name: %s, a driver: %s, a maker: %s, a display: %s\n", *id.Description ? "yes" : "no", *id.Driver ? "yes" : "no", id.VendorId ? "yes" : "no", id.DeviceName);
    D3DPRESENT_PARAMETERS p{};
    p.BackBufferWidth = 800, p.BackBufferHeight = 600, p.BackBufferFormat = D3DFMT_X8R8G8B8, p.BackBufferCount = 1, p.SwapEffect = D3DSWAPEFFECT_DISCARD, p.hDeviceWindow = w;
    IDirect3DDevice9* v = nullptr;
    if (HRESULT e = d->CreateDevice(0, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &v); e < 0) return (void)printf("no device: %lx\n", e);
    const D3DRECT below{0, 300, 800, 600};
    int frames = 0;
    for (const DWORD start = GetTickCount(); GetTickCount() - start < 1000; ++frames) {
        MSG m;
        while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m);
        v->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFFFF0000, 1, 0);
        v->Clear(1, &below, D3DCLEAR_TARGET, 0xFF0000FF, 1, 0);
        v->Present(nullptr, nullptr, nullptr, nullptr);
    }
    HDC dc = GetDC(nullptr);
    const int cx = GetSystemMetrics(SM_CXSCREEN), cy = GetSystemMetrics(SM_CYSCREEN);
    printf("Direct3D 9: %dx%d, above %06lx, below %06lx\n  at the display's pace: %s\n", cx, cy, GetPixel(dc, cx / 2, cy / 4), GetPixel(dc, cx / 2, cy * 3 / 4),
           frames < 38 ? "too slow" : frames < 200 ? "yes" : "no");
    ReleaseDC(nullptr, dc);
    fflush(stdout);
    v->Release();
    d->Release();
}
