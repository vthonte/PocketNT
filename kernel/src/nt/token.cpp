// Tokens, security descriptors and access checks.
#include "token.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <cstring>
#include <mutex>
#include <string_view>

#include "../boot.hpp"
#include "../fs.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../ke.hpp"
#include "../vm.hpp"
#include "../win32k/session.hpp"

namespace pn {

namespace {

constexpr u32 kFirstPrivilege = 2, kLastPrivilege = 36;  // SeCreateTokenPrivilege .. SeDelegateSession...
constexpr u64 kAllPrivileges = (2ull << kLastPrivilege) - (1ull << kFirstPrivilege);
// Enabled from the start: SeChangeNotify, SeImpersonate, SeCreateGlobal.
constexpr u64 kDefaultEnabled = 1ull << 23 | 1ull << 29 | 1ull << 30;

std::atomic<u64> g_luid{0x10000};
u64 next_luid() { return (static_cast<u64>(getpid()) << 24) + g_luid++; }

std::mutex g_mu;
std::shared_ptr<Token> g_token;

u64 users_logon();

u64 logon_id(Account a) {
    switch (a) {
        case Account::System: return 0x3E7;
        case Account::LocalService: return 0x3E5;
        case Account::NetworkService: return 0x3E4;
        case Account::Anonymous: return 0x3E6;
        default: return users_logon();
    }
}

std::shared_ptr<Token> token_of(Call& c, u64 h, NTSTATUS& s) {
    s = st::SUCCESS;
    switch (static_cast<int64_t>(h)) {
        case -4: return process_token();  // NtCurrentProcessToken
        case -5:                          // NtCurrentThreadToken
            if (!c.th || !c.th->token) s = st::NO_TOKEN;
            return c.th ? std::static_pointer_cast<Token>(c.th->token) : nullptr;
        case -6: return effective_token();  // NtCurrentThreadEffectiveToken
    }
    return ref_as<Token>(h, ObjType::Token, s);
}

struct Group {
    u8 authority;
    u8 count;
    u32 subs[15];
    u32 attributes;
    bool operator==(const Group&) const = default;
};

// What lsass put in a token it made. Records are shared by all processes, and are never changed
// or freed: equal ones are the same record.
struct Logon {
    u64 id;
    win32k::svector<Group> groups;
    char16_t pkg_full[160] = {};
    char16_t pkg_app[96] = {};
    u64 pkg_flags = 0;
    u64 pkg_host_id = 0;
    bool has_pkg_host_id = false;
};
struct Logons {
    std::atomic<u64> user{0};  // the user's logon session, once lsass has made one
    std::atomic<u32> count{1};
    Logon* all[8192] = {};
};
constexpr u32 kLogonShift = 48;
Logons& logons() { return win32k::shared_state<Logons>(win32k::SLOT_LOGONS); }
u64 users_logon() {
    u64 id = win32k::session_has(win32k::SLOT_LOGONS) ? logons().user.load() : 0;
    return id ? id : 0x2D3A1;
}
const Logon* logon_of(const Token& t) { return t.logon ? logons().all[t.logon] : nullptr; }
u32 add_logon(u64 id, const std::vector<Group>& g, const std::u16string& pkg_full = {}, const std::u16string& pkg_app = {},
              u64 pkg_flags = 0, u64 pkg_host_id = 0, bool has_pkg_host_id = false) {
    ke::Guard lk;
    Logons& l = logons();
    u32 n = l.count;
    for (u32 i = 1; i < n; ++i)
        if (l.all[i]->id == id && std::equal(g.begin(), g.end(), l.all[i]->groups.begin(), l.all[i]->groups.end()) &&
            pkg_full == l.all[i]->pkg_full && pkg_app == l.all[i]->pkg_app &&
            pkg_flags == l.all[i]->pkg_flags && pkg_host_id == l.all[i]->pkg_host_id &&
            has_pkg_host_id == l.all[i]->has_pkg_host_id)
            return i;
    if (n == std::size(l.all)) return 0;
    auto* r = win32k::shm_new<Logon>();
    r->id = id;
    r->groups.assign(g.begin(), g.end());
    const size_t nf = std::min(pkg_full.size(), std::size(r->pkg_full) - 1);
    const size_t na = std::min(pkg_app.size(), std::size(r->pkg_app) - 1);
    std::memcpy(r->pkg_full, pkg_full.data(), nf * sizeof(char16_t));
    std::memcpy(r->pkg_app, pkg_app.data(), na * sizeof(char16_t));
    r->pkg_flags = pkg_flags;
    r->pkg_host_id = pkg_host_id;
    r->has_pkg_host_id = has_pkg_host_id;
    l.all[n] = r;
    l.count = n + 1;
    return n;
}

// The groups of an account, most of all Administrators; the logon session's own comes last.
std::vector<Group> account_groups(Account a) {
    if (a == Account::Anonymous) return {};  // not even Everyone
    constexpr u32 on = 7;  // MANDATORY | ENABLED_BY_DEFAULT | ENABLED
    std::vector<Group> g = {{1, 1, {0}, on}, {5, 1, {11}, on}, {5, 2, {32, 545}, on}};
    if (a == Account::User || a == Account::System) g.push_back({5, 2, {32, 544}, on | 8});
    // Services that Windows runs as NetworkService or LocalService have this account here (registry.cpp), and still make
    // objects that belong to theirs.
    if (a == Account::System) g.push_back({5, 1, {20}, on | 8}), g.push_back({5, 1, {19}, on | 8});
    if (a == Account::User) g.push_back({5, 1, {4}, on});
    g.push_back({2, 1, {0}, on});       // LOCAL
    g.push_back({5, 3, {5, 0, static_cast<u32>(logon_id(a))}, on | 0xC0000000});
    return g;
}

bool is_admins(const Group& g) { return g.authority == 5 && g.count == 2 && g.subs[0] == 32 && g.subs[1] == 544; }

std::vector<Group> groups_of(const Token& t) {
    auto* l = logon_of(t);
    std::vector<Group> all = l ? std::vector<Group>(l->groups.begin(), l->groups.end()) : account_groups(t.account);
    for (auto& g : all)
        if (t.limited && is_admins(g)) g.attributes = 0x10;  // SE_GROUP_USE_FOR_DENY_ONLY
    return all;
}

// The privileges a token has, enabled or not.
u64 held(const Token& t) {
    if (t.bare) return 1ull << 23;
    // SeShutdown, SeChangeNotify, SeUndock, SeIncreaseWorkingSet, SeTimeZone: what Windows leaves to users.
    if (t.limited) return 1ull << 19 | 1ull << 23 | 1ull << 25 | 1ull << 33 | 1ull << 34;
    return kAllPrivileges;
}
u32 privilege_attributes(const Token& t, u32 luid) {
    return (t.enabled >> luid & 1 ? 2u : 0u) | (kDefaultEnabled >> luid & 1 ? 1u : 0u);
}
u64 logon_id(const Token& t) {
    if (auto* l = logon_of(t)) return l->id;
    return logon_id(t.account);
}

bool read_group(u64 sid, u32 attributes, Group& g) {
    if (!sid || *gp<u8>(sid + 1) > 15) return false;
    g = {};
    g.authority = *gp<u8>(sid + 7);
    g.count = *gp<u8>(sid + 1);
    std::memcpy(g.subs, gp<void>(sid + 8), 4u * g.count);
    g.attributes = attributes;
    return true;
}

u32 sid_of(u64 at, const Group& g) {
    gp<u8>(at)[0] = 1;
    gp<u8>(at)[1] = g.count;
    std::memset(gp<u8>(at + 2), 0, 5);
    gp<u8>(at)[7] = g.authority;
    std::memcpy(gp<u8>(at + 8), g.subs, 4u * g.count);
    return 8 + 4u * g.count;
}

}  // namespace

u32 integrity(const Token& t) {
    constexpr u32 lower[] = {0, 0x2000, 0x1000, 0};
    return t.trust ? lower[t.trust] : t.account == Account::User ? 0x3000 : 0x4000;
}
// What a program sees as the groups: the level of trust is the last of them.
std::vector<Group> shown_groups(const Token& t) {
    auto all = groups_of(t);
    all.push_back({16, 1, {integrity(t)}, 0x60});  // SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED
    return all;
}

std::shared_ptr<Token> make_token(u64 state) {
    auto t = std::make_shared<Token>();
    t->account = static_cast<Account>(state & 0xF);
    t->session = token_session(state);
    t->impersonation = state >> 4 & 1;
    t->level = state >> 5 & 3;
    t->bare = state >> 7 & 1;
    t->trust = state >> 45 & 3;
    t->limited = state >> 47 & 1;
    t->enabled = state >> 8 & held(*t);
    t->logon = static_cast<u32>(state >> kLogonShift);
    t->id = next_luid();
    return t;
}

u64 token_state(Object* o) {
    auto* t = static_cast<Token*>(o);
    return static_cast<u64>(t->account) | u64(t->impersonation) << 4 | u64(t->level & 3) << 5 | u64(t->bare) << 7 | t->enabled << 8 |
           u64(t->trust & 3) << 45 | u64(t->limited) << 47 |
           u64(t->logon) << kLogonShift | (t->session == 0 ? kSessionZero : 0);
}

u64 system_token_state(u32 session) { return 1 | 2 << 5 | 0x1FFFFFFFFCull << 8 | (session == 0 ? kSessionZero : 0); }
u64 user_token_state() { return kDefaultEnabled << 8 | 2 << 5; }

std::shared_ptr<Token> process_token() {
    std::lock_guard lk(g_mu);
    if (!g_token) g_token = make_token(user_token_state());
    return g_token;
}

void set_process_token(u64 state) {
    std::lock_guard lk(g_mu);
    g_token = make_token(state & ~0x10ull);
}

std::shared_ptr<Token> effective_token() {
    if (t_self && t_self->token) return std::static_pointer_cast<Token>(t_self->token);
    return process_token();
}

u32 write_sid(u64 at, u8 auth, std::initializer_list<u32> subs) {
    gp<u8>(at)[0] = 1;
    gp<u8>(at)[1] = static_cast<u8>(subs.size());
    std::memset(gp<u8>(at + 2), 0, 5);
    gp<u8>(at)[7] = auth;
    u32 i = 0;
    for (u32 s : subs) *gp<u32>(at + 8 + 4 * i++) = s;
    return 8 + 4 * static_cast<u32>(subs.size());
}

u32 write_account_sid(u64 at, Account a) {
    switch (a) {
        case Account::System: return write_sid(at, 5, {18});
        case Account::LocalService: return write_sid(at, 5, {19});
        case Account::NetworkService: return write_sid(at, 5, {20});
        case Account::Anonymous: return write_sid(at, 5, {7});
        default: return write_sid(at, 5, {21, 1385281523, 3014575127, 2380912836, 1000});
    }
}

// ---- opening ------------------------------------------------------------------------------

// An executable below WindowsApps belongs to the package named by its first subdirectory:
// Name_Version_Processor_Resource_Publisher. Use the image of the token's owner, not the caller.
std::u16string package_name(const std::u16string& path) {
    constexpr std::u16string_view marker = u"\\WINDOWSAPPS\\";
    const size_t at = upcase(path).find(marker);
    if (at == std::u16string::npos) return {};
    const size_t start = at + marker.size(), end = path.find(u'\\', start);
    if (end == std::u16string::npos) return {};
    const auto full = path.substr(start, end - start);
    return std::count(full.begin(), full.end(), u'_') == 4 ? full : std::u16string();
}

static std::u16string family_from_full(const std::u16string& full) {
    const size_t first = full.find(u'_'), last = full.rfind(u'_');
    if (first == std::u16string::npos || last == std::u16string::npos || first == last) return {};
    return full.substr(0, first) + full.substr(last);
}

static void copy_package(Token& dst, const Token& src) {
    dst.package = src.package;
    dst.package_app_id = src.package_app_id;
    dst.package_family = src.package_family;
}

static std::array<u8, 32> sha256_bytes(const u8* data, size_t len) {
    static constexpr u32 k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };
    std::array<u32, 8> h{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                         0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    std::vector<u8> buf(data, data + len);
    buf.push_back(0x80);
    while ((buf.size() % 64) != 56) buf.push_back(0);
    const u64 bits = static_cast<u64>(len) * 8;
    for (int i = 7; i >= 0; --i) buf.push_back(static_cast<u8>(bits >> (i * 8)));
    for (size_t off = 0; off < buf.size(); off += 64) {
        u32 w[64]{};
        for (int i = 0; i < 16; ++i)
            w[i] = (u32(buf[off + i * 4]) << 24) | (u32(buf[off + i * 4 + 1]) << 16) |
                   (u32(buf[off + i * 4 + 2]) << 8) | u32(buf[off + i * 4 + 3]);
        for (int i = 16; i < 64; ++i) {
            const u32 s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const u32 s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const u32 S1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const u32 ch = (e & f) ^ (~e & g);
            const u32 t1 = hh + S1 + ch + k[i] + w[i];
            const u32 S0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const u32 maj = (a & b) ^ (a & c) ^ (b & c);
            const u32 t2 = S0 + maj;
            hh = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
    }
    std::array<u8, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4 + 0] = static_cast<u8>(h[i] >> 24);
        out[i * 4 + 1] = static_cast<u8>(h[i] >> 16);
        out[i * 4 + 2] = static_cast<u8>(h[i] >> 8);
        out[i * 4 + 3] = static_cast<u8>(h[i]);
    }
    return out;
}

