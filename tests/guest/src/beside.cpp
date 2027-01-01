// A program without a manifest in it takes the file next to it: what that says of Windows' versions, and the directory with DLLs that it
// names (an assembly of its own), where it finds one by its name alone.
#define _WIN32_WINNT 0x0A00
#include <windows.h>

#include <cstdio>

int main() {
    char room[4096];
    SIZE_T n = 0;
    const BOOL ok = QueryActCtxW(0, nullptr, nullptr, CompatibilityInformationInActivationContext, room, sizeof room, &n);
    printf("versions: %d %lu\n", ok, ok ? *reinterpret_cast<DWORD*>(room) : 0);
    HMODULE h = LoadLibraryW(L"pntown.dll");
    char path[MAX_PATH] = "";
    if (h) GetModuleFileNameA(h, path, MAX_PATH);
    printf("its DLL: %s\n", path);
}
