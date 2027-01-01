// A game controller, asked for in every way games have: XInput, SetupAPI, HID, raw input and DirectInput. What the app would send of
// it is written here to C:\t\pad.in, which the kernel follows as its input (scripts/test_device.sh).
#define INITGUID
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <dinput.h>
#include <hidsdi.h>
#include <xinput.h>

#include <cstdio>
#include <cstring>

DEFINE_GUID(kXusb, 0xEC87F1E3, 0xC13B, 0x4100, 0xB5, 0xF7, 0x8B, 0x84, 0xD5, 0x42, 0x60, 0xCB);
DEFINE_GUID(kHid, 0x4D1E55B2, 0xF16F, 0x11CF, 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30);

static int g_came, g_gone, g_reports;
static BYTE g_last[64];
static DWORD g_bytes;

static void send(const char* line) {
    FILE* f = fopen("C:\\t\\pad.in", "ab");
    fprintf(f, "%s\n", line);
    fclose(f);
}

static LONG g_told[2];
static DWORD CALLBACK told(HCMNOTIFICATION, void*, CM_NOTIFY_ACTION what, CM_NOTIFY_EVENT_DATA* d, DWORD bytes) {
    if (what > CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL || d->FilterType != CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE || bytes < 100) return 0;
    if (IsEqualGUID(d->u.DeviceInterface.ClassGuid, kHid) && !wcsncmp(d->u.DeviceInterface.SymbolicLink, L"\\\\?\\HID#VID_045E", 16)) InterlockedIncrement(&g_told[what]);
    return 0;
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_INPUT_DEVICE_CHANGE) ++(wp == GIDC_ARRIVAL ? g_came : g_gone);
    if (m == WM_INPUT) {
        alignas(8) BYTE b[256];
        UINT size = sizeof b;
        const UINT n = GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, b, &size, sizeof(RAWINPUTHEADER));
        auto* r = reinterpret_cast<RAWINPUT*>(b);
        if (n && n != UINT(-1) && r->header.dwType == RIM_TYPEHID) {
            ++g_reports;
            g_bytes = r->data.hid.dwSizeHid;
            memcpy(g_last, r->data.hid.bRawData, g_bytes);
        }
    }
    return DefWindowProcW(w, m, wp, lp);
}

static void pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
}

static void setup(const GUID& what, const char* name) {
    HDEVINFO h = SetupDiGetClassDevsW(&what, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA d{};
    d.cbSize = sizeof d;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(h, nullptr, &what, i, &d); ++i) {
        alignas(8) char b[2048];
        auto* t = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(b);
        t->cbSize = sizeof *t;
        SP_DEVINFO_DATA v{};
        v.cbSize = sizeof v;
        WCHAR id[256] = {}, text[256] = {};
        SetupDiGetDeviceInterfaceDetailW(h, &d, t, sizeof b, nullptr, &v);
        SetupDiGetDeviceInstanceIdW(h, &v, id, 256, nullptr);
        SetupDiGetDeviceRegistryPropertyW(h, &v, SPDRP_DEVICEDESC, nullptr, reinterpret_cast<BYTE*>(text), sizeof text, nullptr);
        printf("%s: %ls\n  %ls, %ls\n", name, t->DevicePath, id, text);
        // Its class has a key in the registry, or Device Manager leaves it out.
        WCHAR cls[64] = L"-", key[128] = L"SYSTEM\\CurrentControlSet\\Control\\Class\\", in_registry[64] = L"-";
        WCHAR* guid = key + wcslen(key);
        DWORD n = sizeof in_registry;
        SetupDiClassNameFromGuidW(&v.ClassGuid, cls, 64, nullptr);
        SetupDiGetDeviceRegistryPropertyW(h, &v, SPDRP_CLASSGUID, nullptr, reinterpret_cast<BYTE*>(guid), 80, nullptr);
        RegGetValueW(HKEY_LOCAL_MACHINE, key, L"Class", RRF_RT_REG_SZ, nullptr, in_registry, &n);
        printf("  its class: %ls, in the registry %ls\n", cls, in_registry);
    }
    SetupDiDestroyDeviceInfoList(h);
}

