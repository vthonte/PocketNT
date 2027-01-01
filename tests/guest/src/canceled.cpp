// What becomes of a message that is canceled: where it is found afterwards, who hears of it, and what a thread gets that comes for a
// message and finds none. rpcrt4 cancels its asynchronous calls so, and its threads have the messages announced at a completion port.
// Then it tells the server by a message that it has reserved before not to wait for the call: what reserves do is here too.
//   canceled
#include <windows.h>
#include <winternl.h>

#include <cstdio>
#include <initializer_list>

struct Message {  // with 64 bits for everyone: LONG_MESSAGE
    USHORT data, total, type, offset;
    ULONG64 pid, tid;
    ULONG id, callback;
    ULONG64 view;
    char text[24];
};
struct Context {
    ULONG allocated = 0x20000000, valid = 0x20000000;
    ULONG_PTR port = 0, message = 0;
    ULONG sequence = 0, id = 0, callback = 0;
};
struct PortAttributes {
    ULONG flags = 0;
    SECURITY_QUALITY_OF_SERVICE qos{sizeof(SECURITY_QUALITY_OF_SERVICE), SecurityImpersonation, 0, 0};
    SIZE_T max_message = 0x100, room[5] = {};
    ULONG types = 0;
#ifdef _WIN64
    ULONG reserved = 0;
#endif
};
extern "C" {
NTSTATUS NTAPI NtAlpcCreatePort(HANDLE*, OBJECT_ATTRIBUTES*, PortAttributes*);
NTSTATUS NTAPI NtAlpcConnectPort(HANDLE*, UNICODE_STRING*, OBJECT_ATTRIBUTES*, PortAttributes*, ULONG, void*, Message*, SIZE_T*, void*, void*, LARGE_INTEGER*);
NTSTATUS NTAPI NtAlpcAcceptConnectPort(HANDLE*, HANDLE, ULONG, OBJECT_ATTRIBUTES*, PortAttributes*, void*, Message*, void*, BOOLEAN);
NTSTATUS NTAPI NtAlpcSendWaitReceivePort(HANDLE, ULONG, Message*, void*, Message*, SIZE_T*, Context*, LARGE_INTEGER*);
NTSTATUS NTAPI NtAlpcCancelMessage(HANDLE, ULONG, void*);
NTSTATUS NTAPI NtAlpcSetInformation(HANDLE, ULONG, void*, ULONG);
NTSTATUS NTAPI NtAlpcCreateResourceReserve(HANDLE, ULONG, SIZE_T, HANDLE*);
NTSTATUS NTAPI NtAlpcDeleteResourceReserve(HANDLE, ULONG, HANDLE);
}
#ifdef _WIN64
constexpr ULONG MARKS = 0;
#else
constexpr ULONG MARKS = 0xC0000000;  // a 32-bit program's call, with such a message
#endif
constexpr ULONG LAST = 0x10000, SYNC = 0x20000;
constexpr ULONG TRY = 1, TELL = 2, CHECK = 8;

static UNICODE_STRING g_name;
static HANDLE g_server, g_client, g_arrivals;

static Message fresh(int data = 8) {
    Message m{};
    m.data = static_cast<USHORT>(data);
    m.total = static_cast<USHORT>(data + 0x28);
    return m;
}
static NTSTATUS receive(HANDLE port, Message& m, Context* a = nullptr, DWORD ms = 0) {
    SIZE_T size = sizeof m;
    LARGE_INTEGER t;
    t.QuadPart = -10000LL * ms;
    return NtAlpcSendWaitReceivePort(port, MARKS, nullptr, nullptr, &m, &size, a, ms == INFINITE ? nullptr : &t);
}
static Context send(ULONG flags = 0) {
    Context a;
    a.message = 0x1234;
    Message m = fresh();
    if (NTSTATUS s = NtAlpcSendWaitReceivePort(g_client, MARKS | flags, &m, &a, nullptr, nullptr, nullptr, nullptr)) printf("not sent: %08lx\n", s);
    return a;
}
static NTSTATUS answer(Message m, ULONG flags = LAST, HANDLE from = g_server) {
    m.data = 2, m.total = 0x2A;
    return NtAlpcSendWaitReceivePort(from, MARKS | flags, &m, nullptr, nullptr, nullptr, nullptr, nullptr);
}
static NTSTATUS cancel(Context& a, ULONG flags = 0, HANDLE at = g_client) { return NtAlpcCancelMessage(at, flags, &a.port); }
static int told(DWORD first = 50) {
    int n = 0;
    DWORD bytes;
    ULONG_PTR key;
    OVERLAPPED* o;
    while (GetQueuedCompletionStatus(g_arrivals, &bytes, &key, &o, n ? 20 : first)) n++;
    return n;
}
static void found(const char* who, HANDLE port) {
    printf("; %s", who);
    for (int i = 0; i < 4; i++) {
        Message m{};
        Context a;
        if (receive(port, m, &a)) break;
        printf(" %d/%d", m.type & 0xFF, m.data);
        if (port == g_client && a.message != 0x1234) printf("(whose?)");
    }
}
static void after() {
    printf(", announced %d", told());
    found("client", g_client);
    found("server", g_server);
    printf("\n");
}
static Message taken() {
    Message m{};
    if (NTSTATUS s = receive(g_server, m, nullptr, 2000)) printf("nothing came: %08lx\n", s);
    return m;
}

