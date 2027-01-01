// Files with the names of Windows' DLLs beside a program: of those that are known DLLs, or that these need, Windows takes its own,
// whatever the file is, and of the others the one beside the program, unless it is for another processor.
#include <windows.h>
#include <cstdio>
#include <cstring>
int main(int argc, char** argv) {
    static const char* const all[] = {"msvcrt.dll", "setupapi.dll", "win32u.dll", "version.dll", "winmm.dll", "cfgmgr32.dll"};
    char self[MAX_PATH], path[MAX_PATH];
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    if (argc > 1) {
        SetErrorMode(SEM_FAILCRITICALERRORS);
        for (auto name : all) {
            HMODULE m = LoadLibraryA(name);
            path[0] = 0;
            if (m) GetModuleFileNameA(m, path, MAX_PATH);
            printf("%s: %s, error %lu\n", name, !m ? "none" : strstr(path, "\\t\\known") ? "beside the program" : "Windows' own", m ? 0 : GetLastError());
        }
        return 0;
    }
    CreateDirectoryA("C:\\t\\known", nullptr);
    CopyFileA(self, "C:\\t\\known\\it.exe", FALSE);
    for (auto name : all) {
        sprintf(path, "C:\\t\\known\\%s", name);
        HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD n;
        WriteFile(f, "no DLL at all", 13, &n, nullptr);
        CloseHandle(f);
    }
    const bool wide = sizeof(void*) == 8;
    CopyFileA(wide ? "C:\\Windows\\System32\\winmm.dll" : "C:\\Windows\\SysWOW64\\winmm.dll", "C:\\t\\known\\winmm.dll", FALSE);
    void* old = nullptr;
    if (!wide) Wow64DisableWow64FsRedirection(&old);
    CopyFileA(wide ? "C:\\Windows\\SysWOW64\\cfgmgr32.dll" : "C:\\Windows\\System32\\cfgmgr32.dll", "C:\\t\\known\\cfgmgr32.dll", FALSE);
    if (!wide) Wow64RevertWow64FsRedirection(old);
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi;
    char line[] = "C:\\t\\known\\it.exe x";
    if (!CreateProcessA(nullptr, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) return printf("no child, error %lu\n", GetLastError());
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    for (auto name : all) sprintf(path, "C:\\t\\known\\%s", name), DeleteFileA(path);
    DeleteFileA("C:\\t\\known\\it.exe"), RemoveDirectoryA("C:\\t\\known");
}
