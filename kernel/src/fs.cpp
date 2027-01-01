#include "fs.hpp"
#include "image.hpp"
#include "log.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <sys/inotify.h>
#include <sys/statfs.h>
#include <time.h>
#include <unistd.h>

#include <mutex>
#include <unordered_map>
#include <algorithm>
#include <vector>

namespace pn {

const std::string& host_name() {
    static const std::string name = [] {
        const char* given = getenv("POCKETNT_HOST");  // on a Mac the Linux below is only a part of it (macos/guest/init.c)
        return std::string(given && *given ? given : access("/system/build.prop", F_OK) == 0 ? "Android" : "Linux").substr(0, 7);
    }();
    return name;
}

static std::string g_root;
static std::vector<Volume> g_volumes = {{u'C', 3, "", u"Windows", false, true}, {u'Z', 9, "", u"Android", false, true}};

void fs_init(const std::string& root) {
    g_root = root;
    while (g_root.size() > 1 && g_root.back() == '/') g_root.pop_back();
    g_volumes[0].host = g_root;
    g_volumes.back().label = widen(host_name());
    if (!read_case_table(g_root + "/Windows/System32/l_intl.nls")) PN_INFO("[fs] no l_intl.nls: only a to z are the same in any case");
    if (access("/", R_OK) != 0) g_volumes.back().listed = false;  // an app may not look there
}

std::u16string Volume::device() const { return u"\\Device\\HarddiskVolume" + std::u16string(1, static_cast<char16_t>(u'0' + number)); }
std::u16string Volume::name() const {
    return u"Volume{504e5400-0000-0000-0000-00000000000" + std::u16string(1, static_cast<char16_t>(u'0' + number)) + u"}";
}

const std::vector<Volume>& volumes() { return g_volumes; }

bool add_drive(const std::string& spec, bool optical) {
    if (spec.size() < 3 || spec[1] != '=' || spec[0] < 'D' || spec[0] > 'Y' || g_volumes.size() > 6) return false;
    Volume v{static_cast<char16_t>(spec[0]), static_cast<u32>(g_volumes.size() + 2), spec.substr(2), u"", true, true, optical};
    if (const size_t at = v.host.find('='); at != std::string::npos) {
        v.label = widen(v.host.substr(at + 1));
        v.host.resize(at);
    }
    while (v.host.size() > 1 && v.host.back() == '/') v.host.pop_back();
    for (Volume& o : g_volumes) {
        if (o.letter == v.letter) return false;
        if (o.letter == u'Z' && !optical) o.listed = false;
    }
    g_volumes.insert(g_volumes.end() - 1, v);  // Z: has everything, and comes last
    return true;
}

const Volume* volume_of(const std::string& host) {
    for (auto& v : g_volumes)
        if (host.compare(0, v.host.size(), v.host) == 0 && (host.size() == v.host.size() || host[v.host.size()] == '/') &&
            (v.letter == u'Z' || !v.host.empty()))
            return &v;
    return nullptr;
}

std::u16string device_path(const std::u16string& path) {
    const size_t at = path.compare(0, 4, u"\\??\\") == 0 ? 4 : 0;
    if (path.size() < at + 2 || path[at + 1] != u':') return path;
    for (auto& v : g_volumes)
        if ((path[at] & ~0x20) == v.letter) return v.device() + path.substr(at + 2);
    return path;
}

const std::string& fs_root() { return g_root; }

static bool ieq(const std::u16string& a, const std::u16string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i] && fold(a[i]) != fold(b[i])) return false;
    return true;
}

static bool starts_with_i(const std::u16string& s, const std::u16string& prefix) {
    return s.size() >= prefix.size() && ieq(s.substr(0, prefix.size()), prefix);
}

// A name as the cache has it for finding: the same whatever the case of its letters. Most names are ASCII, and need no detour.
static std::string fold_name(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (static_cast<unsigned char>(c) >= 0x80) return narrow(fold(widen(out)));
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    }
    return out;
}

