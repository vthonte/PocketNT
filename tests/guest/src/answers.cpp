// Questions programs ask Windows about sockets, jobs, processes, memory and window classes, and what they are told.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#include <pdh.h>
#include <evntrace.h>
#include <stdio.h>
#include <string>
#pragma comment(lib, "ws2_32")

typedef NTSTATUS(NTAPI* Query)(HANDLE, ULONG, void*, ULONG, ULONG*);
typedef NTSTATUS(NTAPI* QueryMemory)(HANDLE, void*, ULONG, void*, SIZE_T, SIZE_T*);

static void sockets() {
    WSADATA w;
    WSAStartup(0x202, &w);
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(s, (sockaddr*)&a, sizeof a);
    DWORD ms = 300, got = 0;
    int n = sizeof got;
    int set = setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&ms, sizeof ms);
    getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&got, &n);
    char b[4];
    ULONGLONG from = GetTickCount64();
    int r = recv(s, b, sizeof b, 0), e = WSAGetLastError();
    ULONGLONG took = GetTickCount64() - from;
    printf("receive timeout: set %d, is %lu, receive %d error %d, %s\n", set, got, r, e, took >= 250 && took < 3000 ? "in time" : "not in time");
    n = sizeof got;
    r = getsockopt(s, SOL_SOCKET, SO_TYPE, (char*)&got, &n);
    printf("type: %d, %lu\n", r, got);
    closesocket(s);
    s = socket(AF_INET, SOCK_STREAM, 0);
    linger l = {1, 7}, m = {};
    n = sizeof m;
    set = setsockopt(s, SOL_SOCKET, SO_LINGER, (char*)&l, sizeof l);
    r = getsockopt(s, SOL_SOCKET, SO_LINGER, (char*)&m, &n);
    printf("linger: %d %d, %d for %d s\n", set, r, m.l_onoff, m.l_linger);
    closesocket(s);
    // IPv4-mapped IPv6 bind: allowed unless IPV6_V6ONLY was explicitly enabled.
    SOCKET v6 = socket(AF_INET6, SOCK_STREAM, 0);
    sockaddr_in6 a6 = {};
    a6.sin6_family = AF_INET6;
    a6.sin6_addr.u.Byte[10] = 0xFF;
    a6.sin6_addr.u.Byte[11] = 0xFF;
    a6.sin6_addr.u.Byte[12] = 127;
    a6.sin6_addr.u.Byte[15] = 1;
    int b_default = bind(v6, (sockaddr*)&a6, sizeof a6);
    closesocket(v6);
    v6 = socket(AF_INET6, SOCK_STREAM, 0);
    DWORD v6only = 1;
    setsockopt(v6, IPPROTO_IPV6, IPV6_V6ONLY, (char*)&v6only, sizeof v6only);
    int b_strict = bind(v6, (sockaddr*)&a6, sizeof a6);
    printf("v6 mapped bind: default %d, strict %s\n", b_default, b_strict != 0 ? "rejected" : "allowed");
    closesocket(v6);
}

static void job() {
    HANDLE j = CreateJobObjectW(0, 0);
    printf("in the job: %d\n", AssignProcessToJobObject(j, GetCurrentProcess()));
    volatile unsigned x = 0;
    for (ULONGLONG t = GetTickCount64(); GetTickCount64() - t < 200;) ++x;
    JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION i = {};
    BOOL ok = QueryInformationJobObject(j, JobObjectBasicAndIoAccountingInformation, &i, sizeof i, 0);
    printf("accounting: %d, %lu active, %s\n", ok, i.BasicInfo.ActiveProcesses,
           i.BasicInfo.TotalUserTime.QuadPart + i.BasicInfo.TotalKernelTime.QuadPart > 500000 ? "it used the processor" : "no time");
}

