// The activation context every process starts with.
//
// Windows builds it in csrss from the program's manifest and the assemblies in WinSxS. The one
// assembly programs ask for in practice is version 6 of the common controls, and the comctl32.dll
// in our System32 is that version, so one fixed context serves every program: it maps the class
// names of the controls to versioned names owned by comctl32.dll. user32 does the rest: when a
// versioned class is not registered yet it loads the DLL and has it register the class.
//
// The others are private, a directory next to the program with a manifest that lists its DLLs, or shared: installers
// put these into WinSxS (driver/sxs). The context then says where the DLLs are. A private assembly can also name COM
// classes, the interfaces that have a proxy, and type libraries: the program then finds these in the context instead
// of the registry (COM without registration). For a class written for .NET that says which assembly has it.
//
// The layouts are the documented ACTIVATION_CONTEXT_* structures; offsets are from the start of the
// data, or of the section inside a section.
#include <dirent.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

#include "boot.hpp"
#include "fs.hpp"
#include "log.hpp"
#include "vm.hpp"

namespace pn {

namespace {

constexpr const char16_t* kClasses[] = {
    u"Button", u"ComboBox", u"ComboBoxEx32", u"ComboLBox", u"Edit", u"ListBox", u"NativeFontCtl",
    u"ReBarWindow32", u"ScrollBar", u"Static", u"SysAnimate32", u"SysDateTimePick32", u"SysHeader32",
    u"SysIPAddress32", u"SysLink", u"SysListView32", u"SysMonthCal32", u"SysPager", u"SysTabControl32",
    u"SysTreeView32", u"ToolbarWindow32", u"msctls_hotkey32", u"msctls_progress32", u"msctls_statusbar32",
    u"msctls_trackbar32", u"msctls_updown32", u"tooltips_class32",
};
constexpr char16_t kVersion[] = u"6.0.26100.4202!";
constexpr char16_t kDll[] = u"comctl32.dll";
#ifdef __x86_64__
#define PN_PROCESSOR u"amd64"
#else
#define PN_PROCESSOR u"arm64"
#endif
constexpr char16_t kIdentity[] =
    u"Microsoft.Windows.Common-Controls,language=\"*\",processorArchitecture=\"" PN_PROCESSOR "\","
    u"publicKeyToken=\"6595b64144ccf1df\",type=\"win32\",version=\"6.0.26100.4202\"";

struct Blob {
    std::vector<u8> b;
    u32 reserve(u32 n) {
        b.resize((b.size() + 7) & ~size_t(7));
        u32 at = static_cast<u32>(b.size());
        b.resize(at + n);
        return at;
    }
    void put(u32 at, std::initializer_list<u32> v) { std::memcpy(&b[at], v.begin(), v.size() * 4); }
    u32 str(const std::u16string& s) {
        u32 at = reserve(static_cast<u32>(s.size() * 2 + 2));
        std::memcpy(&b[at], s.data(), s.size() * 2);
        return at;
    }
};

u32 hash_x65599(const std::u16string& s) {
    u32 h = 0;
    for (char16_t ch : s) h = h * 65599 + fold(ch);
    return h;
}

// The program's manifest: its resource of the type 24 and the name 1.
std::string manifest_of(u64 base) {
    const u8* image = gp<u8>(base);
    auto rd = [](const u8* p) {
        u32 v;
        std::memcpy(&v, p, 4);
        return v;
    };
    const u8* nt = image + rd(image + 0x3C);
    const bool wide = nt[0x19] == 2;  // PE32+, whose directories come later
    u32 rva = rd(nt + 0x18 + (wide ? 0x70 : 0x60) + 2 * 8);
    if (nt[0x18] != 0x0B || !rva) return {};
    const u8* root = image + rva;
    // A directory: 16 bytes, of which two counts at 12, then {id, offset}.
    auto find = [&](const u8* dir, u32 id) -> u32 {
        u32 counts = rd(dir + 12), n = (counts & 0xFFFF) + (counts >> 16);
        for (u32 i = 0; i < n; ++i)
            if (id == ~0u || rd(dir + 16 + i * 8) == id) return rd(dir + 20 + i * 8);
        return 0;
    };
    u32 at = find(root, 24);
    if (at & 0x80000000) at = find(root + (at & 0x7FFFFFFF), 1);
    if (at & 0x80000000) at = find(root + (at & 0x7FFFFFFF), ~0u);
    if (!at || at & 0x80000000) return {};
    return std::string(reinterpret_cast<const char*>(image + rd(root + at)), rd(root + at + 4));
}

std::string whole_file(const std::string& host);

// The one in it, or else the file next to it that has its name and ".manifest", as Blender 4.5 for ARM64 comes with.
std::string manifest_of(const std::u16string& program, u64 base) {
    if (std::string own = manifest_of(base); !own.empty()) return own;
    ResolvedPath rp;
    return nt_success(resolve_nt_path(program + u".manifest", rp)) && rp.exists ? whole_file(rp.host) : std::string();
}

// The values of `attribute` in every element <name ...> of a manifest. The element may have a namespace's prefix, as
// in manifests that mt.exe merged: <ms_compatibility:supportedOS ...> is the same to Windows.
std::vector<std::string> attributes(const std::string& xml, const std::string& name, const std::string& attribute) {
    std::vector<std::string> out;
    for (size_t at = 0; (at = xml.find(name, at)) != std::string::npos;) {
        const char before = at ? xml[at - 1] : 0;
        size_t end = xml.find('>', at += name.size());
        if (end == std::string::npos) break;
        std::string tag = xml.substr(at, end - at);
        if ((before != '<' && before != ':') || tag.empty() || !std::isspace(static_cast<u8>(tag[0]))) continue;
        for (size_t p = 0; (p = tag.find(attribute, p + 1)) != std::string::npos;) {
            size_t q = tag.find_first_not_of(" \t\r\n", p + attribute.size());
            if (!std::isspace(static_cast<u8>(tag[p - 1])) || q == std::string::npos || tag[q] != '=') continue;
            q = tag.find_first_of("\"'", q);
            size_t close = q == std::string::npos ? q : tag.find(tag[q], q + 1);
            if (close != std::string::npos) out.push_back(tag.substr(q + 1, close - q - 1));
            break;
        }
    }
    return out;
}

struct Private {
    std::u16string dll, directory;  // the latter ends with a backslash
};

// What manifests register for COM.
struct ComClass {
    Guid id, library;
    std::u16string dll, name;
    u32 threading;
    std::u16string type, runtime;  // of a class for .NET
    u32 assembly = 1;              // in the roster
};
struct ComInterface {
    Guid id, proxy, library, base;
    std::u16string name;
    u32 methods, valid;  // which of the two before are given: 1 the methods, 2 the base
};
struct ComLibrary {
    Guid id;
    std::u16string dll, help;
    u32 resource, flags, version;
};
struct ComName {
    std::u16string name;
    Guid id;
};
struct Assembly {
    std::u16string identity, manifest;
};
struct Assemblies {
    std::vector<Private> dlls;
    std::vector<ComClass> classes;
    std::vector<ComInterface> interfaces;
    std::vector<ComLibrary> libraries;
    std::vector<ComName> names;
    std::vector<Assembly> managed;   // those with classes for .NET
    std::vector<std::string> needs;  // the assemblies a manifest depends on
};

std::string whole_file(const std::string& host) {
    std::string text;
    FILE* f = std::fopen(host.c_str(), "re");
    if (!f) return text;
    char part[1 << 14];
    while (size_t n = std::fread(part, 1, sizeof part, f)) {
        text.append(part, n);
        if (text.size() > 16 << 20) break;
    }
    std::fclose(f);
    return text;
}

// Adds what a manifest says to `out`. `directory` is where its files are, and `path` the manifest itself.
void read_manifest(const std::string& xml, const std::u16string& directory, const std::u16string& path, Assemblies& out) {
    std::string tag;
    auto value = [&](const char* name) {
        const size_t length = std::strlen(name);
        for (size_t p = 0; (p = tag.find_first_of(" \t\r\n", p)) != std::string::npos;) {
            p = tag.find_first_not_of(" \t\r\n", p);
            if (p == std::string::npos) break;
            const size_t open = tag.find_first_of("\"'", p);
            const size_t close = open == std::string::npos ? open : tag.find(tag[open], open + 1);
            if (close == std::string::npos) break;
            const size_t end = tag.find_first_of("= \t\r\n", p);
            if (end - p == length && !tag.compare(p, length, name)) return tag.substr(open + 1, close - open - 1);
            p = close + 1;
            if (p < tag.size() && !std::isspace(static_cast<u8>(tag[p]))) tag.insert(p, 1, ' ');
        }
        return std::string();
    };
    auto number = [&](const char* name) { return static_cast<u32>(std::strtoul(value(name).c_str(), nullptr, 10)); };
    std::u16string file;      // of the <file> we are in
    const ComClass* made = nullptr;  // the class of the <comClass> or <clrClass> we are in
    bool dependency = false;
    std::u16string identity;  // the assembly's own, as Windows writes it
    u32 in_roster = 0;
    for (size_t at = 0; (at = xml.find('<', at)) != std::string::npos;) {
        if (!xml.compare(at, 4, "<!--")) {
            if ((at = xml.find("-->", at)) == std::string::npos) break;
            continue;
        }
        const size_t end = xml.find('>', at);
        if (end == std::string::npos) break;
        tag = xml.substr(at + 1, end - at - 1);
        at = end;
        const bool closing = tag.starts_with('/'), alone = tag.ends_with('/');
        std::string name = tag.substr(closing, tag.find_first_of(" \t\r\n/", closing) - closing);
        if (const size_t colon = name.find(':'); colon != std::string::npos) name.erase(0, colon + 1);
        if (closing || (alone && (name == "file" || name == "comClass"))) {
            if (closing && name == "file") file.clear();
            if (closing && (name == "comClass" || name == "clrClass")) made = nullptr;
            if (closing && name == "dependency") dependency = false;
            if (closing) continue;
        }
        if (name == "dependency") {
            dependency = !alone;
        } else if (name == "assemblyIdentity") {
            if (dependency) {
                out.needs.push_back(value("name"));
            } else {
                identity = widen(value("name"));
                for (const char* key : {"language", "processorArchitecture", "publicKeyToken", "type", "version"})
                    if (const std::string v = value(key); !v.empty()) identity += u"," + widen(key) + u"=\"" + widen(v) + u"\"";
            }
        } else if (name == "file") {
            const std::u16string dll = widen(value("name"));
            if (dll.empty()) continue;
            // With loadFrom it is not beside the program. Installers name Windows' own DLLs that way, which are found without this.
            if (value("loadFrom").empty()) out.dlls.push_back({dll, directory});
            file = alone ? std::u16string() : dll;
        } else if ((name == "comClass" && !file.empty()) || name == "clrClass") {
            const bool managed = name == "clrClass";
            ComClass k{};
            if (!parse_guid(value("clsid"), k.id)) continue;
            parse_guid(value("tlbid"), k.library);
            k.dll = managed ? u"MSCOREE.DLL" : file;
            k.name = widen(value("progid"));
            const std::string model = value("threadingModel");
            k.threading = model == "Apartment" ? 1 : model == "Free" ? 2 : model == "Both" ? 4 : model == "Neutral" ? 5 : managed && model.empty() ? 4 : 3;
            if (managed) {
                k.type = widen(value("name"));
                k.runtime = widen(value("runtimeVersion"));
                if (!in_roster) {
                    out.managed.push_back({identity, path});
                    in_roster = static_cast<u32>(out.managed.size()) + 2;  // after the program and the common controls
                }
                k.assembly = in_roster;
            }
            if (!k.name.empty()) out.names.push_back({k.name, k.id});
            out.classes.push_back(k);
            made = alone ? nullptr : &out.classes.back();
        } else if (name == "progid" && made) {
            const size_t to = xml.find('<', at);
            if (to != std::string::npos) out.names.push_back({widen(xml.substr(at + 1, to - at - 1)), made->id});
        } else if (name == "typelib" && !file.empty()) {
            ComLibrary l{};
            if (!parse_guid(value("tlbid"), l.id)) continue;
            l.dll = file;
            l.help = widen(value("helpdir"));
            l.resource = number("resourceid");
            const std::string flags = value("flags");
            const std::pair<const char*, u32> known[] = {{"RESTRICTED", 1}, {"CONTROL", 2}, {"HIDDEN", 4}, {"HASDISKIMAGE", 8}};
            for (auto& [word, bit] : known)
                if (std::search(flags.begin(), flags.end(), word, word + std::strlen(word),
                                [](char a, char b) { return std::toupper(static_cast<u8>(a)) == b; }) != flags.end())
                    l.flags |= bit;
            unsigned major = 0, minor = 0;
            std::sscanf(value("version").c_str(), "%u.%u", &major, &minor);
            l.version = (major & 0xFFFF) | (minor & 0xFFFF) << 16;
            out.libraries.push_back(l);
        } else if (name == "comInterfaceExternalProxyStub" || (name == "comInterfaceProxyStub" && !file.empty())) {
            ComInterface i{};
            if (!parse_guid(value("iid"), i.id)) continue;
            const bool given = parse_guid(value("proxyStubClsid32"), i.proxy);
            if (name == "comInterfaceProxyStub") {
                // The file is the proxy, and its class is the interface's own GUID if there is no other.
                if (!given) i.proxy = i.id;
                out.classes.push_back({i.proxy, {}, file, {}, 4});
                made = nullptr;
            }
            parse_guid(value("tlbid"), i.library);
            i.name = widen(value("name"));
            if (const std::string methods = value("numMethods"); !methods.empty()) i.methods = number("numMethods"), i.valid |= 1;
            if (parse_guid(value("baseInterface"), i.base)) i.valid |= 2;
            out.interfaces.push_back(i);
        }
    }
}

// What the program's manifest and the private assemblies it names say, and those that they name.
Assemblies private_assemblies(const std::u16string& program, const std::string& xml) {
    Assemblies out;
    std::u16string dir = program.substr(0, program.rfind(u'\\') + 1);
    auto dos = [](const std::u16string& in) { return in.compare(0, 4, u"\\??\\") == 0 ? in.substr(4) : in; };
    read_manifest(xml, dos(dir), dos(program), out);
    std::set<std::string> seen;
    for (size_t i = 0; i < out.needs.size() && i < 1000; ++i) {
        const std::string name = out.needs[i];
        if (name.empty() || name.starts_with("Microsoft.Windows.") || !seen.insert(name).second) continue;
        for (const std::u16string& in : {dir, dir + widen(name) + u"\\"}) {
            ResolvedPath rp;
            const std::u16string manifest = in + widen(name) + u".manifest";
            if (!nt_success(resolve_nt_path(manifest, rp))) continue;
            const std::string text = whole_file(rp.host);
            if (text.empty()) continue;
            const std::u16string where = dos(manifest.substr(0, manifest.rfind(u'\\') + 1));  // a name can have a directory
            read_manifest(text, where, dos(manifest), out);
            PN_TRACE("    assembly %s in %s", name.c_str(), narrow(where).c_str());
            break;
        }
    }
    // A manifest may name DLLs that are not there: then one of a shared assembly serves, where Windows looks first anyway.
    std::erase_if(out.dlls, [](const Private& p) {
        ResolvedPath rp;
        return !nt_success(resolve_nt_path(u"\\??\\" + p.directory + p.dll, rp)) || !rp.exists;
    });
    if (!out.dlls.empty() || !out.classes.empty() || !out.interfaces.empty())
        PN_INFO("[sxs] %zu assemblies: %zu files, %zu classes, %zu interfaces, %zu type libraries", seen.size(), out.dlls.size(),
                out.classes.size(), out.interfaces.size(), out.libraries.size());
    return out;
}

// The DLLs of the shared assemblies, for the program's processor. It gets all of them, asked for or not: DLLs
// it loads later have manifests of their own, and share this context. Of several versions the newest serves, which is
// what the policies installed with them say.
void add_shared_dlls(std::vector<Private>& out, u64 base) {
    ResolvedPath rp;
    const std::u16string store = u"C:\\Windows\\WinSxS\\";
    if (!nt_success(resolve_nt_path(u"\\??\\" + store + u"Manifests", rp))) return;
    DIR* dir = opendir(rp.host.c_str());
    if (!dir) return;
    u32 nt;
    std::memcpy(&nt, gp<u8>(base) + 0x3C, 4);
    const u16 machine = *gp<u16>(base + nt + 4);
    const std::string processor = machine == 0x14C ? "x86_" : machine == 0x8664 ? "amd64_" : "arm64_";
    struct Shared {
        std::array<u32, 4> version;
        std::u16string directory;
    };
    std::map<std::u16string, Shared> newest;  // by DLL
    while (dirent* e = readdir(dir)) {
        std::string name = e->d_name;
        if (!name.starts_with(processor) || !name.ends_with(".manifest") || name.starts_with(processor + "microsoft.windows.")) continue;
        const std::string text = whole_file(rp.host + "/" + name);
        name.resize(name.size() - 9);
        // processor_name_token_version_language
        const size_t language = name.rfind('_'), version = language ? name.rfind('_', language - 1) : std::string::npos;
        std::array<u32, 4> v{};
        if (version == std::string::npos || std::sscanf(name.c_str() + version + 1, "%u.%u.%u.%u", &v[0], &v[1], &v[2], &v[3]) != 4) continue;
        for (const std::string& dll : attributes(text, "file", "name")) {
            std::u16string key = widen(dll);
            for (char16_t& c : key)
                if (c >= u'A' && c <= u'Z') c += 32;
            auto [it, first] = newest.try_emplace(key);
            if (first || it->second.version < v) it->second = {v, store + widen(name) + u"\\"};
        }
    }
    closedir(dir);
    for (auto& [dll, where] : newest)
        if (std::none_of(out.begin(), out.end(), [&](const Private& p) { return hash_x65599(p.dll) == hash_x65599(dll); })) out.push_back({dll, where.directory});
    PN_TRACE("    %zu DLLs in shared assemblies", newest.size());
}

// What the program's manifest says of DPI, by namespace and name. For a program that says nothing see
// win32k::thread_dpi_context.
struct Setting {
    std::u16string space, name, value;
};
std::vector<Setting> settings(const std::string& xml) {
    std::vector<Setting> out;
    auto text = [&](const std::string& name) {
        for (size_t at = 0; (at = xml.find(name, at)) != std::string::npos; at += name.size()) {
            const char before = at ? xml[at - 1] : 0, after = at + name.size() < xml.size() ? xml[at + name.size()] : 0;
            if ((before != '<' && before != ':') || (after != '>' && !std::isspace(static_cast<u8>(after)))) continue;
            size_t from = xml.find('>', at), to = xml.find('<', at);
            if (from == std::string::npos || to == std::string::npos || to < from) break;
            std::string v = xml.substr(from + 1, to - from - 1);
            v.erase(0, v.find_first_not_of(" \t\r\n"));
            v.erase(v.find_last_not_of(" \t\r\n") + 1);
            return v;
        }
        return std::string();
    };
    const std::string aware = text("dpiAware"), awareness = text("dpiAwareness"), codepage = text("activeCodePage");
    if (!aware.empty()) out.push_back({u"http://schemas.microsoft.com/SMI/2005/WindowsSettings", u"dpiAware", widen(aware)});
    if (!awareness.empty()) out.push_back({u"http://schemas.microsoft.com/SMI/2016/WindowsSettings", u"dpiAwareness", widen(awareness)});
    if (!codepage.empty()) out.push_back({u"http://schemas.microsoft.com/SMI/2019/WindowsSettings", u"activeCodePage", widen(codepage)});
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return hash_x65599(a.name) < hash_x65599(b.name); });
    return out;
}

