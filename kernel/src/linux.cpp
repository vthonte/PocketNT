#include "linux.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#ifndef PR_SET_PTRACER
#define PR_SET_PTRACER 0x59616d61
#endif

namespace pn {

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// ---- the time zone ----

// A rule as POSIX has it for TZ, "CET-1CEST,M3.5.0,M10.5.0/3": the last line of a file of zoneinfo, for the time
// after its last change.
struct Rule {
    struct Day {
        char kind = 0;  // M: weekday `day` in week `week` of `month`; J: day of the year without 29 February; N: with it
        int month = 0, week = 0, day = 0;
        i32 time = 7200;  // seconds after midnight, local time
    };
    bool good = false, saves = false;
    i32 standard = 0, daylight = 0;  // seconds east
    Day start, end;
};

struct Reader {
    const char* p;
    bool ok = true;

    bool take(char c) { return *p == c && ++p; }
    int number() {
        if (*p < '0' || *p > '9') return ok = false, 0;
        int v = 0;
        while (*p >= '0' && *p <= '9' && v < 100000) v = v * 10 + (*p++ - '0');
        return v;
    }
    void name() {
        const char* from = p;
        if (take('<')) {
            while (*p && *p != '>') ++p;
            if (!take('>')) ok = false;
        } else {
            while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) ++p;
            if (p - from < 3) ok = false;
        }
    }
    i32 time() {  // [+-]h[h[h]][:mm[:ss]]
        const bool minus = take('-');
        if (!minus) take('+');
        i32 v = number() * 3600;
        if (take(':')) v += number() * 60;
        if (take(':')) v += number();
        return minus ? -v : v;
    }
    Rule::Day day() {
        Rule::Day d;
        if (take('M')) {
            d.kind = 'M', d.month = number();
            if (!take('.')) ok = false;
            d.week = number();
            if (!take('.')) ok = false;
            d.day = number();
            if (d.month < 1 || d.month > 12 || d.week < 1 || d.week > 5 || d.day > 6) ok = false;
        } else {
            d.kind = take('J') ? 'J' : 'N';
            d.day = number();
        }
        if (take('/')) d.time = time();
        return d;
    }
};

Rule parse_rule(const std::string& text) {
    Rule r;
    Reader in{text.c_str()};
    in.name();
    r.standard = -in.time();
    if (in.ok && *in.p) {
        r.saves = true;
        in.name();
        r.daylight = *in.p && *in.p != ',' ? -in.time() : r.standard + 3600;
        if (in.take(',')) {
            r.start = in.day();
            if (!in.take(',')) in.ok = false;
            r.end = in.day();
        } else {  // none given: those of the United States
            r.start = {'M', 3, 2, 0, 7200}, r.end = {'M', 11, 1, 0, 7200};
        }
    }
    r.good = in.ok && !*in.p;
    return r;
}

using std::chrono::days;
using std::chrono::sys_days;

// When it is, in seconds since 1970, as if local time were UTC.
i64 when(const Rule::Day& d, std::chrono::year y) {
    using namespace std::chrono;
    sys_days at;
    if (d.kind == 'M') {
        const month m{static_cast<unsigned>(d.month)};
        const weekday w{static_cast<unsigned>(d.day)};
        at = d.week == 5 ? sys_days{y / m / w[last]} : sys_days{y / m / w[static_cast<unsigned>(d.week)]};
    } else {
        at = sys_days{y / January / 1} + days{d.kind == 'J' ? d.day - 1 + (y.is_leap() && d.day >= 60) : d.day};
    }
    return i64{at.time_since_epoch().count()} * 86400 + d.time;
}

i32 seconds_east(const Rule& r, i64 t) {
    if (!r.saves) return r.standard;
    const auto day = std::chrono::floor<days>(std::chrono::sys_seconds{std::chrono::seconds{t + r.standard}});
    const std::chrono::year y = std::chrono::year_month_day{day}.year();
    const i64 start = when(r.start, y) - r.standard, end = when(r.end, y) - r.daylight;
    const bool daylight = start < end ? t >= start && t < end : t >= start || t < end;
    return daylight ? r.daylight : r.standard;
}

struct Zone {
    std::string name;
    std::vector<std::pair<i64, i32>> changes;  // when, and seconds east from then on
    i32 before = 0;
    Rule rule;
};

u32 be32(const char* p) {
    u32 v;
    std::memcpy(&v, p, 4);
    return __builtin_bswap32(v);
}