// Its two devices in the list of all, as Device Manager has it.
static void among_all(const char* when) {
    static WCHAR ids[1 << 14];
    CM_Get_Device_ID_ListW(nullptr, ids, 1 << 14, CM_GETIDLIST_FILTER_PRESENT);
    int others = 0;
    printf("among all devices %s:", when);
    for (WCHAR* p = ids; *p; p += wcslen(p) + 1) {
        if (!wcsstr(p, L"VID_045E")) { ++others; continue; }
        DEVINST d = 0, up = 0;
        WCHAR parent[200] = L"-";
        if (!CM_Locate_DevNodeW(&d, p, CM_LOCATE_DEVNODE_NORMAL) && !CM_Get_Parent(&up, d, 0)) CM_Get_Device_IDW(up, parent, 200, 0);
        printf(" %ls below %ls,", p, parent);
    }
    printf(" others %d\n", others > 5);
}

static void xinput(const char* when) {
    XINPUT_STATE s{};
    const DWORD e = XInputGetState(0, &s), other = XInputGetState(1, &s);
    const auto& g = s.Gamepad;
    XInputGetState(0, &s);
    printf("XInput %s: %lu %lu, buttons %04x, triggers %d %d, sticks %d %d %d %d\n", when, e, other, g.wButtons, g.bLeftTrigger, g.bRightTrigger, g.sThumbLX,
           g.sThumbLY, g.sThumbRX, g.sThumbRY);
}

