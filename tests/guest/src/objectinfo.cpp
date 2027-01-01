// GetUserObjectInformation as Windows answers it: with too little room it says how much is needed and which error that is.
// WebRTC asks for the name of the desktop that way before it captures the screen, and ends the program after any other error.
#include <windows.h>

#include <cstdio>
#include <initializer_list>

static void ask(const char* what, HANDLE h, int index, DWORD room, bool buffer = true) {
    BYTE b[256];
    for (BYTE& x : b) x = 0xAA;
    DWORD needed = 0x7777;
    SetLastError(55);
    const BOOL ok = GetUserObjectInformationW(h, index, buffer ? b : nullptr, room, &needed);
    const DWORD error = GetLastError();
    int changed = 0;
    for (BYTE x : b) changed += x != 0xAA;
    printf("%s, %lu bytes: %d, error %lu, needed %lu, written %d\n", what, room, ok, error, needed, changed);
}

int main() {
    HDESK shown = GetThreadDesktop(GetCurrentThreadId()), made = CreateDesktopW(L"another", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    HWINSTA station = GetProcessWindowStation();
    ask("name", shown, UOI_NAME, 0, false);
    for (DWORD room : {4, 15, 16, 17}) ask("name", shown, UOI_NAME, room);
    ask("name without a buffer", shown, UOI_NAME, 256, false);
    ask("type", shown, UOI_TYPE, 0, false);
    ask("type", shown, UOI_TYPE, 256);
    ask("flags", shown, UOI_FLAGS, 11);
    ask("flags", shown, UOI_FLAGS, 12);
    ask("made, name", made, UOI_NAME, 0, false);
    ask("made, name", made, UOI_NAME, 256);
    ask("input", shown, UOI_IO, 0, false);
    ask("input", shown, UOI_IO, 4);
    ask("station, type", station, UOI_TYPE, 0, false);
    ask("station, input", station, UOI_IO, 4);
    BOOL gets = 9;
    GetUserObjectInformationW(made, UOI_IO, &gets, sizeof gets, nullptr);
    printf("one that is not shown gets input: %d\n", gets);
    WCHAR name[16] = {};
    HDESK input = OpenInputDesktop(0, FALSE, GENERIC_READ);
    GetUserObjectInformationW(input, UOI_NAME, name, sizeof name, nullptr);
    gets = 9;
    GetUserObjectInformationW(input, UOI_IO, &gets, sizeof gets, nullptr);
    printf("the one with the input: %ls %d\n", name, gets);
    CloseDesktop(made);
}