static void processes() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    Query process = (Query)GetProcAddress(nt, "NtQueryInformationProcess"), thread = (Query)GetProcAddress(nt, "NtQueryInformationThread");
    ULONG64 v[16] = {};
    ULONG n = 0;
    NTSTATUS s = process(GetCurrentProcess(), 0, v, 0x40, &n);
    printf("extended basic information: %lx, %lu bytes, size %llu, id %s\n", s, n, v[0], v[5] == GetCurrentProcessId() ? "right" : "wrong");
    s = process(GetCurrentProcess(), 0, v, 0x30, &n);
    printf("basic information: %lx, %lu bytes, id %s\n", s, n, v[4] == GetCurrentProcessId() ? "right" : "wrong");
    HANDLE t = CreateThread(0, 0, [](void*) WINAPI -> DWORD { return 0; }, 0, CREATE_SUSPENDED, 0);
    SuspendThread(t);
    ULONG count = 9;
    s = thread(t, 0x23, &count, 4, &n);
    printf("suspended: %lx, %lu times\n", s, count);
    ResumeThread(t);
    ResumeThread(t);
    printf("it ends: %lu\n", WaitForSingleObject(t, 5000));
    GROUP_AFFINITY g = {};
    printf("group: %d, %s\n", GetThreadGroupAffinity(GetCurrentThread(), &g), g.Mask ? "has processors" : "no processors");
    ULONG sub = 99;
    s = process(GetCurrentProcess(), 0x4B, &sub, 4, &n);
    printf("process subsystem: %lx, %lu bytes, %lu\n", s, n, sub);
    sub = 99;
    s = thread(GetCurrentThread(), 0x2D, &sub, 4, &n);
    printf("thread subsystem: %lx, %lu bytes, %lu\n", s, n, sub);
}

// Whether somebody debugs a program, as those ask that do not want it: with wrong lengths and bad addresses, too.
static void debuggers() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    Query process = (Query)GetProcAddress(nt, "NtQueryInformationProcess"), thread = (Query)GetProcAddress(nt, "NtQueryInformationThread");
    typedef NTSTATUS(NTAPI * Set)(HANDLE, ULONG, void*, ULONG);
    Set set = (Set)GetProcAddress(nt, "NtSetInformationThread");
    HANDLE me = GetCurrentProcess(), here = GetCurrentThread();
    ULONG *nowhere = (ULONG*)1, n = 0;
    ULONG64 v[2] = {99};
    NTSTATUS port = process(me, 7, v, 8, &n);
    printf("debug port: %lx, %llu, %lu bytes", port, v[0], n);
    NTSTATUS object = process(me, 0x1E, v, 8, (ULONG*)v);  // one address for the handle and the length
    printf("; object: %lx, %llu", object, v[0]);
    v[0] = 0;
    NTSTATUS flags = process(me, 0x1F, v, 4, &n);
    printf("; flags: %lx, %llu, %lu bytes\n", flags, v[0], n);
    printf("wrong: length %lx, handle %lx, address %lx, alignment %lx, address of the length %lx, without a length %lx\n",
           process(me, 0x1E, v, 9, 0), process((HANDLE)0x9998, 0x1E, v, 8, 0), process(me, 0x1E, 0, 8, 0),
           process(me, 0x1E, (char*)v + 1, 8, 0), process(me, 0x1E, v, 8, nowhere), process(me, 0x1E, v, 0, nowhere));
    BYTE before = 9, after = 9;
    thread(here, 0x11, &before, 1, 0);
    NTSTATUS wrong = set(here, 0x11, &n, 4), right = set(here, 0x11, 0, 0);
    thread(here, 0x11, &after, 1, 0);
    printf("hidden: %d, set with a length %lx, without %lx, then %d\n", before, wrong, right, after);
}

static void memory() {
    QueryMemory query = (QueryMemory)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryVirtualMemory");
    char* p = (char*)VirtualAlloc(0, 0x100000, MEM_RESERVE, PAGE_READWRITE);
    VirtualAlloc(p + 0x10000, 0x3000, MEM_COMMIT, PAGE_READWRITE);
    ULONG64 v[6] = {};
    SIZE_T n = 0;
    NTSTATUS s = query(GetCurrentProcess(), p, 3, v, 0x20, &n);
    printf("region: %lx, %llx reserved, %llx committed\n", s, v[2], v[3]);
}

