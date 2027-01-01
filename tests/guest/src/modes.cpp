// Screens of another size, as older games want them: which there are, and that each way to one gives it, shows what is drawn
// and gives the screen's own back.
#include <initguid.h>
#include <windows.h>
#include <d3d11.h>
#include <d3d9.h>
#include <ddraw.h>
#include <dxgi.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>

static HWND g_window;
static int g_told;  // the width that WM_DISPLAYCHANGE named last

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_DISPLAYCHANGE) g_told = LOWORD(b);
    return DefWindowProcW(h, m, a, b);
}

static void pump() {
    MSG m;
    for (int i = 0; i < 15; ++i, Sleep(10))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

static void check(const char* what, bool ok) { printf("%s: %d\n", what, ok); }
static int width() { return GetSystemMetrics(SM_CXSCREEN); }
static bool small() { return width() == 640 && GetSystemMetrics(SM_CYSCREEN) == 480; }
static bool covers() {
    RECT r;
    GetWindowRect(g_window, &r);
    return r.left == 0 && r.top == 0 && r.right == 640 && r.bottom == 480;
}
static bool red() {
    HDC dc = GetDC(nullptr);
    const COLORREF c = GetPixel(dc, 320, 240);
    ReleaseDC(nullptr, dc);
    return GetRValue(c) > 240 && GetGValue(c) < 16 && GetBValue(c) < 16;
}

static LONG change(int w, int h, int bits, DWORD flags) {
    DEVMODEW d{};
    d.dmSize = sizeof d;
    d.dmPelsWidth = w, d.dmPelsHeight = h, d.dmBitsPerPel = bits;
    d.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return ChangeDisplaySettingsW(&d, flags);
}

static HRESULT WINAPI each(DDSURFACEDESC2* d, void* found) {
    if (d->dwWidth == 640 && d->dwHeight == 480) ++*static_cast<int*>(found);
    return DDENUMRET_OK;
}

static void direct_draw() {
    IDirectDraw7* dd = nullptr;
    if (DirectDrawCreateEx(nullptr, reinterpret_cast<void**>(&dd), IID_IDirectDraw7, nullptr) || !dd) return check("DirectDraw", false);
    int found = 0;
    dd->EnumDisplayModes(0, nullptr, &found, each);
    check("DirectDraw lists 640x480", found == 3);
    dd->SetCooperativeLevel(g_window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    for (DWORD bits : {32, 16}) {
        check(bits == 32 ? "DirectDraw, 32 bits" : "DirectDraw, 16 bits", dd->SetDisplayMode(640, 480, bits, 0, 0) == DD_OK);
        pump();
        check("  the screen", small() && covers());
        DDSURFACEDESC2 s{};
        s.dwSize = sizeof s;
        s.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
        s.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX;
        s.dwBackBufferCount = 1;
        IDirectDrawSurface7 *front = nullptr, *back = nullptr;
        dd->CreateSurface(&s, &front, nullptr);
        DDSCAPS2 caps{};
        caps.dwCaps = DDSCAPS_BACKBUFFER;
        if (front) front->GetAttachedSurface(&caps, &back);
        DDPIXELFORMAT format{};
        format.dwSize = sizeof format;
        if (back) back->GetPixelFormat(&format);
        DDBLTFX fill{};
        fill.dwSize = sizeof fill;
        fill.dwFillColor = format.dwRBitMask;
        if (back) back->Blt(nullptr, nullptr, nullptr, DDBLT_COLORFILL | DDBLT_WAIT, &fill), front->Flip(nullptr, DDFLIP_WAIT);
        pump();
        check("  the picture", red());
        if (back) back->Release();
        if (front) front->Release();
    }
    dd->RestoreDisplayMode();
    dd->SetCooperativeLevel(g_window, DDSCL_NORMAL);
    dd->Release();
    pump();
}

static void direct3d_9() {
    IDirect3D9* d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d) return check("Direct3D 9", false);
    check("Direct3D 9 lists modes", d->GetAdapterModeCount(0, D3DFMT_X8R8G8B8) >= 3 && d->GetAdapterModeCount(0, D3DFMT_R5G6B5) >= 3);
    for (D3DFORMAT format : {D3DFMT_X8R8G8B8, D3DFMT_R5G6B5}) {
        D3DPRESENT_PARAMETERS p{};
        p.BackBufferWidth = 640, p.BackBufferHeight = 480, p.BackBufferFormat = format, p.BackBufferCount = 1;
        p.SwapEffect = D3DSWAPEFFECT_DISCARD;
        p.hDeviceWindow = g_window;
        IDirect3DDevice9* v = nullptr;
        const HRESULT h = d->CreateDevice(0, D3DDEVTYPE_HAL, g_window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &p, &v);
        check(format == D3DFMT_X8R8G8B8 ? "Direct3D 9, 32 bits" : "Direct3D 9, 16 bits", h == S_OK);
        pump();
        check("  the screen", small() && covers());
        HRESULT shown = v ? S_OK : E_FAIL;
        for (int i = 0; v && i < 6; ++i) {  // the last is red
            v->Clear(0, nullptr, D3DCLEAR_TARGET, i < 5 ? 0xFF00FF00 : 0xFFFF0000, 1, 0);
            if (HRESULT e = v->Present(nullptr, nullptr, nullptr, nullptr)) shown = e;
        }
        if (shown) printf("Present %lx\n", shown);
        pump();
        check("  the picture", red());
        if (v) v->Release();
        pump();
    }
    d->Release();
}

static void direct3d_11(int own) {
    DXGI_SWAP_CHAIN_DESC s{};
    s.BufferDesc.Width = 640, s.BufferDesc.Height = 480, s.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    s.SampleDesc.Count = 1;
    s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    s.BufferCount = 2;
    s.OutputWindow = g_window;
    s.Windowed = TRUE;
    s.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    IDXGISwapChain* chain = nullptr;
    ID3D11Device* v = nullptr;
    ID3D11DeviceContext* c = nullptr;
    D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &s, &chain, &v, nullptr, &c);
    if (!chain) return check("Direct3D 11", false);
    IDXGIOutput* o = nullptr;
    chain->GetContainingOutput(&o);
    for (DXGI_FORMAT f : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM}) {
        UINT n = 0;
        if (o) o->GetDisplayModeList(f, 0, &n, nullptr);
        check(f == DXGI_FORMAT_R8G8B8A8_UNORM ? "DXGI lists modes, RGBA" : "DXGI lists modes, BGRA", n >= 3);
    }
    if (o) o->Release();
    const HRESULT h = chain->SetFullscreenState(TRUE, nullptr);
    if (h) printf("SetFullscreenState %lx\n", h);
    pump();
    check("  the screen", small() && covers());
    chain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, s.Flags);
    ID3D11Texture2D* t = nullptr;
    ID3D11RenderTargetView* view = nullptr;
    chain->GetBuffer(0, IID_ID3D11Texture2D, reinterpret_cast<void**>(&t));
    if (t) v->CreateRenderTargetView(t, nullptr, &view);
    const float red_one[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1};
    HRESULT shown = E_FAIL;
    for (int i = 0; view && i < 6; ++i) c->ClearRenderTargetView(view, i < 5 ? green : red_one), shown = chain->Present(0, 0);
    if (shown) printf("Present %lx\n", shown);
    pump();
    check("  the picture", red());
    if (view) view->Release();
    if (t) t->Release();
    chain->SetFullscreenState(FALSE, nullptr);
    pump();
    check("  back", width() == own);
    chain->Release(), c->Release(), v->Release();
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) return change(640, 480, 32, CDS_FULLSCREEN);  // and it ends without giving the screen back
    WNDCLASSW cls{};
    cls.lpfnWndProc = proc;
    cls.lpszClassName = L"modes";
    RegisterClassW(&cls);
    g_window = CreateWindowW(L"modes", L"modes", WS_POPUP | WS_VISIBLE, 0, 0, 300, 200, nullptr, nullptr, nullptr, nullptr);
    pump();

    const int own = width();
    DEVMODEW d{};
    d.dmSize = sizeof d;
    int usual = 0;
    for (int i = 0; EnumDisplaySettingsW(nullptr, i, &d); ++i)
        for (int w : {640, 800, 1024}) usual += int(d.dmPelsWidth) == w && int(d.dmPelsHeight) == w * 3 / 4;
    check("the usual sizes, with 8, 16 and 32 bits", usual == 9);
    check("only a try", change(640, 480, 16, CDS_TEST) == DISP_CHANGE_SUCCESSFUL && width() == own);
    check("a size that there is not", change(641, 480, 32, CDS_FULLSCREEN) == DISP_CHANGE_BADMODE && width() == own);
    check("640x480", change(640, 480, 16, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL && small());
    pump();
    check("  told", g_told == 640);
    EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &d);
    check("  the current one", d.dmPelsWidth == 640 && d.dmPelsHeight == 480 && d.dmBitsPerPel == 16);
    EnumDisplaySettingsW(nullptr, ENUM_REGISTRY_SETTINGS, &d);
    check("  the usual one", int(d.dmPelsWidth) == own);
    check("  back", ChangeDisplaySettingsW(nullptr, 0) == DISP_CHANGE_SUCCESSFUL && width() == own);
    pump();
    check("  told", g_told == own);

    direct_draw();
    check("  back", width() == own);
    direct3d_9();
    check("  back", width() == own);
    direct3d_11(own);

    char self[MAX_PATH], line[MAX_PATH + 16];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    snprintf(line, sizeof line, "\"%s\" leave", self);
    STARTUPINFOA si{sizeof si};
    PROCESS_INFORMATION pi{};
    DWORD code = 1;
    if (CreateProcessA(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 20000);
        GetExitCodeProcess(pi.hProcess, &code);
    }
    pump();
    check("back after a program that ended", code == 0 && width() == own);
    return 0;
}
