// Security descriptors. Nothing here is enforced; they are what programs read, and what a program sets is given back.
// A file gets one by where it is, unless a program gave it one: that one is kept beside the file, in an extended attribute of the host's,
// because programs look at what they or others wrote (the Recycle Bin does, and OpenSSH refuses a config or a key that others may read).
//   - the drive's own folder and what Windows' setup makes there, and anything in Windows or Program Files: TrustedInstaller (the first
//     two) or Administrators, with SYSTEM, Administrators, and read/run for Users;
//   - a user's own folders, C:\Users\...: that user, with SYSTEM, Administrators and the user having all;
//   - anything else: the user, and Everyone may do anything.
// That of a registry key is kept with the key: crypt32 makes its list of the user's root certificates again if it does not have the one
// that it was given.
#include <strings.h>
#include <sys/stat.h>
#include <sys/xattr.h>

#include <cstring>
#include <initializer_list>
#include <string>

#include "../file.hpp"
#include "../fs.hpp"
#include "../log.hpp"
#include "../registry.hpp"
#include "../syscall.hpp"
#include "../thread.hpp"
#include "../win32k/session.hpp"
#include "token.hpp"

namespace pn {

namespace {

constexpr char kSecurity[] = "user.nt.security";
constexpr u32 kOwner = 1, kGroup = 2, kDacl = 4, kLabel = 0x10;
constexpr u32 kProtectDacl = 0x80000000, kUnprotectDacl = 0x20000000;
constexpr u16 kSaclPresent = 0x10, kDaclPresent = 0x4, kDaclBits = 0x4 | 0x8 | 0x100 | 0x400 | 0x1000, kDaclProtected = 0x1000, kSelfRelative = 0x8000;
constexpr size_t kMax = 3000;  // what the host keeps with the file at most

struct Descriptor {
    u16 control = 0;  // of the DACL only
    std::string owner, group, dacl, label;  // of the SACL only the label is ever asked for
};

u32 sid_size(u64 sid) { return 8 + 4u * gp<u8>(sid)[1]; }

// Either form: absolute (pointers) or self-relative (offsets).
Descriptor read_descriptor(u64 sd) {
    Descriptor d;
    u16 control = *gp<u16>(sd + 2);
    bool relative = control & kSelfRelative;
    auto part = [&](int i) -> u64 {
        if (!relative) return *gp<u64>(sd + 8 + 8 * i);
        u32 off = *gp<u32>(sd + 4 + 4 * i);
        return off ? sd + off : 0;
    };
    d.control = control & kDaclBits;
    if (u64 p = part(0)) d.owner.assign(gp<char>(p), sid_size(p));
    if (u64 p = part(1)) d.group.assign(gp<char>(p), sid_size(p));
    if (u64 p = part(2); p && (control & kSaclPresent)) d.label.assign(gp<char>(p), *gp<u16>(p + 2));
    if (u64 p = part(3); p && (control & kDaclPresent)) d.dacl.assign(gp<char>(p), *gp<u16>(p + 2));
    return d;
}

std::string write_descriptor(const Descriptor& d, u32 what) {
    std::string out(20, '\0');
    u16 control = kSelfRelative;
    auto part = [&](int at, const std::string& bytes) {
        if (bytes.empty()) return;
        u32 off = static_cast<u32>(out.size());
        std::memcpy(&out[at], &off, 4);
        out += bytes;
        out.resize(align_up(out.size(), 4));
    };
    out[0] = 1;  // SECURITY_DESCRIPTOR_REVISION
    if (what & kOwner) part(4, d.owner);
    if (what & kGroup) part(8, d.group);
    if (what & kDacl) {
        control |= d.control;
        part(16, d.dacl);
    }
    if ((what & kLabel) && !d.label.empty()) {
        control |= kSaclPresent;
        part(12, d.label);
    }
    std::memcpy(&out[2], &control, 2);
    return out;
}

struct Ace {
    u32 mask;
    u8 authority;
    std::initializer_list<u32> sid;
};

std::string make_dacl(std::initializer_list<Ace> aces, u8 flags) {
    std::string out(8, '\0');
    u16 count = 0;
    for (const Ace& a : aces) {
        alignas(4) u8 b[48] = {};
        const u16 size = static_cast<u16>(8 + write_sid(reinterpret_cast<u64>(b) + 8, a.authority, a.sid));
        b[1] = flags;
        std::memcpy(b + 2, &size, 2);
        std::memcpy(b + 4, &a.mask, 4);
        out.append(reinterpret_cast<char*>(b), size);
        ++count;
    }
    const u16 size = static_cast<u16>(out.size());
    out[0] = 2;  // ACL_REVISION
    std::memcpy(&out[2], &size, 2);
    std::memcpy(&out[4], &count, 2);
    return out;
}

constexpr u32 kAll = 0x1F01FF, kReadAndRun = 0x1200A9;
constexpr u8 kInherit = 3;  // OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE

Descriptor default_descriptor(Account owner = Account::User) {
    Descriptor d;
    alignas(4) u8 b[64] = {};
    d.owner.assign(reinterpret_cast<char*>(b), write_account_sid(reinterpret_cast<u64>(b), owner));
    d.group = d.owner;
    d.dacl = make_dacl({{kAll, 1, {0}}}, kInherit);  // Everyone
    d.control = kDaclPresent;
    return d;
}

// 0: neither, 1: the drive with Windows or a folder that Windows' setup makes there, 2: what is in such a folder.
int system_place(const std::string& path) {
    const std::string& c = volumes().front().host;
    if (path.compare(0, c.size(), c) != 0) return 0;
    if (path.size() <= c.size() + 1) return 1;
    if (path[c.size()] != '/') return 0;
    const size_t from = c.size() + 1, end = path.find('/', from);
    const std::string top = path.substr(from, end == std::string::npos ? end : end - from);
    bool ours = false;
    for (const char* name : {"Windows", "Program Files", "Program Files (x86)"}) ours |= !strcasecmp(top.c_str(), name);
    if (!ours) return 0;
    if (end == std::string::npos) return 1;
    // Everyone may put something there.
    return !strncasecmp(path.c_str() + from, "Windows/Temp", 12) && (path.size() == from + 12 || path[from + 12] == '/') ? 0 : 2;
}

Descriptor system_descriptor(int place, bool directory) {
    Descriptor d;
    alignas(4) u8 b[64] = {};
    const u64 at = reinterpret_cast<u64>(b);
    // TrustedInstaller, and Administrators for what was installed
    const u32 n = place == 1 ? write_sid(at, 5, {80, 956008885, 3418522649, 1831038044, 1853292631, 2271478464}) : write_sid(at, 5, {32, 544});
    d.owner.assign(reinterpret_cast<char*>(b), n);
    d.group = d.owner;
    // SYSTEM, Administrators, Users
    d.dacl = make_dacl({{kAll, 5, {18}}, {kAll, 5, {32, 544}}, {kReadAndRun, 5, {32, 545}}}, directory ? kInherit : 0);
    d.control = kDaclPresent;
    return d;
}

// A user's own folders: what a program writes there belongs to the user, SYSTEM and Administrators, as Windows' profile does.
bool user_place(const std::string& path) {
    const std::string& c = volumes().front().host;
    if (path.compare(0, c.size(), c) != 0 || path.size() <= c.size() + 1 || path[c.size()] != '/') return false;
    const size_t from = c.size() + 1, end = path.find('/', from);
    return !strcasecmp(path.substr(from, end == std::string::npos ? end : end - from).c_str(), "Users");
}

Descriptor user_descriptor(bool directory) {
    Descriptor d;
    alignas(4) u8 b[64] = {};
    const u64 at = reinterpret_cast<u64>(b);
    const u32 n = write_account_sid(at, Account::User);
    d.owner.assign(reinterpret_cast<char*>(b), n);
    d.group = d.owner;
    // SYSTEM, Administrators, the user
    d.dacl = make_dacl({{kAll, 5, {18}}, {kAll, 5, {32, 544}}, {kAll, 5, {21, 1385281523, 3014575127, 2380912836, 1000}}}, directory ? kInherit : 0);
    d.control = kDaclPresent;
    return d;
}

Descriptor descriptor_of(const std::string& path) {
    if (path.empty()) return default_descriptor();
    char b[kMax];
    const ssize_t n = getxattr(path.c_str(), kSecurity, b, sizeof b);
    if (n >= 20) return read_descriptor(reinterpret_cast<u64>(b));
    const int place = system_place(path);
    struct stat sb;
    const bool directory = stat(path.c_str(), &sb) == 0 && S_ISDIR(sb.st_mode);
    if (place) return system_descriptor(place, directory);
    if (user_place(path)) return user_descriptor(directory);
    return default_descriptor();
}

// What NtSetSecurityObject changes of it.
void change_descriptor(Descriptor& d, u64 sd, u32 what) {
    Descriptor given = read_descriptor(sd);
    if ((what & kOwner) && !given.owner.empty()) d.owner = given.owner;
    if ((what & kGroup) && !given.group.empty()) d.group = given.group;
    if ((what & kDacl) && (given.control & kDaclPresent)) {
        d.dacl = given.dacl;
        d.control = given.control;
        if (what & kProtectDacl) d.control |= kDaclProtected;
        if (what & kUnprotectDacl) d.control &= ~kDaclProtected;
    }
    if (what & kLabel) d.label = given.label;
}

std::shared_ptr<RegNode> key_of(u64 handle) {
    auto o = handles().get(handle);
    return o && o->type == ObjType::Key ? key_node(o.get()) : nullptr;
}

Descriptor descriptor_of(RegNode& key) {
    RegistryLock lk;
    return key.security.empty() ? default_descriptor(process_token()->account) : read_descriptor(reinterpret_cast<u64>(key.security.data()));
}

std::string path_of(u64 handle) {
    auto o = handles().get(handle);
    return o && o->type == ObjType::File ? static_cast<File*>(o.get())->host_path : std::string();
}

std::shared_ptr<File> pipe_of(u64 handle) {
    auto o = handles().get(handle);
    auto f = o && o->type == ObjType::File ? std::static_pointer_cast<File>(o) : nullptr;
    return f && f->dev == Device::Pipe ? f : nullptr;
}

Descriptor descriptor_of(const File& pipe) {
    const std::string sd = pipe_security(pipe);
    return sd.empty() ? default_descriptor(process_token()->account) : read_descriptor(reinterpret_cast<u64>(sd.data()));
}

// Desktops and window stations are no handles of the kernel's: there is one of each (win32k/misc.cpp).
bool has_descriptor(u64 handle) {
    return handles().get(handle) || handle == kCurrentProcess || handle == kCurrentThread || win32k::desktop_or_station(handle);
}

// Tokens, processes and threads always have a mandatory label, and programs count on it: the sandbox of Chromium takes the
// first ACE without looking whether there is one. Files have one only if somebody gave it to them.
std::string label_of(u64 handle) {
    u32 mask = 3;  // SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, NO_READ_UP
    std::shared_ptr<Token> token;
    if (handle != kCurrentProcess && handle != kCurrentThread) {
        auto o = handles().get(handle);
        if (!o) return {};
        if (o->type == ObjType::Token) token = std::static_pointer_cast<Token>(o), mask = 1;
        else if (o->type != ObjType::Process && o->type != ObjType::Thread) return {};
    }
    if (!token) token = process_token();
    u8 b[40] = {};
    const u32 sid = write_sid(reinterpret_cast<u64>(b) + 16, 16, {integrity(*token)});
    const u16 ace = static_cast<u16>(8 + sid), acl = static_cast<u16>(8 + ace), count = 1;
    b[0] = 2;  // ACL_REVISION
    std::memcpy(b + 2, &acl, 2);
    std::memcpy(b + 4, &count, 2);
    b[8] = 0x11;  // SYSTEM_MANDATORY_LABEL_ACE_TYPE
    std::memcpy(b + 10, &ace, 2);
    std::memcpy(b + 12, &mask, 4);
    return std::string(reinterpret_cast<char*>(b), acl);
}

}  // namespace

std::string new_security(u64 sd) {
    Descriptor d = default_descriptor(process_token()->account);
    change_descriptor(d, sd, kOwner | kGroup | kDacl);
    // The generic rights become those of a file: CreateNamedPipe without a descriptor gives a DACL with them.
    for (size_t at = 8; at + 8 <= d.dacl.size();) {
        u16 size;
        u32 mask;
        std::memcpy(&size, &d.dacl[at + 2], 2), std::memcpy(&mask, &d.dacl[at + 4], 4);
        if (mask & 0x80000000) mask |= 0x120089;
        if (mask & 0x40000000) mask |= 0x120116;
        if (mask & 0x20000000) mask |= 0x1200A0;
        if (mask & 0x10000000) mask |= kAll;
        mask &= 0x0FFFFFFF;
        std::memcpy(&d.dacl[at + 4], &mask, 4);
        if (size < 8) break;
        at += size;
    }
    return write_descriptor(d, kOwner | kGroup | kDacl);
}

void set_file_security(const std::string& path, u64 sd, u32 what) {
    Descriptor d = descriptor_of(path);
    change_descriptor(d, sd, what);
    std::string all = write_descriptor(d, kOwner | kGroup | kDacl);
    if (all.size() > kMax || setxattr(path.c_str(), kSecurity, all.data(), all.size(), 0) != 0)
        PN_INFO("[file] the security descriptor of %s is not kept (%zu bytes)", path.c_str(), all.size());
}

// NtQuerySecurityObject(Handle, SecurityInformation, Descriptor, Length, LengthNeeded)
NTSYS(NtQuerySecurityObject) {
    if (!has_descriptor(c.arg(0))) return st::INVALID_HANDLE;
    const std::string path = path_of(c.arg(0));
    const auto key = key_of(c.arg(0));
    // What is no file belongs to who asks: a service that makes a pipe looks whether it is its own.
    const auto pipe = pipe_of(c.arg(0));
    Descriptor d = key ? descriptor_of(*key) : pipe ? descriptor_of(*pipe) : path.empty() ? default_descriptor(process_token()->account) : descriptor_of(path);
    if (!key && c.arg32(1) & kLabel) d.label = label_of(c.arg(0));
    std::string sd = write_descriptor(d, c.arg32(1));
    if (c.arg(4)) *gp<u32>(c.arg(4)) = static_cast<u32>(sd.size());
    if (c.arg32(3) < sd.size()) return st::BUFFER_TOO_SMALL;
    std::memcpy(gp<void>(c.arg(2)), sd.data(), sd.size());
    return st::SUCCESS;
}

// NtSetSecurityObject(Handle, SecurityInformation, Descriptor)
NTSYS(NtSetSecurityObject) {
    if (!has_descriptor(c.arg(0))) return st::INVALID_HANDLE;
    if (!c.arg(2)) return st::ACCESS_VIOLATION;
    if (std::string path = path_of(c.arg(0)); !path.empty()) set_file_security(path, c.arg(2), c.arg32(1));
    if (const auto pipe = pipe_of(c.arg(0))) {
        Descriptor d = descriptor_of(*pipe);
        change_descriptor(d, c.arg(2), c.arg32(1));
        set_pipe_security(*pipe, write_descriptor(d, kOwner | kGroup | kDacl));
    }
    if (const auto key = key_of(c.arg(0))) {
        RegistryLock lk;
        Descriptor d = descriptor_of(*key);
        change_descriptor(d, c.arg(2), c.arg32(1));
        return reg_set_security(*key, write_descriptor(d, kOwner | kGroup | kDacl | kLabel));
    }
    return st::SUCCESS;
}

}  // namespace pn
