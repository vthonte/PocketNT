// Guard pages that a program puts into its own stack, above the TEB's stack limit, as _resetstkoflw and Java do: the stack goes on from
// there as from the first one, or has come to its end. Only another thread gets an exception for the guard page itself.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <malloc.h>
static volatile DWORD g_code;
static LONG CALLBACK handler(EXCEPTION_POINTERS* e) {
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code != STATUS_GUARD_PAGE_VIOLATION && code != STATUS_STACK_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;
    g_code = code;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static char* low() {
    MEMORY_BASIC_INFORMATION m;
    VirtualQuery(&m, &m, sizeof m);
    return (char*)m.AllocationBase;
}
static char* limit() { return (char*)((NT_TIB*)NtCurrentTeb())->StackLimit; }
static DWORD protection(char* p) {
    MEMORY_BASIC_INFORMATION m;
    return VirtualQuery(p, &m, sizeof m) && m.State == MEM_COMMIT ? m.Protect : 0;
}
static DWORD touch(char* p) {
    g_code = 0;
    *(volatile char*)p = 1;
    return g_code;
}
static DWORD WINAPI other(void* p) { return touch((char*)p); }
__attribute__((noinline)) static int deep(int n) {
    volatile char room[2000];
    room[0] = (char)n;
    return n ? deep(n - 1) + room[0] - (char)n + 1 : 0;
}
static DWORD WINAPI middle(void*) {
    char* p = low() + 0x40000;
    DWORD old;
    VirtualAlloc(p - 0x4000, 0x5000, MEM_COMMIT, PAGE_READWRITE);
    memset(p - 0x4000, 7, 0x5000);
    VirtualProtect(p, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old);
    DWORD code = touch(p);
    printf("in the middle: %lx, the limit is there %d, below", code, limit() == p);
    for (int i = 1; i <= 4; ++i) printf(" %lx", protection(p - i * 0x1000));
    code = touch(p - 0x1000 + 1);
    printf(", and on: %lx, what was there %d\n", code, p[-0x1000] == 7 && p[0xfff] == 7);
    return 0;
}
static DWORD WINAPI end(void*) {
    for (int at = 0x5000; at >= 0x2000; at -= 0x1000) {
        char* p = low() + at;
        DWORD old;
        VirtualAlloc(p, 0x1000, MEM_COMMIT, PAGE_READWRITE);
        VirtualProtect(p, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old);
        const DWORD code = touch(p);
        printf("%x bytes from the end: %lx\n", at, code);
    }
    return 0;
}
static DWORD WINAPI reset(void*) {
    const int first = _resetstkoflw();
    g_code = 0;
    const int n = deep(150);
    printf("_resetstkoflw %d, then calls %d deep: %lx\n", first != 0, n, g_code);
    return 0;
}
static DWORD WINAPI of_another(void*) {
    char* p = low() + 0x40000;
    DWORD old, code = 0;
    VirtualAlloc(p, 0x1000, MEM_COMMIT, PAGE_READWRITE);
    VirtualProtect(p, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old);
    HANDLE t = CreateThread(0, 0, other, p, 0, 0);
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    printf("in the stack of another thread: %lx\n", code);
    return 0;
}
int main() {
    AddVectoredExceptionHandler(1, handler);
    LPTHREAD_START_ROUTINE all[] = {middle, end, reset, of_another};
    for (LPTHREAD_START_ROUTINE f : all) {
        HANDLE t = CreateThread(0, 1 << 20, f, 0, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
    }
}
