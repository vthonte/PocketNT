#include "disc.hpp"

#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>

#include "../log.hpp"
#include "optical_volume.hpp"

namespace pn {

namespace {

using optical::DiscExtent;

constexpr char kWhere[] = "user.nt.disc";  // on a file: the disc's id, then its extents
constexpr size_t kMostExtents = 200;       // what the host keeps with a file; others are copied at once
constexpr int kMostFiles = 300000, kDeepest = 40;
constexpr NTSTATUS kDiskFull = 0xC000007F, kUnrecognized = 0xC000014F, kNoMedia = 0xC0000013;

std::string g_dir;    // ROOT.disc
std::string g_files;  // ROOT.disc/files

struct Lock {
    int fd;
    Lock() : fd(::open((g_dir + "/lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600)) {
        while (fd >= 0 && flock(fd, LOCK_EX) != 0 && errno == EINTR) {}
    }
    ~Lock() {
        if (fd >= 0) ::close(fd);
    }
};

constexpr const char* kUsbPrefix = "usb:";

// Where a file's contents are, by its descriptor.
struct Where {
    std::shared_ptr<optical::BlockDevice> dev;
    bool lost = false;  // the disc it is of is no longer there
    std::vector<DiscExtent> parts;
};

std::shared_ptr<optical::BlockDevice> open_disc_device(const std::string& source) {
    if (source.rfind(kUsbPrefix, 0) == 0) {
        auto dev = std::make_shared<optical::RemoteBlockDevice>(source.substr(4));
        return dev->connect() ? dev : nullptr;
    }
    auto dev = std::make_shared<optical::FileBlockDevice>();
    return dev->open(source) ? dev : nullptr;
}

std::shared_ptr<Where> where_of(int fd) {
    u64 raw[1 + 2 * kMostExtents];
    const ssize_t n = fgetxattr(fd, kWhere, raw, sizeof raw);
    if (n < 8) return nullptr;
    auto w = std::make_shared<Where>();
    for (size_t i = 1; i + 1 < static_cast<size_t>(n) / 8; i += 2) w->parts.push_back({raw[i], raw[i + 1]});
    const auto disc = disc_info();
    if (disc && disc->id == raw[0]) w->dev = open_disc_device(disc->image);
    w->lost = !w->dev;
    return w;
}

ssize_t read_device_bytes(optical::BlockDevice& dev, u8* to, size_t len, u64 at) {
    const u32 bs = dev.block_size() ? dev.block_size() : optical::kSectorSize;
    std::vector<u8> sector(bs);
    size_t done = 0;
    while (done < len) {
        const u64 pos = at + done;
        const u64 lba = pos / bs;
        const size_t off = static_cast<size_t>(pos % bs);
        const size_t whole = off ? 0 : (len - done) / bs;  // these in one go
        const size_t n = whole ? whole * bs : std::min<size_t>(len - done, bs - off);
        if (whole) {
            if (!dev.read_blocks(lba, static_cast<u32>(whole), to + done)) return errno = EIO, -1;
        } else {
            if (!dev.read_blocks(lba, 1, sector.data())) return errno = EIO, -1;
            std::memcpy(to + done, sector.data() + off, n);
        }
        done += n;
    }
    return static_cast<ssize_t>(done);
}

ssize_t read_parts(const Where& w, u8* to, size_t len, u64 at) {
    if (w.lost || !w.dev) return errno = EIO, -1;
    size_t done = 0;
    for (const DiscExtent& e : w.parts) {
        if (done == len) break;
        if (at >= e.length) {
            at -= e.length;
            continue;
        }
        const size_t n = static_cast<size_t>(std::min<u64>(len - done, e.length - at));
        if (e.at == optical::kZeros) {
            std::memset(to + done, 0, n);
        } else if (read_device_bytes(*w.dev, to + done, n, e.at + at) != static_cast<ssize_t>(n)) {
            return errno = EIO, -1;
        }
        done += n;
        at = 0;
    }
    return static_cast<ssize_t>(done);
}

bool copy_out(const Where& w, int to, u64 size) {
    std::vector<u8> buf(1 << 20);
    for (u64 at = 0; at < size;) {
        const ssize_t n = read_parts(w, buf.data(), static_cast<size_t>(std::min<u64>(buf.size(), size - at)), at);
        if (n <= 0) return false;
        if (pwrite(to, buf.data(), static_cast<size_t>(n), static_cast<off_t>(at)) != n) return false;
        at += static_cast<u64>(n);
    }
    return true;
}

void remove_tree(const std::string& dir) {
    nftw(dir.c_str(), [](const char* p, const struct stat*, int, struct FTW*) { return ::remove(p); }, 16, FTW_DEPTH | FTW_PHYS);
}

struct Maker {
    optical::OpticalVolume& volume;
    const Disc& disc;
    std::shared_ptr<optical::BlockDevice> device;
    timespec times[2];
    int count = 0;

    // `path` is of the disc, `dir` the directory made for it.
    NTSTATUS make(const std::string& path, const std::string& dir, int depth) {
        std::vector<optical::OpticalEntry> all;
        if (depth > kDeepest || !volume.list_dir(path, all)) return depth ? st::SUCCESS : kUnrecognized;
        for (const optical::OpticalEntry& e : all) {
            // The names come from who made the image, and become names on the host.
            if (e.name.empty() || e.name == "." || e.name == ".." || e.name.find_first_of(std::string("/\\\0", 3)) != std::string::npos) continue;
            if (++count > kMostFiles) return kUnrecognized;
            const std::string at = dir + "/" + e.name;
            if (e.is_dir) {
                if (mkdir(at.c_str(), 0755) != 0) {
                    if (errno == EEXIST || errno == ENAMETOOLONG || errno == EINVAL) continue;
                    return errno_status(errno);
                }
                if (NTSTATUS s = make(path + "/" + e.name, at, depth + 1); !nt_success(s)) return s;
                continue;
            }
            const int fd = ::open(at.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
            if (fd < 0) {
                if (errno == EEXIST || errno == ENAMETOOLONG || errno == EINVAL) continue;
                return errno_status(errno);
            }
            const NTSTATUS s = fill_in(e, fd);
            ::close(fd);
            if (!nt_success(s)) return s;
        }
        return st::SUCCESS;
    }

    NTSTATUS fill_in(const optical::OpticalEntry& e, int fd) {
        Where w;
        std::vector<u8> contents;
        if (!volume.where(e, w.parts, contents)) return st::SUCCESS;  // it stays empty
        if (ftruncate(fd, static_cast<off_t>(e.size)) != 0) return errno_status(errno);
        if (!contents.empty()) {
            const size_t n = static_cast<size_t>(std::min<u64>(contents.size(), e.size));
            if (pwrite(fd, contents.data(), n, 0) != static_cast<ssize_t>(n)) return kDiskFull;
        } else if (e.size) {
            std::vector<u64> raw{disc.id};
            for (const DiscExtent& p : w.parts) raw.push_back(p.at), raw.push_back(p.length);
            if (w.parts.size() > kMostExtents || fsetxattr(fd, kWhere, raw.data(), raw.size() * 8, 0) != 0) {
                w.dev = device;
                if (!copy_out(w, fd, e.size)) return errno == ENOSPC ? kDiskFull : st::UNSUCCESSFUL;
            }
        }
        futimens(fd, times);
        return st::SUCCESS;
    }
};

}  // namespace

void disc_init(const std::string& root) {
    g_dir = root;
    while (g_dir.size() > 1 && g_dir.back() == '/') g_dir.pop_back();
    g_dir += ".disc";
    g_files = g_dir + "/files";
    for (char letter = 'E'; letter < 'Y' && !add_drive(std::string(1, letter) + "=" + g_files, true); ++letter) {}
}

std::optional<Disc> disc_info() {
    // Asked for with every list of drives: the file is read again only when it is another one.
    static std::mutex mu;
    static std::optional<Disc> last;
    static ino_t ino;
    static timespec changed;
    std::lock_guard lk(mu);
    struct stat sb;
    const std::string path = g_dir + "/info";
    if (g_dir.empty() || stat(path.c_str(), &sb) != 0) return last.reset(), last;
    if (last && ino == sb.st_ino && changed.tv_sec == sb.st_mtim.tv_sec && changed.tv_nsec == sb.st_mtim.tv_nsec) return last;
    std::ifstream in(path);
    Disc d;
    std::string label;
    if (!(in >> d.id >> d.bytes >> d.system) || in.get() != '\n' || !std::getline(in, label) || !std::getline(in, d.image)) return last.reset(), last;
    d.label = widen(label);
    ino = sb.st_ino;
    changed = sb.st_mtim;
    return last = d;
}

NTSTATUS disc_eject() {
    if (g_dir.empty() || access((g_dir + "/info").c_str(), F_OK) != 0) return kNoMedia;
    Lock lock;
    unlink((g_dir + "/info").c_str());
    remove_tree(g_files);
    PN_INFO("[disc] ejected");
    return st::SUCCESS;
}

NTSTATUS disc_mount_device(std::shared_ptr<optical::BlockDevice> device, const std::string& source, timespec mtim) {
    if (!device) return st::OBJECT_NAME_NOT_FOUND;
    optical::OpticalVolume volume(device);
    if (!volume.mount()) {
        PN_INFO("[disc] %s is not a disc image that is known here (%llu blocks of %u)", source.c_str(),
                (unsigned long long)device->block_count(), device->block_size());
        return kUnrecognized;
    }
    Disc d;
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    d.id = static_cast<u64>(now.tv_sec) * 1000000000 + static_cast<u64>(now.tv_nsec);
    d.bytes = device->block_count() * device->block_size();
    d.image = source;
    d.system = volume.is_udf() ? "UDF" : "CDFS";
    std::string label = volume.volume_id().substr(0, 128);
    std::replace_if(label.begin(), label.end(), [](char ch) { return static_cast<u8>(ch) < ' '; }, ' ');
    mkdir(g_dir.c_str(), 0700);
    Lock lock;
    const std::string fresh = g_dir + "/new", old = g_dir + "/old", info = g_dir + "/info";
    remove_tree(fresh);
    remove_tree(old);
    if (mkdir(fresh.c_str(), 0755) != 0) return errno_status(errno);
    Maker maker{volume, d, device, {mtim, mtim}};
    const NTSTATUS s = maker.make("", fresh, 0);
    if (!nt_success(s)) {
        remove_tree(fresh);
        return s;
    }
    unlink(info.c_str());
    ::rename(g_files.c_str(), old.c_str());
    if (::rename(fresh.c_str(), g_files.c_str()) != 0) return errno_status(errno);
    {
        std::ofstream out(info + ".new", std::ios::trunc);
        out << d.id << ' ' << d.bytes << ' ' << d.system << '\n' << label << '\n' << source << '\n';
        if (!out.flush()) return kDiskFull;
    }
    if (::rename((info + ".new").c_str(), info.c_str()) != 0) return errno_status(errno);
    remove_tree(old);
    PN_INFO("[disc] %s, %s '%s', %d files and directories", source.c_str(), d.system.c_str(), label.c_str(), maker.count);
    return st::SUCCESS;
}

NTSTATUS disc_mount(const std::string& image) {
    if (g_dir.empty()) return st::NOT_SUPPORTED;
    if (image.find('\n') != std::string::npos || on_disc(image)) return st::INVALID_PARAMETER;
    auto device = std::make_shared<optical::FileBlockDevice>();
    if (!device->open(image)) {
        PN_INFO("[disc] %s cannot be opened: %s", image.c_str(), strerror(errno));
        return errno == EACCES ? st::ACCESS_DENIED : st::OBJECT_NAME_NOT_FOUND;
    }
    struct stat sb {};
    stat(image.c_str(), &sb);
    return disc_mount_device(std::move(device), image, sb.st_mtim);
}

NTSTATUS disc_mount_usb(const std::string& abstract_socket) {
    if (g_dir.empty()) return st::NOT_SUPPORTED;
    if (abstract_socket.empty() || abstract_socket.find('\n') != std::string::npos) return st::INVALID_PARAMETER;
    auto device = std::make_shared<optical::RemoteBlockDevice>(abstract_socket);
    if (!device->connect()) return st::OBJECT_NAME_NOT_FOUND;
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    return disc_mount_device(std::move(device), std::string(kUsbPrefix) + abstract_socket, now);
}

bool on_disc(const std::string& host) {
    return !g_files.empty() && host.compare(0, g_files.size(), g_files) == 0 && (host.size() == g_files.size() || host[g_files.size()] == '/');
}

bool disc_read(File& f, void* to, size_t len, u64 at, ssize_t& got) {
    if (!on_disc(f.host_path)) return false;
    if (!f.state) f.state = where_of(f.fd);
    if (!f.state) return false;
    got = read_parts(*static_cast<Where*>(f.state.get()), static_cast<u8*>(to), len, at);
    return true;
}

bool disc_fill(const std::string& host) {
    if (!on_disc(host)) return true;
    if (getxattr(host.c_str(), kWhere, nullptr, 0) <= 0) return true;
    Lock lock;
    const int fd = ::open(host.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = true;
    struct stat sb;
    if (auto w = where_of(fd); w && fstat(fd, &sb) == 0) {  // nobody else did meanwhile
        ok = copy_out(*w, fd, static_cast<u64>(sb.st_size));
        if (ok) {
            fremovexattr(fd, kWhere);
            const timespec times[2] = {sb.st_mtim, sb.st_mtim};
            futimens(fd, times);
        } else {
            const int e = errno;
            if (ftruncate(fd, 0) != 0 || ftruncate(fd, sb.st_size) != 0) {}  // gives the space back
            PN_INFO("[disc] %s cannot be copied: %s", host.c_str(), strerror(e));
        }
    }
    ::close(fd);
    return ok;
}

}  // namespace pn