// What the XInput libraries that games bring along ask for, which are older than the one of Windows: the first forms of the state (xinput9_1_0.dll)
// and of the capabilities (xinput1_1.dll to xinput1_3.dll).
static void first_forms() {
    HANDLE f = CreateFileW(L"\\\\?\\usb#vid_045e&pid_028e#pnt0#{ec87f1e3-c13b-4100-b5f7-8b84d54260cb}", GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    BYTE which[3] = {1, 1, 0}, state[20] = {}, can[24] = {};
    DWORD n = 0, m = 0;
    const BOOL a = DeviceIoControl(f, 0x8000E00C, which + 2, 1, state, sizeof state, &n, nullptr);
    const BOOL b = DeviceIoControl(f, 0x8000E004, which, 3, can, sizeof can, &m, nullptr);
    printf("first forms: state %d, %lu bytes, there %d, buttons %02x%02x, triggers %d %d, sticks %d %d; capabilities %d, %lu bytes, type %d %d, motors %x %x\n", a, n,
           state[0], state[9], state[8], state[10], state[11], *reinterpret_cast<SHORT*>(state + 12), *reinterpret_cast<SHORT*>(state + 14), b, m, can[2], can[3],
           can[22], can[23]);
    CloseHandle(f);
}

// What Windows.Gaming.Input does all the time: it waits for a state that it does not have yet. The state says how long the report is.
static void waits() {
    HANDLE f = CreateFileW(L"\\\\?\\usb#vid_045e&pid_028e#pnt0#{ec87f1e3-c13b-4100-b5f7-8b84d54260cb}", GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    BYTE want[4] = {2, 1, 0, 2}, b[29] = {};
    OVERLAPPED o{};
    o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    for (int i = 0; i < 2; ++i) {
        DWORD n = 0;
        const BOOL at_once = DeviceIoControl(f, 0x8000E3AC, want, sizeof want, b, sizeof b, nullptr, &o);
        const DWORD e = at_once ? 0 : GetLastError();
        if (i) printf("  the next waits %d,", e == ERROR_IO_PENDING && WaitForSingleObject(o.hEvent, 100) == WAIT_TIMEOUT), send("j 0 4096 9 0 0 0 0 0");
        const DWORD w = WaitForSingleObject(o.hEvent, 15000);
        const BOOL ok = GetOverlappedResult(f, &o, &n, FALSE);
        printf("%s %lu %d: %lu bytes, there %d, report of %d, buttons %02x%02x, trigger %d\n", i ? " then" : "the state now:", w, ok, n, b[2], b[10], b[12], b[11], b[13]);
    }
    const BOOL at_once = DeviceIoControl(f, 0x8000E3AC, want, sizeof want, b, sizeof b, nullptr, &o);
    DWORD n = 0;
    printf("  given up: %d %d %lu\n", at_once, CancelIo(f), (GetOverlappedResult(f, &o, &n, TRUE), GetLastError()));
    CloseHandle(f);
}

static void hid(const WCHAR* path) {
    HANDLE f = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    HIDD_ATTRIBUTES a{};
    a.Size = sizeof a;
    WCHAR name[128] = {};
    PHIDP_PREPARSED_DATA p = nullptr;
    const int ok = HidD_GetAttributes(f, &a), named = HidD_GetProductString(f, name, sizeof name), parsed = HidD_GetPreparsedData(f, &p);
    printf("HID: opened %d, %d %04x:%04x, %d '%ls', data %d\n", f != INVALID_HANDLE_VALUE, ok, a.VendorID, a.ProductID, named, name, parsed);
    if (!parsed) return;
    HIDP_CAPS c{};
    HidP_GetCaps(p, &c);
    printf("  usage %x:%x, %d bytes, %d ranges of buttons, %d values, %d indices\n", c.UsagePage, c.Usage, c.InputReportByteLength, c.NumberInputButtonCaps,
           c.NumberInputValueCaps, c.NumberInputDataIndices);
    HIDP_VALUE_CAPS v[16];
    USHORT n = 16;
    HidP_GetValueCaps(HidP_Input, v, &n, p);
    for (int i = 0; i < n; ++i) printf("  value %x:%x, %ld to %ld, %d bits, index %d\n", v[i].UsagePage, v[i].NotRange.Usage, v[i].LogicalMin, v[i].LogicalMax, v[i].BitSize, v[i].NotRange.DataIndex);
    BYTE r[64] = {};
    OVERLAPPED o{};
    o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD got = 0;
    const BOOL at_once = ReadFile(f, r, c.InputReportByteLength, nullptr, &o);
    printf("  a read waits %d,", !at_once && GetLastError() == ERROR_IO_PENDING);
    send("j 0 4097 0 0 -32768 0 0 0");
    const DWORD wait = WaitForSingleObject(o.hEvent, 15000);
    GetOverlappedResult(f, &o, &got, FALSE);
    USAGE pressed[16];
    ULONG many = 16, x = 0, hat = 0;
    HidP_GetUsages(HidP_Input, 9, 0, pressed, &many, p, reinterpret_cast<char*>(r), c.InputReportByteLength);
    HidP_GetUsageValue(HidP_Input, 1, 0, 0x30, &x, p, reinterpret_cast<char*>(r), c.InputReportByteLength);
    HidP_GetUsageValue(HidP_Input, 1, 0, 0x39, &hat, p, reinterpret_cast<char*>(r), c.InputReportByteLength);
    printf(" ends %lu with %lu bytes:", wait, got);
    for (ULONG i = 0; i < many; ++i) printf(" button %d", pressed[i]);
    printf(", X %lu, hat %lu\n", x, hat);
    ReadFile(f, r, c.InputReportByteLength, nullptr, &o);
    printf("  a read is given up: %d %lu\n", CancelIo(f), (GetOverlappedResult(f, &o, &got, TRUE), GetLastError()));
    HidD_FreePreparsedData(p);
    CloseHandle(f);
}

static BOOL CALLBACK each(const DIDEVICEINSTANCEW* d, void* to) {
    printf("DirectInput: '%ls', type %lx, product %08lx\n", d->tszProductName, d->dwDevType & 0xFFFF, d->guidProduct.Data1);
    *static_cast<GUID*>(to) = d->guidInstance;
    return DIENUM_CONTINUE;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.lpszClassName = L"pad";
    RegisterClassW(&wc);
    HWND w = CreateWindowW(L"pad", L"pad", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(w);
    pump();
    send("j 0 0 0 0 0 0 0 0");
    XINPUT_STATE first;
    for (int i = 0; i < 1500 && XInputGetState(0, &first); ++i) Sleep(10);
    xinput("at first");
    XINPUT_CAPABILITIES c{};
    printf("capabilities %lu: type %d %d, buttons %04x, motors %x %x\n", XInputGetCapabilities(0, XINPUT_FLAG_GAMEPAD, &c), c.Type, c.SubType, c.Gamepad.wButtons,
           c.Vibration.wLeftMotorSpeed, c.Vibration.wRightMotorSpeed);
    XINPUT_VIBRATION v{0x8000, 0x4000};
    printf("shaken %lu %lu\n", XInputSetState(0, &v), XInputSetState(1, &v));
    setup(kXusb, "controller");
    setup(kHid, "HID");
    among_all("now");

    RAWINPUTDEVICELIST all[16];
    UINT n = 16, got = GetRawInputDeviceList(all, &n, sizeof all[0]);
    WCHAR path[256] = {};
    for (UINT i = 0; i < got && got < 17; ++i) {
        if (all[i].dwType != RIM_TYPEHID) continue;
        RID_DEVICE_INFO info{};
        UINT size = info.cbSize = sizeof info, chars = 256, data = 0;
        GetRawInputDeviceInfoW(all[i].hDevice, RIDI_DEVICEINFO, &info, &size);
        GetRawInputDeviceInfoW(all[i].hDevice, RIDI_DEVICENAME, path, &chars);
        GetRawInputDeviceInfoW(all[i].hDevice, RIDI_PREPARSEDDATA, nullptr, &data);
        printf("raw input: %04lx:%04lx usage %x:%x, data %d\n  %ls\n", info.hid.dwVendorId, info.hid.dwProductId, info.hid.usUsagePage, info.hid.usUsage, data > 100, path);
    }
    CM_NOTIFY_FILTER filter{};
    filter.cbSize = sizeof filter;
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = kHid;
    HCMNOTIFICATION notes = nullptr;
    printf("asked to be told: %lu\n", CM_Register_Notification(&filter, nullptr, told, &notes));
    RAWINPUTDEVICE want{1, 5, RIDEV_DEVNOTIFY, w};
    printf("registered %d\n", RegisterRawInputDevices(&want, 1, sizeof want));
    if (path[0]) hid(path);

    IDirectInput8W* di = nullptr;
    HRESULT hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void**>(&di), nullptr);
    GUID id{};
    if (SUCCEEDED(hr)) hr = di->EnumDevices(DI8DEVCLASS_GAMECTRL, each, &id, DIEDFL_ATTACHEDONLY);
    printf("DirectInput %lx\n", hr);
    IDirectInputDevice8W* dev = nullptr;
    if (SUCCEEDED(hr) && id.Data1 && SUCCEEDED(hr = di->CreateDevice(id, &dev, nullptr))) {
        dev->SetDataFormat(&c_dfDIJoystick2);
        dev->SetCooperativeLevel(w, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
        DIDEVCAPS caps{};
        caps.dwSize = sizeof caps;
        dev->GetCapabilities(&caps);
        printf("  %lu axes, %lu buttons, %lu hats, acquired %lx\n", caps.dwAxes, caps.dwButtons, caps.dwPOVs, dev->Acquire());
    }
    send("j 0 33284 255 0 32767 -32768 100 -200");
    DIJOYSTATE2 s{};
    for (int i = 0; i < 1500; ++i) {  // until the state that follows
        pump();
        if (dev) dev->Poll(), dev->GetDeviceState(sizeof s, &s);
        XINPUT_STATE x{};
        if (!XInputGetState(0, &x) && x.Gamepad.wButtons == 0x8204 && (!dev || s.rgbButtons[3])) break;
        Sleep(10);
    }
    pump();
    xinput("then");
    first_forms();
    if (dev) printf("DirectInput: X %ld Y %ld Z %ld Rx %ld Ry %ld, hat %lu, buttons %d %d %d %d %d %d\n", s.lX, s.lY, s.lZ, s.lRx, s.lRy, s.rgdwPOV[0], s.rgbButtons[0] >> 7,
                    s.rgbButtons[1] >> 7, s.rgbButtons[2] >> 7, s.rgbButtons[3] >> 7, s.rgbButtons[4] >> 7, s.rgbButtons[5] >> 7);
    printf("raw input: came %d, reports %d, the last", g_came, g_reports > 0);
    for (DWORD i = 0; i < g_bytes; ++i) printf(" %02x", g_last[i]);
    puts("");
    waits();
    send("j 0");
    for (int i = 0; i < 1500 && !g_gone; ++i) pump(), Sleep(10);
    printf("gone %d\n", g_gone);
    xinput("at last");
    among_all("at last");
    send("j 0 0 0 0 0 0 0 0");
    for (int i = 0; i < 1500 && !g_told[0]; ++i) pump(), Sleep(10);
    Sleep(300), pump();
    printf("told of one that went %ld, that came %ld; raw input: came %d\n", g_told[1], g_told[0], g_came);
    printf("told no more: %lu\n", CM_Unregister_Notification(notes));
}
