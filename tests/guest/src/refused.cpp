// Datagrams to a place where nobody listens: a receive says so, everything else goes on.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

static sockaddr_in g_nobody;

static SOCKET bound(sockaddr_in& a) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    int n = sizeof a;
    bind(s, (sockaddr*)&a, sizeof a);
    getsockname(s, (sockaddr*)&a, &n);
    return s;
}
static sockaddr_in here(int port = 0) {
    sockaddr_in a = {AF_INET};
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = (u_short)port;
    return a;
}
// A socket that sends to a port that was free just now.
static SOCKET connected(bool wait) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    connect(s, (sockaddr*)&g_nobody, sizeof g_nobody);
    u_long no_wait = !wait;
    ioctlsocket(s, FIONBIO, &no_wait);
    return s;
}
static int sent(SOCKET s) { return send(s, "?", 1, 0) == 1 ? 0 : WSAGetLastError(); }
static int received(SOCKET s) {
    char c[8];
    return recv(s, c, sizeof c, 0) >= 0 ? 0 : WSAGetLastError();
}
static bool readable(SOCKET s, int ms) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval t = {ms / 1000, ms % 1000 * 1000};
    return select(0, &set, nullptr, nullptr, &t) == 1;
}
// Somebody listens there now, and answers.
static void answer(SOCKET to) {
    sockaddr_in a = g_nobody, b;
    int n = sizeof b;
    SOCKET s = bound(a);
    getsockname(to, (sockaddr*)&b, &n);
    sendto(s, "!", 1, 0, (sockaddr*)&b, sizeof b);
    closesocket(s);
}

int main() {
    WSADATA w;
    WSAStartup(0x202, &w);
    g_nobody = here();
    closesocket(bound(g_nobody));

    SOCKET s = connected(false);
    printf("select: sent %d, ", sent(s));
    printf("readable %d, ", readable(s, 2000));
    int first = received(s);
    printf("received %d, then %d\n", first, received(s));
    printf("two sends: %d", sent(s));
    Sleep(50);
    int second = sent(s);
    printf(" %d, received %d\n", second, received(s));
    closesocket(s);

    s = connected(false);
    HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    WSAEventSelect(s, e, FD_READ);
    printf("events: sent %d, ", sent(s));
    WSANETWORKEVENTS seen = {};
    bool told = WaitForSingleObject(e, 2000) == 0;
    WSAEnumNetworkEvents(s, e, &seen);
    printf("told %d, FD_READ %d, received %d\n", told, seen.lNetworkEvents == FD_READ, received(s));
    answer(s);  // each receive asks for the next event, also one that failed
    told = WaitForSingleObject(e, 2000) == 0;
    printf("events: told of an answer %d, received %d\n", told, received(s));
    closesocket(s);

    s = connected(true);
    char c[8];
    WSABUF b = {sizeof c, c};
    DWORD n = 0, flags = 0;
    WSAOVERLAPPED o = {};
    o.hEvent = WSACreateEvent();
    int r = WSARecv(s, &b, 1, &n, &flags, &o, nullptr);
    const bool pending = r && WSAGetLastError() == WSA_IO_PENDING;
    printf("a receive that waits: pending %d, sent %d, ", pending, sent(s));
    told = WaitForSingleObject(o.hEvent, 2000) == 0;
    printf("ended %d, %d\n", told, WSAGetOverlappedResult(s, &o, &n, FALSE, &flags) ? 0 : WSAGetLastError());
    closesocket(s);

    s = connected(false);
    BOOL off = FALSE;
    r = WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &n, nullptr, nullptr);
    printf("turned off: %d, sent %d, ", r, sent(s));
    printf("readable %d, ", readable(s, 200));
    printf("received %d, ", received(s));
    printf("sent %d", sent(s));
    Sleep(50);
    second = sent(s);
    printf(" %d, received %d\n", second, received(s));
    answer(s);
    printf("turned off: an answer: readable %d, ", readable(s, 2000));
    printf("received %d\n", received(s));
    off = TRUE;
    r = WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &n, nullptr, nullptr);
    printf("turned on: %d, sent %d, ", r, sent(s));
    printf("readable %d, ", readable(s, 2000));
    printf("received %d\n", received(s));
}
