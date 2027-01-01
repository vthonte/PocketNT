// Windows' first setup is over, and programs that ask hear so. Edge's updater looks for updates each minute until then.
#include <windows.h>
#include <stdio.h>

static void CALLBACK tell(void* event) { SetEvent(event); }

int main() {
    const HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
    const auto complete = reinterpret_cast<BOOL(WINAPI*)(BOOL*)>(GetProcAddress(kernel32, "OOBEComplete"));
    const auto wait = reinterpret_cast<BOOL(WINAPI*)(void(CALLBACK*)(void*), void*, void**)>(GetProcAddress(kernel32, "RegisterWaitUntilOOBECompleted"));
    BOOL is = FALSE;
    const BOOL asked = complete(&is);
    printf("asked: %d, complete: %d\n", asked, is);
    // Who would wait for it now is refused (ERROR_INVALID_STATE), and not told.
    HANDLE told = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    void* registration = nullptr;
    SetLastError(0);
    const BOOL waits = wait(tell, told, &registration);
    printf("waits: %d, error %lu, told: %d\n", waits, GetLastError(), WaitForSingleObject(told, 1000) == WAIT_OBJECT_0);
}
