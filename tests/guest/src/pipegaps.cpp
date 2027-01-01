// A server that had many clients at once has its free instance behind the places of those that have gone. The next client gets it all the same.
#include <windows.h>
#include <cstdio>
#include <initializer_list>

static const wchar_t* kName = L"\\\\.\\pipe\\PntGaps";

static HANDLE instance() {
    return CreateNamedPipeW(kName, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, PIPE_UNLIMITED_INSTANCES, 64, 64, 0, nullptr);
}
static HANDLE client() { return CreateFileW(kName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr); }

static void ask(const char* when) {
    BOOL waited = WaitNamedPipeW(kName, 200);
    DWORD wait_error = waited ? 0 : GetLastError();
    HANDLE c = client();
    DWORD error = c == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    printf("%s: waited %d (%lu), a client %d (%lu)\n", when, waited, wait_error, c != INVALID_HANDLE_VALUE, error);
    if (c != INVALID_HANDLE_VALUE) CloseHandle(c);
}

// The first instance stays, as RPC keeps one; `gone` clients come and go; one more instance is free.
static void with(int gone, bool first_stays) {
    HANDLE s[64], c[64];
    for (int i = 0; i <= gone; ++i) {  // each client takes the only one that is free
        s[i] = instance();
        c[i] = client();
        ConnectNamedPipe(s[i], nullptr);
    }
    HANDLE free_one = instance();
    for (int i = first_stays; i <= gone; ++i) {
        CloseHandle(c[i]);
        DisconnectNamedPipe(s[i]);
        CloseHandle(s[i]);
    }
    char when[64];
    snprintf(when, sizeof when, "%d gone, the first %s", gone, first_stays ? "stays" : "too");
    ask(when);
    CloseHandle(free_one);
    if (first_stays) {
        ask("only one that is busy");
        CloseHandle(c[0]);
        CloseHandle(s[0]);
    }
}

int main() {
    for (int gone : {2, 3, 4, 40}) with(gone, true);
    with(5, false);
    ask("none left");
    // A pipe of messages is waited for in the same way.
    HANDLE m = CreateNamedPipeW(kName, PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 2, 64, 64, 0, nullptr);
    ask("a pipe of messages");
    CloseHandle(m);
}
