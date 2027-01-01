#include "startup.hpp"
#include <initguid.h>
#include <knownfolders.h>
#include <netlistmgr.h>
#include <psapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <string>

namespace startup {

static const wchar_t *const kExplorer = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\";

// Android ends Windows when all apps together have more than 32 processes, so what starts by itself leaves room. Right after
// the start there are more services than later.
static bool room() {
    for (int i = 0; i < 20; ++i, Sleep(2000)) {
        DWORD ids[128], bytes = 0, there = 0;
        if (!EnumProcesses(ids, sizeof ids, &bytes)) return false;
        for (DWORD k = 0; k < bytes / sizeof *ids; ++k) there += ids[k] > 64;  // below are those that only have a name here
        if (there < 18) return true;
    }
    return false;
}

// Task Manager's Startup page turns a program off with an odd number at the start of its value.
static bool turned_off(HKEY root, const wchar_t *list, const wchar_t *name) {
    BYTE v[64];
    DWORD size = sizeof v;
    return !RegGetValueW(root, (std::wstring(kExplorer) + list).c_str(), name, RRF_RT_REG_BINARY, nullptr, v, &size) && size && (v[0] & 1);
}

// What comes with Windows wants to update, install or watch what is not here.
static bool of_windows(const std::wstring &line) {
    wchar_t dir[MAX_PATH];
    GetWindowsDirectoryW(dir, MAX_PATH);
    return StrStrIW(line.c_str(), dir) || StrStrIW(line.c_str(), L"\\Microsoft\\Edge") || StrStrIW(line.c_str(), L"OneDrive");
}

static void run(wchar_t *line) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    // The desktop itself is silent about errors such as a missing DLL, and what it starts would be, too.
    if (!CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE, nullptr, nullptr, &si, &pi)) return;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    Sleep(500);
}

static void run_list(HKEY root, REGSAM view, const wchar_t *approved) {
    HKEY key;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ | view, &key)) return;
    for (DWORD i = 0;; ++i) {
        wchar_t name[256], value[2048], line[4096];
        DWORD n = 256, size = sizeof value - sizeof *value, type = 0;
        const LSTATUS s = RegEnumValueW(key, i, name, &n, nullptr, &type, reinterpret_cast<BYTE *>(value), &size);
        if (s == ERROR_MORE_DATA) continue;
        if (s) break;
        value[size / sizeof *value] = 0;
        if ((type != REG_SZ && type != REG_EXPAND_SZ) || !value[0]) continue;
        if (!ExpandEnvironmentStringsW(value, line, 4096) || of_windows(line) || turned_off(root, approved, name)) continue;
        if (!room()) break;
        run(line);
    }
    RegCloseKey(key);
}

// The Startup folder of the Start menu, the user's or everybody's: mostly shortcuts.
static void run_folder(const KNOWNFOLDERID &id, HKEY root) {
    wchar_t *dir = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &dir))) {
        WIN32_FIND_DATAW f;
        HANDLE all = FindFirstFileW((std::wstring(dir) + L"\\*").c_str(), &f);
        for (BOOL more = all != INVALID_HANDLE_VALUE; more; more = FindNextFileW(all, &f)) {
            if (f.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)) continue;
            if (!lstrcmpiW(f.cFileName, L"desktop.ini") || turned_off(root, L"StartupFolder", f.cFileName)) continue;
            if (!room()) break;
            SHELLEXECUTEINFOW e{};
            e.cbSize = sizeof e;
            e.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
            const std::wstring file = std::wstring(dir) + L"\\" + f.cFileName;
            e.lpFile = file.c_str();
            e.lpDirectory = dir;
            e.nShow = SW_SHOWNORMAL;
            ShellExecuteExW(&e);
            Sleep(500);
        }
        if (all != INVALID_HANDLE_VALUE) FindClose(all);
    }
    CoTaskMemFree(dir);
}

// Screen readers and the like do not use those lists: the user's settings name what starts after signing in, and each is registered with its program.
static void run_accessibility() {
    static const wchar_t kAccess[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Accessibility";
    wchar_t names[512];
    DWORD size = sizeof names;
    if (RegGetValueW(HKEY_CURRENT_USER, kAccess, L"Configuration", RRF_RT_REG_SZ, nullptr, names, &size)) return;
    wchar_t *rest = nullptr;
    for (wchar_t *name = wcstok_s(names, L", ", &rest); name; name = wcstok_s(nullptr, L", ", &rest)) {
        const std::wstring key = std::wstring(kAccess) + L"\\ATs\\" + name;
        wchar_t file[MAX_PATH], with[512] = L"";
        size = sizeof file;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"StartExe", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, file, &size)) continue;
        size = sizeof with;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"StartParams", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, with, &size)) with[0] = 0;
        if (of_windows(file) || !room()) continue;  // Narrator, Magnifier: they want what is not here
        PathUnquoteSpacesW(file);
        std::wstring line = L"\"" + std::wstring(file) + L"\" " + with;
        run(line.data());
    }
}

// For its first second the network list service says "not connected", and programs that ask only once believe it. On Windows
// the network's icon in the taskbar has asked long before.
static void wake_network_list() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    INetworkListManager *list;
    if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_INetworkListManager, reinterpret_cast<void **>(&list)))) {
        NLM_CONNECTIVITY how;
        list->GetConnectivity(&how);
        list->Release();
    }
    CoUninitialize();
}

void start() {
    HANDLE t = CreateThread(nullptr, 0, [](void *) -> DWORD {
        Sleep(2000);  // the desktop first
        wake_network_list();
        run_list(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"Run");
        run_list(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, L"Run32");
        run_list(HKEY_CURRENT_USER, 0, L"Run");
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        run_folder(FOLDERID_CommonStartup, HKEY_LOCAL_MACHINE);
        run_folder(FOLDERID_Startup, HKEY_CURRENT_USER);
        CoUninitialize();
        run_accessibility();
        return 0;
    }, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

}  // namespace startup