static void classes() {
    WNDCLASSW c = {};
    c.lpfnWndProc = DefWindowProcW;
    c.lpszClassName = L"answers";
    c.cbClsExtra = 8;
    RegisterClassW(&c);
    HWND h = CreateWindowW(L"answers", L"", 0, 0, 0, 10, 10, 0, 0, 0, 0);
    SetClassLongW(h, 0, 0x11111111);
    SetClassLongW(h, 4, 0x22222222);
    DWORD old = SetClassLongW(h, 0, 0x33333333);
    printf("extra bytes: %lx, %lx, %lx\n", old, GetClassLongW(h, 0), GetClassLongW(h, 4));
    SetLastError(0);
    SetClassLongW(h, 8, 1);
    printf("past the end: %lu\n", GetLastError());
    SetLastError(0);
    LONG r_wnd = SetWindowLongW(h, GWLP_USERDATA, 0x12345678);
    DWORD e_wnd = GetLastError();
    SetLastError(0);
    DWORD r_cls = SetClassLongW(h, GCLP_MENUNAME, 0x12345678);
    DWORD e_cls = GetLastError();
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)0x123456789ABCDEF0ll);
    printf("64-bit longs: wnd %ld/%lu, cls %lu/%lu, ptr %llx\n", r_wnd, e_wnd, r_cls, e_cls,
           (unsigned long long)GetWindowLongPtrW(h, GWLP_USERDATA));
    HDC dc = CreateCompatibleDC(0);
    printf("graphics mode: %d, then %d\n", SetGraphicsMode(dc, GM_ADVANCED), GetGraphicsMode(dc));
    DestroyWindow(h);
}

// What Task Manager asks: the counters of the processors, a program's name by its id, when a process began.
static void numbers() {
    PDH_HQUERY q = 0;
    PDH_HCOUNTER c[4] = {};
    const wchar_t* names[] = {L"% Processor Time", L"% Processor Utility", L"% Processor Performance", L"Actual Frequency"};
    PdhOpenQueryW(0, 0, &q);
    for (int i = 0; i < 4; ++i) PdhAddEnglishCounterW(q, (std::wstring(L"\\Processor Information(_Total)\\") + names[i]).c_str(), 0, &c[i]);
    PDH_STATUS s = PdhCollectQueryData(q);
    const ULONGLONG until = GetTickCount64() + 600;
    while (GetTickCount64() < until) {}
    if (!s) s = PdhCollectQueryData(q);
    printf("counters: %lx\n", s);
    for (int i = 0; i < 4; ++i) {
        PDH_FMT_COUNTERVALUE v{};
        s = PdhGetFormattedCounterValue(c[i], PDH_FMT_DOUBLE, 0, &v);
        printf("%ls: %s\n", names[i], s ? "none" : v.doubleValue >= 0 && v.doubleValue < (i == 3 ? 10000 : i ? 400 : 101) &&  // more than all: faster than the nominal clock
                                                    
                                                     (i == 3 || v.doubleValue > 0) ? "a value" : "wrong");
    }
    PdhCloseQuery(q);

    struct { HANDLE id; UNICODE_STRING name; } p{(HANDLE)(ULONG_PTR)GetCurrentProcessId()};
    wchar_t text[300] = L"";
    p.name.Buffer = text;
    p.name.MaximumLength = sizeof text;
    NTSTATUS r = NtQuerySystemInformation((SYSTEM_INFORMATION_CLASS)0x58, &p, sizeof p, 0);
    const wchar_t* last = wcsrchr(text, L'\\');
    printf("name by id: %lx %ls\n", r, last ? last + 1 : text);

    static char list[2][1 << 19];
    int same = 0, all = 0;
    for (auto& l : list) NtQuerySystemInformation(SystemProcessInformation, l, sizeof l, 0), Sleep(20);
    auto each = [](char* b, auto f) { for (char* e = b;; e += *(ULONG*)e) { f(*(ULONGLONG*)(e + 0x50), *(ULONGLONG*)(e + 0x20)); if (!*(ULONG*)e) break; } };
    each(list[0], [&](ULONGLONG id, ULONGLONG began) {
        each(list[1], [&](ULONGLONG id2, ULONGLONG began2) { if (id == id2) ++all, same += began == began2; }); });
    printf("processes keep the time they began: %s\n", all && same == all ? "yes" : "no");
    // Behind the threads: what kind of process it is, and its name after that.
    int kinds = 0, behind = 0, processes = 0;
    for (char* e = list[1];; e += *(ULONG*)e) {
        char* more = e + 0x100 + *(ULONG*)(e + 4) * 0x50;
        const ULONG kind = *(ULONG*)(more + 0x30) >> 1 & 15;
        const char* name = (const char*)((UNICODE_STRING*)(e + 0x38))->Buffer;
        ++processes, kinds += kind == (*(ULONGLONG*)(e + 0x50) == 4 ? 1u : 0u), behind += !name || name >= more + 0x170;
        if (!*(ULONG*)e) break;
    }
    printf("processes say what kind they are: %s\n", processes && kinds == processes && behind == processes ? "yes" : "no");
}