static std::u16string publisher_id(const std::u16string& publisher) {
    std::vector<u8> bytes;
    bytes.reserve(publisher.size() * 2);
    for (char16_t ch : publisher) {
        bytes.push_back(static_cast<u8>(ch & 0xFF));
        bytes.push_back(static_cast<u8>((ch >> 8) & 0xFF));
    }
    const auto digest = sha256_bytes(bytes.data(), bytes.size());
    static constexpr char kAlphabet[] = "0123456789abcdefghjkmnpqrstvwxyz";
    u64 bits = 0;
    for (int i = 0; i < 8; ++i) bits = (bits << 8) | digest[i];
    std::u16string out;
    out.reserve(13);
    for (int i = 0; i < 13; ++i) {
        const int shift = 64 - 5 * (i + 1);
        const u32 idx = shift >= 0 ? static_cast<u32>((bits >> shift) & 0x1F) : static_cast<u32>((bits << (-shift)) & 0x1F);
        out.push_back(static_cast<char16_t>(kAlphabet[idx]));
    }
    return out;
}

static bool utf8_to_u16(std::string_view s, std::u16string& out) {
    out.clear();
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        const u8 c = static_cast<u8>(s[i]);
        u32 cp = 0;
        size_t need = 0;
        if (c < 0x80) cp = c, need = 1;
        else if ((c & 0xE0) == 0xC0) cp = c & 0x1F, need = 2;
        else if ((c & 0xF0) == 0xE0) cp = c & 0x0F, need = 3;
        else if ((c & 0xF8) == 0xF0) cp = c & 0x07, need = 4;
        else return false;
        if (i + need > s.size()) return false;
        for (size_t j = 1; j < need; ++j) {
            const u8 cont = static_cast<u8>(s[i + j]);
            if ((cont & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cont & 0x3F);
        }
        if ((need == 2 && cp < 0x80) || (need == 3 && cp < 0x800) || (need == 4 && cp < 0x10000) ||
            cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<char16_t>(cp));
        } else {
            cp -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        }
        i += need;
    }
    return true;
}

static std::string decode_xml_entities(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out.push_back(s[i]);
            continue;
        }
        const size_t semi = s.find(';', i + 1);
        if (semi == std::string_view::npos) {
            out.push_back(s[i]);
            continue;
        }
        const std::string_view ent = s.substr(i + 1, semi - i - 1);
        if (ent == "amp") out.push_back('&');
        else if (ent == "lt") out.push_back('<');
        else if (ent == "gt") out.push_back('>');
        else if (ent == "quot") out.push_back('"');
        else if (ent == "apos") out.push_back('\'');
        else out.append(s.substr(i, semi - i + 1));
        i = semi;
    }
    return out;
}

static std::string strip_xml_comments(std::string_view xml) {
    std::string out;
    out.reserve(xml.size());
    size_t i = 0;
    while (i < xml.size()) {
        const size_t cstart = xml.find("<!--", i);
        if (cstart == std::string_view::npos) {
            out.append(xml.substr(i));
            break;
        }
        out.append(xml.substr(i, cstart - i));
        const size_t cend = xml.find("-->", cstart + 4);
        if (cend == std::string_view::npos) break;
        i = cend + 3;
    }
    return out;
}

