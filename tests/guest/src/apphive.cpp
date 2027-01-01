// A registry of a program's own in a file (RegLoadAppKey), as Visual Studio and packaged apps keep theirs.
#include <windows.h>
#include <cstdio>
#include <cstring>

static const wchar_t* kFile = L"C:\\Windows\\Temp\\apphive.dat";
static const wchar_t* kMoved = L"C:\\Windows\\Temp\\apphive2.dat";

static LONG load(const wchar_t* file, HKEY& k) { k = nullptr; return RegLoadAppKeyW(file, &k, KEY_ALL_ACCESS, 0, 0); }
static DWORD number(HKEY k, const wchar_t* sub, const wchar_t* name) {
    DWORD v = 0, n = sizeof v;
    LONG r = RegGetValueW(k, sub, name, RRF_RT_REG_DWORD, nullptr, &v, &n);
    return r ? 100000 + r : v;
}
static void set(HKEY k, const wchar_t* sub, const wchar_t* name, DWORD v) {
    HKEY s;
    LONG r = RegCreateKeyExW(k, sub, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &s, nullptr);
    if (!r) r = RegSetValueExW(s, name, 0, REG_DWORD, reinterpret_cast<BYTE*>(&v), sizeof v);
    if (r) printf("cannot set: %ld\n", r);
    RegCloseKey(s);
}

int main(int argc, char** argv) {
    HKEY k;
    if (argc > 1) {  // another process
        LONG r = load(kFile, k);
        printf("other process: %ld, answer %lu\n", r, number(k, L"Software\\Test", L"Answer"));
        set(k, L"Software\\Test", L"Reply", 43);
        RegCloseKey(k);
        return 0;
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
    DeleteFileW(kFile);
    DeleteFileW(kMoved);
    printf("no folder: %ld\n", load(L"C:\\Windows\\Temp\\no such\\apphive.dat", k));
    printf("new: %ld\n", load(kFile, k));
    set(k, L"Software\\Test", L"Answer", 42);
    char head[4] = {};
    DWORD n = 0;
    HANDLE f = CreateFileW(kFile, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    ReadFile(f, head, 4, &n, nullptr);
    CloseHandle(f);
    printf("file: %.4s\n", head);
    char self[MAX_PATH + 8];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    strcat(self, " x");
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (CreateProcessA(nullptr, self, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) WaitForSingleObject(pi.hProcess, 20000);
    printf("its reply: %lu\n", number(k, L"Software\\Test", L"Reply"));
    RegCloseKey(k);
    MoveFileW(kFile, kMoved);
    printf("moved: %ld", load(kMoved, k));
    printf(", answer %lu\n", number(k, L"Software\\Test", L"Answer"));
    RegCloseKey(k);
    printf("another: %ld", load(kFile, k));
    printf(", answer %lu\n", number(k, L"Software\\Test", L"Answer"));
    RegCloseKey(k);
    // One that Windows wrote: the default user's.
    CopyFileW(L"C:\\Users\\Default\\NTUSER.DAT", kMoved, FALSE);
    SetFileAttributesW(kMoved, FILE_ATTRIBUTE_NORMAL);
    printf("Windows' own: %ld", load(kMoved, k));
    HKEY c;
    printf(", its desktop %ld\n", RegOpenKeyExW(k, L"Control Panel\\Desktop", 0, KEY_READ, &c));
    RegCloseKey(k);
    HKEY m;
    printf("not for others: %ld\n", RegLoadKeyW(HKEY_LOCAL_MACHINE, L"PntTest", kMoved) ? 1L : RegOpenKeyW(HKEY_LOCAL_MACHINE, L"PntTest", &m));
    // Such a hive can be unloaded by its name.
    if (!load(kFile, k)) {
        struct Name { USHORT length, room; WCHAR* text; };
        struct Attributes { ULONG length; HANDLE root; Name* name; ULONG flags; void *security, *quality; };
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        auto query = reinterpret_cast<LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*)>(reinterpret_cast<void*>(GetProcAddress(nt, "NtQueryKey")));
        auto unload = reinterpret_cast<LONG(NTAPI*)(Attributes*, ULONG)>(reinterpret_cast<void*>(GetProcAddress(nt, "NtUnloadKey2")));
        struct { ULONG bytes; WCHAR text[300]; } full{};
        ULONG used = 0;
        LONG s = query(k, 3, &full, sizeof full, &used);  // KeyNameInformation
        RegCloseKey(k);
        Name name{USHORT(full.bytes), USHORT(full.bytes), full.text};
        Attributes at{sizeof at, nullptr, &name, 0x40, nullptr, nullptr};
        printf("unloaded: %08lx %08lx", s, unload(&at, 0));
        printf(", again %ld", load(kFile, k));
        printf(", answer %lu\n", number(k, L"Software\\Test", L"Answer"));
    }
    return 0;
}