// inotify hears nothing of what others do behind FUSE, as in the phone's shared storage.
static bool on_disk(const char* path) {
    struct statfs fs;
    return statfs(path, &fs) == 0 && fs.f_type != 0x65735546 /*FUSE*/;
}

// The names in a directory, for as long as its modification time stands. Most lookups are for
// files that are not there, and System32 has thousands that are.
//
// An installer changes a directory with every file it adds or takes away. So a large one is watched, and only
// what changed is brought up to date.
struct Listing {
    timespec changed{};
    dev_t dev = 0;
    ino_t ino = 0;
    bool settled = false;  // read long enough after the last change to have it all
    bool twins = false;    // there are names that differ in case only
    int watch = -1;
    std::unordered_map<std::string, std::string> names;  // folded, and as they are

    void add(const char* name) {
        auto [it, fresh] = names.emplace(fold_name(name), name);
        if (!fresh && it->second != name) twins = true;
    }
    bool read(const char* dir) {
        names.clear();
        twins = false;
        DIR* d = opendir(dir);
        if (!d) return false;
        while (dirent* e = readdir(d)) add(e->d_name);
        closedir(d);
        return true;
    }
};
static std::mutex g_listings_mu;
static std::unordered_map<std::string, Listing> g_listings;
static std::unordered_map<int, std::string> g_watched;  // the directory of each watch
static int g_watcher = -1;
constexpr size_t kLarge = 300;  // names, from which on a directory is watched

static void unwatch(Listing& l) {
    if (l.watch < 0) return;
    inotify_rm_watch(g_watcher, l.watch);
    g_watched.erase(l.watch);
    l.watch = -1;
    l.settled = false;
}

// Brings the listings of watched directories up to date. The host's kernel queues what happened as it happens.
static void hear_changes() {
    if (g_watched.empty()) return;
    alignas(inotify_event) char buf[16384];
    for (ssize_t n; (n = ::read(g_watcher, buf, sizeof buf)) > 0;) {
        for (char* p = buf; p < buf + n;) {
            auto* e = reinterpret_cast<inotify_event*>(p);
            p += sizeof *e + e->len;
            if (e->mask & IN_Q_OVERFLOW) {
                for (auto& [dir, l] : g_listings) unwatch(l);
                return;
            }
            auto w = g_watched.find(e->wd);
            if (w == g_watched.end()) continue;
            Listing& l = g_listings[w->second];
            if (e->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED | IN_UNMOUNT)) {
                unwatch(l);
            } else if (e->mask & (IN_CREATE | IN_MOVED_TO)) {
                l.add(e->name);
            } else if (l.twins) {
                unwatch(l);
            } else {
                l.names.erase(fold_name(e->name));
            }
        }
    }
}

// Finds the entry of dir whose name matches comp case-insensitively.
static bool find_entry(const std::string& dir, const struct stat& sb, const std::string& comp, std::string& out) {
    const char* path = dir.empty() ? "/" : dir.c_str();
    std::string want = fold_name(comp);
    std::lock_guard lk(g_listings_mu);
    hear_changes();
    if (g_listings.size() > 512) {
        for (auto& [d, l] : g_listings) unwatch(l);
        g_listings.clear();
    }
    Listing& l = g_listings[dir];
    if (l.watch >= 0 && (l.dev != sb.st_dev || l.ino != sb.st_ino)) unwatch(l);  // another directory by that name
    if (l.watch < 0 && (!l.settled || l.changed.tv_sec != sb.st_mtim.tv_sec || l.changed.tv_nsec != sb.st_mtim.tv_nsec)) {
        // The watch comes first: what happens while the directory is read is then heard after it.
        if (l.names.size() >= kLarge && on_disk(path)) {
            if (g_watcher < 0) g_watcher = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
            if (g_watcher >= 0)
                l.watch = inotify_add_watch(g_watcher, path, IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF | IN_ONLYDIR);
            if (l.watch >= 0) {
                // One directory has one watch, also when two paths lead there.
                std::string& whose = g_watched[l.watch];
                if (auto other = g_listings.find(whose); !whose.empty() && whose != dir && other != g_listings.end()) other->second.watch = -1, other->second.settled = false;
                whose = dir;
            }
        }
        timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        l.dev = sb.st_dev;
        l.ino = sb.st_ino;
        l.changed = sb.st_mtim;
        l.settled = (now.tv_sec - sb.st_mtim.tv_sec) * 1000000000ll + now.tv_nsec - sb.st_mtim.tv_nsec > 50000000;
        if (!l.read(path)) {
            unwatch(l);
            return false;
        }
    }
    auto it = l.names.find(want);
    if (it == l.names.end()) return false;
    out = it->second;
    return true;
}