// A trace session is there from its start to its end, by name and by number.
static void trace() {
    struct { EVENT_TRACE_PROPERTIES p; WCHAR name[64]; } t;
    auto fresh = [&] {
        memset(&t, 0, sizeof t);
        t.p.Wnode.BufferSize = sizeof t;
        t.p.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        t.p.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
        t.p.LoggerNameOffset = offsetof(decltype(t), name);
    };
    TRACEHANDLE h = 0;
    fresh();
    printf("trace before: %lu", ControlTraceW(0, L"PocketNT test", &t.p, EVENT_TRACE_CONTROL_QUERY));
    fresh();
    t.p.BufferSize = 128;
    ULONG e = StartTraceW(&h, L"PocketNT test", &t.p);
    printf(", start: %lu %s", e, h ? "with a number" : "without");
    fresh();
    e = ControlTraceW(0, L"PocketNT test", &t.p, EVENT_TRACE_CONTROL_QUERY);
    printf(", query: %lu %lu KB", e, t.p.BufferSize);
    fresh();
    printf(", stop: %lu", ControlTraceW(h, nullptr, &t.p, EVENT_TRACE_CONTROL_STOP));
    fresh();
    printf(", after: %lu\n", ControlTraceW(0, L"PocketNT test", &t.p, EVENT_TRACE_CONTROL_QUERY));
}

// The processors' caches, both ways to ask, and the groups the process runs in. Java does not start without the length of a line.
static void processors() {
    USHORT groups = 0, group[4] = {9};
    BOOL none = GetProcessGroupAffinity(GetCurrentProcess(), &groups, nullptr);
    DWORD e = GetLastError();
    printf("groups: %d error %lu", none, e);
    BOOL some = GetProcessGroupAffinity(GetCurrentProcess(), &groups, group);
    printf(", then %d: %u, the first %u\n", some, groups, group[0]);

    DWORD n = 0;
    GetLogicalProcessorInformation(nullptr, &n);
    auto* p = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION*)malloc(n);
    int lines = 0, odd = 0;
    if (GetLogicalProcessorInformation(p, &n))
        for (DWORD i = 0; i < n / sizeof *p; ++i)
            if (p[i].Relationship == RelationCache) {
                const WORD line = p[i].Cache.LineSize;
                ++lines;
                if (line < 16 || line & (line - 1) || !p[i].Cache.Size || !p[i].ProcessorMask) ++odd;
            }
    free(p);
    n = 0;
    GetLogicalProcessorInformationEx(RelationCache, nullptr, &n);
    char* x = (char*)malloc(n);
    int ex = 0;
    if (GetLogicalProcessorInformationEx(RelationCache, (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*)x, &n))
        for (DWORD at = 0; at < n;) {
            auto* r = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*)(x + at);
            if (r->Relationship != RelationCache || r->Cache.LineSize < 16 || !r->Cache.GroupMask.Mask) ++odd;
            ++ex;
            at += r->Size;
        }
    free(x);
    printf("caches: %s, odd %d\n", lines && lines == ex ? "the same both ways" : "NOT the same", odd);
    // CPU sets: one for each processor, in order
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    ULONG need = 0;
    using Sets = BOOL(WINAPI*)(void*, ULONG, ULONG*, HANDLE, ULONG);
    auto sets = (Sets)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetSystemCpuSetInformation");
    BOOL ok = sets && !sets(nullptr, 0, &need, GetCurrentProcess(), 0) && GetLastError() == ERROR_INSUFFICIENT_BUFFER;
    BYTE* c = (BYTE*)calloc(1, need + 1);
    ok = ok && sets(c, need, &need, GetCurrentProcess(), 0);
    int good = 0;
    for (ULONG i = 0; ok && (i + 1) * 32 <= need; ++i) good += *(DWORD*)(c + 32 * i) == 32 && *(DWORD*)(c + 32 * i + 8) == 256 + i && c[32 * i + 14] == i;
    free(c);
    printf("cpu sets: %d, one for each processor: %d\n", ok, good == (int)si.dwNumberOfProcessors);
    ULONG highest = 9;
    BOOL numa = GetNumaHighestNodeNumber(&highest);
    printf("highest NUMA node: %d, %lu\n", numa, highest);
    IO_COUNTERS io{};
    SIZE_T least = 0, most = 0;
    BOOL counted = GetProcessIoCounters(GetCurrentProcess(), &io), sizes = GetProcessWorkingSetSize(GetCurrentProcess(), &least, &most);
    DWORD quota = 0, used = 0;
    BOOL grows = GetSystemRegistryQuota(&quota, &used);
    printf("registry: %d, room for more: %d\n", grows, quota - used > 1u << 30);
    printf("reads and writes: %d, some %d, working set: %d, from %zu to %zu KB\n", counted, io.ReadOperationCount && io.WriteTransferCount, sizes, least >> 10, most >> 10);
}