// A file of zoneinfo (RFC 8536).
bool read_zone(const std::string& file, Zone& z) {
    size_t at = 0;
    int wide = 4;
    u32 n[6];  // isut, isstd, leap, changes, types, letters
    size_t size = 0;
    auto header = [&] {
        if (file.size() < at + 44 || file.compare(at, 4, "TZif") != 0) return false;
        for (int i = 0; i < 6; ++i) {
            n[i] = be32(&file[at + 20 + 4 * i]);
            if (n[i] > 100000) return false;
        }
        size = size_t{n[3]} * (wide + 1) + size_t{n[4]} * 6 + n[5] + size_t{n[2]} * (wide + 4) + n[1] + n[0];
        return at + 44 + size <= file.size();
    };
    if (!header()) return false;
    if (file[4] >= '2') {  // the same again with numbers of 64 bits
        at += 44 + size, wide = 8;
        if (!header()) return false;
    }
    const char* times = file.data() + at + 44;
    const char* kinds = times + size_t{n[3]} * wide;
    const char* types = kinds + n[3];
    if (!n[4]) return false;
    z.before = static_cast<i32>(be32(types));
    for (u32 i = 0; i < n[3]; ++i) {
        const u32 kind = static_cast<u8>(kinds[i]);
        if (kind >= n[4]) return false;
        const char* p = times + size_t{i} * wide;
        const i64 t = wide == 8 ? static_cast<i64>(u64{be32(p)} << 32 | be32(p + 4)) : static_cast<i32>(be32(p));
        z.changes.emplace_back(t, static_cast<i32>(be32(types + 6 * kind)));
    }
    at += 44 + size;
    if (wide == 8 && at < file.size() && file[at] == '\n') {
        const size_t end = file.find('\n', at + 1);
        if (end != std::string::npos) z.rule = parse_rule(file.substr(at + 1, end - at - 1));
    }
    return true;
}

Zone find_zone() {
    static const std::string kFolder = "/usr/share/zoneinfo/";
    auto name_in = [](const std::string& path) {
        const size_t at = path.find("zoneinfo/");
        if (at == std::string::npos) return std::string();
        std::string name = path.substr(at + 9);
        for (const char* tree : {"posix/", "right/"})
            if (name.starts_with(tree)) name.erase(0, 6);
        return name;
    };
    Zone z;
    if (const char* tz = std::getenv("TZ")) {
        const std::string name = tz[0] == ':' ? tz + 1 : tz;
        if (name.empty()) return z;  // UTC
        const bool whole = name[0] == '/';
        if (name.find("..") == std::string::npos && read_zone(slurp(whole ? name : kFolder + name), z)) {
            z.name = whole ? name_in(name) : name;
            return z;
        }
        z = {};
        z.rule = parse_rule(name);
        // "UTC" where there is no zoneinfo, or a zone that nobody knows: UTC, as in the C library.
        if (!z.rule.good) z.rule = {}, z.name = name;
        return z;
    }
    if (!read_zone(slurp("/etc/localtime"), z)) return {};
    char path[PATH_MAX];
    if (realpath("/etc/localtime", path)) z.name = name_in(path);
    if (z.name.empty()) {
        std::ifstream f("/etc/timezone");
        f >> z.name;
    }
    return z;
}

const Zone& zone() {
    static const Zone z = find_zone();
    return z;
}

// ---- name servers ----

struct Address {
    sockaddr_storage a{};
    socklen_t size = 0;
};

bool parse_address(std::string text, u16 port, Address& out) {
    u32 scope = 0;
    if (const size_t at = text.find('%'); at != std::string::npos) {
        std::ifstream f("/sys/class/net/" + text.substr(at + 1) + "/ifindex");
        if (!(f >> scope)) return false;
        text.resize(at);
    }
    auto* four = reinterpret_cast<sockaddr_in*>(&out.a);
    auto* six = reinterpret_cast<sockaddr_in6*>(&out.a);
    if (inet_pton(AF_INET, text.c_str(), &four->sin_addr) == 1) {
        four->sin_family = AF_INET, four->sin_port = htons(port), out.size = sizeof *four;
        return true;
    }
    if (inet_pton(AF_INET6, text.c_str(), &six->sin6_addr) == 1) {
        six->sin6_family = AF_INET6, six->sin6_port = htons(port), six->sin6_scope_id = scope, out.size = sizeof *six;
        return true;
    }
    return false;
}

// Read anew each time: another network may have others.
std::vector<Address> name_servers() {
    std::vector<Address> all;
    std::ifstream f("/etc/resolv.conf");
    for (std::string line; std::getline(f, line) && all.size() < 3;) {
        std::istringstream words(line);
        std::string what, where;
        Address a;
        if (words >> what >> where && what == "nameserver" && parse_address(where, 53, a)) all.push_back(a);
    }
    if (Address a; all.empty() && parse_address("127.0.0.1", 53, a)) all.push_back(a);  // as the C library does
    return all;
}

bool wait_for(int s, short what, int ms) {
    pollfd p{s, what, 0};
    int n;
    do n = poll(&p, 1, ms);
    while (n < 0 && errno == EINTR);
    return n == 1 && (p.revents & what);
}

