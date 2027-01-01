// Messages between threads: what each way of sending waits for, and what comes back.
#include <windows.h>

#include <cstdio>
#include <cstdlib>

static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_USER) return static_cast<LRESULT>(wp + lp);
    if (msg == WM_USER + 1) return static_cast<LRESULT>(InSendMessageEx(nullptr));
    if (msg == WM_USER + 2) PostQuitMessage(0);
    if (msg == WM_USER + 3) {
        bool ok = ReplyMessage(11);
        WaitForSingleObject(reinterpret_cast<HANDLE>(wp), 5000);
        printf("replied: %d, now %u\n", ok, static_cast<unsigned>(InSendMessageEx(nullptr)));
        return 12;
    }
    if (msg == WM_USER + 4) {
        SetEvent(reinterpret_cast<HANDLE>(wp));
        Sleep(9000);
    }
    if (msg == WM_USER + 5) return Sleep(300), 7;
    return DefWindowProcW(w, msg, wp, lp);
}

static HWND make() {
    WNDCLASSW c = {};
    c.lpfnWndProc = window_proc;
    c.lpszClassName = L"messages";
    c.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&c);
    return CreateWindowW(L"messages", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, c.hInstance, nullptr);
}

static HWND g_other;
static DWORD WINAPI other_thread(void* ready) {
    g_other = make();
    SetEvent(ready);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    return 0;
}

static int g_calls;
static void CALLBACK answered(HWND w, UINT msg, ULONG_PTR data, LRESULT result) {
    ++g_calls;
    printf("callback: %s window, message %u, data %u, result %d\n", w == g_other ? "other" : "own", msg - WM_USER,
           static_cast<unsigned>(data), static_cast<int>(result));
}

// Settings that have changed are told to all windows, with a text, by programs that do not wait and may end right after.
static int g_told;
static LRESULT CALLBACK told_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SETTINGCHANGE && wp >= 700 && wp < 710) {
        printf("told %d: %ls\n", static_cast<int>(wp - 700), lp ? reinterpret_cast<const wchar_t*>(lp) : L"(nothing)");
        ++g_told;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
static void CALLBACK nothing(HWND, UINT, ULONG_PTR, LRESULT) {}

static int tell(HWND to) {
    const SIZE_T size = 0x10000;  // memory that the other program does not have
    void* p = VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    auto* wide = static_cast<wchar_t*>(p);
    auto* narrow = static_cast<char*>(p) + 0x1000;
    lstrcpyW(wide, L"Environment");
    lstrcpyA(narrow, "Policy");
    const LPARAM w = reinterpret_cast<LPARAM>(wide), n = reinterpret_cast<LPARAM>(narrow);
    SendNotifyMessageW(to, WM_SETTINGCHANGE, 700, w);
    SendNotifyMessageA(to, WM_SETTINGCHANGE, 701, n);
    SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 702, w);
    SendNotifyMessageA(HWND_BROADCAST, WM_SETTINGCHANGE, 703, n);
    SendMessageCallbackW(to, WM_SETTINGCHANGE, 704, w, nothing, 0);
    SendNotifyMessageW(to, WM_SETTINGCHANGE, 705, 0);
    SetLastError(0);
    const BOOL posted = PostMessageW(to, WM_SETTINGCHANGE, 706, w);
    return posted ? 1 : static_cast<int>(GetLastError());
}

static void listen() {
    WNDCLASSW c = {};
    c.lpfnWndProc = told_proc;
    c.lpszClassName = L"told";
    c.hInstance = GetModuleHandleW(nullptr);
    RegisterClassW(&c);
    HWND w = CreateWindowW(L"told", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr);
    wchar_t self[MAX_PATH], line[MAX_PATH + 40];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    wsprintfW(line, L"\"%s\" %u", self, static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(w)));
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    CreateProcessW(self, line, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
    WaitForSingleObject(pi.hProcess, 20000);  // it has ended before anything is read
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    for (int i = 0; i < 50 && g_told < 6; ++i) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(10);
    }
    printf("told %d times, posted: error %lu\n", g_told, code);
    DestroyWindow(w);
}