// Who is at the two ends of a pipe, and which processors' programs run.
void ends() {
    HANDLE s = CreateNamedPipeW(L"\\\\.\\pipe\\answers", PIPE_ACCESS_DUPLEX, 0, 1, 4096, 4096, 0, nullptr);
    HANDLE c = CreateFileW(L"\\\\.\\pipe\\answers", GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    for (HANDLE h : {s, c}) {
        ULONG server = 0, client = 0, there = 0, here = 0;
        GetNamedPipeServerProcessId(h, &server), GetNamedPipeClientProcessId(h, &client);
        GetNamedPipeServerSessionId(h, &there), GetNamedPipeClientSessionId(h, &here);
        printf("ends of a pipe: %d %d, sessions %lu %lu\n", server == GetCurrentProcessId(), client == GetCurrentProcessId(), there, here);
        wchar_t computer[64];
        BOOL other = GetNamedPipeClientComputerNameW(h, computer, sizeof computer);
        printf("from another computer: %d, error %lu\n", other, other ? 0 : GetLastError());
    }
    CloseHandle(c), CloseHandle(s);
    // The workstation service answers by a pipe, and only programs of this computer.
    auto about = (DWORD(WINAPI*)(const wchar_t*, DWORD, BYTE**))(void*)GetProcAddress(LoadLibraryW(L"netapi32.dll"), "NetWkstaGetInfo");
    BYTE* computer = nullptr;
    DWORD refused = about(nullptr, 100, &computer);
    printf("about this computer: error %lu, %s\n", refused, computer ? "told" : "nothing");
    using Attributes = HRESULT(WINAPI*)(USHORT, int*);
    auto of = (Attributes)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetMachineTypeAttributes");
    for (USHORT m : {0x14c, 0x8664, 0xaa64}) {
        int what = 0;
        if (of) of(m, &what);
        printf("programs for %x: %s\n", m, what & 1 ? "run" : "do not run");
    }
}

// What a semaphore has: by its own handle, and by one that was opened by its name.
static void counts() {
    auto query = (NTSTATUS(NTAPI*)(HANDLE, int, LONG*, ULONG, ULONG*))(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySemaphore");
    HANDLE made = CreateSemaphoreW(nullptr, 35, 1000, L"answers"), opened = OpenSemaphoreW(SEMAPHORE_ALL_ACCESS, FALSE, L"answers");
    ReleaseSemaphore(made, 2, nullptr);
    WaitForSingleObject(opened, 0);
    HANDLE alone = CreateSemaphoreW(nullptr, 0x21a44a8, 0x40000000, nullptr);
    for (HANDLE h : {made, opened, alone}) {
        LONG has[2] = {-1, -1};  // now, at most
        ULONG size = 0;
        NTSTATUS s = query(h, 0, has, sizeof has, &size);
        printf("a semaphore: %08lx, %ld of %ld, %lu bytes\n", s, has[0], has[1], size);
        CloseHandle(h);
    }
}

// An address where the program has no memory: an answer, and not the end of the program.
static void addresses() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    using Luid = NTSTATUS(NTAPI*)(LUID*);
    using Locale = NTSTATUS(NTAPI*)(BOOLEAN, LCID*);
    using Open = NTSTATUS(NTAPI*)(HANDLE*, ACCESS_MASK, void*);
    auto luid = (Luid)(void*)GetProcAddress(nt, "NtAllocateLocallyUniqueId");
    auto locale = (Locale)(void*)GetProcAddress(nt, "NtQueryDefaultLocale");
    auto open = (Open)(void*)GetProcAddress(nt, "NtOpenEvent");
    HANDLE h = nullptr;
    LUID id = {};
    NTSTATUS none = luid(nullptr), far_away = locale(FALSE, (LCID*)0x45a34de0), name = open(&h, EVENT_ALL_ACCESS, (void*)0x45a34de0);
    printf("no memory there: %lx %lx %lx, then %lx\n", (ULONG)none, (ULONG)far_away, (ULONG)name, (ULONG)luid(&id));
}

// Whether a file is the one that a process runs (ProcessImageFileMapping), as programs ask about who is at the other end of a pipe.
static void runs() {
    auto query = (Query)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    const WCHAR *one = L"C:\\t\\runs1.exe", *two = L"C:\\t\\runs2.exe", *moved = L"C:\\t\\runs3.exe";
    WCHAR cmd[MAX_PATH], line[] = L"runs1 /c exit";
    GetEnvironmentVariableW(L"ComSpec", cmd, MAX_PATH);
    // What is left of a run before this one: nothing is renamed to a name that is taken.
    for (const WCHAR* name : {one, two, moved}) DeleteFileW(name);
    CopyFileW(cmd, one, FALSE), CopyFileW(cmd, two, FALSE);
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(one, line, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi);
    auto file = [](const WCHAR* name, DWORD access) {
        return CreateFileW(name, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    };
    auto ask = [&](HANDLE process, HANDLE f, ULONG size = sizeof(HANDLE)) { return (ULONG)query(process, 44, &f, size, nullptr); };
    HANDLE its = file(one, FILE_EXECUTE), other = file(two, FILE_EXECUTE), read = file(one, FILE_READ_DATA);
    HANDLE bare = nullptr;  // CreateFileW always asks for SYNCHRONIZE too
    DuplicateHandle(GetCurrentProcess(), its, GetCurrentProcess(), &bare, FILE_EXECUTE, FALSE, 0);
    HANDLE by_id = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pi.dwProcessId), limited = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pi.dwProcessId);
    printf("started: %d, runs its file: %lx, by id %lx, another with the same content: %lx\n", ok, ask(pi.hProcess, its), ask(by_id, its), ask(by_id, other));
    printf("rights: to read only %lx, to execute only %lx, limited %lx; length %lx, no file %lx, a process %lx\n", ask(by_id, read), ask(by_id, bare),
           ask(limited, its), ask(by_id, its, 4), ask(by_id, nullptr), ask(by_id, by_id));
    ok = MoveFileW(one, moved);
    CopyFileW(cmd, one, FALSE);
    HANDLE now = file(moved, FILE_EXECUTE), instead = file(one, FILE_EXECUTE);
    printf("renamed: %d, runs it %lx, what has its name now %lx; this process: %lx\n", ok, ask(by_id, now), ask(by_id, instead), ask(GetCurrentProcess(), now));
    TerminateProcess(pi.hProcess, 0);
    WaitForSingleObject(pi.hProcess, 5000);
    printf("ended: %lx\n", ask(pi.hProcess, now));
    for (HANDLE h : {its, other, read, bare, by_id, limited, now, instead, pi.hThread, pi.hProcess}) CloseHandle(h);
    DeleteFileW(one), DeleteFileW(two), DeleteFileW(moved);
}

int main() {
    setvbuf(stdout, 0, _IONBF, 0);
    sockets();
    job();
    processes();
    debuggers();
    memory();
    classes();
    numbers();
    trace();
    processors();
    ends();
    counts();
    addresses();
    runs();
    return 0;
}