bool entry_named(const std::string& dir, const std::string& name, std::vector<std::string>& found) {
    struct stat sb;
    if (stat(dir.empty() ? "/" : dir.c_str(), &sb) != 0) return false;
    std::string real;
    const bool there = find_entry(dir, sb, name, real);
    {
        std::lock_guard lk(g_listings_mu);
        const auto l = g_listings.find(dir);
        if (l == g_listings.end() || l->second.twins || l->second.names.empty()) return false;
    }
    if (there) found.push_back(real);
    return true;
}

static bool device_name(const std::u16string& name, std::u16string& dev) {
    static const char16_t* devs[] = {u"NUL", u"CON", u"CONIN$", u"CONOUT$", u"CONERR$", u"Nsi", u"MountPointManager", u"PntSound", u"PntCamera", u"PntAndroid", u"FltMgr", u"WFPDev", u"NXTIPSECDevice", u"IPSECDOSPDevice", u"MPSDevice", u"WfpAle"};
    for (auto* d : devs) {
        if (ieq(name, d)) {
            dev = d;
            return true;
        }
    }
    return false;
}

NTSTATUS resolve_nt_path(const std::u16string& nt_in, ResolvedPath& out, struct stat* info) {
    out = {};
    std::u16string p = nt_in;
    for (auto& c : p)
        if (c == u'/') c = u'\\';

    std::u16string drive_rel;  // path after "X:"
    char16_t drive = 0;
    auto take_drive = [&](size_t prefix) -> bool {
        if (p.size() < prefix + 2 || p[prefix + 1] != u':') return false;
        drive = p[prefix];
        if (drive >= u'a' && drive <= u'z') drive -= 32;
        drive_rel = p.substr(prefix + 2);
        return true;
    };

    if (starts_with_i(p, u"\\??\\") || starts_with_i(p, u"\\DosDevices\\") || starts_with_i(p, u"\\GLOBAL??\\")) {
        size_t pre = p.find(u'\\', 1) + 1;
        std::u16string rest = p.substr(pre);
        std::u16string dev;
        if (device_name(rest, dev)) {
            out.device = dev;
            return st::SUCCESS;
        }
        if (starts_with_i(rest, u"PIPE\\")) {  // \\.\pipe\name
            out.device = u"NamedPipe\\" + rest.substr(5);
            return st::SUCCESS;
        }
        if (ieq(rest, u"PhysicalDrive0")) {
            p = u"\\??\\C:";
            out.disk = true;
        }
        if (starts_with_i(rest, u"USB#VID_") || starts_with_i(rest, u"HID#VID_")) {  // game controllers (nt/pad.cpp)
            out.device = rest;
            return st::SUCCESS;
        }
        // The names the mount manager gives volumes (nt/mount.cpp).
        if (starts_with_i(rest, u"Volume{"))
            for (auto& v : g_volumes)
                if (const std::u16string name = v.name(); starts_with_i(rest, name)) p = p.substr(0, pre) + v.drive() + rest.substr(name.size());
        if (!take_drive(pre)) {
            if (starts_with_i(rest, u"UNC\\")) return st::OBJECT_PATH_NOT_FOUND;
            return st::OBJECT_NAME_NOT_FOUND;
        }
    } else if (starts_with_i(p, u"\\SystemRoot")) {
        drive = u'C';
        drive_rel = u"\\Windows" + p.substr(11);
    } else if (starts_with_i(p, u"\\OSDataRoot")) {  // the drive with what Windows itself keeps
        drive = u'C';
        drive_rel = p.size() == 11 ? u"\\" : p.substr(11);
    } else if (starts_with_i(p, u"\\Device\\HarddiskVolume")) {
        size_t s = p.find(u'\\', 8);
        drive = u'C';
        for (auto& v : g_volumes)
            if (ieq(p.substr(0, s), v.device())) drive = v.letter;
        drive_rel = s == std::u16string::npos ? u"\\" : p.substr(s);
    } else if (starts_with_i(p, u"\\Device\\Harddisk0\\DR0")) {
        drive = u'C';
        drive_rel.clear();
        out.disk = true;
    } else if (starts_with_i(p, u"\\Device\\")) {
        out.device = p.substr(8);
        return st::SUCCESS;
    } else if (p.size() >= 2 && p[1] == u':') {
        take_drive(0);
    } else {
        return st::OBJECT_PATH_SYNTAX_BAD;
    }

    const Volume* volume = nullptr;
    for (auto& v : g_volumes)
        if (v.letter == drive) volume = &v;
    if (!volume) return st::OBJECT_PATH_NOT_FOUND;

    // Split into components.
    std::vector<std::u16string> comps;
    size_t i = 0;
    while (i < drive_rel.size()) {
        while (i < drive_rel.size() && drive_rel[i] == u'\\') ++i;
        size_t j = drive_rel.find(u'\\', i);
        if (j == std::u16string::npos) j = drive_rel.size();
        if (j > i) {
            std::u16string c = drive_rel.substr(i, j - i);
            if (c == u"..") {
                if (!comps.empty()) comps.pop_back();
            } else if (c != u".") {
                comps.push_back(c);
            }
        }
        i = j;
    }

    // Windows' sxs.dll installs assemblies with a service that is not here: who loads it gets ours (driver/sxs), which
    // passes the rest on to it, by the name pntsxs1.dll. So with winmmbase.dll (driver/audio), by the name pntwinmm1.dll.
    const bool system = drive == u'C' && comps.size() == 3 && (ieq(comps[1], u"System32") || ieq(comps[1], u"SysWOW64"));
    const bool own_sxs = system && ieq(comps[2], u"pntsxs1.dll"), own_winmm = system && ieq(comps[2], u"pntwinmm1.dll");
    if (own_sxs) comps[2] = u"sxs.dll";
    if (own_winmm) comps[2] = u"winmmbase.dll";
    const bool sxs = system && !own_sxs && ieq(comps[2], u"sxs.dll");
    const bool audio = system && !own_winmm && (ieq(comps[2], u"MMDevAPI.dll") || ieq(comps[2], u"winmmbase.dll"));
    // Same pattern for mf.dll: pntmf.dll (when generated via scripts/gen_mf_forwarders.py) intercepts
    // video capture enumeration/source creation and passes everything else to pntmf1.dll (Windows' mf.dll).
    const bool mf_real = system && ieq(comps[2], u"pntmf1.dll");
    if (mf_real) comps[2] = u"mf.dll";
    const bool mf = system && !mf_real && ieq(comps[2], u"mf.dll");
    // Same pattern for DirectShow's devenum.dll (video input devices -> pntcamera.dll).
    const bool devenum_real = system && ieq(comps[2], u"pntdevenum1.dll");
    if (devenum_real) comps[2] = u"devenum.dll";
    const bool devenum = system && !devenum_real && ieq(comps[2], u"devenum.dll");

    // Let the host walk the whole path once when the spelling matches. On a miss
    // we still need to resolve case and distinguish a missing leaf from a missing parent.
    std::string cur = volume->host == "/" && !comps.empty() ? "" : volume->host;
    for (const auto& comp : comps) {
        cur += '/';
        cur += narrow(comp);
    }
    if (cur.empty()) cur = "/";
    struct stat local;
    struct stat& sb = info ? *info : local;
    out.parent_exists = true;
    bool found = lstat(cur.c_str(), &sb) == 0;
    if (!found && !comps.empty()) {
        // Often only the leaf is missing or has different case. If the parent
        // matches, use its metadata for the directory listing straight away.
        std::string dir = cur.substr(0, cur.rfind('/'));
        struct stat parent;
        bool have_parent = stat(dir.empty() ? "/" : dir.c_str(), &parent) == 0;
        if (!have_parent) cur = volume->host;
        for (size_t k = have_parent ? comps.size() - 1 : 0; k < comps.size(); ++k) {
            std::string name = narrow(comps[k]);
            if (!have_parent) {
                dir = cur == "/" ? "" : cur;
                cur = dir + "/" + name;
                found = lstat(cur.c_str(), &sb) == 0;
                if (found) continue;
                have_parent = stat(dir.empty() ? "/" : dir.c_str(), &parent) == 0;
            }
            std::string real;
            if (!have_parent || !find_entry(dir, parent, name, real)) {
                out.host = std::move(cur);
                out.parent_exists = k + 1 == comps.size();
                // Not "not found": of a name with * cmd's copy looks for the files only after this answer.
                if (std::any_of(comps[k].begin(), comps[k].end(), [](char16_t c) { return c < 32 || std::u16string_view(u"\"*<>?|").find(c) != std::u16string_view::npos; })) {
                    out.host.clear();
                    return st::OBJECT_NAME_INVALID;
                }
                return out.parent_exists ? st::SUCCESS : st::OBJECT_PATH_NOT_FOUND;
            }
            cur = dir + "/" + real;
            have_parent = false;
            if (k + 1 == comps.size()) found = lstat(cur.c_str(), &sb) == 0;
        }
    }
    Link link;
    out.link = found && S_ISLNK(sb.st_mode) && read_link(cur, link);
    out.exists = (found && !S_ISLNK(sb.st_mode)) || stat(cur.c_str(), &sb) == 0;
    auto redirect = [&](const std::string& ours) {
        struct stat replacement;
        if (stat(ours.c_str(), &replacement) == 0) {
            cur = ours;
            sb = replacement;
            out.exists = true;
        }
    };
    // Windows' own library for audio devices needs its audio service, and that a sound card's driver:
    // who loads it gets ours (driver/audio).
    // An x64 program gets the x64 ones of our libraries.
    if (audio && ieq(comps[1], u"SysWOW64")) redirect(cur.substr(0, cur.rfind('/') + 1) + "pntaudio.dll");
    if (drive == u'C' && comps.size() == 3 && ieq(comps[1], u"System32")) {
        if (audio) redirect(cur.substr(0, cur.rfind('/') + 1) + (ec_view() ? "pntaudio64.dll" : "pntaudio.dll"));
        else if (ec_view() && starts_with_i(comps[2], u"pnt") && comps[2].size() > 4 && ieq(comps[2].substr(comps[2].size() - 4), u".dll"))
            redirect(cur.substr(0, cur.rfind('.')) + "64.dll");  // if there is one
    }
    if (sxs) redirect(cur.substr(0, cur.rfind('/') + 1) + (ec_view() && ieq(comps[1], u"System32") ? "pntsxs64.dll" : "pntsxs.dll"));
    if (mf) redirect(cur.substr(0, cur.rfind('/') + 1) + (ec_view() && ieq(comps[1], u"System32") ? "pntmf64.dll" : "pntmf.dll"));
    if (devenum) redirect(cur.substr(0, cur.rfind('/') + 1) + (ec_view() && ieq(comps[1], u"System32") ? "pntdevenum64.dll" : "pntdevenum.dll"));
    // The Windows Update Agent ends the program that asks it if its other files are missing, as in a root made before 0.2.6:
    // there, there is no such agent, which programs take for an answer.
    struct stat agent;
    if (drive == u'C' && comps.size() == 3 && ieq(comps[2], u"wuapi.dll") && (ieq(comps[1], u"System32") || ieq(comps[1], u"SysWOW64")) &&
        stat((volume->host + "/Windows/UUS/uusp.json").c_str(), &agent) != 0)
        out.exists = false;
    out.host = std::move(cur);
    return st::SUCCESS;
}

