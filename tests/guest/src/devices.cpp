// The devices as programs see them: the tree, its lists, what each device says of itself, its classes and keys.
#include <windows.h>
#include <initguid.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <stdio.h>

static int devices(const GUID* cls, DWORD flags) {
    HDEVINFO d = SetupDiGetClassDevsW(cls, nullptr, nullptr, flags);
    if (d == INVALID_HANDLE_VALUE) return -1;
    SP_DEVINFO_DATA x = {sizeof x};
    int n = 0;
    while (SetupDiEnumDeviceInfo(d, n, &x)) n++;
    SetupDiDestroyDeviceInfoList(d);
    return n;
}

// The name of the first device of a class, which SetupDi and the registry have to agree on.
static bool named(const GUID& cls, PCWSTR class_name) {
    HDEVINFO d = SetupDiGetClassDevsW(&cls, nullptr, nullptr, DIGCF_PRESENT);
    SP_DEVINFO_DATA x = {sizeof x};
    WCHAR name[300] = L"", its_class[100] = L"", id[300] = L"", key[400], there[300] = L"";
    bool ok = SetupDiEnumDeviceInfo(d, 0, &x) && x.ClassGuid == cls && SetupDiGetDeviceInstanceIdW(d, &x, id, 300, nullptr) &&
              SetupDiGetDeviceRegistryPropertyW(d, &x, SPDRP_DEVICEDESC, nullptr, (BYTE*)name, sizeof name, nullptr) &&
              SetupDiGetDeviceRegistryPropertyW(d, &x, SPDRP_CLASS, nullptr, (BYTE*)its_class, sizeof its_class, nullptr);
    SetupDiDestroyDeviceInfoList(d);
    DWORD size = sizeof there;
    swprintf(key, 400, L"SYSTEM\\CurrentControlSet\\Enum\\%ls", id);
    ok = ok && !RegGetValueW(HKEY_LOCAL_MACHINE, key, L"DeviceDesc", RRF_RT_REG_SZ, nullptr, there, &size);
    return ok && *name && !wcscmp(name, there) && !lstrcmpiW(its_class, class_name);
}

// Whether a window was told since the last time that devices came or went.
static bool told(HWND w) {
    MSG m;
    bool any = false;
    while (PeekMessageW(&m, w, WM_DEVICECHANGE, WM_DEVICECHANGE, PM_REMOVE)) any |= m.wParam == 7;  // DBT_DEVNODES_CHANGED
    return any;
}

// The monitor, as toolkits look for it: from the display's configuration to the interface, and from that to the EDID.
static void monitor() {
    UINT32 paths = 0, modes = 0;
    GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes);
    auto* p = (DISPLAYCONFIG_PATH_INFO*)calloc(paths + 1, sizeof(DISPLAYCONFIG_PATH_INFO));
    auto* m = (DISPLAYCONFIG_MODE_INFO*)calloc(modes + 1, sizeof(DISPLAYCONFIG_MODE_INFO));
    QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, p, &modes, m, nullptr);
    DISPLAYCONFIG_TARGET_DEVICE_NAME t = {};
    t.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof t, p[0].targetInfo.adapterId, p[0].targetInfo.id};
    printf("monitor: %ld %ls\n", DisplayConfigGetDeviceInfo(&t.header), t.monitorFriendlyDeviceName);
    DISPLAY_DEVICEW a = {sizeof a}, d = {sizeof d};
    EnumDisplayDevicesW(nullptr, 0, &a, 0);
    EnumDisplayDevicesW(a.DeviceName, 0, &d, EDD_GET_DEVICE_INTERFACE_NAME);
    printf("both ways the same: %d\n", *d.DeviceID && !lstrcmpiW(d.DeviceID, t.monitorDevicePath));
    HDEVINFO s = SetupDiCreateDeviceInfoList(nullptr, nullptr);
    SP_DEVICE_INTERFACE_DATA i = {sizeof i};
    SP_DEVINFO_DATA x = {sizeof x};
    const BOOL opened = SetupDiOpenDeviceInterfaceW(s, t.monitorDevicePath, 0, &i);
    const DWORD why = opened ? 0 : GetLastError();
    SetupDiGetDeviceInterfaceDetailW(s, &i, nullptr, 0, nullptr, &x);
    HKEY k = SetupDiOpenDevRegKey(s, &x, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    BYTE e[256] = {}, sum = 0;
    DWORD n = sizeof e;
    const LSTATUS r = RegQueryValueExW(k, L"EDID", nullptr, nullptr, e, &n);
    for (int b = 0; b < 128; ++b) sum += e[b];
    const int w = e[56] | (e[58] & 0xF0) << 4, h = e[59] | (e[61] & 0xF0) << 4;
    printf("interface: %d (%lu), EDID %ld, %lu bytes, sum %d, the screen's size %d\n", opened, why, r, n, sum, w == (int)m[0].sourceMode.width || w == (int)m[1].sourceMode.width);
    printf("shape: %d\n", h > 0 && w > 0);
    RegCloseKey(k);
    SetupDiDestroyDeviceInfoList(s);
}