// The same by who waits for the answers, as .NET and installers do after a change of the environment.
static DWORD WINAPI waits(void*) {
    DWORD_PTR result = 0;
    const LPARAM text = reinterpret_cast<LPARAM>(L"Environment");
    const bool sent = SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 707, text, SMTO_NORMAL, 5000, &result) != 0;
    SendMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 708, text);
    return sent;
}
static void all_answer() {
    HWND w = CreateWindowW(L"told", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HANDLE t = CreateThread(nullptr, 0, waits, nullptr, 0, nullptr);
    while (MsgWaitForMultipleObjects(1, &t, FALSE, 20000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    }
    DWORD sent = 0;
    GetExitCodeThread(t, &sent);
    printf("all have answered: %lu\n", sent);
    CloseHandle(t);
    DestroyWindow(w);
}

// A window that destroys itself once more in its WM_DESTROY, as the pages of property sheets do: that call ends it.
static LRESULT CALLBACK again_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static int told = 0;
    if (msg == WM_DESTROY && ++told == 1) {
        const BOOL done = DestroyWindow(w);
        printf("destroyed by itself: %d\n", done);
    } else if (msg == WM_DESTROY) {
        printf("told again\n");
    } else if (msg == WM_NCDESTROY) {
        printf("the last message\n");
    }
    return DefWindowProcW(w, msg, wp, lp);
}
static void destroy_again() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = again_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"pnt again";
    RegisterClassW(&wc);
    HWND parent = CreateWindowW(L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    CreateWindowW(wc.lpszClassName, L"", WS_CHILD, 0, 0, 50, 50, parent, nullptr, wc.hInstance, nullptr);
    printf("its parent: %d\n", DestroyWindow(parent));
}

// Threads whose first call to user32 has a window's handle.
static DWORD WINAPI sends(void*) { return static_cast<DWORD>(SendMessageW(g_other, WM_USER, 10, 20)); }
static DWORD WINAPI times_out(void*) {
    DWORD_PTR result = 0;
    SendMessageTimeoutW(g_other, WM_USER, 11, 20, SMTO_NORMAL, 5000, &result);
    return static_cast<DWORD>(result);
}
static DWORD WINAPI no_limit(void*) {  // UI Automation sends so
    DWORD_PTR result = 0;
    SendMessageTimeoutW(g_other, WM_USER + 5, 0, 0, SMTO_NORMAL, 0, &result);
    return static_cast<DWORD>(result);
}
static DWORD WINAPI looks(void*) { return (GetWindowLongW(g_other, GWL_STYLE) != 0) + 2 * (IsWindow(g_other) != 0); }

static void fresh_threads() {
    printf("fresh threads:");
    static const LPTHREAD_START_ROUTINE all[] = {sends, times_out, no_limit, looks};
    for (LPTHREAD_START_ROUTINE f : all) {
        HANDLE t = CreateThread(nullptr, 0, f, nullptr, 0, nullptr);
        DWORD code = 0;
        WaitForSingleObject(t, 10000);
        GetExitCodeThread(t, &code);
        printf(" %lu", code);
    }
    printf("\n");
}

static int g_apc_ran;
static void CALLBACK apc_cb(ULONG_PTR v) { g_apc_ran = static_cast<int>(v); }
static void alertable_msgwait() {
    g_apc_ran = 0;
    QueueUserAPC(apc_cb, GetCurrentThread(), 42);
    DWORD r0 = MsgWaitForMultipleObjectsEx(0, nullptr, 500, QS_ALLINPUT, MWMO_ALERTABLE);
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE t = CreateThread(nullptr, 0, [](void* p) WINAPI -> DWORD {
        Sleep(20);
        SetEvent(reinterpret_cast<HANDLE>(p));
        return 0;
    }, ev, 0, nullptr);
    DWORD r1 = MsgWaitForMultipleObjectsEx(1, &ev, 2000, QS_ALLINPUT, 0);
    WaitForSingleObject(t, 2000);
    CloseHandle(t);
    CloseHandle(ev);
    printf("msgwait: apc %lu/%d, object %lu\n", r0, g_apc_ran, r1);
    // A message stays new for waits until somebody asks for messages.
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {}
    PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
    r0 = MsgWaitForMultipleObjects(0, nullptr, FALSE, 1000, QS_ALLINPUT);
    r1 = MsgWaitForMultipleObjects(0, nullptr, FALSE, 0, QS_ALLINPUT);
    PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
    const DWORD r2 = MsgWaitForMultipleObjects(0, nullptr, FALSE, 0, QS_ALLINPUT);
    const bool there = PeekMessageW(&m, nullptr, WM_APP, WM_APP, PM_REMOVE);
    printf("msgwait: new %lu, still %lu, seen %lu, there %d\n", r0, r1, r2, there);
}

// Work that other threads give a thread's DispatcherQueue, by a window that this has. None of it may be left.
template <typename... A> static HRESULT call(void* object, int n, A... a) {
    return (*static_cast<HRESULT(STDMETHODCALLTYPE***)(void*, A...)>(object))[n](object, a...);
}
struct Work : IUnknown {
    LONG given = 0, done = 0;
    HRESULT STDMETHODCALLTYPE QueryInterface(const GUID& id, void** out) override {
        const bool mine = id == __uuidof(IUnknown) || id == __uuidof(IAgileObject);
        return *out = mine ? this : nullptr, mine ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    virtual HRESULT STDMETHODCALLTYPE Invoke() { return ++done, S_OK; }
};
static Work g_work[3];
static void* g_queue;
static DWORD WINAPI gives(void* seed) {
    unsigned x = static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(seed));
    for (int i = 0; i < 1000; ++i) {
        x = x * 1103515245 + 12345;
        const int kind = (x >> 16) % 3;
        BOOLEAN taken;
        InterlockedIncrement(&g_work[kind].given);
        call(g_queue, 8 /*TryEnqueueWithPriority*/, 10 * kind - 10, &g_work[kind], &taken);
        Sleep((x >> 20) % 4);
    }
    return 0;
}
static void dispatcher_queue() {
    struct Options { DWORD size, thread, apartment; };
    HMODULE dll = LoadLibraryW(L"CoreMessaging.dll");
    auto create = reinterpret_cast<HRESULT(WINAPI*)(Options, void**)>(GetProcAddress(dll, "CreateDispatcherQueueController"));
    void* controller;
    if (FAILED(create({sizeof(Options), 2 /*this thread*/, 0}, &controller)) || FAILED(call(controller, 6 /*DispatcherQueue*/, &g_queue))) return;
    for (ULONG_PTR i = 0; i < 3; ++i) CloseHandle(CreateThread(nullptr, 0, gives, reinterpret_cast<void*>(i), 0, nullptr));
    ULONGLONG last = GetTickCount64();
    for (LONG done = 0; done < 3000 && GetTickCount64() - last < 3000;) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        const LONG now = g_work[0].done + g_work[1].done + g_work[2].done;
        if (now != done) done = now, last = GetTickCount64();
        else MsgWaitForMultipleObjectsEx(0, nullptr, 500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    printf("work for a queue that is left: low %ld, normal %ld, high %ld\n", g_work[0].given - g_work[0].done, g_work[1].given - g_work[1].done,
           g_work[2].given - g_work[2].done);
}

int main(int argc, char** argv) {
    if (argc > 1) return tell(reinterpret_cast<HWND>(static_cast<ULONG_PTR>(strtoul(argv[1], nullptr, 10))));
    HWND own = make();
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread = CreateThread(nullptr, 0, other_thread, ready, 0, nullptr);
    WaitForSingleObject(ready, INFINITE);

    printf("send: %d\n", static_cast<int>(SendMessageW(g_other, WM_USER, 2, 3)));
    printf("sent by another thread: %d\n", static_cast<int>(SendMessageW(g_other, WM_USER + 1, 0, 0)));

    HANDLE go = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    printf("answered early: %d\n", static_cast<int>(SendMessageW(g_other, WM_USER + 3, reinterpret_cast<WPARAM>(go), 0)));
    SetEvent(go);
    printf("and then: %d\n", static_cast<int>(SendMessageW(g_other, WM_USER, 1, 1)));

    SendMessageCallbackW(own, WM_USER, 4, 5, answered, 1);
    printf("own window: %d calls\n", g_calls);
    SendMessageCallbackW(g_other, WM_USER, 6, 7, answered, 2);
    SendMessageCallbackW(g_other, WM_USER + 1, 0, 0, answered, 3);
    Sleep(100);
    printf("before looking for messages: %d calls\n", g_calls);
    for (int i = 0; i < 100 && g_calls < 3; ++i) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(10);
    }
    printf("after: %d calls\n", g_calls);

    // A thread that does nothing but wait for messages is fine; one that never comes back is hung.
    DWORD_PTR result = 0;
    Sleep(5500);
    // Windows that do not answer get a ghost, unless the program asks for none (32-bit CEF programs do, #381).
    using DisableGhosts = ULONG_PTR(WINAPI*)();
    const auto disable = reinterpret_cast<DisableGhosts>(GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtUserDisableProcessWindowsGhosting"));
    printf("no ghosts: %d\n", disable && (disable() & 0xffffffff) == 1);
    printf("idle: %s\n", IsHungAppWindow(g_other) ? "hung" : "not hung");
    // Messages that are sent go before posted ones: wait until it is at work.
    PostMessageW(g_other, WM_USER + 4, reinterpret_cast<WPARAM>(go), 0);
    WaitForSingleObject(go, 5000);
    const ULONGLONG start = GetTickCount64();
    const LRESULT sent = SendMessageTimeoutW(g_other, WM_USER, 1, 1, SMTO_ABORTIFHUNG, 60000, &result);
    const DWORD error = sent ? 0 : GetLastError();
    const ULONGLONG took = GetTickCount64() - start;
    printf("busy: %s, sent %d, error %lu, %s\n", IsHungAppWindow(g_other) ? "hung" : "not hung", static_cast<int>(sent), error,
           took > 4000 && took < 8000 ? "given up in time" : "at the wrong time");
    printf("later: %d", static_cast<int>(SendMessageW(g_other, WM_USER, 2, 2)));
    printf(", %s\n", IsHungAppWindow(g_other) ? "hung" : "not hung");

    fresh_threads();
    PostMessageW(g_other, WM_USER + 2, 0, 0);
    printf("thread ended: %s\n", WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0 ? "yes" : "no");
    destroy_again();
    alertable_msgwait();
    dispatcher_queue();
    fflush(stdout);
    listen();
    all_answer();
}
