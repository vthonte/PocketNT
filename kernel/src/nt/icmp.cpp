// Echo requests (ping, tracert) over the host's unprivileged ICMP sockets.
//
// iphlpapi sets a row in a table of the network store to send one, and a change notification of that
// row brings the result: from the driver to the NSI service, by RPC, and from there to the program.
#include <errno.h>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>

#include <linux/errqueue.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <string>
#include <vector>

#include "../log.hpp"
#include "../syscall.hpp"
#include "alpc.hpp"
#include "nsi.hpp"

namespace pn {

namespace {

constexpr u32 TIMED_OUT = 0x102, FAILED = 0xC0000001, NO_RESOURCES = 0xC000009A;

struct Echo {
    bool v6 = false;
    u8 key[0x20];  // {ICMP handle, process id, reply buffer, request}, all the program's
    std::vector<u8> data;
    u64 reply = 0;
    u32 room = 0, timeout = 0, header = 0;
    int ttl = 0;
    sockaddr_storage to{};
    sockaddr_storage source{};
    bool has_source = false;
};

struct Result {
    u32 status = TIMED_OUT;
    bool answered = false;  // by an ICMP error, with FAILED
    u32 type = 0, code = 0, size = 0, rtt = 0;
    u8 ttl = 0;
    sockaddr_storage from{};
};

template <class T>
void add(std::vector<u8>& v, T x) {
    while (v.size() % sizeof(T)) v.push_back(0);
    auto* p = reinterpret_cast<u8*>(&x);
    v.insert(v.end(), p, p + sizeof(T));
}
void add_array(std::vector<u8>& v, const void* p, u32 n) {
    add<u32>(v, n);
    v.insert(v.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + n);
}

void report(const Echo& e, const Result& r) {
    u8 row[0x30] = {};
    auto put = [&](u32 at, u32 x) { std::memcpy(row + at, &x, 4); };
    put(0, r.status);
    put(4, r.answered);
    put(8, r.type);
    put(0xC, r.code);
    put(0x10, r.size);
    put(0x18, r.rtt);
    if (e.v6) {
        auto& a = reinterpret_cast<const sockaddr_in6&>(r.from);
        std::memcpy(row + 0x1C, &a.sin6_addr, 16);
        put(0x2C, a.sin6_scope_id);
    } else {
        row[0x14] = r.ttl;
        std::memcpy(row + 0x1C, &reinterpret_cast<const sockaddr_in&>(r.from).sin_addr, 4);
    }
    u32 row_size = e.v6 ? 0x30 : 0x24;
    // NPI_MODULEID of IPv4 or IPv6
    u8 guid[16] = {0x00, 0x4A, 0x00, 0xEB, 0x1A, 0x9B, 0xD4, 0x11, 0x91, 0x23, 0x00, 0x50, 0x04, 0x77, 0x59, 0xBC};
    guid[0] = e.v6;

    std::vector<u8> n;
    add<u32>(n, 0);  // object: {flags, -> module, table}
    add<u32>(n, 0x20000);
    add<u32>(n, 4);
    add<u16>(n, 0x18);
    add<u16>(n, 1);
    add<u32>(n, 1);
    n.insert(n.end(), guid, guid + 16);
    add<u32>(n, 0x20004);  // key: {-> bytes, size}
    add<u32>(n, sizeof e.key);
    add_array(n, e.key, sizeof e.key);
    add<u16>(n, 0);  // data: {kind, -> bytes, size, offset}
    add<u32>(n, 0x20008);
    add<u32>(n, row_size);
    add<u32>(n, 0);
    add_array(n, row, row_size);
    add<u32>(n, 0);  // whom it concerns: everybody
    add<u16>(n, 0);  // what happened: a value changed
    if (!alpc_nsi_notify(n)) PN_INFO("[icmp] the NSI service did not take the answer to an echo request");
}

Result ping(const Echo& e) {
    using Clock = std::chrono::steady_clock;
    Result r;
    int s = ::socket(e.v6 ? AF_INET6 : AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, e.v6 ? static_cast<int>(IPPROTO_ICMPV6) : static_cast<int>(IPPROTO_ICMP));
    if (s < 0) {
        PN_INFO("[icmp] no ICMP socket: %s", std::strerror(errno));
        r.status = NO_RESOURCES;
        return r;
    }
    int on = 1;
    setsockopt(s, e.v6 ? static_cast<int>(IPPROTO_IPV6) : static_cast<int>(IPPROTO_IP), e.v6 ? IPV6_RECVERR : IP_RECVERR, &on, sizeof on);
    setsockopt(s, e.v6 ? static_cast<int>(IPPROTO_IPV6) : static_cast<int>(IPPROTO_IP), e.v6 ? IPV6_RECVHOPLIMIT : IP_RECVTTL, &on, sizeof on);
    if (e.ttl) setsockopt(s, e.v6 ? static_cast<int>(IPPROTO_IPV6) : static_cast<int>(IPPROTO_IP), e.v6 ? IPV6_UNICAST_HOPS : IP_TTL, &e.ttl, sizeof e.ttl);
    socklen_t alen = e.v6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
    if (e.has_source) ::bind(s, reinterpret_cast<const sockaddr*>(&e.source), alen);

    static std::atomic<u16> sequence{1};
    u16 seq = htons(sequence++);
    std::vector<u8> packet(8, 0);
    packet[0] = e.v6 ? 128 : 8;
    std::memcpy(&packet[6], &seq, 2);
    packet.insert(packet.end(), e.data.begin(), e.data.end());
    auto start = Clock::now();
    auto unreachable = [&] {
        r.status = FAILED;
        r.answered = true;
        r.type = e.v6 ? 1 : 3;
    };
    if (::sendto(s, packet.data(), packet.size(), 0, reinterpret_cast<const sockaddr*>(&e.to), alen) < 0) {
        unreachable();
        ::close(s);
        return r;
    }
    std::vector<u8> in(e.data.size() + 0x1000);
    for (;;) {
        auto passed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
        if (passed > e.timeout) break;
        pollfd p{s, POLLIN, 0};
        if (::poll(&p, 1, static_cast<int>(e.timeout - passed)) <= 0) continue;
        bool error = p.revents & POLLERR;
        alignas(8) char control[512];
        iovec v{in.data(), in.size()};
        msghdr m{};
        m.msg_name = &r.from;
        m.msg_namelen = sizeof r.from;
        m.msg_iov = &v;
        m.msg_iovlen = 1;
        m.msg_control = control;
        m.msg_controllen = sizeof control;
        ssize_t n = ::recvmsg(s, &m, MSG_DONTWAIT | (error ? MSG_ERRQUEUE : 0));
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) continue;
            unreachable();
            break;
        }
        r.rtt = static_cast<u32>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
        sock_extended_err ee{};
        for (cmsghdr* h = CMSG_FIRSTHDR(&m); h; h = CMSG_NXTHDR(&m, h)) {
            bool err = (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_RECVERR) ||
                       (h->cmsg_level == IPPROTO_IPV6 && h->cmsg_type == IPV6_RECVERR);
            if (err) {
                std::memcpy(&ee, CMSG_DATA(h), sizeof ee);
                std::memcpy(&r.from, CMSG_DATA(h) + sizeof ee, alen);  // who says so
            } else if (h->cmsg_level == IPPROTO_IP && h->cmsg_type == IP_TTL) {
                int t;
                std::memcpy(&t, CMSG_DATA(h), 4);
                r.ttl = static_cast<u8>(t);
            }
        }
        if (error) {
            unreachable();
            if (ee.ee_origin == SO_EE_ORIGIN_ICMP || ee.ee_origin == SO_EE_ORIGIN_ICMP6) r.type = ee.ee_type, r.code = ee.ee_code;
            break;
        }
        if (n < 8 || in[0] != (e.v6 ? 129 : 0) || std::memcmp(&in[6], &seq, 2) != 0) continue;
        r.status = 0;
        r.size = std::min<u32>(static_cast<u32>(n) - 8, e.room > e.header ? e.room - e.header : 0);
        std::memcpy(gp<void>(e.reply + e.header), &in[8], r.size);
        break;
    }
    ::close(s);
    return r;
}