void make_folders(const std::u16string& nt) {
    ResolvedPath at;
    do resolve_nt_path(nt, at);  // to the first one that is missing
    while (!at.exists && mkdir(at.host.c_str(), 0755) == 0);
}

bool read_link(const std::string& host, Link& out) {
    char text[4096];
    const ssize_t n = readlink(host.c_str(), text, sizeof text);
    if (n < 3 || n == sizeof text) return false;
    std::string s(text, static_cast<size_t>(n));
    out = {};
    if (s.compare(0, 3, "///") == 0) out.tag = kSymbolicLink, s.erase(0, 2);
    else if (s.compare(0, 2, "//") == 0) out.tag = kJunction, s.erase(0, 1);
    else if (s.compare(0, 2, "./") == 0) out.tag = kSymbolicLink, out.relative = true, s.erase(0, 2);
    else return false;
    out.directory = out.tag == kJunction || s.back() == '/';
    if (s.size() > 1 && s.back() == '/') s.pop_back();
    out.target = std::move(s);
    return true;
}

bool make_link(const std::string& host, const Link& link) {
    std::string text = link.relative ? "./" : link.tag == kJunction ? "/" : "//";
    text += link.target;
    if (link.directory && link.tag == kSymbolicLink) text += '/';
    // First beside it: not every file system has links, and then what is there stays.
    const std::string beside = host + ".pnt-link";
    ::unlink(beside.c_str());
    if (symlink(text.c_str(), beside.c_str()) != 0) return false;
    struct stat sb;
    if (lstat(host.c_str(), &sb) == 0 && S_ISDIR(sb.st_mode) && rmdir(host.c_str()) != 0) {
        const int e = errno;
        ::unlink(beside.c_str());
        errno = e;
        return false;
    }
    return rename(beside.c_str(), host.c_str()) == 0;
}