int main() {
    DEVINST root = 0, one = 0, up = 0;
    WCHAR top[] = L"HTREE\\ROOT\\0", none[] = L"ROOT\\NOSUCH\\0000", id[MAX_DEVICE_ID_LEN];
    printf("root %lx, again %lx\n", CM_Locate_DevNodeW(&root, nullptr, 0), CM_Locate_DevNodeW(&one, top, 0));
    printf("the same %d, one that is not there %lx\n", root == one, CM_Locate_DevNodeW(&one, none, 0));

    int count = 0, good = 0;
    CONFIGRET e = CM_Get_Child(&one, root, 0);
    for (; !e; e = CM_Get_Sibling(&one, one, 0)) {
        ULONG status = 0, problem = 1;
        count++;
        good += !CM_Get_Device_IDW(one, id, MAX_DEVICE_ID_LEN, 0) && !CM_Get_DevNode_Status(&status, &problem, one, 0) && (status & DN_STARTED) &&
                !(status & DN_HAS_PROBLEM) && !problem && !CM_Get_Parent(&up, one, 0) && up == root;
    }
    printf("children: %d, all started and without a problem %d, end %lx\n", count > 5, count == good, e);

    ULONG size = 0;
    e = CM_Get_Device_ID_List_SizeW(&size, nullptr, CM_GETIDLIST_FILTER_PRESENT);
    WCHAR* list = (WCHAR*)calloc(size + 1, 2);
    CONFIGRET f = CM_Get_Device_ID_ListW(nullptr, list, size, CM_GETIDLIST_FILTER_PRESENT);
    int listed = 0;
    for (WCHAR* p = list; *p; p += wcslen(p) + 1) listed++;
    printf("list: %lx %lx, the root, its children and the monitor %d\n", e, f, listed == count + 2);
    printf("devices: all %d, present %d\n", devices(nullptr, DIGCF_ALLCLASSES) >= count, devices(nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT) >= count);

    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    const GUID computer = {0x4d36e966, 0xe325, 0x11ce, {0xbf, 0xc1, 8, 0, 0x2b, 0xe1, 3, 0x18}}, processor = {0x50127dc3, 0x0f36, 0x415e, {0xa6, 0xcc, 0x4c, 0xb3, 0xbe, 0x91, 0x0b, 0x65}};
    GUID disk = computer, display = computer, net = computer, usb = computer;
    disk.Data1 = 0x4d36e967, display.Data1 = 0x4d36e968, net.Data1 = 0x4d36e972, usb.Data1 = 0x36fc9e60;
    printf("computer %d, a processor for each %d, display %d, disk %d, USB %d\n", devices(&computer, DIGCF_PRESENT),
           devices(&processor, DIGCF_PRESENT) == (int)si.dwNumberOfProcessors, devices(&display, DIGCF_PRESENT), devices(&disk, DIGCF_PRESENT),
           devices(&usb, DIGCF_PRESENT));
    // The device that EnumDisplayDevices names is one that is there: browsers find the driver's version with it
    DISPLAY_DEVICEW shown{sizeof shown};
    EnumDisplayDevicesW(nullptr, 0, &shown, 0);
    HDEVINFO same = SetupDiGetClassDevsW(nullptr, shown.DeviceID, nullptr, DIGCF_PRESENT | DIGCF_PROFILE | DIGCF_ALLCLASSES);
    SP_DEVINFO_DATA card{sizeof card};
    WCHAR card_key[300] = L"SYSTEM\\CurrentControlSet\\Control\\Class\\", version[64] = L"";
    DWORD room = sizeof version;
    const size_t used = wcslen(card_key);
    const bool found = SetupDiEnumDeviceInfo(same, 0, &card) && SetupDiGetDeviceRegistryPropertyW(same, &card, SPDRP_DRIVER, nullptr, (BYTE*)(card_key + used), sizeof card_key - used * 2, nullptr);
    printf("the shown display: %d, version of its driver %d\n", found, !RegGetValueW(HKEY_LOCAL_MACHINE, card_key, L"DriverVersion", RRF_RT_REG_SZ, nullptr, version, &room) && version[0]);
    SetupDiDestroyDeviceInfoList(same);
    // The name of its interface opens it, in 32-bit programs too: DxDiag asks this way whether games are drawn by a card
    {
        const GUID arrival = {0x1CA05180, 0xA699, 0x450A, {0x9A, 0x0C, 0xDE, 0x4F, 0xBE, 0x3D, 0xDD, 0x89}};
        struct Open { PCWSTR name; UINT adapter; LUID luid; } open{};
        struct Info { UINT adapter, type; void* data; UINT size; } info{};
        struct { UINT version; WCHAR name[260]; } driver{};
        ULONG chars = 0;
        CM_Get_Device_Interface_List_SizeW(&chars, const_cast<GUID*>(&arrival), nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        WCHAR* name = (WCHAR*)calloc(chars + 1, 2);
        CM_Get_Device_Interface_ListW(const_cast<GUID*>(&arrival), nullptr, name, chars, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        HMODULE gdi = LoadLibraryW(L"gdi32.dll");
        auto by_name = (LONG(WINAPI*)(Open*))GetProcAddress(gdi, "D3DKMTOpenAdapterFromDeviceName");
        auto ask = (LONG(WINAPI*)(const Info*))GetProcAddress(gdi, "D3DKMTQueryAdapterInfo");
        open.name = name;
        const LONG opened = by_name(&open);
        info = {open.adapter, 1, &driver, sizeof driver};
        const LONG asked = ask(&info);
        printf("by its interface: %d %lx, its driver %lx %d\n", *name != 0, opened, asked, wcsstr(driver.name, L".dll") != nullptr);
        free(name);
    }
    printf("names: %d %d %d\n", named(processor, L"Processor"), named(display, L"Display"), named(disk, L"DiskDrive"));
    monitor();

    GUID g;
    int classes = 0;
    while (!CM_Enumerate_Classes(classes, &g, 0)) classes++;
    WCHAR text[200] = L"";
    printf("classes %d, a name %d\n", classes > 20, SetupDiGetClassDescriptionW(&display, text, 200, nullptr) && *text && *text != L'@');
    HKEY key = nullptr;
    e = CM_Open_Class_KeyW(&display, nullptr, KEY_READ, RegDisposition_OpenExisting, &key, CM_OPEN_CLASS_KEY_INSTALLER);
    size = sizeof text;
    LSTATUS l = RegGetValueW(key, nullptr, L"Class", RRF_RT_REG_SZ, nullptr, text, &size);
    printf("key of a class: %lx, %ld, %ls\n", e, l, text);

    // What is uninstalled is gone, for all programs, until someone looks for new hardware. Nothing can be disabled.
    GUID media = computer;
    media.Data1 = 0x4d36e96c;
    SP_DEVINFO_DATA d = {sizeof d};
    HDEVINFO set = SetupDiGetClassDevsW(&media, nullptr, nullptr, DIGCF_PRESENT);
    SetupDiEnumDeviceInfo(set, 0, &d);
    PNP_VETO_TYPE why = PNP_VetoTypeUnknown;
    HWND w = CreateWindowW(L"Static", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
    e = CM_Query_And_Remove_SubTreeW(root, &why, id, MAX_DEVICE_ID_LEN, 0);
    printf("the root stays: %d, %d\n", e == CR_REMOVE_VETOED, why == PNP_VetoNonDisableable);
    e = CM_Disable_DevNode(d.DevInst, 0);
    printf("disabled: %d, still there %d, told %d\n", !e, devices(&media, DIGCF_PRESENT), told(w));
    BOOL removed = SetupDiCallClassInstaller(DIF_REMOVE, set, &d);
    if (sizeof(void*) == 4)  // Windows keeps 32-bit programs from that, but not from this
        removed = !removed && GetLastError() == ERROR_IN_WOW64 && !CM_Query_And_Remove_SubTreeW(d.DevInst, &why, id, MAX_DEVICE_ID_LEN, 0);
    printf("uninstalled: %d, left %d, told %d\n", removed, devices(&media, DIGCF_PRESENT), told(w));
    e = CM_Reenumerate_DevNode(root, 0);
    printf("looked again: %lx, there %d, told %d\n", e, devices(&media, DIGCF_PRESENT), told(w));
    set = SetupDiGetClassDevsW(&media, nullptr, nullptr, DIGCF_PRESENT);
    SetupDiEnumDeviceInfo(set, 0, &d);
    e = CM_Query_And_Remove_SubTreeW(d.DevInst, &why, id, MAX_DEVICE_ID_LEN, CM_REMOVE_NO_RESTART);
    printf("restarted: %lx, left %d, ", e, devices(&media, DIGCF_PRESENT));
    e = CM_Setup_DevNode(d.DevInst, CM_SETUP_DEVNODE_READY);
    printf("%lx, there %d, told %d\n", e, devices(&media, DIGCF_PRESENT), told(w));
}
