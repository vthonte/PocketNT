// A file is the same one by its name and by its handle: its volume's number is, too, wherever it is asked for.
#include <windows.h>
#include <stdio.h>

int main() {
    const wchar_t* name = L"C:\\t\\sameserial.txt";
    HANDLE h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 7, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD serial = 0;
    GetVolumeInformationW(L"C:\\", nullptr, 0, &serial, nullptr, nullptr, nullptr, 0);
    BY_HANDLE_FILE_INFORMATION by{};
    GetFileInformationByHandle(h, &by);
    printf("by handle: %d\n", by.dwVolumeSerialNumber == serial);
    FILE_ID_INFO id{};
    const BOOL ok = GetFileInformationByHandleEx(h, FileIdInfo, &id, sizeof id);
    printf("the long number: %d, %d\n", ok, DWORD(id.VolumeSerialNumber) == serial);
    // Since Windows 11 24H2. FILE_STAT_BASIC_INFORMATION: the volume is at 80, the file's number at 0.
    BYTE stat[0x68]{};
    using ByName = BOOL(WINAPI*)(PCWSTR, int, void*, ULONG);
    const auto by_name = reinterpret_cast<ByName>(GetProcAddress(GetModuleHandleW(L"kernelbase"), "GetFileInformationByName"));
    const BOOL named = by_name && by_name(name, 3, stat, sizeof stat);
    printf("by name: %d, %d, the file: %d\n", named, *reinterpret_cast<DWORD*>(stat + 80) == serial, *reinterpret_cast<DWORD*>(stat) == by.nFileIndexLow);
    CloseHandle(h);
    DeleteFileW(name);
}