static std::string xml_attr(std::string_view tag, std::string_view attr) {
    for (size_t p = 0; (p = tag.find(attr, p)) != std::string_view::npos; p += attr.size()) {
        if (p == 0 || !std::isspace(static_cast<u8>(tag[p - 1]))) continue;
        size_t q = p + attr.size();
        while (q < tag.size() && std::isspace(static_cast<u8>(tag[q]))) ++q;
        if (q >= tag.size() || tag[q] != '=') continue;
        ++q;
        while (q < tag.size() && std::isspace(static_cast<u8>(tag[q]))) ++q;
        if (q >= tag.size() || (tag[q] != '"' && tag[q] != '\'')) continue;
        const char quote = tag[q++];
        const size_t close = tag.find(quote, q);
        if (close == std::string_view::npos) return {};
        return decode_xml_entities(tag.substr(q, close - q));
    }
    return {};
}

static std::vector<std::string_view> xml_tags(std::string_view xml, std::string_view name) {
    std::vector<std::string_view> out;
    for (size_t p = 0; (p = xml.find(name, p)) != std::string_view::npos; p += name.size()) {
        const char before = p ? xml[p - 1] : 0;
        const size_t after_pos = p + name.size();
        if ((before != '<' && before != ':') || after_pos >= xml.size()) continue;
        const char after = xml[after_pos];
        if (!std::isspace(static_cast<u8>(after)) && after != '>' && after != '/') continue;
        const size_t end = xml.find('>', after_pos);
        if (end == std::string_view::npos) break;
        out.push_back(xml.substr(after_pos, end - after_pos));
    }
    return out;
}