static DWORD WINAPI connect(void*) {
    PortAttributes pa;
    return NtAlpcConnectPort(&g_client, &g_name, nullptr, &pa, SYNC, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
}
static HANDLE g_empty;  // the port that look() looks at
static DWORD WINAPI look(void*) {
    Message m{};
    return receive(g_empty, m, nullptr, INFINITE);
}
static void nothing_there(const char* when, HANDLE port) {
    g_empty = port;
    HANDLE thread = CreateThread(nullptr, 0, look, nullptr, 0, nullptr);
    DWORD s = 0;
    if (WaitForSingleObject(thread, 2000)) {
        printf("%s: waits\n", when);
        Context a = send(port == g_server ? LAST : 0);  // that ends it
        if (port == g_client) answer(taken());
        WaitForSingleObject(thread, 3000);
    } else {
        GetExitCodeThread(thread, &s);
        printf("%s: %08lx\n", when, s);
    }
    CloseHandle(thread);
    told();
}

static Context g_call;
static DWORD WINAPI waits(void*) {
    Message m = fresh(), got{};
    SIZE_T size = sizeof got;
    g_call = {};
    return NtAlpcSendWaitReceivePort(g_client, MARKS | SYNC, &m, &g_call, &got, &size, nullptr, nullptr);
}
static void in_the_call(const char* when, ULONG flags, bool works) {
    HANDLE thread = CreateThread(nullptr, 0, waits, nullptr, 0, nullptr);
    Message m{};
    if (works) m = taken();
    for (int i = 0; i < 2000 && !*const_cast<volatile ULONG*>(&g_call.id); i++) Sleep(1);
    Sleep(50);
    printf("%s, %lx: %08lx", when, flags, cancel(g_call, flags));
    DWORD s = 0;
    const bool back = !WaitForSingleObject(thread, 500);
    if (back) GetExitCodeThread(thread, &s), printf(", the thread gets %08lx", s);
    else printf(", the thread waits");
    if (works) printf(", the answer %08lx", answer(m));
    if (!back) WaitForSingleObject(thread, 3000), GetExitCodeThread(thread, &s), printf(", the thread gets %08lx", s);
    CloseHandle(thread);
    after();
}

static NTSTATUS send_reserved(HANDLE reserve, Context* a = nullptr, ULONG flags = 0) {
    Context c;
    c.message = 0x1234;
    Message m = fresh();
    m.type = 0x4000;  // the receiver is not to act as the sender, and sees this
    m.id = HandleToULong(reserve);
    const NTSTATUS s = NtAlpcSendWaitReceivePort(g_client, MARKS | flags, &m, &c, nullptr, nullptr, nullptr, nullptr);
    if (m.id != HandleToULong(reserve)) printf("(the message names another)");
    if (a) *a = c;
    return s;
}
static void reserves() {
    HANDLE one = nullptr, two = nullptr;
    NTSTATUS s = NtAlpcCreateResourceReserve(g_client, 0, 0x100, &one), other = NtAlpcCreateResourceReserve(g_client, 0, 0x100, &two);
    printf("two reserves: %08lx %08lx, too small %08lx\n", s, other, NtAlpcCreateResourceReserve(g_client, 0, 0x20, &two));
    printf("sent: %08lx", send_reserved(one));
    printf(", again %08lx, the other %08lx", send_reserved(one), send_reserved(two));
    Message m = taken();
    printf(", type %x", m.type);
    answer(m);
    answer(taken());
    printf(", answered %08lx", send_reserved(one));
    receive(g_client, m);
    printf(", and that taken %08lx\n", send_reserved(one));
    answer(taken());
    receive(g_client, m), receive(g_client, m);
    Context a;
    s = send_reserved(one, &a);
    printf("canceled: %08lx %08lx", s, cancel(a));
    printf(", again %08lx", send_reserved(one));
    receive(g_server, m);
    printf(", the server has seen it %08lx\n", send_reserved(one, nullptr, LAST));
    receive(g_server, m);
    s = NtAlpcDeleteResourceReserve(g_client, 0, one);
    printf("deleted: %08lx, sent %08lx, twice %08lx", s, send_reserved(one), NtAlpcDeleteResourceReserve(g_client, 0, one));
    send_reserved(two);
    s = NtAlpcDeleteResourceReserve(g_client, 0, two);
    printf("; while it is out: %08lx, twice %08lx\n", s, NtAlpcDeleteResourceReserve(g_client, 0, two));
    receive(g_server, m);
    answer(m);
    receive(g_client, m);
    told();
}

int main() {
    RtlInitUnicodeString(&g_name, L"\\RPC Control\\canceled");
    OBJECT_ATTRIBUTES oa;
    InitializeObjectAttributes(&oa, &g_name, 0, nullptr, nullptr);
    PortAttributes pa;
    NTSTATUS s = NtAlpcCreatePort(&g_server, &oa, &pa);
    HANDLE thread = CreateThread(nullptr, 0, connect, nullptr, 0, nullptr), own = nullptr;
    Message m = taken();
    if (!s) s = NtAlpcAcceptConnectPort(&own, g_server, MARKS, nullptr, &pa, nullptr, &m, nullptr, TRUE);
    WaitForSingleObject(thread, 5000);
    printf("a connection: %08lx\n", s);
    nothing_there("nothing at a port that announces nothing", g_client);
    g_arrivals = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
    void* to[2] = {nullptr, g_arrivals};
    s = NtAlpcSetInformation(g_client, 2, to, sizeof to);
    if (s) printf("not announced: %08lx\n", s);
    nothing_there("nothing at a client's port", g_client);

    printf("\ntype/length of what each finds afterwards: 1 a request, 2 an answer, 3 a datagram, 12 canceled\n");
    for (ULONG f : {0ul, TRY, TELL, CHECK}) {
        Context a = send();
        printf("nobody has looked, %lx: %08lx", f, cancel(a, f));
        after();
    }
    for (ULONG f : {0ul, TRY, TELL, CHECK}) {
        Context a = send();
        answer(taken());
        printf("answered, %lx: %08lx", f, cancel(a, f));
        after();
    }
    for (ULONG f : {0ul, TRY, TELL, CHECK}) {
        Context a = send();
        m = taken();
        printf("the server works on it, %lx: %08lx", f, cancel(a, f));
        printf(", the answer %08lx", answer(m));
        after();
    }
    for (ULONG f : {0ul, TRY, TELL}) {
        Context a = send();
        printf("the server cancels what it has not looked at, %lx: %08lx", f, cancel(a, f, g_server));
        after();
    }
    for (ULONG f : {0ul, TRY}) {
        Context a = send();
        m = taken();
        printf("the server cancels what it works on, %lx: %08lx", f, cancel(a, f, g_server));
        printf(", the answer %08lx", answer(m));
        after();
    }
    for (ULONG f : {0ul, TRY}) {
        Context a = send();
        answer(taken(), 0);
        printf("an answer that wants one, %lx: %08lx", f, cancel(a, f));
        after();
    }
    for (ULONG f : {0ul, TELL}) {
        Context a = send(LAST);
        printf("a datagram, %lx: %08lx", f, cancel(a, f));
        after();
    }
    in_the_call("a thread waits in the call, nobody has looked", 0, false);
    in_the_call("a thread waits in the call, the server works on it", 0, true);
    in_the_call("a thread waits in the call, the server works on it", TRY, true);

    printf("\n");
    Context a = send();
    answer(taken());
    receive(g_client, m);
    printf("the answer was taken: %08lx\n", cancel(a));
    a = send();
    s = cancel(a);
    printf("twice: %08lx %08lx\n", s, cancel(a));
    receive(g_server, m);
    a = send();
    a.message = 1;
    printf("another context: %08lx", cancel(a, CHECK));
    a.id = 0;
    printf(", no identity: %08lx, unknown flags: %08lx\n", cancel(a), cancel(a, 0x10));
    receive(g_server, m);
    told();
    reserves();
    nothing_there("nothing is left at the client's port", g_client);
    return 0;
}
