// The performance counter: it runs as fast as it says, never goes back, on any thread, and the precise times that
// Windows works out from it agree with the others. A sleep without end does not end by itself. With an argument: how
// long asking takes, too.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <realtimeapiset.h>
#include <stdio.h>

static LONGLONG counter() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
static LONGLONG file_time(void(WINAPI* get)(FILETIME*)) {
    FILETIME t;
    get(&t);
    return LONGLONG(t.dwHighDateTime) << 32 | t.dwLowDateTime;
}

static volatile LONGLONG g_last;
static volatile LONG g_back;
static DWORD WINAPI watch(void*) {
    for (int i = 0; i < 20000; ++i) {
        LONGLONG before = InterlockedCompareExchange64(&g_last, 0, 0), now = counter();
        if (now < before) InterlockedIncrement(&g_back);
        InterlockedCompareExchange64(&g_last, now, before);
    }
    return 0;
}

static volatile LONG g_woke;
static DWORD WINAPI sleeper(void*) {
    SleepEx(INFINITE, TRUE);  // .NET's thread for timers does this in a loop
    InterlockedIncrement(&g_woke);
    return 0;
}

static volatile LONG calls;
static void CALLBACK called(ULONG_PTR n) { InterlockedExchangeAdd(&calls, LONG(n)); }

int main(int argc, char**) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    LONGLONG c0 = counter(), s0 = file_time(GetSystemTimePreciseAsFileTime);
    ULONGLONG t0 = GetTickCount64(), i0, i1, i2;
    QueryInterruptTimePrecise(&i0);
    Sleep(1000);
    LONGLONG c1 = counter(), s1 = file_time(GetSystemTimePreciseAsFileTime);
    ULONGLONG t1 = GetTickCount64();
    QueryInterruptTimePrecise(&i1);
    QueryInterruptTime(&i2);
    double c = double(c1 - c0) / f.QuadPart, s = double(s1 - s0) / 1e7, i = double(i1 - i0) / 1e7, t = double(t1 - t0) / 1e3;
    auto near_to = [](double a, double b, double by) { return a > b - by && a < b + by; };
    printf("a second is %s\n", c >= 0.98 && c < 3 ? "a second" : "wrong");
    printf("system time %s, interrupt time %s, ticks %s\n", near_to(s, c, 0.03) ? "agrees" : "differs", near_to(i, c, 0.03) ? "agrees" : "differs",
           near_to(t, c, 0.06) ? "agree" : "differ");
    printf("precise and coarse: %s, %s\n", near_to(double(file_time(GetSystemTimePreciseAsFileTime) - file_time(GetSystemTimeAsFileTime)) / 1e7, 0, 0.1) ? "near" : "apart",
           near_to((double(i1) - double(i2)) / 1e7, 0, 0.1) ? "near" : "apart");
    HANDLE h[4];
    for (auto& x : h) x = CreateThread(nullptr, 0, watch, nullptr, 0, nullptr);
    WaitForMultipleObjects(4, h, TRUE, INFINITE);
    printf("went back %ld times\n", g_back);
    HANDLE z = CreateThread(nullptr, 0, sleeper, nullptr, 0, nullptr);
    Sleep(300);
    printf("a sleep without end %s", g_woke ? "ended" : "lasts");
    QueueUserAPC(called, z, 0);
    printf(", and %s\n", WaitForSingleObject(z, 5000) == WAIT_OBJECT_0 ? "is woken by a call" : "cannot be woken");
    QueueUserAPC(called, GetCurrentThread(), 1);
    SleepEx(0, FALSE);
    bool deferred = calls == 0;
    DWORD result = SleepEx(0, TRUE);
    printf("a zero sleep %s\n", deferred && result == WAIT_IO_COMPLETION && calls == 1 ? "runs a call only when alertable" : "failed");
    if (argc > 1) {
        c0 = counter();
        for (int k = 0; k < 100000; ++k) counter();
        c1 = counter();
        printf("frequency %lld, %.0f ns each; %f %f %f %f\n", f.QuadPart, double(c1 - c0) / f.QuadPart * 1e4, c, s, i, t);
    }
}
