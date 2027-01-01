// Registry system calls over the tree in registry.cpp.
#include <cstring>

#include "../file.hpp"
#include "../fs.hpp"
#include "../log.hpp"
#include "../registry.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "accounts.hpp"
#include "keywatch.hpp"
#include "token.hpp"
#include "triggers.hpp"

namespace pn {

namespace {

constexpr u32 OBJ_OPENLINK = 0x100;

struct Key : Object {
    explicit Key(std::shared_ptr<RegNode> n) : Object(ObjType::Key), node(std::move(n)) {}
    ~Key() override {
        if (watch) end_key_watch(*watch);
    }
    std::shared_ptr<RegNode> node;
    std::shared_ptr<KeyWatch> watch;
};

std::shared_ptr<Key> key_of(u64 h, NTSTATUS& s) {
    auto k = ref_as<Key>(h, ObjType::Key, s);
    if (k && k->node->deleted) {
        s = reg::KEY_DELETED;
        return nullptr;
    }
    return k;
}

u64 open_handle(std::shared_ptr<RegNode> n, u32 access, u32 attributes) {
    auto k = std::make_shared<Key>(n);
    k->name = reg_path(*n);
    return handles().insert(k, access, attributes);
}

}  // namespace

std::u16string key_path(Object* o) { return reg_path(*static_cast<Key*>(o)->node); }

std::shared_ptr<RegNode> key_node(Object* o) { return static_cast<Key*>(o)->node; }

std::shared_ptr<Object> open_key_path(const std::u16string& path) {
    RegistryLock lk;
    std::shared_ptr<RegNode> n;
    if (!nt_success(reg_open(path, false, n)) || !n) return nullptr;
    auto k = std::make_shared<Key>(n);
    k->name = path;
    return k;
}

namespace {

u32 attributes_of(u64 oa) { return oa ? gp<ObjectAttributes>(oa)->Attributes : 0; }

// Writes a host-built record to a caller buffer the way the key and value queries do:
// too small for the fixed part is an error, too small for the rest is a partial copy.
NTSTATUS copy_out(const std::vector<u8>& blob, u32 fixed, u64 buf, u32 len, u64 result_len) {
    if (result_len) *gp<u32>(result_len) = static_cast<u32>(blob.size());
    if (len < fixed) return st::BUFFER_TOO_SMALL;
    if (!AddressSpace::get().writable(buf, std::min<u64>(len, blob.size()))) return st::ACCESS_VIOLATION;
    std::memcpy(gp<void>(buf), blob.data(), std::min<size_t>(len, blob.size()));
    return len < blob.size() ? st::BUFFER_OVERFLOW : st::SUCCESS;
}

struct Builder {
    std::vector<u8> b;
    explicit Builder(size_t fixed) : b(fixed, 0) {}
    template <typename T>
    void at(size_t off, T v) {
        std::memcpy(&b[off], &v, sizeof(T));
    }
    size_t append(const void* p, size_t n) {
        size_t off = b.size();
        b.insert(b.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + n);
        return off;
    }
    size_t append(const std::u16string& s) { return append(s.data(), s.size() * 2); }
    void align(size_t a) {
        while (b.size() % a) b.push_back(0);
    }
};

struct Stats {
    u32 subkeys = 0, max_name = 0, max_class = 0, values = 0, max_value_name = 0, max_value_data = 0;
};

Stats stats_of(RegNode& n) {
    reg_load(n);
    Stats s;
    s.subkeys = static_cast<u32>(n.kids.size());
    for (size_t i = 0; i < n.kids.size(); ++i) s.max_name = std::max<u32>(s.max_name, static_cast<u32>(reg_kid_name_size(n, i) * 2));
    for (auto& k : n.made) s.max_class = std::max<u32>(s.max_class, static_cast<u32>(k->cls.size() * 2));
    for (auto& v : n.values) {
        ++s.values;
        s.max_value_name = std::max<u32>(s.max_value_name, static_cast<u32>(v.name.size() * 2));
        s.max_value_data = std::max<u32>(s.max_value_data, static_cast<u32>(v.data.size()));
    }
    return s;
}

// KEY_*_INFORMATION for a key, as the query classes number them.
NTSTATUS key_info(RegNode& n, u32 cls, std::vector<u8>& out, u32& fixed) {
    switch (cls) {
        case 0: {  // KeyBasicInformation {LastWriteTime, TitleIndex, NameLength, Name[]}
            Builder b(0x10);
            b.at<u64>(0, n.last_write);
            b.at<u32>(0xC, static_cast<u32>(n.name.size() * 2));
            b.append(n.name);
            out = std::move(b.b);
            fixed = 0x10;
            return st::SUCCESS;
        }
        case 1: {  // KeyNodeInformation {LastWriteTime, TitleIndex, ClassOffset, ClassLength, NameLength, Name[]}
            Builder b(0x18);
            b.at<u64>(0, n.last_write);
            b.at<u32>(0x14, static_cast<u32>(n.name.size() * 2));
            b.append(n.name);
            if (!n.cls.empty()) {
                b.at<u32>(0xC, static_cast<u32>(b.append(n.cls)));
                b.at<u32>(0x10, static_cast<u32>(n.cls.size() * 2));
            } else {
                b.at<u32>(0xC, 0xFFFFFFFF);
            }
            out = std::move(b.b);
            fixed = 0x18;
            return st::SUCCESS;
        }
        case 2: {  // KeyFullInformation
            Stats s = stats_of(n);
            Builder b(0x2C);
            b.at<u64>(0, n.last_write);
            b.at<u32>(0xC, n.cls.empty() ? 0xFFFFFFFF : 0x2C);
            b.at<u32>(0x10, static_cast<u32>(n.cls.size() * 2));
            b.at<u32>(0x14, s.subkeys);
            b.at<u32>(0x18, s.max_name);
            b.at<u32>(0x1C, s.max_class);
            b.at<u32>(0x20, s.values);
            b.at<u32>(0x24, s.max_value_name);
            b.at<u32>(0x28, s.max_value_data);
            b.append(n.cls);
            out = std::move(b.b);
            fixed = 0x2C;
            return st::SUCCESS;
        }
        case 3: {  // KeyNameInformation {NameLength, Name[]}: the full path
            std::u16string p = reg_path(n);
            Builder b(4);
            b.at<u32>(0, static_cast<u32>(p.size() * 2));
            b.append(p);
            out = std::move(b.b);
            fixed = 4;
            return st::SUCCESS;
        }
        case 4: {  // KeyCachedInformation
            Stats s = stats_of(n);
            Builder b(0x28);
            b.at<u64>(0, n.last_write);
            b.at<u32>(0xC, s.subkeys);
            b.at<u32>(0x10, s.max_name);
            b.at<u32>(0x14, s.values);
            b.at<u32>(0x18, s.max_value_name);
            b.at<u32>(0x1C, s.max_value_data);
            b.at<u32>(0x20, static_cast<u32>(n.name.size() * 2));
            out = std::move(b.b);
            fixed = 0x28;
            return st::SUCCESS;
        }
        case 5:    // KeyFlagsInformation {Wow64Flags, KeyFlags, ControlFlags}
            out.assign(12, 0);
            fixed = 12;
            return st::SUCCESS;
        case 6:    // KeyVirtualizationInformation
        case 7:    // KeyHandleTagsInformation
        case 8:    // KeyTrustInformation
        case 9:    // KeyLayerInformation
            out.assign(4, 0);
            fixed = 4;
            return st::SUCCESS;
        default:
            PN_INFO("[registry] key information class %u not supported", cls);
            return st::INVALID_INFO_CLASS;
    }
}

// KEY_VALUE_*_INFORMATION.
NTSTATUS value_info(const RegValue& v, u32 cls, std::vector<u8>& out, u32& fixed) {
    u32 nlen = static_cast<u32>(v.name.size() * 2);
    u32 dlen = static_cast<u32>(v.data.size());
    switch (cls) {
        case 0: {  // KeyValueBasicInformation {TitleIndex, Type, NameLength, Name[]}
            Builder b(0xC);
            b.at<u32>(4, v.type);
            b.at<u32>(8, nlen);
            b.append(v.name);
            out = std::move(b.b);
            fixed = 0xC;
            return st::SUCCESS;
        }
        case 1:    // KeyValueFullInformation {TitleIndex, Type, DataOffset, DataLength, NameLength, Name[]}
        case 3: {  // KeyValueFullInformationAlign64
            Builder b(0x14);
            b.at<u32>(4, v.type);
            b.at<u32>(0xC, dlen);
            b.at<u32>(0x10, nlen);
            b.append(v.name);
            b.align(cls == 3 ? 8 : 4);
            b.at<u32>(8, static_cast<u32>(b.b.size()));
            b.append(v.data.data(), dlen);
            out = std::move(b.b);
            fixed = 0x14;
            return st::SUCCESS;
        }
        case 2: {  // KeyValuePartialInformation {TitleIndex, Type, DataLength, Data[]}
            Builder b(0xC);
            b.at<u32>(4, v.type);
            b.at<u32>(8, dlen);
            b.append(v.data.data(), dlen);
            out = std::move(b.b);
            fixed = 0xC;
            return st::SUCCESS;
        }
        case 4: {  // KeyValuePartialInformationAlign64 {Type, DataLength, Data[]}
            Builder b(8);
            b.at<u32>(0, v.type);
            b.at<u32>(4, dlen);
            b.append(v.data.data(), dlen);
            out = std::move(b.b);
            fixed = 8;
            return st::SUCCESS;
        }
        default:
            PN_INFO("[registry] value information class %u not supported", cls);
            return st::INVALID_INFO_CLASS;
    }
}

NTSTATUS open_key(Call& c, u64 handle_out, u32 access, u64 oa, u32 options) {
    std::u16string path;
    NTSTATUS s = object_path(oa, path);
    if (!nt_success(s)) return s;
    bool open_link = (attributes_of(oa) & OBJ_OPENLINK) || (options & reg::OPTION_OPEN_LINK);
    std::shared_ptr<RegNode> n;
    s = reg_open(path, open_link, n);
    PN_TRACE("    key %s -> %08x", narrow(path).c_str(), s);
    if (!nt_success(s)) return s;
    // The accounts of services: others than administrators cannot look into them, by which scripts tell the two apart.
    if (std::u16string up = upcase(path); up.starts_with(u"\\REGISTRY\\USER\\S-1-5-19") || up.starts_with(u"\\REGISTRY\\USER\\S-1-5-20"))
        if (effective_token()->limited) return st::ACCESS_DENIED;
    *gp<u64>(handle_out) = open_handle(n, access, attributes_of(oa));
    (void)c;
    return st::SUCCESS;
}

}  // namespace

NTSYS(NtOpenKey) { return open_key(c, c.arg(0), c.arg32(1), c.arg(2), 0); }
NTSYS(NtOpenKeyEx) { return open_key(c, c.arg(0), c.arg32(1), c.arg(2), c.arg32(3)); }
NTSYS(NtOpenKeyTransacted) { return open_key(c, c.arg(0), c.arg32(1), c.arg(2), 0); }
NTSYS(NtOpenKeyTransactedEx) { return open_key(c, c.arg(0), c.arg32(1), c.arg(2), c.arg32(3)); }

NTSYS(NtCreateKey) {
    // (KeyHandle, DesiredAccess, ObjectAttributes, TitleIndex, Class, CreateOptions, Disposition)
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    std::u16string cls = c.arg(4) ? read_ustr(c.arg(4)) : std::u16string();
    u32 options = c.arg32(5);
    if (attributes_of(c.arg(2)) & OBJ_OPENLINK) options |= reg::OPTION_OPEN_LINK;
    std::shared_ptr<RegNode> n;
    bool created = false;
    s = reg_create(path, options, cls, n, created);
    PN_TRACE("    key %s -> %08x%s", narrow(path).c_str(), s, created ? " (created)" : "");
    if (!nt_success(s)) return s;
    *gp<u64>(c.arg(0)) = open_handle(n, c.arg32(1), attributes_of(c.arg(2)));
    if (c.arg(6)) *gp<u32>(c.arg(6)) = created ? 1 : 2;  // REG_CREATED_NEW_KEY / REG_OPENED_EXISTING_KEY
    return st::SUCCESS;
}

NTSYS(NtCreateKeyTransacted) {
    // (KeyHandle, DesiredAccess, ObjectAttributes, TitleIndex, Class, CreateOptions, Transaction, Disposition)
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    std::shared_ptr<RegNode> n;
    bool created = false;
    s = reg_create(path, c.arg32(5), c.arg(4) ? read_ustr(c.arg(4)) : std::u16string(), n, created);
    if (!nt_success(s)) return s;
    *gp<u64>(c.arg(0)) = open_handle(n, c.arg32(1), attributes_of(c.arg(2)));
    if (c.arg(7)) *gp<u32>(c.arg(7)) = created ? 1 : 2;
    return st::SUCCESS;
}

NTSYS(NtQueryKey) {
    // (KeyHandle, KeyInformationClass, KeyInformation, Length, ResultLength)
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    RegistryLock lk;
    std::vector<u8> blob;
    u32 fixed;
    s = key_info(*k->node, c.arg32(1), blob, fixed);
    if (!nt_success(s)) return s;
    return copy_out(blob, fixed, c.arg(2), c.arg32(3), c.arg(4));
}

NTSYS(NtEnumerateKey) {
    // (KeyHandle, Index, KeyInformationClass, KeyInformation, Length, ResultLength)
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    RegistryLock lk;
    reg_load(*k->node);
    u32 index = c.arg32(1);
    if (index >= k->node->kids.size()) return st::NO_MORE_ENTRIES;
    std::vector<u8> blob;
    u32 fixed;
    RegNode peeked;
    if (c.arg32(2) <= 1 && reg_peek_kid(*k->node, index, peeked)) {  // no more than its name, as most who go through all want
        s = key_info(peeked, c.arg32(2), blob, fixed);
    } else {
        const std::shared_ptr<RegNode> kid = reg_kid(*k->node, index);
        reg_load(*kid);
        s = key_info(*kid, c.arg32(2), blob, fixed);
    }
    if (!nt_success(s)) return s;
    return copy_out(blob, fixed, c.arg(3), c.arg32(4), c.arg(5));
}

// lsass.exe makes its databases only while Windows Setup runs, and to everybody else setup is over
// (registry_init). So on a new root it is told otherwise, once.
static bool setup_for_lsass(const std::u16string& value) {
    return making_accounts() && upcase(value) == u"SYSTEMSETUPINPROGRESS";
}

// services.exe asks about a service that a program installed, and that starts by itself.
static bool asks_of_programs(RegNode& key) {
    static const bool asks = narrow(process().image_path).ends_with("services.exe");
    if (!asks || key.hive) return false;
    const RegValue *start = reg_value(key, u"Start"), *group = reg_value(key, u"Group");
    return start && !group && start->data.size() == 4 && start->data[0] == 2;
}

// Whether it is to start after the others: always. Windows' own come first, and programs that use COM wait for all that start by
// themselves.
static bool starts_later(const std::u16string& name, RegNode& key) { return upcase(name) == u"DELAYEDAUTOSTART" && asks_of_programs(key); }

// Those that start later start one by one, each when the one before runs, and the local session manager is one of them. A service that
// asks for the sessions before it says that it runs would wait for the session manager, and that for the service, until the service
// manager gives up after two minutes. On Windows the session manager runs long before, so here they need it.
static bool needs_sessions(const std::u16string& name, RegNode& key, const RegValue* v, RegValue& needs) {
    if (upcase(name) != u"DEPENDONSERVICE" || (v && v->type != reg::REG_MULTI_SZ) || !asks_of_programs(key)) return false;
    // It can say so itself, also because a program wrote back what the service manager told it.
    const auto has = v ? std::u16string_view(reinterpret_cast<const char16_t*>(v->data.data()), v->data.size() / 2) : std::u16string_view();
    for (size_t i = 0, e; i < has.size() && has[i]; i = e + 1) {
        e = std::min(has.find(u'\0', i), has.size());
        if (upcase(std::u16string(has.substr(i, e - i))) == u"LSM") return false;
    }
    static const bool there = [] {
        ResolvedPath lsm;
        return nt_success(resolve_nt_path(u"\\SystemRoot\\System32\\lsm.dll", lsm)) && lsm.exists;
    }();
    if (!there) return false;
    const std::u16string one(u"LSM\0\0", v && v->data.size() > 2 ? 4 : 5);
    auto* p = reinterpret_cast<const u8*>(one.data());
    needs = {name, reg::REG_MULTI_SZ, std::vector<u8>(p, p + one.size() * 2)};
    if (one.size() == 4) needs.data.insert(needs.data.end(), v->data.begin(), v->data.end());
    return true;
}

NTSYS(NtQueryValueKey) {
    // (KeyHandle, ValueName, KeyValueInformationClass, KeyValueInformation, Length, ResultLength)
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    std::u16string name = read_ustr(c.arg(1));
    RegistryLock lk;
    const RegValue* v = reg_value(*k->node, name);
    PN_TRACE("    value %s\\%s%s", narrow(k->name).c_str(), narrow(name).c_str(), v ? "" : " (none)");
    static const RegValue kLater{u"DelayedAutostart", reg::REG_DWORD, {1, 0, 0, 0}};
    if (!v && starts_later(name, *k->node)) v = &kLater;
    RegValue needs;
    if (needs_sessions(name, *k->node, v, needs)) v = &needs;
    if (!v) return st::OBJECT_NAME_NOT_FOUND;
    std::vector<u8> blob;
    u32 fixed;
    RegValue setup;
    if (setup_for_lsass(name)) {
        setup = *v;
        if (setup.data.size() == 4) setup.data[0] = 1;
        v = &setup;
    }
    s = value_info(*v, c.arg32(2), blob, fixed);
    if (!nt_success(s)) return s;
    return copy_out(blob, fixed, c.arg(3), c.arg32(4), c.arg(5));
}

NTSYS(NtEnumerateValueKey) {
    // (KeyHandle, Index, KeyValueInformationClass, KeyValueInformation, Length, ResultLength)
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    RegistryLock lk;
    reg_load(*k->node);
    u32 index = c.arg32(1);
    if (index >= k->node->values.size()) return st::NO_MORE_ENTRIES;
    std::vector<u8> blob;
    u32 fixed;
    s = value_info(k->node->values[index], c.arg32(2), blob, fixed);
    if (!nt_success(s)) return s;
    return copy_out(blob, fixed, c.arg(3), c.arg32(4), c.arg(5));
}

NTSYS(NtQueryMultipleValueKey) {
    // (KeyHandle, ValueEntries, EntryCount, ValueBuffer, BufferLength (in/out), RequiredBufferLength)
    // KEY_VALUE_ENTRY {PUNICODE_STRING ValueName, ULONG DataLength, ULONG DataOffset, ULONG Type}
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    RegistryLock lk;
    u64 entries = c.arg(1);
    u32 count = c.arg32(2);
    u32 cap = *gp<u32>(c.arg(4));
    u32 used = 0;
    bool fits = true;
    for (u32 i = 0; i < count; ++i) {
        u64 e = entries + 0x18ull * i;
        const RegValue* v = reg_value(*k->node, read_ustr(*gp<u64>(e)));
        if (!v) return st::OBJECT_NAME_NOT_FOUND;
        used = (used + 7) & ~7u;
        u32 n = static_cast<u32>(v->data.size());
        *gp<u32>(e + 8) = n;
        *gp<u32>(e + 12) = used;
        *gp<u32>(e + 16) = v->type;
        if (used + n <= cap) std::memcpy(gp<void>(c.arg(3) + used), v->data.data(), n);
        else fits = false;
        used += n;
    }
    *gp<u32>(c.arg(4)) = std::min(used, cap);
    if (c.arg(5)) *gp<u32>(c.arg(5)) = used;
    return fits ? st::SUCCESS : st::BUFFER_OVERFLOW;
}

NTSYS(NtSetValueKey) {
    // (KeyHandle, ValueName, TitleIndex, Type, Data, DataSize)
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    u32 size = c.arg32(5);
    if (size && !AddressSpace::get().readable(c.arg(4), size)) return st::ACCESS_VIOLATION;
    const std::u16string name = read_ustr(c.arg(1));
    s = reg_set_value(*k->node, name, c.arg32(3), gp<u8>(c.arg(4)), size);
    if (nt_success(s)) service_set(*k->node, name);
    return s;
}

NTSYS(NtDeleteValueKey) {
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    return reg_delete_value(*k->node, read_ustr(c.arg(1)));
}

NTSYS(NtDeleteKey) {
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    return reg_delete(*k->node);
}

NTSYS(NtRenameKey) {
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    return reg_rename(*k->node, read_ustr(c.arg(1)));
}

NTSYS(NtFlushKey) { return st::SUCCESS; }  // the journal is written as changes happen
NTSYS(NtCompactKeys) { return st::SUCCESS; }
NTSYS(NtSetInformationKey) { return st::SUCCESS; }  // write times, wow64 and control flags

NTSYS(NtQueryOpenSubKeys) {
    if (c.arg(1)) *gp<u32>(c.arg(1)) = 0;
    return st::SUCCESS;
}

// (key, event, APC, its context, status block, filter, tree, buffer, its size, asynchronous)
NTSYS(NtNotifyChangeKey) {
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    std::vector<std::u16string> paths;
    {
        RegistryLock lk;
        paths.push_back(reg_path(*k->node));
    }
    return watch_keys(c, k->watch, std::move(paths), {c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg32(5), c.flag(6), c.flag(9)});
}

// (key, how many others, their OBJECT_ATTRIBUTES, event and on as above). There can be one other.
NTSYS(NtNotifyChangeMultipleKeys) {
    NTSTATUS s;
    auto k = key_of(c.arg(0), s);
    if (!k) return s;
    if (c.arg32(1) > 1) return st::INVALID_PARAMETER;
    std::vector<std::u16string> paths;
    std::u16string other;
    if (c.arg32(1)) {
        s = object_path(c.arg(2), other);
        if (!nt_success(s)) return s;
    }
    {
        RegistryLock lk;
        paths.push_back(reg_path(*k->node));
        if (c.arg32(1)) {
            std::shared_ptr<RegNode> n;
            s = reg_open(other, false, n);
            if (!nt_success(s)) return s;
            paths.push_back(reg_path(*n));
        }
    }
    return watch_keys(c, k->watch, std::move(paths), {c.arg(3), c.arg(4), c.arg(5), c.arg(6), c.arg32(7), c.flag(8), c.flag(11)});
}

// A program can load a hive for itself. No other can be loaded, but the person's own registry is there from the start, as after
// a logon. The profile service asks for it when a program loads the user's profile, and makes a temporary profile where it
// cannot have it.
static NTSTATUS load_key(u64 target, u64 source, u32 flags, u32 access, u64 handle_out) {
    std::u16string path, file;
    NTSTATUS s = object_path(target, path);
    if (!nt_success(s)) return s;
    if (source) object_path(source, file);
    constexpr u32 REG_APP_HIVE = 0x10;
    if (flags & REG_APP_HIVE) {
        if (!handle_out) return st::INVALID_PARAMETER;
        ResolvedPath at;
        s = resolve_nt_path(file, at);
        std::shared_ptr<RegNode> n;
        if (nt_success(s)) s = reg_app_hive(at.host, n);
        if (!nt_success(s)) {
            PN_INFO("[registry] no hive %s: %08x", narrow(file).c_str(), s);
            return s;
        }
        *gp<u64>(handle_out) = open_handle(n, access, attributes_of(target));
        return st::SUCCESS;
    }
    RegistryLock lk;
    std::shared_ptr<RegNode> n;
    const bool own = nt_success(reg_open(path, false, n)) && n && reg_is_users(*n);
    PN_INFO("[registry] load %s at %s: %s", narrow(file).c_str(), narrow(path).c_str(), own ? "there already" : "denied");
    if (!own) return st::ACCESS_DENIED;
    constexpr u32 REG_LOAD_HIVE_OPEN_HANDLE = 0x800;
    if ((flags & REG_LOAD_HIVE_OPEN_HANDLE) && handle_out) *gp<u64>(handle_out) = open_handle(n, access, attributes_of(target));
    return st::SUCCESS;
}

// The person stays logged on, so their registry stays. Program hives (\REGISTRY\A\<id>) keep their changes in the journal
// and hold no open backing file once loaded, so unloading them succeeds while preserving the journaled state for reload.
static NTSTATUS unload_key(u64 target) {
    std::u16string path;
    NTSTATUS s = object_path(target, path);
    if (!nt_success(s)) return s;
    RegistryLock lk;
    std::shared_ptr<RegNode> n;
    return nt_success(reg_open(path, false, n)) && n && (reg_is_users(*n) || reg_is_app_hive(*n)) ? st::SUCCESS : st::ACCESS_DENIED;
}

NTSYS(NtLoadKey) { return load_key(c.arg(0), c.arg(1), 0, 0, 0); }
NTSYS(NtLoadKey2) { return load_key(c.arg(0), c.arg(1), c.arg32(2), 0, 0); }
NTSYS(NtLoadKeyEx) { return load_key(c.arg(0), c.arg(1), c.arg32(2), c.arg32(5), c.arg(6)); }
NTSYS(NtLoadKey3) { return load_key(c.arg(0), c.arg(1), c.arg32(2), c.arg32(5), c.arg(6)); }
NTSYS(NtUnloadKey) { return unload_key(c.arg(0)); }
NTSYS(NtUnloadKey2) { return unload_key(c.arg(0)); }

static NTSTATUS save_key(u64 key_h, u64 file_h) {
    NTSTATUS s;
    auto k = key_of(key_h, s);
    if (!k) return s;
    auto f = ref_as<File>(file_h, ObjType::File, s);
    if (!f) return s;
    return reg_save_key(*k->node, f->fd);
}

NTSYS(NtSaveKey) { return save_key(c.arg(0), c.arg(1)); }
NTSYS(NtSaveKeyEx) { return save_key(c.arg(0), c.arg(1)); }

}  // namespace pn