std::string follow_links(std::string host) {
    const Volume* v = volume_of(host);
    size_t at = v ? v->host.size() + 1 : std::string::npos;
    for (int links = 0; at < host.size();) {
        const size_t end = std::min(host.find('/', at), host.size());
        Link link;
        if (!read_link(host.substr(0, end), link)) {
            at = end + 1;
            continue;
        }
        if (++links > 40) break;
        std::string to = link.target;
        if (link.relative) {
            to = host.substr(0, at - 1);
            for (size_t i = 0; i < link.target.size();) {
                const size_t j = std::min(link.target.find('/', i), link.target.size());
                const std::string part = link.target.substr(i, j - i);
                if (part == "..") to.resize(std::min(to.rfind('/'), to.size()));
                else if (!part.empty() && part != ".") to += "/" + part;
                i = j + 1;
            }
        }
        host = to + host.substr(end);
        v = volume_of(host);
        if (!v) break;
        at = v->host.size() + 1;
    }
    return host;
}

std::u16string host_to_dos(const std::string& host) {
    const Volume* v = volume_of(host);
    if (!v) return {};
    std::string rel = host.substr(v->host.size());
    std::u16string out = v->drive();
    std::u16string w = widen(rel);
    for (auto& c : w)
        if (c == u'/') c = u'\\';
    out += w.empty() ? u"\\" : w;
    return out;
}

}  // namespace pn