// The versions of Windows a program's manifest says it knows, as GUIDs, and the build it was tested up to. A program
// may ask for them (QueryActCtxW).
struct Known {
    std::vector<Guid> systems;
    u64 tested = 0;
};
Known known_systems(const std::string& xml) {
    Known out;
    for (const std::string& id : attributes(xml, "supportedOS", "Id")) {
        if (Guid g; parse_guid(id, g)) out.systems.push_back(g);
    }
    for (const std::string& v : attributes(xml, "maxversiontested", "Id")) {
        unsigned n[4] = {};
        if (std::sscanf(v.c_str(), "%u.%u.%u.%u", n, n + 1, n + 2, n + 3) >= 3)
            out.tested = std::max<u64>(out.tested, u64(n[0] & 0xFFFF) << 48 | u64(n[1] & 0xFFFF) << 32 | u64(n[2] & 0xFFFF) << 16 | (n[3] & 0xFFFF));
    }
    return out;
}

}  // namespace

std::vector<u8> default_activation_context(const std::u16string& program, u64 base) {
    Blob o;
    const std::string xml = manifest_of(program, base);
    Assemblies said_by = private_assemblies(program, xml);
    std::vector<Private>& dlls = said_by.dlls;
    add_shared_dlls(dlls, base);
    std::sort(dlls.begin(), dlls.end(), [](auto& a, auto& b) { return hash_x65599(a.dll) < hash_x65599(b.dll); });
    u32 head = o.reserve(0x20), toc = o.reserve(0x10), entries = o.reserve(9 * 0x10);
    // The assembly roster: entry 0 is unused, 1 is the program, 2 the common controls. The others are those that .NET is
    // to find by their identity.
    std::vector<Assembly> listed = {{u"PocketNT.Program,type=\"win32\",version=\"1.0.0.0\"", {}}, {kIdentity, {}}};
    listed.insert(listed.end(), said_by.managed.begin(), said_by.managed.end());
    const u32 known_assemblies = static_cast<u32>(listed.size());
    u32 roster = o.reserve(0x14), assemblies = o.reserve((known_assemblies + 1) * 0x18);

    // Section 1: what is known of each assembly.
    u32 info = o.reserve(0x2C), info_list = o.reserve(known_assemblies * 0x18);
    for (u32 i = 0; i < known_assemblies; ++i) {
        const std::u16string& id = listed[i].identity;
        const std::u16string& file = listed[i].manifest;
        u32 name = o.str(id), bytes = static_cast<u32>(id.size() * 2);
        const u32 path = file.empty() ? 0 : o.str(file);
        u32 d = o.reserve(0x78);  // last: another section has to begin right where this one ends, or ntdll takes the data for damaged
        o.put(d, {0x78, i ? 0u : 1u, bytes, name - info});
        if (path) o.put(d + 0x10, {2 /*a file*/, static_cast<u32>(file.size() * 2), path - info});
        o.put(info_list + i * 0x18, {hash_x65599(id), name - info, bytes, d - info, 0x78, i + 1});
        o.put(assemblies + (i + 1) * 0x18, {i ? 0u : 2u, hash_x65599(id), name, bytes, d, 0x78});
    }
    o.put(info, {0x64487353, 0x2C, 1, 1, 1, known_assemblies, info_list - info, 1, 0, 0, 0});
    u32 info_end = static_cast<u32>(o.b.size());

    // Section 3: window classes, sorted by hash.
    std::vector<std::u16string> names(std::begin(kClasses), std::end(kClasses));
    std::sort(names.begin(), names.end(), [](auto& a, auto& b) { return hash_x65599(a) < hash_x65599(b); });
    u32 n = static_cast<u32>(names.size());
    u32 sec = o.reserve(0x2C), list = o.reserve(n * 0x18);
    u32 dll = o.str(kDll);
    for (u32 i = 0; i < n; ++i) {
        u32 key = o.str(names[i]);
        u32 d = o.reserve(0x18);
        std::u16string v = kVersion + names[i];
        u32 vn = o.str(v);
        o.put(d, {0x18, 0, static_cast<u32>(v.size() * 2), vn - d, sizeof(kDll) - 2, dll - sec});
        o.put(list + i * 0x18, {hash_x65599(names[i]), key - sec, static_cast<u32>(names[i].size() * 2), d - sec, 0x18, 2});
    }
    // Case-insensitive, entries in hash order, x65599 hashes.
    o.put(sec, {0x64487353, 0x2C, 1, 1, 3, n, list - sec, 1, 0, 0, 0});

    u32 classes_end = static_cast<u32>(o.b.size());

    // Section 2: where DLLs are.
    u32 count = static_cast<u32>(dlls.size());
    u32 redirect = o.reserve(0x2C), where = o.reserve(count * 0x18);
    for (u32 i = 0; i < count; ++i) {
        u32 key = o.str(dlls[i].dll), path = o.str(dlls[i].directory);
        u32 bytes = static_cast<u32>(dlls[i].directory.size() * 2);
        u32 d = o.reserve(0x14), segment = o.reserve(8);
        o.put(segment, {bytes, path - redirect});
        o.put(d, {0x14, 0 /*the whole path but the name*/, bytes, 1, segment - redirect});
        o.put(where + i * 0x18, {hash_x65599(dlls[i].dll), key - redirect, static_cast<u32>(dlls[i].dll.size() * 2), d - redirect, 0x14, 1});
    }
    o.put(redirect, {0x64487353, 0x2C, 1, 1, 3, count, where - redirect, 1, 0, 0, 0});

    u32 redirect_end = static_cast<u32>(o.b.size());

    // Section 10: settings.
    const std::vector<Setting> said = settings(xml);
    count = static_cast<u32>(said.size());
    u32 set = o.reserve(0x2C), set_list = o.reserve(count * 0x18);
    for (u32 i = 0; i < count; ++i) {
        const Setting& s = said[i];
        auto bytes = [](const std::u16string& v) { return static_cast<u32>(v.size() * 2); };
        u32 d = o.reserve(0x20), space = o.str(s.space), name = o.str(s.name), value = o.str(s.value);  // from d, forwards
        o.put(d, {0x20, 0, bytes(s.space), space - d, bytes(s.name), name - d, bytes(s.value), value - d});
        o.put(set_list + i * 0x18, {hash_x65599(s.name), name - set, bytes(s.name), d - set, 0x20, 1});
    }
    o.put(set, {0x64487353, 0x2C, 1, 1, 3, count, set_list - set, 1, 0, 0, 0});

    u32 set_end = static_cast<u32>(o.b.size());

    // Section 11: {count; {GUID, type, the version tested} each}.
    const Known known = known_systems(xml);
    count = static_cast<u32>(known.systems.size()) + (known.tested != 0);
    u32 compat = o.reserve(8 + count * 0x20);
    o.put(compat, {count, 0});
    for (u32 i = 0; i < known.systems.size(); ++i) {
        auto& g = known.systems[i];
        o.put(compat + 8 + i * 0x20, {g[0], g[1], g[2], g[3], 1 /*a system*/, 0, 0, 0});
    }
    if (known.tested)
        o.put(compat + 8 + (count - 1) * 0x20, {0, 0, 0, 0, 3 /*tested up to*/, 0, static_cast<u32>(known.tested), static_cast<u32>(known.tested >> 32)});

    u32 compat_end = static_cast<u32>(o.b.size());

    // Sections 4 to 6: COM's classes, interfaces and type libraries, by GUID: {GUID, data, its size, assembly} each.
    struct Section {
        u32 at, size;
    };
    auto put_guid = [&](u32 at, const Guid& g) { std::memcpy(&o.b[at], g.data(), 16); };
    auto text = [&](const std::u16string& v, u32 from, u32 length_at) {  // {length, offset}
        if (v.empty()) return;
        const u32 at = o.str(v);
        o.put(length_at, {static_cast<u32>(v.size() * 2), at - from});
    };
    auto by_guid = [&](auto& items, u32 size, auto&& fill) {
        std::stable_sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.id < b.id; });
        items.erase(std::unique(items.begin(), items.end(), [](auto& a, auto& b) { return a.id == b.id; }), items.end());
        const u32 n = static_cast<u32>(items.size()), at = o.reserve(0x28), list = o.reserve(n * 0x1C);
        o.put(at, {0x64487347, 0x28, 1, 1, 0 /*in no order ntdll could use*/, n, list - at, 0, 0, 0});
        for (u32 i = 0; i < n; ++i) {
            // What belongs to the item follows it and counts for its size. The name of its DLL is the section's.
            u32 file = 0;
            if constexpr (requires { items[i].dll; }) file = o.str(items[i].dll) - at;
            const u32 d = o.reserve(size);
            o.put(d, {size});
            put_guid(list + i * 0x1C, items[i].id);
            u32 assembly = 1;
            if constexpr (requires { items[i].assembly; }) assembly = items[i].assembly;
            fill(items[i], d, file);
            o.put(list + i * 0x1C + 0x10, {d - at, static_cast<u32>(o.b.size()) - d, assembly});
        }
        return Section{at, static_cast<u32>(o.b.size()) - at};
    };
    const Section com_classes = by_guid(said_by.classes, 0x78, [&](const ComClass& k, u32 d, u32 file) {
        o.put(d + 8, {k.threading});
        for (u32 id = 0; id < 3; ++id) put_guid(d + 0xC + id * 16, k.id);  // asked for, configured, implemented
        put_guid(d + 0x3C, k.library);
        const u32 file_bytes = static_cast<u32>(k.dll.size() * 2);
        o.put(d + 0x4C, {file_bytes, file});
        text(k.name, d, d + 0x54);
        if (k.type.empty()) return;
        // For mscoree.dll: {size, flags, 2 for .NET's, the DLL that knows it, the type, the version of the runtime, other data}
        const u32 shim = o.reserve(0x2C);
        o.put(shim, {0x2C, 0, 2, file_bytes, file});
        text(k.type, shim, shim + 0x14);
        text(k.runtime, shim, shim + 0x1C);
        o.put(d + 0x5C, {static_cast<u32>(o.b.size()) - shim, shim - d});
    });
    const Section com_interfaces = by_guid(said_by.interfaces, 0x44, [&](const ComInterface& i, u32 d, u32) {
        o.put(d + 4, {i.valid});
        put_guid(d + 8, i.proxy);
        o.put(d + 0x18, {i.methods});
        put_guid(d + 0x1C, i.library);
        put_guid(d + 0x2C, i.base);
        text(i.name, d, d + 0x3C);
    });
    const Section com_libraries = by_guid(said_by.libraries, 0x20, [&](const ComLibrary& l, u32 d, u32 file) {
        o.put(d + 8, {static_cast<u32>(l.dll.size() * 2), file});
        o.put(d + 0x10, {l.resource | l.flags << 16});
        text(l.help, d, d + 0x14);
        o.put(d + 0x1C, {l.version});
    });

    // Section 7: the names of COM's classes.
    std::vector<ComName>& progids = said_by.names;
    std::stable_sort(progids.begin(), progids.end(), [](auto& a, auto& b) { return hash_x65599(a.name) < hash_x65599(b.name); });
    count = static_cast<u32>(progids.size());
    const u32 ids = o.reserve(0x2C), ids_list = o.reserve(count * 0x18);
    for (u32 i = 0; i < count; ++i) {
        const u32 key = o.str(progids[i].name), d = o.reserve(0xC), id = o.reserve(16);
        put_guid(id, progids[i].id);
        o.put(d, {0xC, 0, id - ids});
        o.put(ids_list + i * 0x18, {hash_x65599(progids[i].name), key - ids, static_cast<u32>(progids[i].name.size() * 2), d - ids, 0xC, 1});
    }
    o.put(ids, {0x64487353, 0x2C, 1, 1, 3, count, ids_list - ids, 1, 0, 0, 0});

    u32 total = static_cast<u32>(o.b.size());
    o.put(assemblies, {1, 0, 0, 0, 0, 0});  // invalid
    o.put(roster, {0x14, 1, known_assemblies + 1, assemblies, info});
    // {section, where, its size, 1 for one by names and 2 for one by GUIDs}; those of COM only for who has them.
    std::vector<std::array<u32, 4>> sections = {{1, info, info_end - info, 1}, {2, redirect, redirect_end - redirect, 1}, {3, sec, classes_end - sec, 1}};
    if (!said_by.classes.empty()) sections.push_back({4, com_classes.at, com_classes.size, 2});
    if (!said_by.interfaces.empty()) sections.push_back({5, com_interfaces.at, com_interfaces.size, 2});
    if (!said_by.libraries.empty()) sections.push_back({6, com_libraries.at, com_libraries.size, 2});
    if (!progids.empty()) sections.push_back({7, ids, total - ids, 1});
    sections.push_back({10, set, set_end - set, 1});
    sections.push_back({11, compat, compat_end - compat, 0});
    std::memcpy(&o.b[entries], sections.data(), sections.size() * 16);
    o.put(toc, {0x10, static_cast<u32>(sections.size()), entries, 2});
    o.put(head, {0x78746341, 0x20, 1, total, toc, 0, roster, 0});
    return std::move(o.b);
}

}  // namespace pn
