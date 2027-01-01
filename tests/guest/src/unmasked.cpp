// What a thread starts with for floating point: no exception of it is wanted. Programs with a C library of their own look at MXCSR
// when a logarithm of 0 is asked for, and end if it says otherwise. In ARM64 programs the hardware's register says it.
#include <windows.h>

#include <cmath>
#include <cstdio>
#if defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>
static bool masked() { return (_mm_getcsr() & 0x1F80) == 0x1F80; }
#else
static bool masked() {
    unsigned long long v;
    __asm__ volatile("mrs %0, fpcr" : "=r"(v));
    return !(v & 0x9F00);
}
#endif

static void say(const char* where) {
    printf("%s: %s\n", where, masked() ? "none wanted" : "WANTED");
    fflush(stdout);
}
static DWORD WINAPI thread(void*) {
    say("a thread");
    return 0;
}
static void CALLBACK call(ULONG_PTR) { say("a call to a thread"); }
static void CALLBACK work(PTP_CALLBACK_INSTANCE, void*, PTP_WORK) { say("a thread of the pool"); }

int main() {
    say("the first thread");
    HANDLE t = CreateThread(nullptr, 0, thread, nullptr, 0, nullptr);
    WaitForSingleObject(t, INFINITE);
    QueueUserAPC(call, GetCurrentThread(), 0);
    SleepEx(10, TRUE);
    PTP_WORK w = CreateThreadpoolWork(work, nullptr, nullptr);
    SubmitThreadpoolWork(w);
    WaitForThreadpoolWorkCallbacks(w, FALSE);
    volatile double zero = 0;
    printf("log10(0) = %f\n", log10(zero));
    say("after it");
}