bool by_udp(const Address& to, const std::string& packet, std::string& reply, int ms) {
    const int s = ::socket(to.a.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return false;
    bool ok = false;
    if (::connect(s, reinterpret_cast<const sockaddr*>(&to.a), to.size) == 0 &&
        ::send(s, packet.data(), packet.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(packet.size())) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        for (;;) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
            if (left <= 0 || !wait_for(s, POLLIN, static_cast<int>(left))) break;
            reply.resize(65535);
            const ssize_t n = ::recv(s, reply.data(), reply.size(), 0);
            if (n < 0) break;  // nobody listens there
            reply.resize(static_cast<size_t>(n));
            if ((ok = n >= 12 && reply.compare(0, 2, packet, 0, 2) == 0 && (reply[2] & 0x80))) break;
        }
    }
    ::close(s);
    return ok;
}

bool by_tcp(const Address& to, const std::string& packet, std::string& reply, int ms) {
    const int s = ::socket(to.a.ss_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) return false;
    timeval limit{ms / 1000, ms % 1000 * 1000};
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    auto read_all = [&](void* at, size_t n) {
        for (size_t got = 0; got < n;) {
            const ssize_t k = ::recv(s, static_cast<char*>(at) + got, n - got, 0);
            if (k <= 0 && !(k < 0 && errno == EINTR)) return false;
            if (k > 0) got += static_cast<size_t>(k);
        }
        return true;
    };
    std::string whole{static_cast<char>(packet.size() >> 8), static_cast<char>(packet.size())};
    whole += packet;
    u8 size[2];
    bool ok = ::connect(s, reinterpret_cast<const sockaddr*>(&to.a), to.size) == 0 &&
              ::send(s, whole.data(), whole.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(whole.size()) && read_all(size, 2);
    if (ok) {
        std::string all(size_t{size[0]} << 8 | size[1], '\0');
        ok = all.size() >= 12 && read_all(all.data(), all.size()) && all.compare(0, 2, packet, 0, 2) == 0;
        if (ok) reply = std::move(all);
    }
    ::close(s);
    return ok;
}

// The one question of a packet. The name is in small letters.
bool question(const std::string& p, std::string& name, u32& type, size_t& end) {
    size_t at = 12;
    if (p.size() < 17 || p[4] || p[5] != 1) return false;
    while (at < p.size() && p[at]) {
        const u8 n = static_cast<u8>(p[at]);
        if (n > 63 || at + 1 + n >= p.size()) return false;
        if (!name.empty()) name += '.';
        for (size_t i = 0; i < n; ++i) name += static_cast<char>(std::tolower(static_cast<u8>(p[at + 1 + i])));
        at += 1 + n;
    }
    if (at + 5 > p.size()) return false;
    type = static_cast<u8>(p[at + 1]) << 8 | static_cast<u8>(p[at + 2]);
    end = at + 5;
    return true;
}

// A reply without a server's help: this code, and these addresses.
std::string reply_to(const std::string& p, size_t end, u32 code, u32 type, const std::vector<std::string>& addresses) {
    std::string r = p.substr(0, 12);
    r[2] = static_cast<char>(0x80 | (p[2] & 0x79));
    r[3] = static_cast<char>(0x80 | code);
    r[4] = 0, r[5] = end > 12, r[6] = 0, r[7] = static_cast<char>(addresses.size());
    std::memset(&r[8], 0, 4);
    r.append(p, 12, end - 12);
    for (const std::string& a : addresses) {
        const char head[] = {'\xC0', '\x0C', 0, static_cast<char>(type), 0, 1, 0, 0, 0, 60, 0, static_cast<char>(a.size())};
        r.append(head, sizeof head);
        r += a;
    }
    return r;
}

// What /etc/hosts has for the name. Whether it is there at all, if only with an address of the other kind.
bool in_hosts(const std::string& name, u32 type, std::vector<std::string>& addresses) {
    bool there = false;
    std::ifstream f("/etc/hosts");
    for (std::string line; std::getline(f, line);) {
        line.resize(std::min(line.find('#'), line.size()));
        std::istringstream words(line);
        std::string address, word;
        if (!(words >> address)) continue;
        while (words >> word) {
            for (char& c : word) c = static_cast<char>(std::tolower(static_cast<u8>(c)));
            if (word != name) continue;
            there = true;
            char b[16];
            if (inet_pton(type == 1 ? AF_INET : AF_INET6, address.c_str(), b) == 1 && addresses.size() < 16)
                addresses.emplace_back(b, type == 1 ? 4 : 16);
            break;
        }
    }
    return there;
}

[[noreturn]] void refuse(const std::string& text) {
    std::fprintf(stderr, "pocketnt: %s\n", text.c_str());
    std::exit(2);
}

}  // namespace