static bool read_manifest_file(const std::u16string& nt_path, std::string& xml) {
    ResolvedPath at;
    if (!nt_success(resolve_nt_path(nt_path, at)) || at.host.empty()) return false;
    int fd = ::open(at.host.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat sb;
    bool ok = fstat(fd, &sb) == 0 && S_ISREG(sb.st_mode) && sb.st_size > 0 && sb.st_size <= (1 << 20);
    if (ok) {
        xml.resize(static_cast<size_t>(sb.st_size));
        size_t got = 0;
        while (got < xml.size()) {
            const ssize_t r = ::read(fd, xml.data() + got, xml.size() - got);
            if (r <= 0) {
                ok = false;
                break;
            }
            got += static_cast<size_t>(r);
        }
    }
    ::close(fd);
    return ok;
}

static std::u16string normalize_rel_path(std::u16string s) {
    for (char16_t& ch : s)
        if (ch == u'/') ch = u'\\';
    while (s.size() >= 2 && s[0] == u'.' && s[1] == u'\\') s.erase(0, 2);
    return upcase(s);
}

static bool bad_id_part(std::string_view s) {
    return s.empty() || s.find('/') != std::string_view::npos || s.find('\\') != std::string_view::npos;
}

void set_token_package(Token& token, const std::u16string& path) {
    token.package.clear();
    token.package_app_id.clear();
    token.package_family.clear();

    const size_t last_sep = path.find_last_of(u"\\/");
    if (last_sep == std::u16string::npos) return;
    const std::u16string exe_dir = path.substr(0, last_sep);
    const std::u16string fallback = package_name(path);
    if (fallback.empty()) return;  // a manifest elsewhere is only a file: Windows gives an identity to packages that are installed

    std::u16string manifest_dir = exe_dir;
    std::string raw_xml;
    bool found_manifest = read_manifest_file(exe_dir + u"\\AppxManifest.xml", raw_xml);
    if (!found_manifest) {
        constexpr std::u16string_view marker = u"\\WINDOWSAPPS\\";
        const size_t at = upcase(path).find(marker);
        const size_t start = at + marker.size();
        const size_t end = path.find(u'\\', start);
        if (at != std::u16string::npos && end != std::u16string::npos) {
            const std::u16string pkg_root = path.substr(0, end);
            if (upcase(pkg_root) != upcase(exe_dir) && read_manifest_file(pkg_root + u"\\AppxManifest.xml", raw_xml)) {
                manifest_dir = pkg_root;
                found_manifest = true;
            }
        }
    }

    if (!found_manifest) {
        token.package = fallback;
        token.package_app_id = u"App";
        token.package_family = family_from_full(fallback);
        return;
    }

    // Strip UTF-8 BOM if present, then XML comments.
    std::string_view view(raw_xml);
    if (view.size() >= 3 && u8(view[0]) == 0xEF && u8(view[1]) == 0xBB && u8(view[2]) == 0xBF) view.remove_prefix(3);
    const std::string xml = strip_xml_comments(view);

    const auto id_tags = xml_tags(xml, "Identity");
    if (id_tags.empty()) return;
    const std::string name_s = xml_attr(id_tags[0], "Name");
    const std::string ver_s = xml_attr(id_tags[0], "Version");
    const std::string arch_s = xml_attr(id_tags[0], "ProcessorArchitecture");
    const std::string res_s = xml_attr(id_tags[0], "ResourceId");
    const std::string pub_s = xml_attr(id_tags[0], "Publisher");
    if (bad_id_part(name_s) || bad_id_part(ver_s) || bad_id_part(arch_s) || bad_id_part(pub_s)) return;
    if (res_s.find('/') != std::string::npos || res_s.find('\\') != std::string::npos) return;

    std::u16string name, ver, arch, res, pub;
    if (!utf8_to_u16(name_s, name) || !utf8_to_u16(ver_s, ver) || !utf8_to_u16(arch_s, arch) ||
        !utf8_to_u16(res_s, res) || !utf8_to_u16(pub_s, pub))
        return;

    const std::u16string pub_id = publisher_id(pub);
    const std::u16string full = name + u"_" + ver + u"_" + arch + u"_" + res + u"_" + pub_id;
    const std::u16string family = name + u"_" + pub_id;
    if (std::count(full.begin(), full.end(), u'_') != 4) return;
    if (upcase(fallback) != upcase(full)) return;

    std::u16string app_id;
    if (path.size() > manifest_dir.size() + 1) {
        const std::u16string rel_exe = normalize_rel_path(path.substr(manifest_dir.size() + 1));
        for (std::string_view tag : xml_tags(xml, "Application")) {
            const std::string exe_s = xml_attr(tag, "Executable");
            const std::string aid_s = xml_attr(tag, "Id");
            std::u16string exe_u16, aid_u16;
            if (!exe_s.empty() && !aid_s.empty() && utf8_to_u16(exe_s, exe_u16) && utf8_to_u16(aid_s, aid_u16) &&
                normalize_rel_path(exe_u16) == rel_exe) {
                app_id = aid_u16;
                break;
            }
        }
    }
    if (app_id.empty()) {
        app_id = u"App";
    }

    token.package = full;
    token.package_app_id = app_id;
    token.package_family = family;
}

static NTSTATUS open_process_token(u64 h, u32 access, u64 out) {
    std::shared_ptr<Token> t;
    if (auto p = remote_process(h)) {
        t = make_token(p->cell ? p->cell->token : system_token_state(p->session));
        set_token_package(*t, p->image_path);
    } else {
        t = process_token();
    }
    put_word(out, handles().insert(t, access));
    return st::SUCCESS;
}

NTSYS(NtOpenProcessToken) { return open_process_token(c.arg(0), c.arg32(1), c.arg(2)); }
NTSYS(NtOpenProcessTokenEx) { return open_process_token(c.arg(0), c.arg32(1), c.arg(3)); }

static NTSTATUS open_thread_token(Call& c, u64 out) {
    auto th = c.arg(0) == kCurrentThread ? find_thread(c.th->tid) : std::static_pointer_cast<Thread>([&] {
        auto o = handles().get(c.arg(0));
        return o && o->type == ObjType::Thread ? o : nullptr;
    }());
    if (!th) return st::INVALID_HANDLE;
    if (!th->token) return st::NO_TOKEN;
    put_word(out, handles().insert(th->token, c.arg32(1)));
    return st::SUCCESS;
}

NTSYS(NtOpenThreadToken) { return open_thread_token(c, c.arg(3)); }
NTSYS(NtOpenThreadTokenEx) { return open_thread_token(c, c.arg(4)); }

// Whoever hides its own rights from a server has this token meanwhile. DcomLaunch does, and opens it at once.
NTSYS(NtImpersonateAnonymousToken) {
    NTSTATUS s = st::SUCCESS;
    auto th = c.arg(0) == kCurrentThread ? find_thread(c.th->tid) : ref_as<Thread>(c.arg(0), ObjType::Thread, s);
    if (!th) return nt_success(s) ? st::INVALID_HANDLE : s;
    auto t = std::make_shared<Token>();
    t->account = Account::Anonymous;
    t->session = 0;
    t->impersonation = t->bare = true;
    t->trust = 3;
    t->enabled = 1ull << 23;
    t->id = next_luid();
    impersonate_as(*th, t);
    return st::SUCCESS;
}
NTSYS(NtImpersonateThread) { return st::SUCCESS; }

// ---- questions ----------------------------------------------------------------------------

// LUID_AND_ATTRIBUTES[]
static void put_privileges(const Token& t, u64 at) {
    for (u32 luid = kFirstPrivilege; luid <= kLastPrivilege; ++luid) {
        if (!(held(t) >> luid & 1)) continue;
        gp<u32>(at)[0] = luid;
        gp<u32>(at)[1] = 0;
        gp<u32>(at)[2] = privilege_attributes(t, luid);
        at += 12;
    }
}

static NTSTATUS security_attributes(const Token& token, u64 names, u32 count, u64 to, u32 len, u32* ret);

NTSYS(NtQueryInformationToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u32 cls = c.arg32(1);
    u64 buf = c.arg(2);
    u32 len = c.arg32(3);
    u32* ret = out_ptr<u32>(c.arg(4));
    auto need = [&](u32 n) {
        if (ret) *ret = n;
        return len >= n;
    };
    auto put32 = [&](u32 v) -> NTSTATUS {
        if (!need(4)) return st::BUFFER_TOO_SMALL;
        *gp<u32>(buf) = v;
        return st::SUCCESS;
    };
    auto groups = [&](const std::vector<Group>& g) -> NTSTATUS {  // TOKEN_GROUPS
        u32 n = static_cast<u32>(g.size()), total = 8 + 16 * n;
        for (auto& x : g) total += 8 + 4u * x.count;
        if (!need(total)) return st::BUFFER_TOO_SMALL;
        *gp<u32>(buf) = n;
        u64 at = buf + 8 + 16 * n;
        for (u32 i = 0; i < n; ++i) {
            *gp<u64>(buf + 8 + 16 * i) = at;
            *gp<u64>(buf + 16 + 16 * i) = g[i].attributes;
            at += sid_of(at, g[i]);
        }
        return st::SUCCESS;
    };
    switch (cls) {
        case 1:    // TokenUser: SID_AND_ATTRIBUTES then the SID
            PN_TRACE("    user of token %llx: account %d", static_cast<unsigned long long>(token_state(t.get())), static_cast<int>(t->account));
            [[fallthrough]];
        case 4:    // TokenOwner: PSID then the SID
        case 5: {  // TokenPrimaryGroup
            u8 sid[32];
            u32 n = write_account_sid(reinterpret_cast<u64>(sid), t->account), hdr = cls == 1 ? 16 : 8;
            if (!need(hdr + n)) return st::BUFFER_TOO_SMALL;
            std::memset(gp<void>(buf), 0, hdr);
            *gp<u64>(buf) = buf + hdr;
            std::memcpy(gp<void>(buf + hdr), sid, n);
            return st::SUCCESS;
        }
        case 2: return groups(shown_groups(*t));  // TokenGroups
        case 28: {  // TokenLogonSid
            for (auto& g : groups_of(*t))
                if ((g.attributes & 0xC0000000) == 0xC0000000) return groups({g});
            return st::NOT_FOUND;
        }
        case 11: case 30: case 37: case 38: return groups({});   // restricted SIDs, capabilities, device groups
        case 3: {  // TokenPrivileges
            const u32 n = static_cast<u32>(std::popcount(held(*t)));
            if (!need(4 + 12 * n)) return st::BUFFER_TOO_SMALL;
            *gp<u32>(buf) = n;
            put_privileges(*t, buf + 4);
            return st::SUCCESS;
        }
        case 6: {  // TokenDefaultDacl: one entry, Everyone, everything
            if (!need(8 + 8 + 20)) return st::BUFFER_TOO_SMALL;
            u64 acl = buf + 8;
            *gp<u64>(buf) = acl;
            std::memset(gp<void>(acl), 0, 28);
            *gp<u8>(acl) = 2;
            *gp<u16>(acl + 2) = 28;
            *gp<u16>(acl + 4) = 1;
            *gp<u16>(acl + 10) = 20;
            *gp<u32>(acl + 12) = 0x10000000;
            write_sid(acl + 16, 1, {0});
            return st::SUCCESS;
        }
        case 7: {  // TokenSource
            if (!need(16)) return st::BUFFER_TOO_SMALL;
            std::memcpy(gp<void>(buf), t->account == Account::User ? "User32  " : "Advapi  ", 8);
            *gp<u64>(buf + 8) = 0x3E7;
            return st::SUCCESS;
        }
        case 8: return put32(t->impersonation ? 2 : 1);  // TokenType
        case 9:                                          // TokenImpersonationLevel
            if (!t->impersonation) return st::INVALID_INFO_CLASS;
            return put32(t->level);
        case 10: {  // TokenStatistics
            if (!need(0x38)) return st::BUFFER_TOO_SMALL;
            std::memset(gp<void>(buf), 0, 0x38);
            *gp<u64>(buf) = t->id;
            // If the user could not be logged on, lsass knows of no session of theirs: for it and the other
            // services the user's credentials are then those of the system's session. The loader of the visual style needs
            // that session's always: with the user's it gives up, and Task Manager doesn't start without the style.
            static const bool service = fcntl(win32k::kLivenessFd, F_GETFD) < 0, loader = win32k::theme_loader();
            *gp<u64>(buf + 8) = service && !t->logon && t->account == Account::User && (loader || !logons().user) ? 0x3E7 : logon_id(*t);
            *gp<u64>(buf + 0x10) = 0x7FFFFFFFFFFFFFFFull;  // ExpirationTime
            *gp<u32>(buf + 0x18) = t->impersonation ? 2 : 1;
            *gp<u32>(buf + 0x1C) = t->impersonation ? t->level : 0;
            *gp<u32>(buf + 0x28) = static_cast<u32>(shown_groups(*t).size());
            *gp<u32>(buf + 0x2C) = static_cast<u32>(std::popcount(held(*t)));
            *gp<u64>(buf + 0x30) = t->id;  // ModifiedId
            return st::SUCCESS;
        }
        case 12: return put32(t->session);  // TokenSessionId
        case 14: return put32(0);           // TokenSessionReference
        case 13: {  // TokenGroupsAndPrivileges
            auto g = shown_groups(*t);
            u32 n = static_cast<u32>(g.size()), privileges = static_cast<u32>(std::popcount(held(*t))), sids = 16 * n;
            for (auto& x : g) sids += 8 + 4u * x.count;
            if (!need(0x38 + sids + 12 * privileges)) return st::BUFFER_TOO_SMALL;
            std::memset(gp<void>(buf), 0, 0x38);
            u64 list = buf + 0x38, at = list + 16 * n;
            gp<u32>(buf)[0] = n;
            gp<u32>(buf)[1] = sids;
            *gp<u64>(buf + 0x08) = list;
            for (u32 i = 0; i < n; ++i) {
                gp<u64>(list)[2 * i] = at;
                gp<u64>(list)[2 * i + 1] = g[i].attributes;
                at += sid_of(at, g[i]);
            }
            at = list + sids;
            gp<u32>(buf)[8] = privileges;
            gp<u32>(buf)[9] = 12 * privileges;
            *gp<u64>(buf + 0x28) = at;
            put_privileges(*t, at);
            *gp<u64>(buf + 0x30) = logon_id(*t);
            return st::SUCCESS;
        }
        case 19: return 0xC000005F;  // TokenLinkedToken: STATUS_NO_SUCH_LOGON_SESSION, there is no other half
        case 15: return put32(0);  // TokenSandBoxInert
        case 17: {  // TokenOrigin
            if (!need(8)) return st::BUFFER_TOO_SMALL;
            *gp<u64>(buf) = 0x3E7;
            return st::SUCCESS;
        }
        case 18: return put32(1);  // TokenElevationType: default
        case 20: return put32(!t->limited && (t->trust == 0));  // TokenElevation
        case 21: case 23: case 24: case 26: case 29: case 40: case 42: case 47: case 48:
            // HasRestrictions, Virtualization*, UIAccess, IsAppContainer, IsRestricted, PrivateNameSpace, ...
            return put32(0);
        case 27: return put32(1);  // TokenMandatoryPolicy: no write up
        case 25: {  // TokenIntegrityLevel
            if (!need(16 + 12)) return st::BUFFER_TOO_SMALL;
            *gp<u64>(buf) = buf + 16;
            *gp<u64>(buf + 8) = 0x60;  // SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED
            write_sid(buf + 16, 16, {integrity(*t)});
            return st::SUCCESS;
        }
        case 44: {  // TokenBnoIsolation {IsolationPrefix, IsolationEnabled}: not isolated
            if (!need(16)) return st::BUFFER_TOO_SMALL;
            std::memset(gp<void>(buf), 0, 16);
            return st::SUCCESS;
        }
        case 39: return security_attributes(*t, 0, 0, buf, len, ret);  // TokenSecurityAttributes
        case 33: case 34: {  // claims of the user and the device: none
            if (!need(16)) return st::BUFFER_TOO_SMALL;
            std::memset(gp<void>(buf), 0, 16);
            *gp<u16>(buf) = 1;
            return st::SUCCESS;
        }
        case 41: {  // TokenProcessTrustLevel: who may write trust labels. Services that ask for protection have one.
            struct { u8 revision = 1, count = 2, authority[6] = {0, 0, 0, 0, 0, 19}; u32 type, level; } sid;
            // PS_PROTECTION: the type in the low three bits, in the high four who has signed the program
            static constexpr u16 kLevels[] = {0, 1024, 1536, 1536, 4096, 4096, 8192, 8192, 2048};
            const u8 p = process().protection, signer = p >> 4;
            const bool has = (p & 7) && signer < std::size(kLevels);
            sid.type = (p & 7) == 1 ? 512 : 1024;
            sid.level = has ? kLevels[signer] : 0;
            if (!need(has ? 8 + sizeof sid : 8)) return st::BUFFER_TOO_SMALL;
            *gp<u64>(buf) = has ? buf + 8 : 0;
            if (has) std::memcpy(gp<void>(buf + 8), &sid, sizeof sid);
            return st::SUCCESS;
        }
        case 31: {  // TokenAppContainerSid: none
            if (!need(8)) return st::BUFFER_TOO_SMALL;
            *gp<u64>(buf) = 0;
            return st::SUCCESS;
        }
    }
    PN_INFO("[token] NtQueryInformationToken class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

u32 generic_rights(u32 m, const u32* gm) {
    u32 r = m & 0x0FFFFFFF;
    if (m & 0x80000000) r |= gm[0];
    if (m & 0x40000000) r |= gm[1];
    if (m & 0x20000000) r |= gm[2];
    if (m & 0x10000000) r |= gm[3];
    return r;
}

static u32 rights_given(u32 mask, const u32* gm) { return mask & 0x02000000 /*MAXIMUM_ALLOWED*/ ? gm[3] : generic_rights(mask, gm); }

u32 file_rights(u32 mask) {
    static constexpr u32 kFile[] = {0x120089, 0x120116, 0x1200A0, 0x1F01FF};
    return rights_given(mask, kFile);
}

u32 key_rights(u32 mask) {
    static constexpr u32 kKey[] = {0x20019, 0x20006, 0x20019, 0xF003F};
    return rights_given(mask, kKey) | (mask & 0x300);  // KEY_WOW64_64KEY, KEY_WOW64_32KEY
}

// ~0 is anything.
// self: whom PRINCIPAL_SELF, S-1-5-10, stands for in this descriptor.
u32 allowed_access(u64 sd, const Token& who, const u32* gm, u64 self) {
    auto mine = groups_of(who);
    u8 user[28];
    write_account_sid(reinterpret_cast<u64>(user), who.account);
    auto is_mine = [&](u64 sid, u32 counts = 4 /*SE_GROUP_ENABLED*/) {
        if (!sid) return false;
        static constexpr u8 principal_self[12] = {1, 1, 0, 0, 0, 0, 0, 5, 10};
        if (self && !std::memcmp(gp<void>(sid), principal_self, sizeof principal_self)) sid = self;
        if (user[1] == *gp<u8>(sid + 1) && std::memcmp(user, gp<void>(sid), 8 + 4 * user[1]) == 0) return true;
        for (auto& g : mine)
            if (g.attributes & counts && g.authority == *gp<u8>(sid + 7) && g.count == *gp<u8>(sid + 1) &&
                std::memcmp(g.subs, gp<void>(sid + 8), 4u * g.count) == 0)
                return true;
        return false;
    };
    u16 control = *gp<u16>(sd + 2);
    bool relative = control & 0x8000;
    u64 owner = relative ? (*gp<u32>(sd + 4) ? sd + *gp<u32>(sd + 4) : 0) : *gp<u64>(sd + 8);
    u64 dacl = relative ? (*gp<u32>(sd + 16) ? sd + *gp<u32>(sd + 16) : 0) : *gp<u64>(sd + 0x20);
    u32 allowed = 0, denied = 0;
    if (!(control & 4) || !dacl) allowed = ~0u;  // no DACL: anyone, anything
    if (is_mine(owner)) allowed |= 0x60000;      // READ_CONTROL | WRITE_DAC
    if (allowed != ~0u) {
        u64 ace = dacl + 8;
        for (u32 n = *gp<u16>(dacl + 4); n--; ace += *gp<u16>(ace + 2)) {
            u8 type = *gp<u8>(ace), flags = *gp<u8>(ace + 1);
            if (g_verbose >= 3) {
                std::string sid = "S-1-" + std::to_string(*gp<u8>(ace + 15));
                for (u32 k = 0; type < 2 && k < *gp<u8>(ace + 9); ++k) sid += "-" + std::to_string(*gp<u32>(ace + 16 + 4 * k));
                logf("    ace type %u mask %x %s%s", type, *gp<u32>(ace + 4), sid.c_str(), is_mine(ace + 8) ? " (held)" : "");
            }
            if ((flags & 8) || !is_mine(ace + 8, type == 1 ? 0x14 : 4)) continue;  // INHERIT_ONLY_ACE
            u32 mask = generic_rights(*gp<u32>(ace + 4), gm);
            if (type == 0) allowed |= mask & ~denied;
            else if (type == 1) denied |= mask & ~allowed;
        }
    }
    return allowed;
}

// NtAccessCheck(SecurityDescriptor, Token, DesiredAccess, GenericMapping, PrivilegeSet,
//               PrivilegeSetLength, GrantedAccess, AccessStatus)
// Programs use it to ask what a token may do, and whether it is in a group (CheckTokenMembership).
static NTSTATUS access_check(Call& c, u64 sd, u64 token, u32 desired, u64 map, u64 granted, u64 status, u64 self = 0) {
    if (!sd || !map || !granted || !status) return st::ACCESS_VIOLATION;
    std::shared_ptr<Token> who;
    if (token) {
        NTSTATUS s;
        who = token_of(c, token, s);
        if (!who) return s;
    } else {
        who = effective_token();
    }
    const u32* gm = gp<u32>(map);  // GenericRead, Write, Execute, All
    u32 asked = generic_rights(desired, gm), allowed = allowed_access(sd, *who, gm, self);
    bool maximum = asked & 0x02000000;
    asked &= ~0x02000000u;
    u32 got = maximum ? (allowed == ~0u ? gm[3] | asked : allowed) : asked;
    bool ok = (asked & ~allowed) == 0 && got != 0;
    *gp<u32>(granted) = ok ? got : 0;
    *gp<u32>(status) = ok ? 0 : 0xC0000022;
    if (!ok) {
        std::string aces;
        u16 control = *gp<u16>(sd + 2);
        bool relative = control & 0x8000;
        u64 dacl = relative ? (*gp<u32>(sd + 16) ? sd + *gp<u32>(sd + 16) : 0) : *gp<u64>(sd + 0x20);
        if ((control & 4) && dacl) {
            u64 ace = dacl + 8;
            for (u32 n = *gp<u16>(dacl + 4); n--; ace += *gp<u16>(ace + 2)) {
                u8 type = *gp<u8>(ace);
                char b[64];
                std::snprintf(b, sizeof(b), "%s%x:S-1-%u", aces.empty() ? "" : ",", *gp<u32>(ace + 4), *gp<u8>(ace + 15));
                aces += b;
                for (u32 k = 0; type < 2 && k < *gp<u8>(ace + 9) && k < 6; ++k) {
                    std::snprintf(b, sizeof(b), "-%u", *gp<u32>(ace + 16 + 4 * k));
                    aces += b;
                }
            }
        }
        PN_INFO("[token] access check: asked %x, allowed %x, as account %d lim=%d self=%llx aces=[%s]",
                asked, allowed, static_cast<int>(who->account), who->limited ? 1 : 0, (unsigned long long)self, aces.c_str());
    }
    return st::SUCCESS;
}

static void no_privileges(u64 set, u64 len) {
    if (set && len && *gp<u32>(len) >= 8) std::memset(gp<void>(set), 0, 8);
}

// NtAccessCheck(SecurityDescriptor, ClientToken, DesiredAccess, GenericMapping, PrivilegeSet, Length,
//               GrantedAccess, AccessStatus)
NTSYS(NtAccessCheck) {
    no_privileges(c.arg(4), c.arg(5));
    return access_check(c, c.arg(0), c.arg(1), c.arg32(2), c.arg(3), c.arg(6), c.arg(7));
}

// NtAccessCheckByType(SecurityDescriptor, PrincipalSelfSid, ClientToken, DesiredAccess, ObjectTypeList,
//                     ListLength, GenericMapping, PrivilegeSet, Length, GrantedAccess, AccessStatus)
NTSYS(NtAccessCheckByType) {
    no_privileges(c.arg(7), c.arg(8));
    return access_check(c, c.arg(0), c.arg(2), c.arg32(3), c.arg(6), c.arg(9), c.arg(10), c.arg(1));
}

// NtAccessCheckByTypeResultList: the same, with an answer for each of the list. Rights for single objects of it are not told apart.
NTSYS(NtAccessCheckByTypeResultList) {
    no_privileges(c.arg(7), c.arg(8));
    NTSTATUS s = access_check(c, c.arg(0), c.arg(2), c.arg32(3), c.arg(6), c.arg(9), c.arg(10), c.arg(1));
    for (u32 i = 1; nt_success(s) && i < c.arg32(5); ++i) {
        gp<u32>(c.arg(9))[i] = *gp<u32>(c.arg(9));
        gp<u32>(c.arg(10))[i] = *gp<u32>(c.arg(10));
    }
    return s;
}

// The versions that also write to the security log, of which there is none.
// NtAccessCheckAndAuditAlarm(Subsystem, HandleId, ObjectTypeName, ObjectName, SecurityDescriptor, DesiredAccess,
//                            GenericMapping, ObjectCreation, GrantedAccess, AccessStatus, GenerateOnClose)
NTSYS(NtAccessCheckAndAuditAlarm) {
    if (c.arg(10)) *gp<u8>(c.arg(10)) = 0;
    return access_check(c, c.arg(4), 0, c.arg32(5), c.arg(6), c.arg(8), c.arg(9));
}

// NtAccessCheckByTypeAndAuditAlarm(Subsystem, HandleId, ObjectTypeName, ObjectName, SecurityDescriptor,
//                                  PrincipalSelfSid, DesiredAccess, AuditType, Flags, ObjectTypeList, ListLength,
//                                  GenericMapping, ObjectCreation, GrantedAccess, AccessStatus, GenerateOnClose)
NTSYS(NtAccessCheckByTypeAndAuditAlarm) {
    if (c.arg(15)) *gp<u8>(c.arg(15)) = 0;
    return access_check(c, c.arg(4), 0, c.arg32(6), c.arg(11), c.arg(13), c.arg(14), c.arg(5));
}
NTSYS(NtOpenObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtCloseObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtDeleteObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtPrivilegeObjectAuditAlarm) { return st::SUCCESS; }
NTSYS(NtPrivilegedServiceAuditAlarm) { return st::SUCCESS; }

// lsass makes the tokens of those who log on. The accounts known here are few: a SID that is not
// one of them counts as the user. The groups and the logon id stay as lsass gives them.
static NTSTATUS create_token(Call& c) {
    u64 user = c.arg(6), groups = c.arg(7), privileges = c.arg(8);
    if (!user) return st::INVALID_PARAMETER;
    u64 sid = *gp<u64>(user);
    auto t = make_token(0);
    t->account = Account::User;
    u8 user_sid[32];
    u32 user_len = write_account_sid(reinterpret_cast<u64>(user_sid), Account::User);
    if (u64 none = 0; sid && c.arg(4) && !std::memcmp(gp<void>(sid), user_sid, user_len))
        logons().user.compare_exchange_strong(none, *gp<u64>(c.arg(4)));
    if (sid && *gp<u8>(sid + 1) == 1 && *gp<u8>(sid + 7) == 5) {
        u32 rid = *gp<u32>(sid + 8);
        if (rid == 18) t->account = Account::System;
        else if (rid == 19) t->account = Account::LocalService;
        else if (rid == 20) t->account = Account::NetworkService;
    }
    t->session = t->account == Account::User ? 1 : 0;
    std::vector<Group> list;
    if (groups)
        for (u32 i = 0; i < *gp<u32>(groups); ++i) {
            Group g;
            if (read_group(*gp<u64>(groups + 8 + 16 * i), *gp<u32>(groups + 16 + 16 * i), g)) list.push_back(g);
        }
    t->logon = add_logon(c.arg(4) ? *gp<u64>(c.arg(4)) : 0, list);
    if (privileges)
        for (u32 i = 0; i < *gp<u32>(privileges); ++i) {
            u32 luid = *gp<u32>(privileges + 4 + 12 * i);
            if (luid < 64 && *gp<u32>(privileges + 12 + 12 * i) & 2) t->enabled |= 1ull << luid & kAllPrivileges;
        }
    t->impersonation = c.arg32(3) == 2;
    t->level = 2;
    u32 access = c.arg32(1);
    put_word(c.arg(0), handles().insert(t, access & 0x02000000 ? 0xF01FF : access));
    return st::SUCCESS;
}
// NtCreateToken(TokenHandle, DesiredAccess, ObjectAttributes, TokenType, AuthenticationId, ExpirationTime, User,
//               Groups, Privileges, ...)
NTSYS(NtCreateToken) { return create_token(c); }
NTSYS(NtCreateTokenEx) { return create_token(c); }

// NtPrivilegeCheck(Token, PRIVILEGE_SET {Count, Control, [LUID, Attributes]}, Result)
NTSYS(NtPrivilegeCheck) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u64 set = c.arg(1);
    u32 n = *gp<u32>(set), have = 0;
    for (u32 i = 0; i < n; ++i)
        if (u32 luid = *gp<u32>(set + 8 + 12 * i); luid < 64 && (t->enabled >> luid & 1)) {
            *gp<u32>(set + 16 + 12 * i) |= 0x80000000;  // SE_PRIVILEGE_USED_FOR_ACCESS
            ++have;
        }
    *gp<u8>(c.arg(2)) = *gp<u32>(set + 4) & 1 ? have == n : have != 0;
    return st::SUCCESS;
}

// ---- changes ------------------------------------------------------------------------------

// NtAdjustPrivilegesToken(Token, DisableAll, NewState, BufferLength, PreviousState, ReturnLength)
NTSYS(NtAdjustPrivilegesToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    u64 in = c.arg(2), prev = c.arg(4);
    std::vector<std::pair<u32, u32>> was;
    u64 now = t->enabled;
    bool all = true;
    if (c.flag(1)) {
        now = 0;
    } else if (in) {
        for (u32 i = 0; i < *gp<u32>(in); ++i) {
            u32 luid = *gp<u32>(in + 4 + 12 * i), attr = *gp<u32>(in + 12 + 12 * i);
            if (luid < kFirstPrivilege || luid > kLastPrivilege || !(held(*t) >> luid & 1)) {
                all = false;
                continue;
            }
            u64 bit = 1ull << luid;
            bool on = attr & 2;
            if (((now & bit) != 0) != on) was.emplace_back(luid, now & bit ? 2 : 0);
            now = on ? now | bit : now & ~bit;
        }
    }
    u32 need = 4 + 12 * std::max<u32>(1, static_cast<u32>(was.size()));
    if (c.arg(5)) *gp<u32>(c.arg(5)) = need;
    if (prev) {
        if (c.arg32(3) < need) return st::BUFFER_TOO_SMALL;
        *gp<u32>(prev) = static_cast<u32>(was.size());
        for (size_t i = 0; i < was.size(); ++i) {
            *gp<u32>(prev + 4 + 12 * i) = was[i].first;
            *gp<u32>(prev + 8 + 12 * i) = 0;
            *gp<u32>(prev + 12 + 12 * i) = was[i].second;
        }
    }
    t->enabled = now;
    return all ? st::SUCCESS : st::NOT_ALL_ASSIGNED;
}

NTSYS(NtAdjustGroupsToken) { return st::SUCCESS; }

// The package that this program belongs to: either under WindowsApps\<full>\ or a folder carrying AppxManifest.xml
// registered in AppRepository (e.g., inbox packages under C:\Windows\ImmersiveControlPanel or C:\Windows\SystemApps).
static std::string xml_attr(const std::string& xml, const char* tag, const char* attr) {
    const std::string open_tag = std::string("<") + tag + " ";
    const size_t t = xml.find(open_tag);
    if (t == std::string::npos) return {};
    const size_t end = xml.find('>', t);
    if (end == std::string::npos) return {};
    const std::string key = std::string(" ") + attr + "=\"";
    const size_t a = xml.find(key, t);
    if (a == std::string::npos || a >= end) return {};
    const size_t v = a + key.size(), ve = xml.find('"', v);
    return ve != std::string::npos && ve <= end ? xml.substr(v, ve - v) : std::string();
}
const PackageInfo& package_info() {
    static const PackageInfo info = []() -> PackageInfo {
        const std::u16string& path = process().image_path;
        const size_t at = upcase(path).find(u"\\WINDOWSAPPS\\");
        if (at != std::u16string::npos) {
            const std::u16string rest = path.substr(at + 13);
            const std::u16string full = rest.substr(0, rest.find(u'\\'));
            if (full != rest && std::count(full.begin(), full.end(), u'_') == 4) return {full, u"App"};
            return {};
        }
        const size_t slash = path.find_last_of(u'\\');
        if (slash == std::u16string::npos) return {};
        ResolvedPath mp;
        if (!nt_success(resolve_nt_path(path.substr(0, slash) + u"\\AppxManifest.xml", mp)) || !mp.exists) return {};
        const int fd = open(mp.host.c_str(), O_RDONLY);
        if (fd < 0) return {};
        char buf[16384];
        const ssize_t n = read(fd, buf, sizeof buf);
        close(fd);
        if (n <= 0) return {};
        const std::string xml(buf, static_cast<size_t>(n));
        const std::string name = xml_attr(xml, "Identity", "Name"), ver = xml_attr(xml, "Identity", "Version");
        if (name.empty() || ver.empty()) return {};
        const std::string app_id = xml_attr(xml, "Application", "Id");
        const std::u16string prefix = upcase(widen(name + "_" + ver + "_"));
        ResolvedPath repo;
        if (!nt_success(resolve_nt_path(u"\\??\\C:\\ProgramData\\Microsoft\\Windows\\AppRepository", repo)) || !repo.exists) return {};
        DIR* dir = opendir(repo.host.c_str());
        if (!dir) return {};
        std::u16string full;
        while (auto* ent = readdir(dir)) {
            std::string fn = ent->d_name;
            if (fn.size() <= 4 || strcasecmp(fn.c_str() + fn.size() - 4, ".xml") != 0) continue;
            const std::u16string stem = widen(fn.substr(0, fn.size() - 4));
            if (upcase(stem).rfind(prefix, 0) == 0 && std::count(stem.begin(), stem.end(), u'_') == 4) {
                full = stem;
                break;
            }
        }
        closedir(dir);
        if (full.empty()) return {};
        PN_INFO("[token] package_info: %s -> %s (app %s)", narrow(path).c_str(), narrow(full).c_str(), app_id.c_str());
        return {full, app_id.empty() ? u"App" : widen(app_id)};
    }();
    return info;
}

// (TokenHandle, Attributes, NumberOfAttributes, Buffer, Length, ReturnLength), the answer is a TOKEN_SECURITY_ATTRIBUTES_INFORMATION.
// The only attributes are those of a packaged program: WIN://SYSAPPID with the package's full name, the program's name in it and
// the name of the package's family, and WIN://PKG with what kind of package it is.
void set_token_package(const PackageInfo& pkg) {
    if (pkg.full.empty()) return;
    std::lock_guard lk(g_mu);
    if (!g_token) g_token = make_token(user_token_state());
    u64 pkg_flags = 0, pkg_host_id = 0;
    bool has_pkg_host_id = false;
    std::u16string full = pkg.full, app = pkg.app;
    if (const Logon* l = logon_of(*g_token)) {
        if (l->pkg_full[0]) full = l->pkg_full;
        if (l->pkg_app[0]) app = l->pkg_app;
        pkg_flags = l->pkg_flags;
        pkg_host_id = l->pkg_host_id;
        has_pkg_host_id = l->has_pkg_host_id;
    }
    const auto g = groups_of(*g_token);
    const u32 idx = add_logon(logon_id(*g_token), g, full, app, pkg_flags, pkg_host_id, has_pkg_host_id);
    if (idx) g_token->logon = idx;
}

// Both token queries return TOKEN_SECURITY_ATTRIBUTES_INFORMATION. Only the named query filters the list.
// The only attributes are those of a packaged program: WIN://SYSAPPID with the package's full name, the program's name in it and
// the name of the package's family, and WIN://PKG with what kind of package it is (plus WIN://PKGHOSTID when set).
static NTSTATUS security_attributes(const Token& token, u64 names, u32 count, u64 to, u32 len, u32* ret) {
    struct Attribute {
        std::u16string name;
        std::vector<std::u16string> texts;
        u64 number;
    };
    std::vector<Attribute> all, found;
    if (const auto& full = token.package; !full.empty()) {
        const std::u16string app_id = token.package_app_id.empty() ? std::u16string(u"App") : token.package_app_id;
        const std::u16string family = token.package_family.empty() ? family_from_full(full) : token.package_family;
        all.push_back({u"WIN://SYSAPPID", {full, app_id, family}, 0});
        all.push_back({u"WIN://PKG", {}, 3ull << 32 | 5});  // from the Store; a packaged program with full trust
    } else if (const Logon* l = logon_of(token)) {
        if (l->pkg_full[0]) {
            const std::u16string full(l->pkg_full);
            const std::u16string app = l->pkg_app[0] ? std::u16string(l->pkg_app) : u"App";
            all.push_back({u"WIN://SYSAPPID", {full, app, family_from_full(full)}, 0});
        }
        if (l->pkg_full[0] || l->pkg_flags)
            all.push_back({u"WIN://PKG", {}, l->pkg_flags ? l->pkg_flags : (3ull << 32 | 5)});
    }
    if (const Logon* l = logon_of(token); l && l->has_pkg_host_id)
        all.push_back({u"WIN://PKGHOSTID", {}, l->pkg_host_id});
    if (!count) found = std::move(all);
    for (u32 i = 0; i < count; ++i) {
        const u64 at = names + 16 * i;
        if (!AddressSpace::get().readable(at, 16)) return st::ACCESS_VIOLATION;
        const u32 n = *gp<u16>(at);
        const u64 text = *gp<u64>(at + 8);
        if (n && !AddressSpace::get().readable(text, n)) return st::ACCESS_VIOLATION;
        if (all.empty()) continue;
        const std::u16string asked = upcase(std::u16string(gp<char16_t>(text), n / 2));
        for (auto& a : all)
            if (a.name == asked) found.push_back(a);
    }
    if (count && found.empty()) {
        if (ret) {
            if (!AddressSpace::get().writable(reinterpret_cast<u64>(ret), sizeof(u32))) return st::ACCESS_VIOLATION;
            *ret = 0;
        }
        return st::NOT_FOUND;
    }
    const u64 heads = 16, values = heads + 40 * found.size();  // {Version, Reserved, AttributeCount, Attribute pointer}
    u64 texts = values, n = values;
    for (auto& a : found) {
        const u64 size = a.texts.empty() ? 8 : 16 * a.texts.size();
        texts += size, n += size + a.name.size() * 2;
        for (auto& t : a.texts) n += t.size() * 2;
    }
    if (ret) {
        if (!AddressSpace::get().writable(reinterpret_cast<u64>(ret), sizeof(u32))) return st::ACCESS_VIOLATION;
        *ret = u32(n);
    }
    if (len < n) return st::BUFFER_TOO_SMALL;
    if (!AddressSpace::get().writable(to, n)) return st::ACCESS_VIOLATION;
    std::memset(gp<void>(to), 0, n);
    *gp<u16>(to) = 1;
    *gp<u32>(to + 4) = u32(found.size());
    *gp<u64>(to + 8) = to + heads;
    u64 text = to + texts, value = to + values;
    auto put = [&](u64 at, const std::u16string& v) {
        *gp<u16>(at) = *gp<u16>(at + 2) = u16(v.size() * 2);
        *gp<u64>(at + 8) = text;
        std::memcpy(gp<void>(text), v.data(), v.size() * 2);
        text += v.size() * 2;
    };
    for (size_t i = 0; i < found.size(); ++i) {
        const u64 at = to + heads + 40 * i;
        const auto& a = found[i];
        put(at, a.name);
        *gp<u16>(at + 16) = a.texts.empty() ? 2 : 3;  // numbers of 64 bits, strings
        *gp<u32>(at + 24) = a.texts.empty() ? 1 : u32(a.texts.size());
        *gp<u64>(at + 32) = value;
        if (a.texts.empty()) *gp<u64>(value) = a.number, value += 8;
        for (auto& t : a.texts) put(value, t), value += 16;
    }
    return st::SUCCESS;
}

NTSYS(NtQuerySecurityAttributesToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    return security_attributes(*t, c.arg(1), c.arg32(2), c.arg(3), c.arg32(4), out_ptr<u32>(c.arg(5)));
}

// (Token, Class, Information, Length)
NTSYS(NtSetInformationToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    if (c.arg32(1) == 12) {  // TokenSessionId: what is started with the token is in that session.
        if (c.arg32(3) != sizeof(u32)) return st::INFO_LENGTH_MISMATCH;
        if (!AddressSpace::get().readable(c.arg(2), sizeof(u32))) return st::ACCESS_VIOLATION;
        const u32 to = *gp<u32>(c.arg(2));
        if (to == t->session) return st::SUCCESS;
        if (effective_token()->account != Account::System) return st::PRIVILEGE_NOT_HELD;
        if (to > 1) return st::INVALID_PARAMETER;
        t->session = to;  // lsass does so with the token of who logs on
        return st::SUCCESS;
    }
    if (c.arg32(1) == 25) {  // TokenIntegrityLevel
        Group g;
        if (c.arg32(3) < 16 || !read_group(*gp<u64>(c.arg(2)), 0, g) || g.authority != 16 || g.count != 1) return st::INVALID_PARAMETER;
        if (g.subs[0] < integrity(*t)) t->trust = g.subs[0] < 0x1000 ? 3 : g.subs[0] < 0x2000 ? 2 : g.subs[0] < 0x3000 ? 1 : t->trust;
    }
    if (c.arg32(1) == 39) {  // TokenSecurityAttributes (TOKEN_SECURITY_ATTRIBUTES_AND_OPERATION_INFORMATION)
        if (c.arg32(3) < 16 || !AddressSpace::get().readable(c.arg(2), 16)) return st::INFO_LENGTH_MISMATCH;
        const u64 attrs = *gp<u64>(c.arg(2));
        const u64 ops = *gp<u64>(c.arg(2) + 8);
        if (attrs && AddressSpace::get().readable(attrs, 16)) {
            const u32 count = *gp<u32>(attrs + 4);
            const u64 arr = *gp<u64>(attrs + 8);
            std::u16string pkg_full, pkg_app;
            u64 pkg_flags = 0, pkg_host_id = 0;
            bool has_pkg_host_id = false;
            bool changed = false;
            if (const Logon* l = logon_of(*t)) {
                pkg_full = l->pkg_full;
                pkg_app = l->pkg_app;
                pkg_flags = l->pkg_flags;
                pkg_host_id = l->pkg_host_id;
                has_pkg_host_id = l->has_pkg_host_id;
            }
            for (u32 i = 0; i < count && arr && AddressSpace::get().readable(arr + 40 * i, 40); ++i) {
                const u64 a = arr + 40 * i;
                const u32 nlen = *gp<u16>(a);
                const u64 nptr = *gp<u64>(a + 8);
                const u16 vtype = *gp<u16>(a + 16);
                const u32 vcnt = *gp<u32>(a + 24);
                const u64 vptr = *gp<u64>(a + 32);
                const u32 op = (ops && AddressSpace::get().readable(ops + 4 * i, 4)) ? *gp<u32>(ops + 4 * i) : 0;
                if (!nlen || !AddressSpace::get().readable(nptr, nlen)) continue;
                const std::u16string name = upcase(std::u16string(gp<char16_t>(nptr), nlen / 2));
                PN_INFO("[token] set attr %s op=%u type=%u count=%u", narrow(name).c_str(), op, vtype, vcnt);
                if (name == u"WIN://SYSAPPID") {
                    if (op == 3) { pkg_full.clear(); pkg_app.clear(); changed = true; }
                    else if (vtype == 3 && vcnt >= 2 && vptr && AddressSpace::get().readable(vptr, 32)) {
                        const u16 l0 = *gp<u16>(vptr), l1 = *gp<u16>(vptr + 16);
                        const u64 p0 = *gp<u64>(vptr + 8), p1 = *gp<u64>(vptr + 24);
                        if (l0 && l1 && AddressSpace::get().readable(p0, l0) && AddressSpace::get().readable(p1, l1)) {
                            pkg_full.assign(gp<char16_t>(p0), l0 / 2);
                            pkg_app.assign(gp<char16_t>(p1), l1 / 2);
                            changed = true;
                        }
                    }
                } else if (name == u"WIN://PKG") {
                    if (op == 3) { pkg_flags = 0; changed = true; }
                    else if (vtype == 2 && vcnt >= 1 && vptr && AddressSpace::get().readable(vptr, 8)) {
                        pkg_flags = *gp<u64>(vptr);
                        changed = true;
                    }
                } else if (name == u"WIN://PKGHOSTID") {
                    if (op == 3) { pkg_host_id = 0; has_pkg_host_id = false; changed = true; }
                    else if (vtype == 2 && vcnt >= 1 && vptr && AddressSpace::get().readable(vptr, 8)) {
                        pkg_host_id = *gp<u64>(vptr);
                        has_pkg_host_id = true;
                        changed = true;
                    }
                }
            }
            if (changed) {
                const u64 id = logon_of(*t) ? logon_of(*t)->id : logon_id(t->account);
                const u32 idx = add_logon(id, groups_of(*t), pkg_full, pkg_app, pkg_flags, pkg_host_id, has_pkg_host_id);
                if (idx) t->logon = idx;
            }
        }
        return st::SUCCESS;
    }
    return st::SUCCESS;
}

// NtDuplicateToken(Token, Access, ObjectAttributes, EffectiveOnly, TokenType, NewToken)
NTSYS(NtDuplicateToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    auto n = make_token(token_state(t.get()));
    copy_package(*n, *t);
    n->impersonation = c.arg32(4) == 2;
    // The level comes with OBJECT_ATTRIBUTES.SecurityQualityOfService.
    if (u64 qos = c.arg(2) ? *gp<u64>(c.arg(2) + 0x28) : 0) n->level = *gp<u32>(qos + 4) & 3;
    put_word(c.arg(5), handles().insert(n, c.arg32(1), handle_attributes(c.arg(2))));
    return st::SUCCESS;
}

// NtFilterToken(Existing, Flags, SidsToDisable, PrivilegesToDelete, RestrictedSids, NewToken)
NTSYS(NtFilterToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(0), s);
    if (!t) return s;
    auto n = make_token(token_state(t.get()));
    copy_package(*n, *t);
    const u32 flags = c.arg32(1);
    if (u64 off = c.arg(2))  // TOKEN_GROUPS. Of the groups only Administrators makes a difference here.
        for (u32 i = 0; i < *gp<u32>(off); ++i) {
            Group g;
            if (read_group(*gp<u64>(off + 8 + 16 * i), 0, g) && is_admins(g)) n->limited = true;
        }
    if (flags & 1) n->bare = true;  // DISABLE_MAX_PRIVILEGE
    if (flags & 4) {                // LUA_TOKEN: what a program gets that did not ask for an administrator
        n->limited = true;
        if (!n->trust) n->trust = 1;
    }
    n->enabled &= held(*n);
    put_word(c.arg(5), handles().insert(n, 0xF01FF));
    return st::SUCCESS;
}

// NtCreateLowBoxToken(NewToken, Existing, Access, ObjectAttributes, PackageSid, CapabilityCount, Capabilities, HandleCount, Handles).
// A token for a process in an AppContainer. Nothing here keeps such a process apart: it is the existing token once more, and says so
// when it is asked (TokenIsAppContainer).
NTSYS(NtCreateLowBoxToken) {
    NTSTATUS s;
    auto t = token_of(c, c.arg(1), s);
    if (!t) return s;
    auto n = make_token(token_state(t.get()));
    copy_package(*n, *t);
    put_word(c.arg(0), handles().insert(n, c.arg32(2), handle_attributes(c.arg(3))));
    return st::SUCCESS;
}

NTSYS(NtCompareTokens) {
    NTSTATUS s;
    auto a = token_of(c, c.arg(0), s);
    if (!a) return s;
    auto b = token_of(c, c.arg(1), s);
    if (!b) return s;
    *gp<u8>(c.arg(2)) = a->account == b->account && a->logon == b->logon && a->limited == b->limited && a->bare == b->bare;
    return st::SUCCESS;
}

NTSYS(NtAllocateLocallyUniqueId) {
    *gp<u64>(c.arg(0)) = next_luid();
    return st::SUCCESS;
}

}  // namespace pn
