// Signals between threads and processes while many other threads wait for something else: none is lost, whoever waits longest has the
// first, and they take no longer than without the others.
#include <windows.h>
#include <stdio.h>

static HANDLE run(DWORD(WINAPI* p)(void*), void* a) { return CreateThread(nullptr, 65536, p, a, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr); }
static double now() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return 1e3 * t.QuadPart / f.QuadPart;
}

// Two pass a ball. Each signal is for one, who may not be waiting yet, and how they wait is another each time.
static const int kPasses = 4000;
struct Ball {
    HANDLE to[2], never, semaphore[2], mutex;
    volatile LONG lost;
};
static bool wait(Ball& b, int me, int how) {
    HANDLE any[] = {b.never, b.to[me], b.semaphore[me]}, both[] = {b.to[me], b.mutex};
    MSG m;
    DWORD r;
    switch (how % 5) {
        case 0: r = WaitForSingleObject(b.to[me], 5000); break;
        case 1: r = WaitForMultipleObjects(3, any, FALSE, 5000); break;
        case 2:
            r = WaitForMultipleObjects(2, both, TRUE, 5000);
            if (r < 2) ReleaseMutex(b.mutex);
            break;
        case 3:
            r = MsgWaitForMultipleObjects(3, any, FALSE, 5000, QS_ALLINPUT);
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {}
            break;
        default: r = WaitForSingleObjectEx(b.to[me], 5000, TRUE);
    }
    return r < 3;
}
static DWORD WINAPI idler(void* h) { return WaitForSingleObject(h, INFINITE); }
template <int me>
static DWORD WINAPI player(void* a) {
    Ball& b = *(Ball*)a;
    for (int i = 0; i < kPasses; ++i) {
        if (!wait(b, me, i)) return InterlockedIncrement(&b.lost), 0;
        if (i % 10 == 5) SignalObjectAndWait(b.to[!me], b.never, 0, FALSE);
        else SetEvent(b.to[!me]);
    }
    return 0;
}

// Many wait for the same semaphore, and for an event that all of them see.
static HANDLE g_many, g_all;
static volatile LONG g_taken, g_seen;
static DWORD WINAPI taker(void*) {
    HANDLE h[] = {g_all, g_many};
    for (;;) {
        DWORD r = WaitForMultipleObjects(2, h, FALSE, 5000);
        if (r != 1) return r == 0 ? InterlockedIncrement(&g_seen) : 0;
        InterlockedIncrement(&g_taken);
    }
}

static HANDLE g_one;
static volatile LONG g_place, g_order[8];
static DWORD WINAPI queued(void* n) {
    WaitForSingleObject(g_one, 5000);
    g_order[InterlockedIncrement(&g_place) - 1] = (LONG)(INT_PTR)n;
    return 0;
}

// The best of some turns: how long it takes to signal an event that nobody waits for.
static double signals() {
    HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    double best = 1e9;
    for (int k = 0; k < 10; ++k) {
        const double start = now();
        for (int i = 0; i < 2000; ++i) SetEvent(e);
        const double took = now() - start;
        if (took < best) best = took;
    }
    CloseHandle(e);
    return best / 2;  // microseconds each
}

int main(int n, char** a) {
    if (n > 1) {  // the other process: answers each signal
        HANDLE in = OpenEventW(SYNCHRONIZE, FALSE, L"signals-in"), out = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"signals-out");
        for (int i = 0; i < 1000; ++i) {
            if (WaitForSingleObject(in, 5000)) return 1;
            SetEvent(out);
        }
        return 0;
    }
    const double before = signals();
    HANDLE idle = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    for (int i = 0; i < 300; ++i) CloseHandle(run(idler, idle));
    Sleep(300);
    const double after = signals();
    const bool quick = after < before * 2 || after < 4;  // looking through all of them took 6 us and more
    printf("300 threads wait for something else: signals as quick as before: %s\n", quick ? "yes" : "NO");
    if (!quick || GetEnvironmentVariableW(L"SIGNALS_TIMES", nullptr, 0)) printf("  %.2f us, then %.2f us\n", before, after);

    static Ball balls[4];
    HANDLE t[8];
    LONG lost = 0;
    for (int i = 0; i < 4; ++i) {
        Ball& b = balls[i];
        for (int k = 0; k < 2; ++k) b.to[k] = CreateEventW(nullptr, FALSE, FALSE, nullptr), b.semaphore[k] = CreateSemaphoreW(nullptr, 0, 9, nullptr);
        b.never = CreateEventW(nullptr, TRUE, FALSE, nullptr), b.mutex = CreateMutexW(nullptr, FALSE, nullptr);
        t[2 * i] = run(player<0>, &b), t[2 * i + 1] = run(player<1>, &b);
        SetEvent(b.to[0]);
    }
    const bool ended = WaitForMultipleObjects(8, t, TRUE, 60000) != WAIT_TIMEOUT;
    for (Ball& b : balls) lost += b.lost;
    printf("eight threads signal each other: ended %d, lost %ld\n", ended, lost);

    g_many = CreateSemaphoreW(nullptr, 0, 100000, nullptr), g_all = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE takers[20];
    for (HANDLE& h : takers) h = run(taker, nullptr);
    for (int i = 0; i < 5000; ++i) ReleaseSemaphore(g_many, 1 + i % 3, nullptr);
    for (int i = 0; i < 500 && g_taken < 9999; ++i) Sleep(10);
    SetEvent(g_all);
    WaitForMultipleObjects(20, takers, TRUE, 6000);
    printf("20 threads and a semaphore: %ld of 9999 taken, %ld saw the event for all\n", g_taken, g_seen);

    g_one = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    for (INT_PTR i = 0; i < 5; ++i) t[i] = run(queued, (void*)i), Sleep(50);
    for (int i = 0; i < 5; ++i) {
        SetEvent(g_one);
        for (int k = 0; k < 300 && g_place <= i; ++k) Sleep(10);
    }
    printf("who waits longest is first:");
    for (int i = 0; i < 5; ++i) printf(" %ld", g_order[i]);

    HANDLE in = CreateEventW(nullptr, FALSE, FALSE, L"signals-in"), out = CreateEventW(nullptr, FALSE, FALSE, L"signals-out");
    char line[MAX_PATH + 8];
    snprintf(line, sizeof line, "\"%s\" x", a[0]);
    STARTUPINFOA si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    CreateProcessA(nullptr, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    int i = 0;
    for (; i < 1000; ++i) {
        SetEvent(in);
        if (WaitForSingleObject(out, 5000)) break;
    }
    printf("\nanother process: %d of 1000 answers\n", i);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
}
