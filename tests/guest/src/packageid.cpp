// Query the same token both ways, in and out of a WindowsApps folder.
#include <windows.h>
#include <winternl.h>

#include <cstdio>
#include <cstring>
#include <cwchar>

using Query = LONG (NTAPI*)(HANDLE, ULONG, void*, ULONG, ULONG*);
using Attributes = LONG (NTAPI*)(HANDLE, UNICODE_STRING*, ULONG, void*, ULONG, ULONG*);

struct Attribute {
    UNICODE_STRING name;
    USHORT type, reserved;
    ULONG flags, count;
    UNICODE_STRING* strings;
};
struct Info {
    USHORT version, reserved;
    ULONG count;
    Attribute* attributes;
};

static bool same(UNICODE_STRING s, const wchar_t* expected) {
    return s.Length == wcslen(expected) * sizeof(wchar_t) && !wmemcmp(s.Buffer, expected, s.Length / sizeof(wchar_t));
}

static bool valid(const Info& info, bool packaged) {
    if (info.version != 1 || info.count != (packaged ? 2u : 0u)) return false;
    if (!packaged) return true;
    for (ULONG i = 0; i < info.count; ++i) {
        const Attribute& a = info.attributes[i];
        if (same(a.name, L"WIN://SYSAPPID"))
            return a.type == 3 && a.count == 3 && same(a.strings[0], L"PocketNT.Sample_1.0.0.0_neutral__abcdefghijklm") &&
                   same(a.strings[1], L"App") && same(a.strings[2], L"PocketNT.Sample_abcdefghijklm");
    }
    return false;
}

static bool missing(Attributes attributes, HANDLE token, const wchar_t* name, void* buf, ULONG len) {
    USHORT bytes = static_cast<USHORT>(wcslen(name) * sizeof(wchar_t));
    UNICODE_STRING attr{bytes, USHORT(bytes + sizeof(wchar_t)), const_cast<PWSTR>(name)};
    ULONG used = 0xdeadbeef;
    return attributes(token, &attr, 1, buf, len, &used) == LONG(0xc0000225);
}

static const wchar_t package[] = L"PocketNT.Sample_1.0.0.0_neutral__abcdefghijklm";

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "child")) return 0;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    auto query = reinterpret_cast<Query>(GetProcAddress(nt, "NtQueryInformationToken"));
    auto attributes = reinterpret_cast<Attributes>(GetProcAddress(nt, "NtQuerySecurityAttributesToken"));
    HANDLE token;
    if (!query || !attributes || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token)) return 1;
    alignas(Info) unsigned char data[1024]{};
    ULONG size = 0, used = 0;
    bool packaged = argc > 1;
    LONG s = query(token, 39, nullptr, 0, &size);
    bool ok = s == LONG(0xc0000023) && size >= sizeof(Info) && size <= sizeof data;
    ok = ok && !query(token, 39, data, size, &used) && size == used && valid(*reinterpret_cast<Info*>(data), packaged);
    printf("security attributes %s\n", ok ? "ok" : "failed");
    memset(data, 0, sizeof data);
    s = attributes(token, nullptr, 0, data, sizeof data, &used);
    // (WOW64 says another number to a 32-bit program, that of its own form.)
    ok = !s && (used == size || sizeof(void*) == 4) && valid(*reinterpret_cast<Info*>(data), packaged);
    printf("all attributes %s\n", ok ? "ok" : "failed");
    if (!ok) printf("  %08lx, %lu bytes and not %lu\n", s, used, size);
    ok = missing(attributes, token, L"WP://SKUID", nullptr, 0) &&
         missing(attributes, token, L"XBOX://LI", nullptr, 0) &&
         missing(attributes, token, L"WIN://NONEXISTENT", nullptr, 0) &&
         missing(attributes, token, L"WIN://NOALLAPPPKG", data, 108);
    if (!packaged)
        ok = ok && missing(attributes, token, L"WIN://SYSAPPID", nullptr, 0) &&
             missing(attributes, token, L"WIN://PKG", data, 108);
    printf("missing attributes %s\n", ok ? "ok" : "failed");
    using Policy = LONG (WINAPI*)(HANDLE, ULONG*);
    auto windowing = reinterpret_cast<Policy>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "AppPolicyGetWindowingModel"));
    auto clr = reinterpret_cast<Policy>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "AppPolicyGetClrCompat"));
    ULONG wm = 0, cc = 0;
    ok = windowing && clr && !windowing(token, &wm) && !clr(token, &cc) &&
         wm == 2u && cc == (packaged ? 3u : 1u);
    printf("app policy %s\n", ok ? "ok" : "failed");
    HANDLE duplicate;
    if (!DuplicateToken(token, SecurityImpersonation, &duplicate)) return 1;
    memset(data, 0, sizeof data);
    ok = !query(duplicate, 39, data, sizeof data, &used) && valid(*reinterpret_cast<Info*>(data), packaged);
    printf("duplicate %s\n", ok ? "ok" : "failed");
    CloseHandle(duplicate);
    CloseHandle(token);

    // An explicit process handle takes the token path even for the calling process.
    using FullName = LONG (WINAPI*)(HANDLE, UINT32*, WCHAR*);
    auto full = reinterpret_cast<FullName>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetPackageFullName"));
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    WCHAR name[256]{};
    UINT32 length = 256;
    if (!process || !full) return 1;
    LONG result = full(process, &length, name);
    ok = packaged ? !result && !wcscmp(name, package) : result == 15700;
    printf("process package %s\n", ok ? "ok" : "failed");
    CloseHandle(process);

    // Query a child with the opposite identity before it can exit.
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    wchar_t plain[] = L"C:\\t\\packageid.exe child";
    wchar_t nested[] = L"C:\\t\\WindowsApps\\PocketNT.Sample_1.0.0.0_neutral__abcdefghijklm\\packageid.exe child";
    if (!CreateProcessW(nullptr, packaged ? plain : nested, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
        return 1;
    length = 256;
    result = full(pi.hProcess, &length, name);
    ok = packaged ? result == 15700 : !result && !wcscmp(name, package);
    printf("child package %s\n", ok ? "ok" : "failed");
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}
