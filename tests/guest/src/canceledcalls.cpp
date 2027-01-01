// Asynchronous remote procedure calls that are canceled: before the server looks, while it works, and when the answer is just there.
// Every one of them ends, and afterwards there are as few threads as before: none was left waiting for a message that had gone.
//   canceledcalls
#include <windows.h>
#include <rpc.h>
#include <rpcasync.h>
#include <rpcndr.h>
#include <tlhelp32.h>

#include <cstdio>

extern "C" RPC_STATUS WINAPI I_RpcAsyncSetHandle(RPC_MESSAGE*, RPC_ASYNC_STATE*);

static void __RPC_STUB work(RPC_MESSAGE* m) {
    static LONG count;
    const LONG n = InterlockedIncrement(&count);
    if (n % 3) Sleep(n % 3);
    m->BufferLength = 0;
    I_RpcGetBuffer(m);
}
static RPC_DISPATCH_FUNCTION g_calls[] = {work, nullptr};
static RPC_DISPATCH_TABLE g_table = {1, g_calls, 0};
#define WHAT {{0x3f0c7a53, 0x1d7e, 0x4c55, {0x8a, 0x21, 1, 2, 3, 4, 5, 6}}, {1, 0}}, {{0x8a885d04, 0x1ceb, 0x11c9, {0x9f, 0xe8, 8, 0, 0x2b, 0x10, 0x48, 0x60}}, {2, 0}}
static RPC_SERVER_INTERFACE g_server = {sizeof g_server, WHAT, &g_table, 0, nullptr, nullptr, nullptr, 0};
static RPC_CLIENT_INTERFACE g_client = {sizeof g_client, WHAT, nullptr, 0, nullptr, 0, nullptr, 0};

static RPC_BINDING_HANDLE g_binding;
static LONG g_answered, g_canceled, g_other, g_never;

static void spin(unsigned us) {
    LARGE_INTEGER f, from, now;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&from);
    do QueryPerformanceCounter(&now);
    while ((now.QuadPart - from.QuadPart) * 1000000 / f.QuadPart < us);
}

static void call(HANDLE done, unsigned us, bool abort) {
    RPC_MESSAGE m{};
    RPC_ASYNC_STATE state;
    RpcAsyncInitializeHandle(&state, sizeof state);
    state.NotificationType = RpcNotificationTypeEvent;
    state.u.hEvent = done;
    m.Handle = g_binding;
    m.DataRepresentation = 0x10;
    m.RpcInterfaceInformation = &g_client;
    m.ProcNum = RPC_FLAGS_VALID_BIT;  // a 32-bit program's flags count only with it
    m.RpcFlags = RPC_BUFFER_ASYNC;
    RPC_STATUS s = I_RpcGetBuffer(&m);
    if (!s) s = I_RpcAsyncSetHandle(&m, &state);
    if (!s) s = I_RpcSend(&m);
    if (s) {
        InterlockedIncrement(&g_other);
        return;
    }
    spin(us);
    const RPC_STATUS back = RpcAsyncCancelCall(&state, abort);
    if (WaitForSingleObject(done, 10000)) {
        InterlockedIncrement(&g_never);
        printf("a call never ends (after %u us, abort %d: %ld, now %ld)\n", us, abort, back, RpcAsyncGetCallStatus(&state));
        ExitProcess(1);
    }
    s = I_RpcReceive(&m, 0);
    if (!s) I_RpcFreeBuffer(&m);
    InterlockedIncrement(!s ? &g_answered : s == RPC_S_CALL_CANCELLED ? &g_canceled : &g_other);
    if (s && s != RPC_S_CALL_CANCELLED) fprintf(stderr, "error %ld\n", s);
}

static DWORD WINAPI client(void* which) {
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    for (unsigned i = 0; i < 400; i++) call(done, (i * 37 + 11 * static_cast<unsigned>(reinterpret_cast<UINT_PTR>(which))) % 3000, i % 4 != 0);
    CloseHandle(done);
    return 0;
}

static void calls() {
    HANDLE t[4];
    for (int i = 0; i < 4; i++) t[i] = CreateThread(nullptr, 0, client, reinterpret_cast<void*>(static_cast<UINT_PTR>(i)), 0, nullptr);
    WaitForMultipleObjects(4, t, TRUE, 60000);
    for (HANDLE h : t) CloseHandle(h);
    Sleep(300);
}

static int threads() {
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 e{sizeof e};
    int n = 0;
    for (BOOL more = Thread32First(all, &e); more; more = Thread32Next(all, &e)) n += e.th32OwnerProcessID == GetCurrentProcessId();
    CloseHandle(all);
    return n;
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    char name[40], address[80];
    wsprintfA(name, "canceledcalls-%lu", GetCurrentProcessId());
    wsprintfA(address, "ncalrpc:[%s]", name);
    RPC_STATUS s = RpcServerUseProtseqEpA(reinterpret_cast<RPC_CSTR>(const_cast<char*>("ncalrpc")), 10, reinterpret_cast<RPC_CSTR>(name), nullptr);
    if (!s) s = RpcServerRegisterIf(&g_server, nullptr, nullptr);
    if (!s) s = RpcServerListen(1, 100, TRUE);
    if (!s) s = RpcBindingFromStringBindingA(reinterpret_cast<RPC_CSTR>(address), &g_binding);
    printf("a server: %ld\n", s);
    calls();
    const int before = threads();
    calls();
    calls();
    const int after = threads();
    fprintf(stderr, "answered %ld, canceled %ld, threads %d, then %d\n", g_answered, g_canceled, before, after);
    printf("%ld calls ended, %ld with another error\n", g_answered + g_canceled + g_other, g_other);
    printf("canceled: %s, answered all the same: %s\n", g_canceled ? "some" : "none", g_answered ? "some" : "none");
    printf("threads: %s\n", after <= before + 4 ? "no more than before" : "more and more");
    ExitProcess(0);
}