void* echo_main(void* p) {
    std::unique_ptr<Echo> e(static_cast<Echo*>(p));
    Result r = ping(*e);
    PN_TRACE("    echo: status %x type %u code %u, %u bytes, %u ms", r.status, r.type, r.code, r.size, r.rtt);
    report(*e, r);
    return nullptr;
}

}  // namespace

// data: {u32 size, u32 room, -> data, -> reply buffer, u32 header size, u32 timeout, .., +0x34 TTL,
// IPv4: +0x3C source, +0x40 destination; IPv6: +0x38 source, +0x48 destination}
NTSTATUS icmp_echo(bool v6, u64 key, u64 data) {
    auto e = std::make_unique<Echo>();
    e->v6 = v6;
    std::memcpy(e->key, gp<void>(key), sizeof e->key);
    u32 size = *gp<u16>(data);
    e->room = *gp<u32>(data + 4);
    if (size) e->data.assign(gp<u8>(*gp<u64>(data + 8)), gp<u8>(*gp<u64>(data + 8)) + size);
    e->reply = *gp<u64>(data + 0x10);
    e->header = *gp<u32>(data + 0x18);
    e->timeout = *gp<u32>(data + 0x1C);
    e->ttl = *gp<u8>(data + 0x34);
    if (v6) {
        auto &a = reinterpret_cast<sockaddr_in6&>(e->to), &b = reinterpret_cast<sockaddr_in6&>(e->source);
        a.sin6_family = b.sin6_family = AF_INET6;
        std::memcpy(&b.sin6_addr, gp<void>(data + 0x38), 16);
        std::memcpy(&a.sin6_addr, gp<void>(data + 0x48), 16);
        e->has_source = !IN6_IS_ADDR_UNSPECIFIED(&b.sin6_addr);
    } else {
        auto &a = reinterpret_cast<sockaddr_in&>(e->to), &b = reinterpret_cast<sockaddr_in&>(e->source);
        a.sin_family = b.sin_family = AF_INET;
        b.sin_addr.s_addr = *gp<u32>(data + 0x3C);
        a.sin_addr.s_addr = *gp<u32>(data + 0x40);
        e->has_source = b.sin_addr.s_addr != 0;
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t t;
    int bad = pthread_create(&t, &attr, echo_main, e.get());
    pthread_attr_destroy(&attr);
    if (bad) return st::INSUFFICIENT_RESOURCES;
    e.release();
    return st::SUCCESS;
}

}  // namespace pn