bool on_linux() {
#ifdef __ANDROID__
    // maybe replace it with false later?
    static const bool yes = android_get_device_api_level() <= 0;
    return yes;
#else
    return true;
#endif
}

void linux_check(const std::string& root) {
    if (const long page = sysconf(_SC_PAGESIZE); page != 4096)
        refuse("This Linux has memory pages of " + std::to_string(page / 1024) +
               " KB. Windows needs pages of 4 KB: start the computer with another kernel (docs/linux.md).");
    if (std::atoi(slurp("/proc/sys/kernel/yama/ptrace_scope").c_str()) >= 2)
        refuse("This Linux forbids processes to work together as those of Windows do (kernel.yama.ptrace_scope is 2 or 3).\n"
               "An administrator can allow it: sudo sysctl kernel.yama.ptrace_scope=1");
    if (struct stat st{}; stat((root + "/Windows/System32/ntdll.dll").c_str(), &st) != 0)
        refuse("There is no Windows in " + root + ".\nInstall it with setup.sh, or say where it is with --root or POCKETNT_ROOT.");
    if (access(root.c_str(), W_OK) != 0) refuse(root + " cannot be written to: " + std::strerror(errno) + ".");
}

// MRS and MSR of the registers S3_3_C9_C12_0 to S3_3_C9_C14_7. In their place stands UDF with a number of its own, which
// has the bits in which they differ: whether it reads, CRm, op2 and the register of the program.
constexpr u32 kCounterMask = 0xFFDFF000, kCounter = 0xD51B9000, kStandIn = 0xA000, kStandInMask = 0xFFFFF000;

void linux_replace_counters(u8* code, u64 bytes) {
    for (u64 at = 0; at + 4 <= bytes; at += 4) {
        u32 w;
        std::memcpy(&w, code + at, 4);
        const u32 crm = w >> 8 & 15;
        if ((w & kCounterMask) != kCounter || crm < 12 || crm > 14) continue;
        w = kStandIn | (w >> 21 & 1) << 10 | (crm - 12) << 8 | (w & 0xFF);
        std::memcpy(code + at, &w, 4);
    }
}

u32 linux_counter(u32 w) {
    if ((w & kStandInMask) != kStandIn || w >> 11 & 1 || (w >> 8 & 3) == 3) return w;
    return kCounter | (w >> 10 & 1) << 21 | ((w >> 8 & 3) + 12) << 8 | (w & 0xFF);
}

bool linux_no_counter() {
    static const bool none = std::getenv("POCKETNT_NO_COUNTER") != nullptr;
    return none;
}

void linux_allow_peers() { prctl(PR_SET_PTRACER, -1ul, 0, 0, 0); }  // fails without Yama, where it is not needed

std::string linux_zone() { return zone().name; }

i32 linux_seconds_east(time_t t) {
    const Zone& z = zone();
    if (z.changes.empty() || t >= z.changes.back().first)
        return z.rule.good ? seconds_east(z.rule, t) : z.changes.empty() ? z.before : z.changes.back().second;
    auto next = std::upper_bound(z.changes.begin(), z.changes.end(), i64{t}, [](i64 v, auto& c) { return v < c.first; });
    return next == z.changes.begin() ? z.before : std::prev(next)->second;
}

std::string linux_ask_dns(const std::string& packet) {
    std::string name;
    u32 type = 0;
    size_t end = 12;
    const bool one = question(packet, name, type, end);
    if (one && (type == 1 || type == 28))
        if (std::vector<std::string> addresses; in_hosts(name, type, addresses)) return reply_to(packet, end, 0, type, addresses);
    // Out there with another number, since that and the port are all that tells a true reply.
    std::string asked = packet, reply;
    arc4random_buf(asked.data(), 2);
    const std::vector<Address> servers = name_servers();
    for (int ms : {2000, 4000})
        for (const Address& to : servers) {
            if (!by_udp(to, asked, reply, ms)) continue;
            if (reply[2] & 2) by_tcp(to, asked, reply, ms);  // cut off
            if ((reply[3] & 15) == 2 && &to != &servers.back()) continue;  // this one failed, another may not
            return reply.replace(0, 2, packet, 0, 2);
        }
    return reply_to(packet, end, 2, type, {});
}

std::string linux_authorities() {
    std::vector<const char*> paths;
    if (const char* own = std::getenv("SSL_CERT_FILE"); own && *own) paths.push_back(own);
    for (const char* p : {"/etc/ssl/certs/ca-certificates.crt",                 // Debian, Arch, Alpine, Gentoo
                          "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",  // Fedora
                          "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"})
        paths.push_back(p);
    for (const char* p : paths)
        if (std::string text = slurp(p); !text.empty()) return text;
    return {};
}

}  // namespace pn
