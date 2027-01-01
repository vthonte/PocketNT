// File and section services.
#include <filesystem>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/statvfs.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <set>
#include <map>
#include <mutex>

#include "../debug.hpp"
#include "../boot.hpp"
#include "../console.hpp"
#include "../file.hpp"
#include "../fs.hpp"
#include "../image.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../oldlinux.hpp"
#include "../registry.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "../win32k/session.hpp"
#include "../win32k/win32k.hpp"
#include "devices.hpp"
#include "disc.hpp"
#include "afd.hpp"
#include "alpc.hpp"
#include "condrv.hpp"
#include "android.hpp"
#include "mount.hpp"
#include "nsi.hpp"
#include "pad.hpp"
#include "pcw.hpp"
#include "mmcss.hpp"
#include "camera.hpp"
#include "sound.hpp"
#include "token.hpp"
#include "../unaligned.hpp"
#include "volume.hpp"

namespace pn {

// nt/pipe.cpp. `completed`: the request's status block, event and so on are taken care of.
NTSTATUS pipe_read(Call& c, const std::shared_ptr<File>& f, u64 buf, u32 len);
NTSTATUS pipe_write(Call& c, const std::shared_ptr<File>& f, u64 buf, u32 len);
std::vector<std::pair<std::u16string, u32>> pipe_list();  // all there are, and how many instances of each
NTSTATUS pipe_fsctl(Call& c, const std::shared_ptr<File>& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info,
                    bool& completed);

File::~File() {
    if (sock) afd_closed(*this);
    if (directory && state && !whole) notify_cancel(*this, 0, nullptr, true);
    if (changed && !delete_on_close) journal(host_path, kDataChanged);
    if (fd >= 0 && owns_fd) ::close(fd);
    if (delete_on_close && !host_path.empty()) {
        journal(host_path, kDeleted);
        if ((directory && !link ? rmdir(host_path.c_str()) : unlink(host_path.c_str())) != 0)
            PN_TRACE("    %s stays: %s", host_path.c_str(), std::strerror(errno));
    }
}

std::shared_ptr<File> make_fd_file(int fd, bool owns, Device dev) {
    auto f = std::make_shared<File>();
    f->fd = fd;
    f->owns_fd = owns;
    f->dev = dev;
    f->options = FILE_SYNCHRONOUS_IO_NONALERT;
    return f;
}

std::u16string file_nt_path(Object* o) { return static_cast<File*>(o)->nt_path; }

// Where the file really is, if a link led to it.
static std::string final_path(const File& f) {
    if (f.link || f.fd < 0) return f.host_path;
    char at[32], real[4096];
    snprintf(at, sizeof at, "/proc/self/fd/%d", f.fd);
    const ssize_t n = readlink(at, real, sizeof real);
    // The way to the drive may have links of the host's.
    const Volume* v = volume_of(f.host_path);
    const size_t skip = v ? v->host.size() : 0, rest = f.host_path.size() - skip;
    if (n >= static_cast<ssize_t>(rest) && f.host_path.compare(skip, rest, real + n - rest, rest) == 0) return f.host_path;
    return follow_links(f.host_path);
}

// \Device\HarddiskVolume3\Windows\... form, as ObjectNameInformation reports it.
std::u16string file_device_path(Object* o) {
    auto* f = static_cast<File*>(o);
    if (f->host_path.empty()) return f->dev == Device::Null ? u"\\Device\\Null" : u"";
    return device_path(host_to_dos(final_path(*f)));
}

// ---- time and attributes --------------------------------------------------------------------

constexpr u32 FILE_ATTRIBUTE_READONLY = 0x1, FILE_ATTRIBUTE_HIDDEN = 0x2, FILE_ATTRIBUTE_SYSTEM = 0x4, FILE_ATTRIBUTE_DIRECTORY = 0x10,
              FILE_ATTRIBUTE_ARCHIVE = 0x20, FILE_ATTRIBUTE_NORMAL = 0x80, FILE_ATTRIBUTE_SPARSE_FILE = 0x200,
              FILE_ATTRIBUTE_REPARSE_POINT = 0x400;

static std::string base_name(const std::string& p) {
    auto s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

// Attributes that programs set are kept beside the file, in an extended attribute of the host's.
constexpr char kAttributes[] = "user.nt.attributes";
constexpr u32 kKeptAttributes = 0x1 | 0x2 | 0x4 | 0x20 | 0x100 | 0x2000;  // read-only, hidden, system, archive, temporary, not indexed

static u32 attributes_of(const struct stat& sb, const std::string& path) {
    if (Link link; S_ISLNK(sb.st_mode) && read_link(path, link)) return FILE_ATTRIBUTE_REPARSE_POINT | (link.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE);
    const u32 type = S_ISDIR(sb.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0;
    u32 a = 0;
    if (getxattr(path.c_str(), kAttributes, &a, sizeof a) == sizeof a) a |= type;
    else {
        a = type ? type : FILE_ATTRIBUTE_ARCHIVE;
        std::string name = base_name(path);
        if (!name.empty() && name[0] == '.' && name != "." && name != "..") a |= FILE_ATTRIBUTE_HIDDEN;
        // Setup marks these, and the folders whose names and icons they give. The root is only a copy of the
        // files. Without the marks the shell shows the first and does not read the second.
        if (strcasecmp(name.c_str(), "desktop.ini") == 0) a |= FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
        if (type && ::access((path + "/desktop.ini").c_str(), F_OK) == 0) a |= FILE_ATTRIBUTE_READONLY;
    }
    if (!(sb.st_mode & S_IWUSR)) a |= FILE_ATTRIBUTE_READONLY;
    return a ? a : FILE_ATTRIBUTE_NORMAL;
}

static u32 tag_of(const struct stat& sb, const std::string& path) {
    Link link;
    return S_ISLNK(sb.st_mode) && read_link(path, link) ? link.tag : 0;
}

static bool set_attributes(const std::string& path, u32 a) {
    a &= kKeptAttributes;
    // Only FSCTL_SET_SPARSE changes this one.
    if (u32 was = 0; getxattr(path.c_str(), kAttributes, &was, sizeof was) == sizeof was) a |= was & FILE_ATTRIBUTE_SPARSE_FILE;
    return setxattr(path.c_str(), kAttributes, &a, sizeof a, 0) == 0;
}

struct BasicInfo {
    u64 CreationTime, LastAccessTime, LastWriteTime, ChangeTime;
    u32 FileAttributes, pad;
};

static BasicInfo basic_of(const struct stat& sb, const std::string& path) {
    return BasicInfo{nt_time(sb.st_mtim), nt_time(sb.st_atim), nt_time(sb.st_mtim), nt_time(sb.st_ctim),
                     attributes_of(sb, path), 0};
}

bool file_stat(const std::string& path, FileStat& out) {
    struct stat sb;
    if (lstat(path.c_str(), &sb) != 0) return false;
    BasicInfo b = basic_of(sb, path);
    bool dir = S_ISDIR(sb.st_mode);
    out = {b.CreationTime, b.LastWriteTime, b.ChangeTime, b.LastAccessTime, dir ? 0 : u64(align_up(sb.st_size, 4096)),
           dir ? 0 : u64(sb.st_size), u64(sb.st_ino), b.FileAttributes};
    return true;
}

NTSTATUS errno_status(int e) {
    switch (e) {
        case ENOENT: return st::OBJECT_NAME_NOT_FOUND;
        case ENOTDIR: return st::OBJECT_PATH_NOT_FOUND;
        case EEXIST: return st::OBJECT_NAME_COLLISION;
        case EACCES:
        case EPERM: return st::ACCESS_DENIED;
        case EISDIR: return st::FILE_IS_A_DIRECTORY;
        case ENOTEMPTY: return st::DIRECTORY_NOT_EMPTY;
        case EXDEV: return st::NOT_SAME_DEVICE;  // to another drive: programs copy it then
        case ENOSPC: return 0xC000007F;  // STATUS_DISK_FULL
        case EPIPE: return st::PIPE_BROKEN;
    }
    return st::UNSUCCESSFUL;
}

// ---- open/create ---------------------------------------------------------------------------

constexpr u32 FILE_SUPERSEDE = 0, FILE_OPEN = 1, FILE_CREATE = 2, FILE_OPEN_IF = 3, FILE_OVERWRITE = 4,
              FILE_OVERWRITE_IF = 5;
constexpr u32 FILE_SUPERSEDED = 0, FILE_OPENED = 1, FILE_CREATED = 2, FILE_OVERWRITTEN = 3,
              FILE_DOES_NOT_EXIST = 5;

static bool wants_write(u32 access) {
    return access & (0x2 | 0x4 | 0x40000000 | 0x10000000 | 0x02000000);  // WRITE/APPEND/GENERIC_WRITE/ALL/MAX
}

static NTSTATUS open_file(Call& c, u64 handle_out, u32 access, u64 attrs, u64 iosb, u32 disposition,
                          u32 options, u32 share, u64 ea = 0, u32 ea_len = 0, u32 attributes = 0) {
    std::u16string path;
    NTSTATUS s = object_path(attrs, path);
    if (!nt_success(s)) return s;
    if (is_console_path(upcase(path))) {
        std::shared_ptr<File> f;
        // A console that a program makes for itself, a pseudoconsole, has its host also where the others are the terminal's.
        bool hosted = g_config.console_windows && !console_enabled();
        if (!hosted) {
            const std::u16string up = upcase(path);
            auto root = handles().get(gp<ObjectAttributes>(attrs)->RootDirectory);
            hosted = root && root->type == ObjType::File ? static_cast<File&>(*root).dev == Device::ConDrv : up.ends_with(u"\\SERVER");
        }
        s = hosted ? condrv_open(path, attrs, access, options, ea, ea_len, f) : console_open(path, access, options, f);
        if (!nt_success(s)) return s;
        put_word(handle_out, handles().insert(f, access, handle_attributes(attrs)));
        put_iosb(iosb, st::SUCCESS, FILE_OPENED);
        return st::SUCCESS;
    }
    ResolvedPath rp;
    struct stat sb;
    s = resolve_nt_path(path, rp, &sb);
    if (!nt_success(s)) {
        PN_TRACE("    open %s: 0x%x", narrow(path).c_str(), s);
        return s;
    }
    if (!rp.device.empty()) {
        std::u16string d = upcase(rp.device);
        std::shared_ptr<File> f;
        u64 opened = FILE_OPENED;
        if (d == u"NULL" || d == u"NUL") f = make_fd_file(::open("/dev/null", O_RDWR | O_CLOEXEC), true, Device::Null);
        // The Plug and Play manager, which cfgmgr32 connects to when it loads.
        else if (d == u"DEVICEAPI\\CMAPI") f = make_fd_file(-1, false, Device::CmApi);
        // Where it asks to hear of devices that come and go.
        else if (d == u"DEVICEAPI\\CMNOTIFY") attach_endpoint(*(f = make_fd_file(-1, false, Device::CmNotify)), -1);
        // ... and for lists of them (DevGetObjects).
        else if (d == u"DEVICEAPI\\DEV\\QUERY") attach_endpoint(*(f = make_fd_file(-1, false, Device::DevQuery)), -1);
        else if (d == u"PCWDRV") attach_endpoint(*(f = make_fd_file(-1, false, Device::Pcw)), -1);
        // The kernel crypto driver: bcryptprimitives seeds its generator from it.
        else if (d == u"CNG") f = make_fd_file(-1, false, Device::Random);
        // What bcrypt asks which provider implements an algorithm: nt/ksec.cpp.
        else if (d == u"KSECDD") f = make_fd_file(-1, false, Device::Ksec);
        else if (console_enabled() && (d == u"CONIN$" || d == u"CONOUT$" || d == u"CONERR$" || d == u"CON"))
            f = console_file(d == u"CONIN$" || (d == u"CON" && !wants_write(access)) ? ConKind::CurrentIn
                                                                                       : ConKind::CurrentOut);
        else if (condrv_attached() && (d == u"CONIN$" || d == u"CONOUT$" || d == u"CONERR$" || d == u"CON")) {
            s = condrv_open(d == u"CONIN$" ? u"\\CurrentIn" : d == u"CON" ? u"\\Console" : u"\\CurrentOut", 0, access, options, 0, 0, f);
            if (!nt_success(s)) return s;
        }
        // A program with windows and no console: Anki, for one, tries whether there is one to write to.
        else if (g_config.console_windows && (d == u"CONIN$" || d == u"CONOUT$" || d == u"CONERR$" || d == u"CON")) return st::INVALID_HANDLE;
        else if (d == u"CONOUT$" || d == u"CONERR$") f = make_fd_file(d == u"CONOUT$" ? 1 : 2, false, Device::Pipe);
        else if (d == u"CONIN$") f = make_fd_file(0, false, Device::Pipe);
        else if (d == u"NAMEDPIPE" || d.compare(0, 10, u"NAMEDPIPE\\") == 0) {
            s = pipe_open(rp.device.size() > 10 ? rp.device.substr(10) : u"", access, options, f);
            if (!nt_success(s)) {
                PN_TRACE("    pipe open %s: 0x%x", narrow(path).c_str(), s);
                return s;
            }
        }
        // The network's file system, which the Workstation service sets up. Programs ask that service for the names of the
        // computer and its domain; shares of other computers there are none.
        else if (d == u"LANMANREDIRECTOR") f = make_fd_file(-1, false, Device::Redirector);
        // The manager of file system filters, of which there are none. Scripts list them to find out whether they are run by an
        // administrator, since nobody else may.
        else if (d == u"WFPDEV" || d == u"NXTIPSECDEVICE" || d == u"IPSECDOSPDEVICE" || d == u"MPSDEVICE" || d == u"WFPALE") attach_endpoint(*(f = make_fd_file(-1, false, Device::Packets)), -1);
        else if (d == u"FLTMGR") {
            if (effective_token()->limited) return st::ACCESS_DENIED;
            f = make_fd_file(-1, false, Device::Filters);
        }
        else if (d == u"MOUNTPOINTMANAGER") f = make_fd_file(-1, false, Device::Mount);
        else if (d == u"PNTSOUND") sound_open(*(f = make_fd_file(-1, false, Device::Sound)));
        else if (d == u"PNTCAMERA") camera_open(*(f = make_fd_file(-1, false, Device::Camera)));
        else if (d.compare(0, 8, u"USB#VID_") == 0 || d.compare(0, 8, u"HID#VID_") == 0) {
            f = make_fd_file(-1, false, Device::Pad);
            if (!pad_open(rp.device, *f)) return st::OBJECT_NAME_NOT_FOUND;
        }
        else if (d == u"PNTANDROID") f = make_fd_file(-1, false, Device::Android);
        else if (d == u"MMCSS\\MMTHREAD" || d == u"MMCSS\\TASKINDEX")
            opened = mmcss_open(*(f = make_fd_file(-1, false, Device::Mmcss)), d == u"MMCSS\\MMTHREAD", ea, ea_len);
        else if (d == u"NSI") attach_endpoint(*(f = make_fd_file(-1, false, Device::Nsi)), -1);
        else if (d == u"AFD" || d.compare(0, 4, u"AFD\\") == 0) {
            s = afd_open(rp.device.size() > 4 ? rp.device.substr(4) : u"", ea, ea_len, f);
            if (!nt_success(s)) return s;
        }
        if (!f) {
            PN_INFO("[file] device %s is not available", narrow(rp.device).c_str());
            return st::OBJECT_NAME_NOT_FOUND;
        }
        if (f->dev != Device::Pipe || f->nt_path.empty()) f->nt_path = path;  // the end of a pipe has its name already
        f->options = options;
        put_word(handle_out, handles().insert(f, access, handle_attributes(attrs)));
        put_iosb(iosb, st::SUCCESS, opened);
        return st::SUCCESS;
    }
    if (!rp.parent_exists) return st::OBJECT_PATH_NOT_FOUND;

    Link link;
    const bool as_link = rp.link && (options & FILE_OPEN_REPARSE_POINT) && lstat(rp.host.c_str(), &sb) == 0 && read_link(rp.host, link);
    bool exists = rp.exists || as_link;
    const bool to_dir = as_link ? link.directory : exists && S_ISDIR(sb.st_mode);
    u32 info = FILE_OPENED;
    const bool drive = exists && !path.empty() && (rp.disk || path.back() == u':' || path.back() == u'}') &&
                       volume_of(rp.host) && volume_of(rp.host)->host == rp.host;  // \\.\C:, a drive as a whole
    // Write or append data, write attributes, delete, generic write, everything; or to make or empty a file.
    if (on_disc(rp.host) && !drive && ((access & 0x50010106) || (exists ? disposition != FILE_OPEN && disposition != FILE_OPEN_IF && disposition != FILE_CREATE
                                                               : disposition != FILE_OPEN && disposition != FILE_OVERWRITE)))
        return 0xC00000A2;  // STATUS_MEDIA_WRITE_PROTECTED
    if (exists) {
        if (disposition == FILE_CREATE) return st::OBJECT_NAME_COLLISION;
        if (to_dir && (options & FILE_NON_DIRECTORY_FILE) && !drive) {
            PN_TRACE("    open %s: a directory", narrow(path).c_str());
            return st::FILE_IS_A_DIRECTORY;
        }
        if (!to_dir && (options & FILE_DIRECTORY_FILE)) return st::NOT_A_DIRECTORY;
        bool replaces = disposition == FILE_SUPERSEDE || disposition == FILE_OVERWRITE || disposition == FILE_OVERWRITE_IF;
        // WRITE_DATA, APPEND_DATA, GENERIC_WRITE, GENERIC_ALL
        if (!to_dir && !as_link && ((access & 0x50000006) || replaces) && (attributes_of(sb, rp.host) & FILE_ATTRIBUTE_READONLY))
            return st::ACCESS_DENIED;
    } else {
        if (disposition == FILE_OPEN || disposition == FILE_OVERWRITE) return st::OBJECT_NAME_NOT_FOUND;
        if (options & FILE_DIRECTORY_FILE) {
            if (mkdir(rp.host.c_str(), 0755) != 0) return errno_status(errno);
        } else {
            int fd = ::open(rp.host.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0644);
            if (fd < 0) return errno_status(errno);
            ::close(fd);
        }
        info = FILE_CREATED;
        if (attributes & kKeptAttributes & ~FILE_ATTRIBUTE_ARCHIVE)
            set_attributes(rp.host, attributes | (options & FILE_DIRECTORY_FILE ? 0 : FILE_ATTRIBUTE_ARCHIVE));
        if (u64 sd = gp<ObjectAttributes>(attrs)->SecurityDescriptor) set_file_security(rp.host, sd, 7);  // owner, group, DACL
        stat(rp.host.c_str(), &sb);
        journal(rp.host, kCreated);
    }

    int fd;
    bool dir = as_link ? link.directory : S_ISDIR(sb.st_mode);
    if (as_link) {
        fd = ::open(rp.host.c_str(), O_PATH | O_NOFOLLOW | O_CLOEXEC);
    } else if (dir) {
        fd = ::open(rp.host.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    } else {
        fd = wants_write(access) ? ::open(rp.host.c_str(), O_RDWR | O_CLOEXEC) : -1;
        if (fd < 0) fd = ::open(rp.host.c_str(), O_RDONLY | O_CLOEXEC);
    }
    if (fd < 0) return errno_status(errno);
    bool replaces = exists && !dir && !as_link &&
                    (disposition == FILE_SUPERSEDE || disposition == FILE_OVERWRITE || disposition == FILE_OVERWRITE_IF);
    s = as_link ? st::SUCCESS : share_open(fd, access | (replaces ? 0x2u : 0u), share);
    if (!nt_success(s)) {
        PN_TRACE("    open %s: in use (access %x, share %x)", narrow(path).c_str(), access, share);
        ::close(fd);
        return s;
    }
    if (replaces) {
        if (ftruncate(fd, 0) != 0) {
            ::close(fd);
            return errno_status(errno);
        }
        if (attributes & kKeptAttributes) set_attributes(rp.host, attributes | FILE_ATTRIBUTE_ARCHIVE);
        info = disposition == FILE_SUPERSEDE ? FILE_SUPERSEDED : FILE_OVERWRITTEN;
    }
    auto f = make_fd_file(fd, true, Device::Disk);
    f->host_path = rp.host;
    f->nt_path = path;
    f->directory = dir;
    f->link = as_link;
    f->whole = drive;
    f->disk = rp.disk;
    f->access = access;
    f->options = options;
    f->delete_on_close = options & FILE_DELETE_ON_CLOSE;
    put_word(handle_out, handles().insert(f, access, attrs ? gp<ObjectAttributes>(attrs)->Attributes : 0));
    put_iosb(iosb, st::SUCCESS, info);
    (void)c;
    return st::SUCCESS;
}

NTSYS(NtCreateFile) {
    return open_file(c, c.arg(0), c.arg32(1), c.arg(2), c.arg(3), c.arg32(7), c.arg32(8), c.arg32(6), c.arg(9),
                     c.arg32(10), c.arg32(5));
}

NTSYS(NtOpenFile) { return open_file(c, c.arg(0), c.arg32(1), c.arg(2), c.arg(3), FILE_OPEN, c.arg32(5), c.arg32(4)); }

static std::shared_ptr<File> file_of(u64 h, NTSTATUS& s) { return ref_as<File>(h, ObjType::File, s); }

// ---- read/write -----------------------------------------------------------------------------

// Everything but sockets is finished when the call returns, but an overlapped caller still expects
// what follows: the event, the APC, or a packet at the port the file is associated with.
void complete_io(Call& c, u64 event, u64 iosb, NTSTATUS s, u64 info) {
    put_iosb(iosb, s, info);
    // On Windows, synchronous NT_ERROR returns (including STATUS_END_OF_FILE) never
    // signal the event or queue an APC / IOCP packet; callers treat them as completed
    // immediately and may free the OVERLAPPED / TP_IO right away.
    if (s >= 0xC0000000) return;
    std::shared_ptr<Event> ev;
    NTSTATUS es;
    if (event) ev = ref_as<Event>(event, ObjType::Event, es);
    auto f = ref_as<File>(c.arg(0), ObjType::File, es);
    u64 apc = c.arg(2), ctx = c.arg(3);
    std::lock_guard lk(wait_mutex());
    if (ev) ev->set(true);
    if (apc && c.th) c.th->apcs.push_back(Apc{apc, ctx, iosb, 0});
    else if (f && f->port && ctx && !(f->port_flags & 1)) iocp_post(f->port.get(), f->port_key, ctx, s, info);
}

NTSYS(NtReadFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    u64 buf = c.arg(5);
    u32 len = c.arg32(6);
    u64 off_ptr = c.arg(7);
    ssize_t n;
    if (f->dev == Device::Afd) return afd_read_write(c, f, false);
    about_to_write(buf, len);
    if (f->dev == Device::Pad) return pad_read(c, f, buf, len);
    if (f->dev == Device::Pipe && f->sock) return pipe_read(c, f, buf, len);
    if (f->dev == Device::ConDrv) {
        u64 done = 0;
        s = condrv_transfer(*f, buf, len, false, done);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, done);
        return s;
    }
    if (f->dev == Device::Console) {
        u64 done = 0;
        s = console_read(c, *f, buf, len, done);
        if (s == st::SUCCESS || s == st::END_OF_FILE) complete_io(c, c.arg(1), c.arg(4), s, done);
        return s;
    }
    if (f->dev == Device::Pipe || f->dev == Device::Null) {
        n = ::read(f->fd, gp<void>(buf), len);
    } else {
        std::lock_guard lk(f->mu);
        int64_t off = off_ptr ? *gp<int64_t>(off_ptr) : -2;
        // -2 (FILE_USE_FILE_POINTER_POSITION) or no offset: the current position.
        u64 at = (off == -2 || !off_ptr) ? f->pos() : static_cast<u64>(off);
        if (!disc_read(*f, gp<void>(buf), len, at, n)) n = pread(f->fd, gp<void>(buf), len, at);
        if (n > 0) f->set_pos(at + n);
    }
    if (n < 0) return errno_status(errno);
    if (n == 0 && len) {
        complete_io(c, c.arg(1), c.arg(4), st::END_OF_FILE, 0);
        return st::END_OF_FILE;
    }
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, n);
    return st::SUCCESS;
}

NTSYS(NtWriteFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    u64 buf = c.arg(5);
    u32 len = c.arg32(6);
    u64 off_ptr = c.arg(7);
    ssize_t n;
    if (f->dev == Device::Afd) return afd_read_write(c, f, true);
    if (f->dev == Device::Pipe && f->sock) return pipe_write(c, f, buf, len);
    if (f->dev == Device::ConDrv) {
        u64 done = 0;
        s = condrv_transfer(*f, buf, len, true, done);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, done);
        return s;
    }
    if (f->dev == Device::Console) {
        u64 done = 0;
        s = console_write(c, *f, buf, len, done);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, done);
        return s;
    }
    if (f->dev == Device::Pipe || f->dev == Device::Null) {
        n = ::write(f->fd, gp<void>(buf), len);
    } else {
        std::lock_guard lk(f->mu);
        int64_t off = off_ptr ? *gp<int64_t>(off_ptr) : -2;
        u64 at;
        // FILE_WRITE_TO_END_OF_FILE, or a file opened to append (FILE_APPEND_DATA without FILE_WRITE_DATA).
        if (off == -1 || ((f->access & 6) == 4 && !(f->access & 0x52000000))) {
            struct stat sb;
            if (fstat(f->fd, &sb) != 0) return errno_status(errno);
            at = sb.st_size;
        } else {
            at = (off == -2 || !off_ptr) ? f->pos() : static_cast<u64>(off);
        }
        n = pwrite(f->fd, gp<void>(buf), len, at);
        if (n > 0) f->set_pos(at + n), f->changed = true;
    }
    if (n < 0) return errno_status(errno);
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, n);
    return st::SUCCESS;
}

// NtReadFileScatter/NtWriteFileGather(file, event, apc, context, iosb, pages[], length, offset, key): unbuffered
// files, whose data is in pages here and there
static NTSTATUS scattered(Call& c, bool write) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    if (f->dev != Device::Disk || !c.arg(7)) return st::INVALID_PARAMETER;
    std::vector<iovec> parts;
    u32 left = c.arg32(6);
    for (u64 p = c.arg(5); left; p += 8) {
        u32 n = std::min<u32>(left, 4096);
        parts.push_back({gp<void>(*gp<u64>(p)), n});
        left -= n;
    }
    int64_t at = *gp<int64_t>(c.arg(7));
    u64 done = 0;
    for (size_t i = 0; i < parts.size(); i += 512) {
        int count = static_cast<int>(std::min<size_t>(512, parts.size() - i));
        if (!write && !disc_fill(f->host_path)) return st::UNSUCCESSFUL;
        ssize_t n = write ? pwritev(f->fd, &parts[i], count, at) : preadv(f->fd, &parts[i], count, at);
        if (n < 0) return errno_status(errno);
        done += static_cast<u64>(n);
        at += n;
        if (write) f->changed = true;
        if (n < count * 4096) break;
    }
    if (!write && !done && c.arg32(6)) return st::END_OF_FILE;
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, done);
    return st::SUCCESS;
}
NTSYS(NtReadFileScatter) { return scattered(c, false); }
NTSYS(NtWriteFileGather) { return scattered(c, true); }

NTSYS(NtFlushBuffersFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    if (f->dev == Device::Disk) {
        PN_TRACE("    flush of %s", f->host_path.c_str());
        fsync(f->fd);
    }
    put_iosb(c.arg(1), st::SUCCESS, 0);
    return st::SUCCESS;
}

NTSYS(NtFlushBuffersFileEx) {
    put_iosb(c.arg(4), st::SUCCESS, 0);
    return st::SUCCESS;
}

NTSYS(NtCancelIoFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    if (f->sock) afd_cancel(f, 0, c.th);
    notify_cancel(*f, 0, c.th, false);
    put_iosb(c.arg(1), st::SUCCESS, 0);
    return st::SUCCESS;
}

NTSYS(NtCancelIoFileEx) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    bool any = (f->sock && afd_cancel(f, c.arg(1), nullptr)) || notify_cancel(*f, c.arg(1), nullptr, false);
    s = any ? st::SUCCESS : 0xC0000225;  // STATUS_NOT_FOUND: nothing pending
    put_iosb(c.arg(2), s, 0);
    return s;
}

// ---- information --------------------------------------------------------------------------

// Programs compare what they learn of a file by its name with what they learn by a handle, to see that it is still the same one, and the
// volume's number is part of both (Node.js' dev). So it is the same one everywhere.
static u32 volume_serial(const std::string& host) {
    const Volume* v = volume_of(host);
    if (const auto disc = v && v->optical ? disc_info() : std::nullopt) return static_cast<u32>(disc->id >> 20);
    return 0x504E5431 + (v && v->letter != u'C' ? v->number : 0);
}

static NTSTATUS fill_file_info(File* f, u32 cls, u64 buf, u32 len, u32& written) {
    struct stat sb {};
    bool have = f->fd >= 0 && fstat(f->fd, &sb) == 0;
    if (f->link) sb.st_size = 0;
    auto need = [&](u32 n) { written = n; return len >= n; };
    if (f->dev == Device::Pipe) {
        NTSTATUS s;
        if (pipe_file_info(f, cls, buf, len, written, s)) return s;
    }
    switch (cls) {
        case 4: {  // FileBasicInformation
            if (!need(sizeof(BasicInfo))) return st::INFO_LENGTH_MISMATCH;
            BasicInfo bi = have ? basic_of(sb, f->host_path) : BasicInfo{};
            if (f->dev != Device::Disk) bi.FileAttributes = FILE_ATTRIBUTE_NORMAL;
            std::memcpy(gp<void>(buf), &bi, sizeof(bi));
            return st::SUCCESS;
        }
        case 5: {  // FileStandardInformation
            if (!need(0x18)) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 0x18);
            if (have && f->dev == Device::Disk) {
                *gp<u64>(buf) = align_up(sb.st_size, 4096);
                *gp<u64>(buf + 8) = sb.st_size;
                *gp<u32>(buf + 16) = static_cast<u32>(sb.st_nlink);
                gp<u8>(buf)[21] = S_ISDIR(sb.st_mode) || (f->link && f->directory);
            } else {
                *gp<u32>(buf + 16) = 1;
            }
            gp<u8>(buf)[20] = f->delete_on_close;
            return st::SUCCESS;
        }
        case 6: {  // FileInternalInformation
            if (!need(8)) return st::INFO_LENGTH_MISMATCH;
            *gp<u64>(buf) = have ? sb.st_ino : 0;
            return st::SUCCESS;
        }
        case 7: if (!need(4)) return st::INFO_LENGTH_MISMATCH; *gp<u32>(buf) = 0; return st::SUCCESS;  // FileEaInformation
        case 8: if (!need(4)) return st::INFO_LENGTH_MISMATCH; *gp<u32>(buf) = file_rights(f->access); return st::SUCCESS;
        case 9:   // FileNameInformation
        case 48:  // FileNormalizedNameInformation (host paths are already canonical)
        {
            const std::u16string dos = f->host_path.empty() ? u"" : host_to_dos(final_path(*f));
            const std::u16string name_no_drive = dos.size() > 2 ? dos.substr(2) : f->dev == Device::Pipe ? pipe_name(*f) : u"\\";
            u32 n = static_cast<u32>(name_no_drive.size() * 2);
            written = 4 + n;
            if (len < 4) return st::INFO_LENGTH_MISMATCH;
            *gp<u32>(buf) = n;
            u32 copy = std::min(n, len - 4);
            std::memcpy(gp<void>(buf + 4), name_no_drive.data(), copy);
            if (copy < n) {
                written = len;
                return st::BUFFER_OVERFLOW;
            }
            return st::SUCCESS;
        }
        case 14: {  // FilePositionInformation
            if (!need(8)) return st::INFO_LENGTH_MISMATCH;
            *gp<u64>(buf) = f->pos();
            return st::SUCCESS;
        }
        case 16: if (!need(4)) return st::INFO_LENGTH_MISMATCH; *gp<u32>(buf) = f->options & 0x103E; return st::SUCCESS;  // FileModeInformation
        case 17: if (!need(4)) return st::INFO_LENGTH_MISMATCH; *gp<u32>(buf) = 0; return st::SUCCESS;  // FileAlignmentInformation
        case 18: {  // FileAllInformation
            u32 w;
            if (len < 0x68) {
                written = 0x68;
                return st::INFO_LENGTH_MISMATCH;
            }
            fill_file_info(f, 4, buf, 0x28, w);
            fill_file_info(f, 5, buf + 0x28, 0x18, w);
            fill_file_info(f, 6, buf + 0x40, 8, w);
            fill_file_info(f, 7, buf + 0x48, 4, w);
            fill_file_info(f, 8, buf + 0x4C, 4, w);
            fill_file_info(f, 14, buf + 0x50, 8, w);
            fill_file_info(f, 16, buf + 0x58, 4, w);
            fill_file_info(f, 17, buf + 0x5C, 4, w);
            NTSTATUS s = fill_file_info(f, 9, buf + 0x60, len - 0x60, w);
            written = 0x60 + w;
            return s;
        }
        case 22: {  // FileStreamInformation {next, name's bytes, size, allocated, name}: a file has the one without a name, a directory none
            if (!have || S_ISDIR(sb.st_mode) || f->link) return written = 0, st::SUCCESS;
            constexpr char16_t name[] = u"::$DATA";
            constexpr u32 bytes = sizeof name - 2;
            if (len < 24) return st::INFO_LENGTH_MISMATCH;
            if (!need(24 + bytes)) return st::BUFFER_OVERFLOW;
            *gp<u32>(buf) = 0;
            *gp<u32>(buf + 4) = bytes;
            *gp<u64>(buf + 8) = sb.st_size;
            *gp<u64>(buf + 16) = align_up(sb.st_size, 4096);
            std::memcpy(gp<void>(buf + 24), name, bytes);
            return st::SUCCESS;
        }
        case 28: {  // FileCompressionInformation: host files are uncompressed
            if (!need(16)) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 16);
            if (have) *gp<i64>(buf) = sb.st_size;
            return st::SUCCESS;
        }
        case 34: {  // FileNetworkOpenInformation
            if (!need(0x38)) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 0x38);
            if (have) {
                BasicInfo bi = basic_of(sb, f->host_path);
                std::memcpy(gp<void>(buf), &bi, 32);
                *gp<u64>(buf + 32) = align_up(sb.st_size, 4096);
                *gp<u64>(buf + 40) = sb.st_size;
                *gp<u32>(buf + 48) = bi.FileAttributes;
            }
            return st::SUCCESS;
        }
        case 35: {  // FileAttributeTagInformation
            if (!need(8)) return st::INFO_LENGTH_MISMATCH;
            *gp<u32>(buf) = have ? attributes_of(sb, f->host_path) : FILE_ATTRIBUTE_NORMAL;
            *gp<u32>(buf + 4) = have ? tag_of(sb, f->host_path) : 0;
            return st::SUCCESS;
        }
        case 43: if (!need(4)) return st::INFO_LENGTH_MISMATCH; *gp<u32>(buf) = 2; return st::SUCCESS;  // FileIoPriorityHintInformation
        case 54: {  // FileStandardLinkInformation (12 bytes)
            if (!need(12)) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 12);
            const u32 links = have && f->dev == Device::Disk ? static_cast<u32>(sb.st_nlink) : 1u;
            *gp<u32>(buf) = links;
            *gp<u32>(buf + 4) = links;
            gp<u8>(buf)[8] = f->delete_on_close;
            gp<u8>(buf)[9] = 1;  // AccessibleIfMarkedForDelete
            return st::SUCCESS;
        }
        case 55: return st::INVALID_PARAMETER;  // FileRemoteProtocolInformation: all files here are local
        case 59: {  // FileIdInformation
            if (!need(24)) return st::INFO_LENGTH_MISMATCH;
            *gp<u64>(buf) = have ? volume_serial(f->host_path) : 0;
            *gp<u64>(buf + 8) = have ? sb.st_ino : 0;
            *gp<u64>(buf + 16) = 0;
            return st::SUCCESS;
        }
        case 68: {  // FileStatInformation
            if (!need(0x48)) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 0x48);
            if (have) {
                *gp<u64>(buf) = sb.st_ino;
                BasicInfo bi = basic_of(sb, f->host_path);
                std::memcpy(gp<void>(buf + 8), &bi, 32);
                *gp<u64>(buf + 40) = align_up(sb.st_size, 4096);
                *gp<u64>(buf + 48) = sb.st_size;
                *gp<u32>(buf + 56) = bi.FileAttributes;
                *gp<u32>(buf + 60) = tag_of(sb, f->host_path);
                *gp<u32>(buf + 64) = static_cast<u32>(sb.st_nlink);
                *gp<u32>(buf + 68) = file_rights(f->access);
            }
            return st::SUCCESS;
        }
        case 71:  // FileCaseSensitiveInformation: Flags = 0 (case-insensitive)
            if (!need(4)) return st::INFO_LENGTH_MISMATCH;
            *gp<u32>(buf) = 0;
            return st::SUCCESS;
        case 74:  // FileStorageReserveIdInformation: StorageReserveIdNone (0)
            if (!need(4)) return st::INFO_LENGTH_MISMATCH;
            *gp<u32>(buf) = 0;
            return st::SUCCESS;
        case 77: {  // FileStatBasicInformation: as above, with the volume and the long file number instead of the rights
            if (!need(0x68)) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 0x68);
            if (have) {
                BasicInfo bi = basic_of(sb, f->host_path);
                *gp<u64>(buf) = sb.st_ino;
                std::memcpy(gp<void>(buf + 8), &bi, 32);
                *gp<u64>(buf + 40) = align_up(sb.st_size, 4096);
                *gp<u64>(buf + 48) = sb.st_size;
                *gp<u32>(buf + 56) = bi.FileAttributes;
                *gp<u32>(buf + 60) = tag_of(sb, f->host_path);
                *gp<u32>(buf + 64) = static_cast<u32>(sb.st_nlink);
                *gp<u32>(buf + 68) = 7;     // FILE_DEVICE_DISK
                *gp<u32>(buf + 72) = 0x20;  // FILE_DEVICE_IS_MOUNTED
                *gp<u64>(buf + 80) = volume_serial(f->host_path);
                *gp<u64>(buf + 88) = sb.st_ino;
            }
            return st::SUCCESS;
        }
    }
    PN_INFO("[file] NtQueryInformationFile class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

NTSYS(NtSetCachedSigningLevel) { return st::SUCCESS; }  // code signing policy is not enforced

NTSYS(NtQueryInformationFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    u32 written = 0;
    s = fill_file_info(f.get(), c.arg32(4), c.arg(2), c.arg32(3), written);
    if (nt_success(s) || s == st::BUFFER_OVERFLOW) put_iosb(c.arg(1), s, written);
    return s;
}

// Whether both paths are one entry of one directory, to which a link may lead.
static bool same_entry(const std::string& a, const std::string& b) {
    struct stat x, y;
    auto same = [&] { return x.st_dev == y.st_dev && x.st_ino == y.st_ino; };
    if (lstat(a.c_str(), &x) != 0 || lstat(b.c_str(), &y) != 0 || !same()) return false;
    const std::string in_a = a.substr(0, a.rfind('/') + 1), in_b = b.substr(0, b.rfind('/') + 1);
    return stat(in_a.c_str(), &x) == 0 && stat(in_b.c_str(), &y) == 0 && same();
}

// Gives a file its own name in another case. In Android's shared storage both are one name, and it takes a third one in between.
static int respell(const std::string& from, const std::string& to) {
    struct stat sb;
    if (from == to || lstat(to.c_str(), &sb) != 0) return rename(from.c_str(), to.c_str());
    std::string via = to;
    do via.insert(to.rfind('/') + 1, "~");
    while (lstat(via.c_str(), &sb) == 0);
    if (rename(from.c_str(), via.c_str()) != 0) return -1;
    if (rename(via.c_str(), to.c_str()) == 0) {
        unlink(via.c_str());  // renaming one name of a file to another does nothing
        return 0;
    }
    const int e = errno;
    rename(via.c_str(), from.c_str());
    errno = e;
    return -1;
}

// A second name for a file. Android does not let apps have hard links, so there it becomes a copy.
static NTSTATUS another_name(const std::string& from, const std::string& to) {
    struct stat sb;
    if (stat(from.c_str(), &sb) != 0) return errno_status(errno);
    if (S_ISDIR(sb.st_mode)) return st::FILE_IS_A_DIRECTORY;
    const std::string temp = to + ".pnt-link";
    ::unlink(temp.c_str());
    if (::link(from.c_str(), temp.c_str()) != 0) {
        const int in = ::open(from.c_str(), O_RDONLY | O_CLOEXEC);
        if (in < 0) return errno_status(errno);
        const int out = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, sb.st_mode & 0777);
        bool ok = out >= 0;
        std::vector<char> part(1 << 20);
        for (ssize_t n; ok && (n = ::read(in, part.data(), part.size())) != 0;) ok = n > 0 && ::write(out, part.data(), n) == n;
        const int e = errno;
        const timespec times[2] = {sb.st_atim, sb.st_mtim};
        if (ok) ::futimens(out, times);
        ::close(in);
        if (out >= 0) ::close(out);
        if (!ok) {
            ::unlink(temp.c_str());
            return errno_status(e);
        }
    }
    if (::rename(temp.c_str(), to.c_str()) != 0) {
        const int e = errno;
        ::unlink(temp.c_str());
        return errno_status(e);
    }
    ::unlink(temp.c_str());  // renaming one name of a file to another does nothing
    return st::SUCCESS;
}

NTSYS(NtSetInformationFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    u64 buf = c.arg(2);
    u32 cls = c.arg32(4);
    switch (cls) {
        case 4: {  // FileBasicInformation: 0 leaves a time or the attributes alone
            if (f->host_path.empty() || f->link) break;
            auto& b = *gp<BasicInfo>(buf);
            timespec t[2] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
            auto set = [](timespec& to, u64 v) {
                if (v && static_cast<i64>(v) > 0 && v >= 116444736000000000ull) {
                    v -= 116444736000000000ull;
                    to = {static_cast<time_t>(v / 10000000), static_cast<long>(v % 10000000 * 100)};
                }
            };
            set(t[0], b.LastAccessTime);
            set(t[1], b.LastWriteTime);
            if (b.FileAttributes && !set_attributes(f->host_path, b.FileAttributes)) return errno_status(errno);
            if (t[0].tv_nsec != UTIME_OMIT || t[1].tv_nsec != UTIME_OMIT) futimens(f->fd, t);
            break;
        }
        case 13:    // FileDispositionInformation
        case 64: {  // FileDispositionInformationEx: 1 delete, 0x10 even if it is read-only
            u32 fl = cls == 13 ? gp<u8>(buf)[0] != 0 : *gp<u32>(buf);
            struct stat sb;
            std::error_code ec;
            if ((fl & 0x11) == 1 && !f->directory && !f->link && !f->host_path.empty() && stat(f->host_path.c_str(), &sb) == 0 &&
                (attributes_of(sb, f->host_path) & FILE_ATTRIBUTE_READONLY))
                return st::CANNOT_DELETE;
            if ((fl & 1) && !f->directory && f->fd >= 0 && file_has_section(f->fd)) return st::CANNOT_DELETE;
            if ((fl & 1) && f->directory && !f->link && !std::filesystem::is_empty(f->host_path, ec) && !ec) return st::DIRECTORY_NOT_EMPTY;
            f->delete_on_close = (fl & 1) != 0;
            break;
        }
        case 30:
        case 61: {  // FileCompletionInformation {Port, Key}, FileReplaceCompletionInformation
            std::shared_ptr<Object> port;
            if (u64 h = *gp<u64>(buf)) {
                port = handles().get(h);
                if (!port || port->type != ObjType::IoCompletion) return st::INVALID_HANDLE;
            }
            std::lock_guard lk(wait_mutex());
            if (cls == 30 && f->port) return st::INVALID_PARAMETER;
            f->port = port;
            f->port_key = *gp<u64>(buf + 8);
            break;
        }
        case 41: {  // FileIoCompletionNotificationInformation
            std::lock_guard lk(wait_mutex());
            f->port_flags |= static_cast<u8>(*gp<u32>(buf));
            break;
        }
        case 23:  // FilePipeInformation {ReadMode, CompletionMode} (SetNamedPipeHandleState)
            if (f->dev != Device::Pipe) return st::INVALID_PARAMETER;
            if (*gp<u32>(buf) && !f->messages) return st::INVALID_PARAMETER;
            f->read_messages = *gp<u32>(buf) != 0;
            f->no_wait = gp<u32>(buf)[1] != 0;
            break;
        case 14: {  // FilePositionInformation
            std::lock_guard lk(f->mu);
            f->set_pos(*gp<u64>(buf));
            break;
        }
        case 19: {  // FileAllocationInformation: a smaller size cuts the file. CreateFile sets 0 for TRUNCATE_EXISTING
            if (f->dev != Device::Disk) break;
            if (c.arg32(3) < 8) return st::INFO_LENGTH_MISMATCH;
            if (!(file_rights(f->access) & 0x2)) return st::ACCESS_DENIED;  // FILE_WRITE_DATA
            const i64 size = *gp<i64>(buf);
            if (f->directory || size < 0) return st::INVALID_PARAMETER;
            struct stat sb;
            if (fstat(f->fd, &sb) != 0) return errno_status(errno);
            if (size >= sb.st_size) break;
            if (file_has_section(f->fd)) return 0xC0000243;  // STATUS_USER_MAPPED_FILE
            const i64 end = std::min<i64>(align_up(size, 4096), sb.st_size);  // whole clusters stay, but the file never grows
            if (ftruncate(f->fd, end) != 0) return errno_status(errno);
            f->changed = true;
            break;
        }
        case 20:   // FileEndOfFileInformation
            PN_TRACE("    %s: end at %lld", f->host_path.c_str(), (long long)*gp<int64_t>(buf));
            if (ftruncate(f->fd, *gp<int64_t>(buf)) != 0) return errno_status(errno);
            f->changed = true;
            break;
        case 10:
        case 65:    // FileRenameInformation(Ex)
        case 11:
        case 72: {  // FileLinkInformation(Ex)
            const bool link = cls == 11 || cls == 72, ex = cls == 65 || cls == 72;
            u32 flags = ex ? *gp<u32>(buf) : gp<u8>(buf)[0];
            bool replace = ex ? (flags & 1) : flags != 0;
            u64 root = *gp<u64>(buf + 8);
            u32 nlen = *gp<u32>(buf + 16);
            std::u16string name(gp<char16_t>(buf + 20), nlen / 2);
            if (root) {
                auto r = handles().get(root);
                if (!r || r->type != ObjType::File) return st::INVALID_HANDLE;
                name = static_cast<File*>(r.get())->nt_path + u"\\" + name;
            }
            ResolvedPath rp;
            s = resolve_nt_path(name, rp);
            if (!nt_success(s)) return s;
            // The file itself is not in the way of its own name in another case. The new name is spelled as it is asked for.
            while (name.ends_with(u'\\')) name.pop_back();
            const std::u16string asked = name.substr(name.find_last_of(u"\\/") + 1);
            auto is_asked = [&](const std::string& host) { return fold(widen(base_name(host))) == fold(asked); };
            const bool itself = !link && (rp.exists || rp.link) && is_asked(f->host_path) && same_entry(rp.host, f->host_path);
            std::string named = is_asked(rp.host) ? rp.host.substr(0, rp.host.rfind('/') + 1) + narrow(asked) : rp.host;
            if ((rp.exists || rp.link) && !replace && !itself) return st::OBJECT_NAME_COLLISION;
            if (rp.exists && !rp.link && !itself && rp.host != f->host_path && !file_can_be_replaced(rp.host)) return st::ACCESS_DENIED;
            if (link) {
                s = rp.exists && rp.host == f->host_path ? st::SUCCESS : another_name(f->host_path, rp.host);
                if (!nt_success(s)) return s;
                journal(rp.host, kCreated);
                break;
            }
            journal(f->host_path, kOldName);
            if (itself) {
                if (respell(f->host_path, named) != 0) return errno_status(errno);
            } else {
                if (rename(f->host_path.c_str(), rp.host.c_str()) != 0) return errno_status(errno);
                if (named != rp.host && rename(rp.host.c_str(), named.c_str()) != 0) named = rp.host;
            }
            journal(named, kNewName);
            f->host_path = named;
            f->nt_path = name;
            break;
        }
        case 74:  // FileStorageReserveIdInformation: no storage reserves, accept quietly
            break;
        default:
            PN_INFO("[file] NtSetInformationFile class %u ignored", cls);
    }
    put_iosb(c.arg(1), st::SUCCESS, 0);
    return st::SUCCESS;
}

static NTSTATUS query_attributes(u64 attrs, bool full, u64 out) {
    std::u16string path;
    NTSTATUS s = object_path(attrs, path);
    if (!nt_success(s)) return s;
    ResolvedPath rp;
    struct stat sb;
    s = resolve_nt_path(path, rp, &sb);
    PN_TRACE("    attributes of %s", narrow(path).c_str());
    if (!nt_success(s)) return s;
    if (!rp.device.empty()) return st::OBJECT_NAME_NOT_FOUND;
    if (rp.link) {  // the link's own
        lstat(rp.host.c_str(), &sb);
        sb.st_size = 0;
    }
    if (!rp.exists && !rp.link) return st::OBJECT_NAME_NOT_FOUND;
    BasicInfo bi = basic_of(sb, rp.host);
    if (!full) {
        std::memcpy(gp<void>(out), &bi, sizeof(bi));
    } else {
        std::memcpy(gp<void>(out), &bi, 32);
        *gp<u64>(out + 32) = align_up(sb.st_size, 4096);
        *gp<u64>(out + 40) = sb.st_size;
        *gp<u32>(out + 48) = bi.FileAttributes;
        *gp<u32>(out + 52) = 0;
    }
    return st::SUCCESS;
}

NTSYS(NtQueryAttributesFile) { return query_attributes(c.arg(0), false, c.arg(1)); }
NTSYS(NtQueryFullAttributesFile) { return query_attributes(c.arg(0), true, c.arg(1)); }

// (OBJECT_ATTRIBUTES*, status block*, buffer, length, class): what NtQueryInformationFile tells, without a handle.
NTSYS(NtQueryInformationByName) {
    const u32 cls = c.arg32(4);
    if (cls != 68 && cls != 77) return st::INVALID_INFO_CLASS;
    std::u16string path;
    NTSTATUS s = object_path(c.arg(0), path);
    if (!nt_success(s)) return s;
    ResolvedPath rp;
    s = resolve_nt_path(path, rp);
    PN_TRACE("    class %u of %s", cls, narrow(path).c_str());
    if (!nt_success(s)) return s;
    if (!rp.device.empty() || (!rp.exists && !rp.link)) return st::OBJECT_NAME_NOT_FOUND;
    File f;
    f.link = rp.link;
    f.fd = ::open(rp.host.c_str(), O_PATH | O_CLOEXEC | (rp.link ? O_NOFOLLOW : 0));
    if (f.fd < 0) return errno_status(errno);
    f.host_path = rp.host;
    f.access = 0x1F01FF;
    u32 written = 0;
    s = fill_file_info(&f, cls, c.arg(2), c.arg32(3), written);
    if (nt_success(s)) put_iosb(c.arg(1), s, written);
    return s;
}

NTSYS(NtQueryVolumeInformationFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    u64 buf = c.arg(2);
    u32 len = c.arg32(3), cls = c.arg32(4);
    u32 n = 0;
    switch (cls) {
        case 1: {  // FileFsVolumeInformation
            const Volume* v = volume_of(f->host_path);
            const auto disc = v && v->optical ? disc_info() : std::nullopt;
            std::u16string label = disc ? disc->label : v ? v->label : u"";
            n = 0x12 + static_cast<u32>(label.size() * 2);
            if (len < 0x12) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, std::min(len, n));
            *gp<u32>(buf + 8) = volume_serial(f->host_path);
            *gp<u32>(buf + 12) = static_cast<u32>(label.size() * 2);
            u32 copy = std::min<u32>(label.size() * 2, len - 0x12);
            std::memcpy(gp<void>(buf + 0x12), label.data(), copy);
            if (copy < label.size() * 2) {
                put_iosb(c.arg(1), st::BUFFER_OVERFLOW, len);
                return st::BUFFER_OVERFLOW;
            }
            break;
        }
        case 3:    // FileFsSizeInformation
        case 7: {  // FileFsFullSizeInformation
            struct statvfs v {};
            fstatvfs(f->fd, &v);
            u64 unit = 4096;
            u64 total = static_cast<u64>(v.f_blocks) * v.f_frsize / unit;
            u64 avail = static_cast<u64>(v.f_bavail) * v.f_frsize / unit;
            const auto disc = on_disc(f->host_path) ? disc_info() : std::nullopt;
            if (disc) total = disc->bytes / 2048, avail = 0;  // units of one sector
            if (cls == 3) {
                n = 0x18;
                if (len < n) return st::INFO_LENGTH_MISMATCH;
                *gp<u64>(buf) = total;
                *gp<u64>(buf + 8) = avail;
                *gp<u32>(buf + 16) = disc ? 1 : 8;
                *gp<u32>(buf + 20) = disc ? 2048 : 512;
            } else {
                n = 0x20;
                if (len < n) return st::INFO_LENGTH_MISMATCH;
                *gp<u64>(buf) = total;
                *gp<u64>(buf + 8) = avail;
                *gp<u64>(buf + 16) = avail;
                *gp<u32>(buf + 24) = disc ? 1 : 8;
                *gp<u32>(buf + 28) = disc ? 2048 : 512;
            }
            break;
        }
        case 4: {  // FileFsDeviceInformation
            n = 8;
            if (len < n) return st::INFO_LENGTH_MISMATCH;
            u32 type = f->dev == Device::Disk ? 7 : f->dev == Device::Null ? 0x15 : f->dev == Device::Pipe || f->dev == Device::Afd ? 0x11 : 0x50;
            *gp<u32>(buf) = type;
            const Volume* v = volume_of(f->host_path);
            // FILE_DEVICE_IS_MOUNTED, FILE_REMOVABLE_MEDIA
            *gp<u32>(buf + 4) = f->dev != Device::Disk ? 0 : v && v->removable ? 0x21 : 0x20;
            if (f->dev == Device::Disk && v && v->optical) *gp<u32>(buf) = 2, *gp<u32>(buf + 4) = 0x23;  // FILE_DEVICE_CD_ROM, read-only
            break;
        }
        case 5: {  // FileFsAttributeInformation
            const auto disc = on_disc(f->host_path) ? disc_info() : std::nullopt;
            std::u16string fs = disc ? widen(disc->system) : u"NTFS";
            n = 12 + static_cast<u32>(fs.size() * 2);
            if (len < 12) return st::INFO_LENGTH_MISMATCH;
            *gp<u32>(buf) = 0x0000000F | 0x00040000;  // case preserving/sensitive search, unicode, ACLs; named streams
            if (disc) *gp<u32>(buf) = 0x00080006;  // preserves case, Unicode, read-only
            *gp<int32_t>(buf + 4) = 255;
            *gp<u32>(buf + 8) = static_cast<u32>(fs.size() * 2);
            std::memcpy(gp<void>(buf + 12), fs.data(), std::min<u32>(fs.size() * 2, len - 12));
            break;
        }
        case 11: {  // FileFsSectorSizeInformation
            n = 0x1C;
            if (len < n) return st::INFO_LENGTH_MISMATCH;
            for (int i = 0; i < 4; ++i) *gp<u32>(buf + 4 * i) = 4096;
            *gp<u32>(buf + 16) = 0;
            *gp<u32>(buf + 20) = 0;
            *gp<u32>(buf + 24) = 0;
            break;
        }
        default:
            PN_INFO("[file] NtQueryVolumeInformationFile class %u not supported", cls);
            return st::INVALID_INFO_CLASS;
    }
    put_iosb(c.arg(1), st::SUCCESS, n);
    return st::SUCCESS;
}

// ---- directories --------------------------------------------------------------------------

// Whether a name fits a mask. Besides * and ? there are three signs that FindFirstFile makes of the DOS forms:
//   <  any characters, but not the last period of the name ("*." asks for names without an extension)
//   >  one character, or none at a period and at the end of the name
//   "  a period, or nothing at the end of the name ("cmd.exe.*" finds cmd.exe)
static bool mask_match(const std::u16string& mask, const std::u16string& name) {
    if (mask.empty() || mask == u"*" || mask == u"*.*") return true;
    const std::u16string m = fold(mask), n = fold(name);
    const size_t last_period = n.rfind(u'.');
    std::vector<bool> at(m.size() + 1), next;  // the places in the mask that the name so far can have led to
    at[0] = true;
    for (size_t k = 0;; ++k) {
        const bool end = k == n.size();
        const char16_t ch = end ? 0 : n[k];
        for (size_t i = 0; i < m.size(); ++i)  // signs that may stand for nothing here
            if (at[i] && (m[i] == u'*' || m[i] == u'<' || (m[i] == u'>' && (end || ch == u'.')) || (m[i] == u'"' && end))) at[i + 1] = true;
        if (end) return at[m.size()];
        next.assign(m.size() + 1, false);
        for (size_t i = 0; i < m.size(); ++i) {
            if (!at[i]) continue;
            switch (m[i]) {
                case u'*': next[i] = true; break;
                case u'<': if (k != last_period) next[i] = true; break;
                case u'?': next[i + 1] = true; break;
                case u'>': if (ch != u'.') next[i + 1] = true; break;
                case u'"': if (ch == u'.') next[i + 1] = true; break;
                default: if (m[i] == ch) next[i + 1] = true;
            }
        }
        at.swap(next);
    }
}

static u32 dir_entry_size(u32 cls, u32 name_bytes) {
    switch (cls) {
        case 1: return 0x40 + name_bytes;   // FileDirectoryInformation
        case 2: return 0x44 + name_bytes;   // FileFullDirectoryInformation
        case 3: return 0x5E + name_bytes;   // FileBothDirectoryInformation
        case 12: return 0x0C + name_bytes;  // FileNamesInformation
        case 37: return 0x68 + name_bytes;  // FileIdBothDirectoryInformation
        case 38: return 0x50 + name_bytes;  // FileIdFullDirectoryInformation
        case 60: return 0x58 + name_bytes;  // FileIdExtdDirectoryInformation
        case 63: return 0x70 + name_bytes;  // FileIdExtdBothDirectoryInformation
    }
    return 0;
}

static void write_dir_entry(u32 cls, u64 at, const struct stat& sb, const std::string& path,
                            const std::u16string& wname) {
    u32 nb = static_cast<u32>(wname.size() * 2);
    u32 size = dir_entry_size(cls, nb);
    std::memset(gp<void>(at), 0, size);
    if (cls == 12) {
        *gp<u32>(at + 8) = nb;
        std::memcpy(gp<void>(at + 0x0C), wname.data(), nb);
        return;
    }
    BasicInfo bi = basic_of(sb, path);
    std::memcpy(gp<void>(at + 0x08), &bi, 32);
    *gp<u64>(at + 0x28) = S_ISDIR(sb.st_mode) ? 0 : sb.st_size;
    *gp<u64>(at + 0x30) = S_ISDIR(sb.st_mode) ? 0 : align_up(sb.st_size, 4096);
    *gp<u32>(at + 0x38) = bi.FileAttributes;
    *gp<u32>(at + 0x3C) = nb;
    // Where other files have the size of their extended attributes a link has its tag.
    if (const u32 tag = tag_of(sb, path); tag && cls != 1) *gp<u32>(at + (cls == 60 || cls == 63 ? 0x44 : 0x40)) = tag;
    u32 name_off = 0x40;
    switch (cls) {
        case 2: name_off = 0x44; break;
        case 3: name_off = 0x5E; break;
        case 37: *gp<u64>(at + 0x60) = sb.st_ino; name_off = 0x68; break;
        case 38: *gp<u64>(at + 0x48) = sb.st_ino; name_off = 0x50; break;
        case 60: *gp<u64>(at + 0x48) = sb.st_ino; name_off = 0x58; break;
        case 63: *gp<u64>(at + 0x48) = sb.st_ino; name_off = 0x70; break;
    }
    std::memcpy(gp<void>(at + name_off), wname.data(), nb);
}

static NTSTATUS query_directory(Call& c, u64 h, u64 iosb, u64 buf, u32 len, u32 cls, bool single,
                                u64 mask_ptr, bool restart) {
    NTSTATUS s;
    auto f = file_of(h, s);
    if (!f) return s;
    if (!f->directory && !f->pipe_dir) return st::INVALID_PARAMETER;
    if (!dir_entry_size(cls, 0)) {
        PN_INFO("[file] directory class %u not supported", cls);
        return st::INVALID_INFO_CLASS;
    }
    std::lock_guard lk(f->mu);
    bool first = !f->listed;
    if (!f->listed || restart) {
        f->entries.clear();
        f->mask = mask_ptr ? read_ustr(mask_ptr) : u"";
        if (!f->pipe_dir && !f->mask.empty() && f->mask != u"." && f->mask != u".." && f->mask.find_first_of(u"*?<>\"") == f->mask.npos &&
            entry_named(f->host_path, narrow(f->mask), f->entries)) {
            // Programs ask for a single file more often than for all: that is known without reading the folder.
        } else if (f->pipe_dir) {
            for (auto& p : pipe_list()) f->entries.push_back(narrow(p.first));
        } else {
            DIR* d = opendir(f->host_path.c_str());
            if (!d) return errno_status(errno);
            while (dirent* e = readdir(d)) f->entries.emplace_back(e->d_name);
            closedir(d);
            // Every folder but a drive's first has these two, also an empty one. Linux has them in all of them, the Mac's shared ones in none.
            std::u16string path = f->nt_path;
            while (path.ends_with(u'\\')) path.pop_back();
            const bool first_one = path.ends_with(u':') || (path.starts_with(u"\\Device\\") && path.find(u'\\', 8) == path.npos);
            std::erase_if(f->entries, [](const std::string& n) { return n == "." || n == ".."; });
            if (!first_one) f->entries.insert(f->entries.end(), {".", ".."});
        }
        std::sort(f->entries.begin(), f->entries.end(), [](const std::string& a, const std::string& b) {
            auto rank = [](const std::string& n) { return n == "." ? 0 : n == ".." ? 1 : 2; };  // programs count on these coming first
            if (rank(a) != rank(b)) return rank(a) < rank(b);
            return fold(widen(a)) < fold(widen(b));
        });
        f->listed = true;
        f->next_entry = 0;
        PN_TRACE("    list %s for '%s'", f->host_path.c_str(), narrow(f->mask).c_str());
    }
    u64 at = buf, prev = 0;
    u32 used = 0;
    int count = 0;
    while (f->next_entry < f->entries.size()) {
        const std::string& name = f->entries[f->next_entry];
        std::u16string w = widen(name);
        if (!mask_match(f->mask, w)) {
            ++f->next_entry;
            continue;
        }
        u32 size = dir_entry_size(cls, static_cast<u32>(w.size() * 2));
        u32 aligned = static_cast<u32>(align_up(size, 8));
        if (at - buf + size > len) {
            if (!count) {
                put_iosb(iosb, st::BUFFER_OVERFLOW, 0);
                return st::BUFFER_OVERFLOW;
            }
            break;
        }
        struct stat sb {};
        const std::string entry = f->pipe_dir ? std::string() : f->host_path + "/" + name;
        if (f->pipe_dir) sb.st_mode = S_IFREG | 0600, sb.st_nlink = 1, sb.st_size = 1;
        else if (lstat(entry.c_str(), &sb) == 0 && S_ISLNK(sb.st_mode)) {
            if (tag_of(sb, entry)) sb.st_size = 0;
            else stat(entry.c_str(), &sb);
        }
        write_dir_entry(cls, at, sb, entry, w);
        if (prev) *gp<u32>(prev) = static_cast<u32>(at - prev);
        prev = at;
        used = static_cast<u32>(at - buf) + size;
        at += aligned;
        ++count;
        ++f->next_entry;
        if (single) break;
    }
    if (!count) {
        NTSTATUS e = first ? st::NO_SUCH_FILE : st::NO_MORE_FILES;
        put_iosb(iosb, e, 0);
        return e;
    }
    put_iosb(iosb, st::SUCCESS, used);
    (void)c;
    return st::SUCCESS;
}

NTSYS(NtQueryDirectoryFile) {
    return query_directory(c, c.arg(0), c.arg(4), c.arg(5), c.arg32(6), c.arg32(7), c.flag(8), c.arg(9),
                           c.flag(10));
}

NTSYS(NtQueryDirectoryFileEx) {
    u32 flags = c.arg32(8);  // SL_RESTART_SCAN 1, SL_RETURN_SINGLE_ENTRY 2
    return query_directory(c, c.arg(0), c.arg(4), c.arg(5), c.arg32(6), c.arg32(7), flags & 2, c.arg(9), flags & 1);
}

NTSYS(NtDeleteFile) {
    std::u16string path;
    NTSTATUS s = object_path(c.arg(0), path);
    if (!nt_success(s)) return s;
    ResolvedPath rp;
    s = resolve_nt_path(path, rp);
    if (!nt_success(s)) return s;
    if (!rp.exists && !rp.link) return st::OBJECT_NAME_NOT_FOUND;
    journal(rp.host, kDeleted);
    if (unlink(rp.host.c_str()) != 0 && rmdir(rp.host.c_str()) != 0) return errno_status(errno);
    return st::SUCCESS;
}

// Console and device control: there is no console driver; callers fall back to plain I/O.
NTSTATUS ksec_ioctl(u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info);

NTSYS(NtDeviceIoControlFile) {
    // (FileHandle, Event, ApcRoutine, ApcContext, IoStatusBlock, IoControlCode, InputBuffer, InputBufferLength,
    //  OutputBuffer, OutputBufferLength)
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    if (f->dev == Device::ConDrv) {
        u64 info = 0;
        s = condrv_ioctl(c, f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Console) {
        u64 info = 0;
        s = console_ioctl(c, *f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        if (s != 0x103) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Random) {  // whatever is asked (IOCTL_KSEC_RNG and friends): random bytes
        u64 out = c.arg(8);
        u32 len = c.arg32(9);
        for (u32 done = 0; done < len;) {
            ssize_t n = getrandom(gp<void>(out + done), len - done, 0);
            if (n <= 0) return st::UNSUCCESSFUL;
            done += n;
        }
        complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, len);
        return st::SUCCESS;
    }
    if (f->dev == Device::Afd)
        return afd_ioctl(c, f, c.arg(1), c.arg(2), c.arg(3), c.arg(4), c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9));
    if (f->dev == Device::Nsi) {
        // A wait for a table to change (NotifyAddrChange, NotifyRouteChange). To refuse it makes programs ask again and again (Steam).
        if (c.arg32(5) == 0x12003F) return submit_io(c, f, 0, [seen = networks_seen()](NTSTATUS& rs, u64&, NTSTATUS end) {
            rs = end;
            return end || networks_seen() != seen;
        });
        if (c.arg32(5) == 0x120040 && c.arg32(7) >= (g_wow ? 4 : 8)) {  // no longer: {the waiting request's status block}
            u64 which = g_wow ? *gp<u32>(c.arg(6)) : *gp<u64>(c.arg(6));
            s = which && afd_cancel(f, which, nullptr) ? st::SUCCESS : st::NOT_FOUND;
            if (!s) complete_io(c, c.arg(1), c.arg(4), s, 0);
            return s;
        }
        u64 info = 0;
        s = nsi_ioctl(c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Pcw) return pcw_ioctl(c, f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9));
    if (f->dev == Device::CmApi) {
        u64 info = 0;
        s = cmapi_ioctl(c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::DevQuery) {
        u64 info = 0;
        {
            std::lock_guard lk(f->mu);
            s = devquery_ioctl(f->state, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        }
        if (s == st::PENDING) return submit_io(c, f, 0, [](NTSTATUS& rs, u64&, NTSTATUS end) { return end && (rs = end, true); });
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::CmNotify) {
        const u32 code = c.arg32(5);
        PN_TRACE("    device notification request %x", code);
        if (code != 0x470800 && code != 0x470804 && code != 0x47080C)  // the others wait for news
            return submit_io(c, f, 0, [](NTSTATUS& rs, u64&, NTSTATUS end) { return end && (rs = end, true); });
        u64 info = 0;
        s = code == 0x47080C ? st::SUCCESS : cm_notify(*f, code, c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Sound) {
        u64 info = 0;
        s = sound_ioctl(*f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Camera) {
        u64 info = 0;
        s = camera_ioctl(*f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Pad) {
        if (c.arg32(5) == kPadWait) return pad_wait(c, f, c.arg(8), c.arg32(9));
        u64 info = 0;
        s = pad_ioctl(*f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Android) {
        s = android_ioctl(c.arg32(5), c.arg(6), c.arg32(7));
        complete_io(c, c.arg(1), c.arg(4), s, 0);
        return s;
    }
    if (f->dev == Device::Mmcss) {
        u64 info = 0;
        s = mmcss_ioctl(c.arg32(5), c.arg(8), c.arg32(9), info);
        complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Filters) return st::NO_MORE_ENTRIES;
    if (f->dev == Device::Mount) {
        u64 info = 0;
        s = mount_ioctl(c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        if (s < 0xC0000000) complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (f->dev == Device::Ksec) {
        u64 info = 0;
        s = ksec_ioctl(c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info);
        complete_io(c, c.arg(1), c.arg(4), s, info);
        return s;
    }
    if (c.arg32(5) == 0x4D0008 && !f->host_path.empty()) {  // IOCTL_MOUNTDEV_QUERY_DEVICE_NAME, of a volume or its root
        std::u16string dos = host_to_dos(f->host_path);
        if (dos.size() > 3) return st::INVALID_PARAMETER;
        std::u16string name = device_path(dos.substr(0, 2));
        u32 bytes = static_cast<u32>(name.size() * 2), len = c.arg32(9);
        if (len < 4) return st::INVALID_PARAMETER;
        *gp<u16>(c.arg(8)) = static_cast<u16>(bytes);
        bool fits = len >= bytes + 2;
        if (fits) std::memcpy(gp<void>(c.arg(8) + 2), name.data(), bytes);
        s = fits ? st::SUCCESS : st::BUFFER_OVERFLOW;
        complete_io(c, c.arg(1), c.arg(4), s, fits ? bytes + 2 : 4);
        return s;
    }
    if (c.arg32(5) == 0x4D0000 && !f->host_path.empty()) {  // IOCTL_MOUNTDEV_QUERY_UNIQUE_ID {bytes, the disk's signature, where on it}
        const std::u16string dos = host_to_dos(f->host_path);
        if (dos.size() > 3) return st::INVALID_PARAMETER;
        const std::string serial = disk_serial();
        u16 id[7] = {12};
        const u64 from = (1ull << 20) * (1 + ((dos[0] | 32) - u'a'));
        std::memcpy(id + 1, serial.data(), 4), std::memcpy(id + 3, &from, 8);
        const u32 len = c.arg32(9);
        if (len < 4) return st::INVALID_PARAMETER;
        const bool fits = len >= sizeof id;
        std::memcpy(gp<void>(c.arg(8)), id, fits ? sizeof id : 2);
        s = fits ? st::SUCCESS : st::BUFFER_OVERFLOW;
        complete_io(c, c.arg(1), c.arg(4), s, fits ? sizeof id : 4);
        return s;
    }
    if (f->dev == Device::Disk && on_disc(f->host_path)) {
        const u32 code = c.arg32(5);
        u64 info = 0;
        if (code == 0x2D4808 || code == 0x74808 || code == 0x24808) s = disc_eject();  // IOCTL_STORAGE_, _DISK_ and _CDROM_EJECT_MEDIA
        else if (code == 0x2D4800 || code == 0x2D0800 || code == 0x74800 || code == 0x24800) s = st::SUCCESS;  // ..._CHECK_VERIFY
        else if (code == 0x2D4804 || code == 0x74804) s = st::SUCCESS;                             // IOCTL_STORAGE_MEDIA_REMOVAL: nobody locks it
        else if (code == 0x70024) s = 0xC00000A2;                               // IOCTL_DISK_IS_WRITABLE
        else if (code == 0x2D1080) {                                            // IOCTL_STORAGE_GET_DEVICE_NUMBER
            const u32 number[3] = {2, 0, ~0u};                                  // FILE_DEVICE_CD_ROM, the first, no partition
            s = c.arg32(9) < sizeof number ? 0xC0000023 : st::SUCCESS;          // STATUS_BUFFER_TOO_SMALL
            if (nt_success(s)) std::memcpy(gp<void>(c.arg(8)), number, info = sizeof number);
        } else s = st::INVALID_DEVICE_REQUEST;
        if (s != st::INVALID_DEVICE_REQUEST) {
            if (nt_success(s)) complete_io(c, c.arg(1), c.arg(4), s, info);
            return s;
        }
    }
    // What the packets go through in Windows, for its firewall. Android sends them here and nothing holds them up: rules are kept, and
    // none has an effect.
    if (f->dev == Device::Packets) {
        PN_TRACE("    packets: 0x%x, %u bytes in, %u out", c.arg32(5), c.arg32(7), c.arg32(9));
        if (c.arg32(5) == 0x7D008004)  // for the next event, which there is none of
            return submit_io(c, f, 0, [](NTSTATUS& rs, u64&, NTSTATUS end) { return end && (rs = end, true); });
        if (c.arg(8) && c.arg32(9)) std::memset(gp<void>(c.arg(8)), 0, c.arg32(9));
        static std::atomic<u32> number{0x100};
        if (c.arg(8) && c.arg32(9) == 4) *gp<u32>(c.arg(8)) = ++number;  // of what was added
        complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, c.arg32(9));
        return st::SUCCESS;
    }
    if (const Volume* v = whole_volume(*f)) {
        s = volume_ioctl(c, f, *v);
        if (s != st::INVALID_DEVICE_REQUEST) return s;
    }
    PN_INFO("[file] NtDeviceIoControlFile code 0x%x not supported", c.arg32(5));
    return st::INVALID_DEVICE_REQUEST;
}

// ---- links --------------------------------------------------------------------------------

// REPARSE_DATA_BUFFER: {tag, u16 bytes that follow, u16 0; u16 where and how long the target is, and its name for people;
// of a symbolic link: flags, 1 relative; text}.

static bool become(File& f, int flags) {  // the handle stays, for what is there now
    const int fd = ::open(f.host_path.c_str(), flags | O_CLOEXEC);
    if (fd < 0) return false;
    const bool ok = dup3(fd, f.fd, O_CLOEXEC) >= 0;
    ::close(fd);
    return ok;
}

// FSCTL_SET_REPARSE_POINT: an empty directory or file becomes a link.
static NTSTATUS set_link(Call& c, File& f) {
    const u64 in = c.arg(6);
    const u32 len = c.arg32(7);
    if (len < 16) return 0xC0000278;  // STATUS_IO_REPARSE_DATA_INVALID
    Link link;
    link.tag = *gp<u32>(in);
    if (link.tag != kJunction && link.tag != kSymbolicLink) return st::INVALID_DEVICE_REQUEST;
    const u32 text = link.tag == kJunction ? 16 : 20, at = text + *gp<u16>(in + 8), bytes = *gp<u16>(in + 10);
    if (len < text || at + bytes > len || !bytes) return 0xC0000278;
    if (link.tag == kJunction && !f.directory) return st::NOT_A_DIRECTORY;
    if (on_disc(f.host_path)) return 0xC00000A2;  // STATUS_MEDIA_WRITE_PROTECTED
    std::error_code ec;
    if (f.directory && !f.link && !std::filesystem::is_empty(f.host_path, ec) && !ec) return st::DIRECTORY_NOT_EMPTY;
    link.relative = link.tag == kSymbolicLink && (*gp<u32>(in + 16) & 1);
    link.directory = f.directory;
    std::u16string to(gp<char16_t>(in + at), bytes / 2), as_told = to;
    const std::string parent = f.host_path.substr(0, f.host_path.rfind('/'));
    if (link.relative) to = u"\\??\\" + (to[0] == u'\\' ? host_to_dos(parent).substr(0, 2) + to : host_to_dos(parent) + u"\\" + to);
    ResolvedPath rp;
    if (const NTSTATUS s = resolve_nt_path(to, rp); !nt_success(s) && rp.host.empty()) return s;
    if (rp.host.empty()) return st::INVALID_DEVICE_REQUEST;
    link.target = rp.host;
    if (link.relative) {  // as it was given, if the host finds it by that
        for (char16_t& x : as_told)
            if (x == u'\\') x = u'/';
        link.target = narrow(as_told);
        struct stat a, b;
        if (link.target[0] == '/' || (rp.exists && (stat((parent + "/" + link.target).c_str(), &a) != 0 || stat(rp.host.c_str(), &b) != 0 || a.st_ino != b.st_ino)))
            link.target = std::filesystem::path(rp.host).lexically_relative(parent).string();
    }
    if (!make_link(f.host_path, link)) return errno == EPERM || errno == EOPNOTSUPP ? st::INVALID_DEVICE_REQUEST : errno_status(errno);
    f.link = true;
    become(f, O_PATH | O_NOFOLLOW);
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
    return st::SUCCESS;
}

static NTSTATUS get_link(Call& c, File& f) {
    Link link;
    if (!f.link || !read_link(f.host_path, link)) return st::NOT_A_REPARSE_POINT;
    std::u16string shown = link.relative ? widen(link.target) : host_to_dos(link.target);
    for (char16_t& x : shown)
        if (x == u'/') x = u'\\';
    const std::u16string target = link.relative ? shown : dos_to_nt(shown);
    // A junction's texts end with zeros that are not counted.
    const u32 text = link.tag == kJunction ? 16 : 20, end = link.tag == kJunction ? 2 : 0;
    const u32 a = static_cast<u32>(target.size() * 2), b = static_cast<u32>(shown.size() * 2), all = text + a + b + 2 * end;
    const u64 out = c.arg(8);
    if (c.arg32(9) < all) {
        if (c.arg32(9) < 24) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(out), 0, c.arg32(9));
        *gp<u32>(out) = link.tag;
        *gp<u16>(out + 4) = static_cast<u16>(all - 8);
        complete_io(c, c.arg(1), c.arg(4), st::BUFFER_OVERFLOW, c.arg32(9));
        return st::BUFFER_OVERFLOW;
    }
    std::memset(gp<void>(out), 0, all);
    *gp<u32>(out) = link.tag;
    *gp<u16>(out + 4) = static_cast<u16>(all - 8);
    *gp<u16>(out + 10) = static_cast<u16>(a);
    *gp<u16>(out + 12) = static_cast<u16>(a + end);
    *gp<u16>(out + 14) = static_cast<u16>(b);
    if (link.tag == kSymbolicLink) *gp<u32>(out + 16) = link.relative;
    std::memcpy(gp<void>(out + text), target.data(), a);
    std::memcpy(gp<void>(out + text + a + end), shown.data(), b);
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, all);
    return st::SUCCESS;
}

// FSCTL_DELETE_REPARSE_POINT: an empty directory or file again.
static NTSTATUS delete_link(Call& c, File& f) {
    Link link;
    if (!f.link || !read_link(f.host_path, link)) return st::NOT_A_REPARSE_POINT;
    if (c.arg32(7) < 8 || *gp<u32>(c.arg(6)) != link.tag) return 0xC0000277;  // STATUS_IO_REPARSE_TAG_MISMATCH
    if (::unlink(f.host_path.c_str()) != 0) return errno_status(errno);
    if (link.directory) {
        if (mkdir(f.host_path.c_str(), 0755) != 0) return errno_status(errno);
        become(f, O_RDONLY | O_DIRECTORY);
    } else {
        become(f, O_RDWR | O_CREAT);
    }
    f.link = false;
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
    return st::SUCCESS;
}

// A folder of the host's that cannot do it answers as a FAT volume does.
static NTSTATUS not_sparse_status() { return errno == EOPNOTSUPP ? st::INVALID_DEVICE_REQUEST : errno_status(errno); }

// FSCTL_SET_SPARSE. The host's files have holes in any case: what is never written takes no room and reads as zeros. So only the mark is left.
static NTSTATUS set_sparse(Call& c, const File& f) {
    struct stat sb;
    if (::stat(f.host_path.c_str(), &sb) != 0) return errno_status(errno);
    if (S_ISDIR(sb.st_mode)) return st::INVALID_PARAMETER;
    if (!(file_rights(f.access) & 0x102)) return st::ACCESS_DENIED;  // FILE_WRITE_DATA, FILE_WRITE_ATTRIBUTES
    const bool sparse = !c.arg(6) || !c.arg32(7) || *gp<u8>(c.arg(6));
    const u32 a = (attributes_of(sb, f.host_path) & kKeptAttributes) | (sparse ? FILE_ATTRIBUTE_SPARSE_FILE : 0);
    if (setxattr(f.host_path.c_str(), kAttributes, &a, sizeof a, 0) != 0) return not_sparse_status();
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
    return st::SUCCESS;
}

// FSCTL_SET_ZERO_DATA {FileOffset, BeyondFinalZero}: zeros in a part of the file, which gives its room back. The file gets no longer by it.
static NTSTATUS set_zeros(Call& c, const File& f) {
    if (!c.arg(6) || c.arg32(7) < 16) return st::INVALID_PARAMETER;
    const i64 from = *gp<i64>(c.arg(6)), to = *gp<i64>(c.arg(6) + 8);
    if (from < 0 || to < from) return st::INVALID_PARAMETER;
    if (!(file_rights(f.access) & 0x2)) return st::ACCESS_DENIED;  // FILE_WRITE_DATA
    struct stat sb;
    if (::fstat(f.fd, &sb) != 0) return errno_status(errno);
    const i64 end = std::min<i64>(to, sb.st_size);
    if (from < end && ::fallocate(f.fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, from, end - from) != 0) return not_sparse_status();
    complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
    return st::SUCCESS;
}

NTSYS(NtFsControlFile) {
    NTSTATUS s;
    auto f = file_of(c.arg(0), s);
    if (!f) return s;
    if (f->dev == Device::Pipe) {
        u64 info = 0;
        bool completed = false;
        s = pipe_fsctl(c, f, c.arg32(5), c.arg(6), c.arg32(7), c.arg(8), c.arg32(9), info, completed);
        if (s != st::INVALID_DEVICE_REQUEST) {
            if (!completed && s < 0xC0000000) complete_io(c, c.arg(1), c.arg(4), s, info);
            return s;
        }
    }
    if (const Volume* v = whole_volume(*f)) {
        s = volume_fsctl(c, f, *v);
        if (s != st::INVALID_DEVICE_REQUEST) return s;
    }
    if (!f->host_path.empty()) {
        switch (c.arg32(5)) {
        case 0x900EB: return file_usn(c, f);  // FSCTL_READ_FILE_USN_DATA
        case 0x9003C:  // FSCTL_GET_COMPRESSION: COMPRESSION_FORMAT_NONE
            if (c.arg32(9) < 2) return st::INFO_LENGTH_MISMATCH;
            if (!c.arg(8)) return st::INVALID_PARAMETER;
            *gp<u16>(c.arg(8)) = 0;
            complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 2);
            return st::SUCCESS;
        case 0x940CF: {  // FSCTL_QUERY_ALLOCATED_RANGES
            if (c.arg32(7) < 16 || !c.arg(6)) return st::INVALID_PARAMETER;
            const i64 req_off = *gp<i64>(c.arg(6));
            const i64 req_len = *gp<i64>(c.arg(6) + 8);
            if (req_off < 0 || req_len < 0) return st::INVALID_PARAMETER;
            struct stat sb;
            if (::stat(f->host_path.c_str(), &sb) != 0) return errno_status(errno);
            const i64 file_size = sb.st_size;
            const i64 req_end = req_len > INT64_MAX - req_off ? INT64_MAX : req_off + req_len;
            const i64 end = std::min<i64>(file_size, req_end);
            if (req_len == 0 || req_off >= file_size || end <= req_off) {
                complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
                return st::SUCCESS;
            }
            if (c.arg32(9) < 16) return st::BUFFER_TOO_SMALL;
            if (!c.arg(8)) return st::INVALID_PARAMETER;
            *gp<i64>(c.arg(8)) = req_off;
            *gp<i64>(c.arg(8) + 8) = end - req_off;
            complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 16);
            return st::SUCCESS;
        }
        case 0x900C4: return set_sparse(c, *f);
        case 0x980C8: return set_zeros(c, *f);
        case 0x900A4: return set_link(c, *f);
        case 0x900A8: return get_link(c, *f);
        case 0x900AC: return delete_link(c, *f);
        case 0x900A0:  // FSCTL_DELETE_OBJECT_ID: they are made from the file's number, and go with it
            complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
            return st::SUCCESS;
        case 0x9009C:    // FSCTL_GET_OBJECT_ID
        case 0x900C0: {  // FSCTL_CREATE_OR_GET_OBJECT_ID: {id, and where the file was born: volume, id, domain}
            struct stat sb;
            if (c.arg32(9) < 64) return st::INFO_LENGTH_MISMATCH;
            if (::stat(f->host_path.c_str(), &sb) != 0) return st::OBJECT_NAME_NOT_FOUND;
            u64 out = c.arg(8), id[2] = {static_cast<u64>(sb.st_ino), 0x504E5400ull << 32 | static_cast<u32>(sb.st_dev)};
            std::memset(gp<void>(out), 0, 64);
            std::memcpy(gp<void>(out), id, 16);
            std::memcpy(gp<void>(out + 16), &id[1], 8);
            std::memcpy(gp<void>(out + 32), id, 16);
            complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 64);
            return st::SUCCESS;
        }
        }
    }
    if (f->dev == Device::Redirector) {
        PN_TRACE("    redirector: 0x%x, %u bytes in, %u out", c.arg32(5), c.arg32(7), c.arg32(9));
        if (c.arg(8) && c.arg32(9)) std::memset(gp<void>(c.arg(8)), 0, c.arg32(9));
        complete_io(c, c.arg(1), c.arg(4), st::SUCCESS, 0);
        return st::SUCCESS;
    }
    PN_INFO("[file] NtFsControlFile code 0x%x not supported", c.arg32(5));
    return st::INVALID_DEVICE_REQUEST;
}

static void complete_plain(u64 event, u64 iosb, NTSTATUS s, u64 info) {
    put_iosb(iosb, s, info);
    NTSTATUS es;
    if (auto ev = event ? ref_as<Event>(event, ObjType::Event, es) : nullptr) {
        std::lock_guard lk(wait_mutex());
        ev->set(true);
    }
}

// NtCopyFileChunk(SourceHandle, DestHandle, Event, IoStatusBlock, Length, SourceOffset, DestOffset,
//                 SourceKey, DestKey, Flags): CopyFile's data path.
NTSYS(NtCopyFileChunk) {
    NTSTATUS s;
    auto src = file_of(c.arg(0), s);
    if (!src) return s;
    auto dst = file_of(c.arg(1), s);
    if (!dst) return s;
    if (src->fd < 0 || dst->fd < 0) return st::INVALID_DEVICE_REQUEST;
    u32 len = c.arg32(4);
    long long in = c.arg(5) ? *gp<int64_t>(c.arg(5)) : 0;
    long long out = c.arg(6) ? *gp<int64_t>(c.arg(6)) : 0;
    u64 done = 0;
    while (done < len) {
        char piece[65536];
        ssize_t n = 0;
        if (disc_read(*src, piece, std::min<u64>(sizeof piece, len - done), in, n)) {
            if (n > 0) n = pwrite(dst->fd, piece, n, out);
            if (n > 0) in += n, out += n;
        } else if ((n = copy_range(src->fd, &in, dst->fd, &out, len - done)) < 0 && (errno == EXDEV || errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP)) {
            // Not on one file system: copy through memory.
            ssize_t r = pread(src->fd, piece, std::min<u64>(sizeof piece, len - done), in);
            if (r > 0) r = pwrite(dst->fd, piece, r, out);
            if (r > 0) {
                in += r;
                out += r;
            }
            n = r;
        }
        if (n < 0) return errno_status(errno);
        if (n == 0) break;
        done += n;
    }
    if (done == 0 && len) {
        complete_plain(c.arg(2), c.arg(3), st::END_OF_FILE, 0);
        return st::END_OF_FILE;
    }
    dst->changed = true;
    complete_plain(c.arg(2), c.arg(3), st::SUCCESS, done);
    return st::SUCCESS;
}

NTSYS(NtQueryEaFile) { return 0xC00000BB; }  // STATUS_NOT_SUPPORTED... Windows: STATUS_EAS_NOT_SUPPORTED
NTSYS(NtSetEaFile) { return 0xC00000BB; }

// ---- sections -----------------------------------------------------------------------------

static NTSTATUS create_section(Call& c, u64 handle_out, u32 access, u64 attrs, u64 size_ptr, u32 prot,
                               u32 alloc_attrs, u64 file_handle) {
    std::shared_ptr<Section> sec;
    if (alloc_attrs & SEC_IMAGE) {
        NTSTATUS s;
        auto f = file_of(file_handle, s);
        if (!f) return s;
        if (!disc_fill(f->host_path)) return 0xC0000006 /* STATUS_IN_PAGE_ERROR */;
        sec = std::make_shared<Section>();
        sec->image = true;
        sec->use_file(reopen_file(f->fd));
        sec->host_path = f->host_path;
        sec->nt_path = f->nt_path;
        sec->attrs = alloc_attrs;
        sec->prot = prot;
        // Windows' H.264 decoder is code that Windows' licensing unlocks, which there is not here. It is as in the editions of
        // Windows without media: not there. Programs then take a decoder of their own, or say what they miss.
        if (upcase(f->nt_path).ends_with(u"\\SYSTEM32\\MSMPEG2VDEC.DLL")) return st::DLL_NOT_FOUND;
        s = read_image_info(sec->fd, sec->img);
        if (!nt_success(s)) return st::INVALID_IMAGE_FORMAT;
        // For its resources alone it may be for any processor: SEC_IMAGE_NO_EXECUTE, or one that has no code, as many DLLs with a
        // program's texts are.
        if ((alloc_attrs & 0x11000000) != 0x11000000 && !sec->img.runs() && (sec->img.contains_code || sec->img.managed)) {
            PN_INFO("[section] %s is not ARM64 (machine 0x%x)", narrow(f->nt_path).c_str(), sec->img.machine);
            return st::INVALID_IMAGE_FORMAT;
        }
        sec->size = sec->img.size_of_image;
        // Event Viewer asks the service manager whether the log's service runs, and does not start it.
        std::u16string up = upcase(sec->nt_path);
        if (up.ends_with(u"\\EVENTVIEWER.DLL")) alpc_event_log();
        else if (up.ends_with(u"\\TASKSCHD.DLL")) alpc_task_scheduler();
        else if (up.ends_with(u"\\USERMGR.DLL")) alpc_user_manager(true);
        else if (up.ends_with(u"\\USERMGRCLI.DLL")) alpc_user_manager(false);
        else if (up.ends_with(u"\\WEVTAPI.DLL") || up.ends_with(u"\\CLR.DLL")) alpc_reads_events();
    } else {
        sec = std::make_shared<Section>();
        sec->attrs = alloc_attrs;
        sec->prot = prot;
        u64 size = size_ptr ? *gp<u64>(size_ptr) : 0;
        if (file_handle) {
            NTSTATUS s;
            auto f = file_of(file_handle, s);
            if (!f) return s;
            if (!disc_fill(f->host_path)) return 0xC0000006 /* STATUS_IN_PAGE_ERROR */;
            struct stat sb;
            if (fstat(f->fd, &sb) != 0) return errno_status(errno);
            if (!size) size = sb.st_size;
            if (!size) return 0xC0000156;  // STATUS_MAPPED_FILE_SIZE_ZERO
            if (size > static_cast<u64>(sb.st_size)) {  // only a section that may be written to makes the file longer
                if (!wants_write(f->access) || !(prot & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE))) return st::SECTION_TOO_BIG;
                if (ftruncate(f->fd, size) != 0) return errno_status(errno);
            }
            sec->use_file(reopen_file(f->fd));
            sec->host_path = f->host_path;
            sec->nt_path = f->nt_path;
        } else {
            if (!size) return st::INVALID_PARAMETER;
            sec->fd = static_cast<int>(syscall(SYS_memfd_create, "section", MFD_CLOEXEC));
            if (sec->fd < 0 || ftruncate(sec->fd, align_up(size, kPage)) != 0) return st::NO_MEMORY;
        }
        sec->size = size;
        PN_TRACE("    section of 0x%llx bytes, attributes %x, %s", (unsigned long long)size, alloc_attrs, sec->host_path.c_str());
    }
    std::u16string path;
    NTSTATUS s = new_object_path(attrs, path);
    if (!nt_success(s)) return s;
    NTSTATUS result = st::SUCCESS;
    std::shared_ptr<Object> obj = sec;
    if (!path.empty()) PN_TRACE("    section %s", narrow(path).c_str());
    if (!path.empty()) {
        // A section cannot shadow a directory, a namespace link or a local object.
        if (auto existing = Namespace::get().lookup(path))
            return existing->type == ObjType::Section ? st::OBJECT_NAME_COLLISION : st::OBJECT_TYPE_MISMATCH;
        ke::Guard g;
        if (ke::Cell* cell = ke::find_name(path)) {
            if (cell->type != ObjType::Section) return st::OBJECT_TYPE_MISMATCH;
            if (!(gp<ObjectAttributes>(attrs)->Attributes & OBJ_OPENIF)) return st::OBJECT_NAME_COLLISION;
            obj = ke::proxy(cell);
            result = st::OBJECT_NAME_EXISTS;
        } else if (sec->host_path.empty() && sec->size > (256u << 20)) {
            PN_INFO("[section] %s is too large to share", narrow(path).c_str());
            return st::NO_MEMORY;
        } else {
            obj = ke::share_section(*sec);
            ke::set_name(obj->cell, path);
            // The desktop's visual style outlives the program that loaded it.
            if (path.find(u"\\Windows\\Theme") != std::u16string::npos) ++obj->cell->in_flight;
        }
    }
    if (u64 sd = attrs ? gp<ObjectAttributes>(attrs)->SecurityDescriptor : 0; sd && nt_success(result))
        obj->grantable = allowed_access(sd, *effective_token(), kSectionRights);
    put_word(handle_out, handles().insert(obj, access, handle_attributes(attrs)));
    (void)c;
    return result;
}

NTSYS(NtCreateSection) {
    return create_section(c, c.arg(0), c.arg32(1), c.arg(2), c.arg(3), c.arg32(4), c.arg32(5), c.arg(6));
}

NTSYS(NtCreateSectionEx) {
    return create_section(c, c.arg(0), c.arg32(1), c.arg(2), c.arg(3), c.arg32(4), c.arg32(5), c.arg(6));
}

// Which DLL stands behind each API set, whose names here end before their last hyphen: `API-MS-WIN-DEVICES-CONFIG-L1-1` and CFGMGR32.DLL.
static std::map<std::u16string, std::u16string> api_sets() {
    std::map<std::u16string, std::u16string> all;
    ResolvedPath rp;
    if (!nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\System32\\apisetschema.dll", rp)) || !rp.exists) return all;
    const std::vector<u8> b = pe_section_bytes(rp.host, ".apiset");
    auto word = [&](size_t at) {
        u32 v = 0;
        if (at + 4 <= b.size()) std::memcpy(&v, b.data() + at, 4);
        return v;
    };
    auto text = [&](u32 at, u32 bytes) {
        std::u16string s;
        if (u64{at} + bytes <= b.size()) s.assign(reinterpret_cast<const char16_t*>(b.data() + at), bytes / 2);
        return upcase(s);
    };
    if (word(0) != 6) return all;
    for (u32 i = 0, count = word(12), at = word(16); i < count && at + 24 <= b.size(); ++i, at += 24) {
        const u32 values = word(at + 16), n = word(at + 20);
        if (n && word(values + 16)) all[text(word(at + 4), word(at + 12))] = text(word(values + 12), word(values + 16));
    }
    return all;
}

// Windows' own DLLs that a program gets from Windows, whatever lies beside it: those that the registry names, and what they need.
static bool known_dll(const std::u16string& name, const std::u16string& directory) {
    static std::mutex mu;
    static std::set<std::u16string> all;
    std::lock_guard lk(mu);
    if (all.empty()) {
        std::vector<std::u16string> next;
        {
            RegistryLock rl;
            std::shared_ptr<RegNode> n;
            if (nt_success(reg_open(u"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Session Manager\\KnownDLLs", false, n)) && n) {
                reg_load(*n);
                for (const RegValue& v : n->values)
                    if (std::u16string s(reinterpret_cast<const char16_t*>(v.data.data()), v.data.size() / 2); v.type == reg::REG_SZ) {
                        s.resize(std::min(s.size(), s.find(u'\0')));
                        if (s = upcase(s); s.ends_with(u".DLL")) next.push_back(s);
                    }
            }
        }
        all.insert(u"");
        const auto sets = api_sets();
        while (!next.empty()) {
            std::u16string dll = std::move(next.back());
            next.pop_back();
            if (dll.starts_with(u"API-MS-") || dll.starts_with(u"EXT-MS-")) {
                const auto set = sets.find(dll.substr(0, dll.rfind(u'-')));
                if (set == sets.end()) continue;
                dll = set->second;
            }
            if (all.contains(dll)) continue;
            NTSTATUS s;
            auto sec = open_image_section(u"\\??\\" + directory + dll, s);
            if (!sec) continue;
            all.insert(dll);
            for (auto& needs : image_imports(sec->fd, sec->img)) next.push_back(std::move(needs));
        }
    }
    return all.contains(name);
}

// Windows' own DLL, if the program has a file of that name beside it that is not to be used: for a known DLL whatever it is, and else one
// for another processor. Some programs bring those, and end with STATUS_INVALID_IMAGE_FORMAT when they get them (#705). In all other
// cases the loader finds the file by itself.
static std::shared_ptr<Section> known_dll_section(const std::u16string& up) {
    const bool wow = up.starts_with(u"\\KNOWNDLLS32\\");
    if ((!wow && !up.starts_with(u"\\KNOWNDLLS\\")) || !up.ends_with(u".DLL")) return nullptr;
    const std::u16string name = up.substr(up.rfind(u'\\') + 1), directory = wow ? u"C:\\Windows\\SysWOW64\\" : u"C:\\Windows\\System32\\";
    const std::u16string& program = process().image_path;
    const std::u16string beside = program.substr(0, program.rfind(u'\\') + 1);
    if (beside.empty() || upcase(beside).ends_with(upcase(directory.substr(2)))) return nullptr;
    ResolvedPath rp;
    if (!nt_success(resolve_nt_path(beside + name, rp)) || !rp.exists) return nullptr;
    if (!known_dll(name, directory)) {
        ImageInfo img;
        const int fd = ::open(rp.host.c_str(), O_RDONLY | O_CLOEXEC);
        const bool other = fd >= 0 && nt_success(read_image_info(fd, img)) && !img.runs() && (img.contains_code || img.managed);
        if (fd >= 0) ::close(fd);
        if (!other) return nullptr;
    }
    PN_INFO("[section] %s is Windows' own, not the one beside the program", narrow(name).c_str());
    NTSTATUS s;
    return open_image_section(u"\\??\\" + directory + name, s);
}

NTSYS(NtOpenSection) {
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    if (path.size() > 13 && path.compare(path.size() - 13, 13, u"\\ThemeSection") == 0) win32k::want_theme();
    std::shared_ptr<Object> o = Namespace::get().lookup(path);
    PN_TRACE("    section %s", narrow(path).c_str());
    if (!o) {
        ke::Guard g;
        if (ke::Cell* cell = ke::find_name(path)) o = ke::proxy(cell);
    }
    if (!o) {
        // Programs that want ntdll.dll as it was before anyone changed it take it from here. The loader asks for the
        // other DLLs too, and reads their files when they are not there.
        const std::u16string up = upcase(path);
        const char16_t* file = up == u"\\KNOWNDLLS\\NTDLL.DLL" ? u"\\??\\C:\\Windows\\System32\\ntdll.dll"
                             : up == u"\\KNOWNDLLS32\\NTDLL.DLL" ? u"\\??\\C:\\Windows\\SysWOW64\\ntdll.dll" : nullptr;
        o = file ? open_image_section(file, s) : known_dll_section(up);
    }
    if (!o) return st::OBJECT_NAME_NOT_FOUND;
    if (o->type != ObjType::Section) return st::OBJECT_TYPE_MISMATCH;
    put_word(c.arg(0), handles().insert(o, c.arg32(1), handle_attributes(c.arg(2))));
    return st::SUCCESS;
}

NTSTATUS map_section(const std::shared_ptr<Section>& sec, u64& base, u64 zero_bits, u64& offset, u64& size, u32 type, u32 prot) {
    NTSTATUS s;
    if (sec->image) {
        // The translator of 32-bit programs keeps the address of a page of its own in 32 bits. Above 4 GB they were also those of a page
        // that the program can have, and its code there was run as ARM64 code, untranslated. The end is out of the program's way.
        // An x64 processor needs none: wow64cpu.dll goes to the program's code and back, which has an address of its in 32 bits.
        if (g_wow && !base && !zero_bits && (sec->nt_path.find(u"\\xtajit") != std::u16string::npos || upcase(sec->nt_path).ends_with(u"\\WOW64CPU.DLL")))
            zero_bits = 0xFFFFFFFF, sec->last = true;
        s = map_image(sec, base, zero_bits);
        if (!nt_success(s)) return s;
        size = sec->img.size_of_image;
        PN_INFO("[image] %s at %llx", narrow(sec->nt_path).c_str(), (unsigned long long)base);
        if (g_ec && !g_translator && sec->nt_path.find(u"\\xtajit64") != std::u16string::npos)
            g_translator_end = base + sec->img.size_of_image, g_translator = base;
        debug_image_mapped(narrow(sec->nt_path), base);
        {
            std::u16string up = upcase(sec->nt_path);
            const auto is = [&](std::u16string_view n) { return up.size() >= n.size() && up.compare(up.size() - n.size(), n.size(), n) == 0; };
            if (is(u"\\SYSTEM32\\WIN32U.DLL")) win32k::bind(base);
            if (g_wow && is(u"\\WOW64WIN.DLL")) {  // it makes the calls itself; their numbers are in the 64-bit win32u.dll
                u64 at = 0;
                auto w = open_image_section(u"\\??\\C:\\Windows\\System32\\win32u.dll", s);
                if (w && nt_success(map_image(w, at))) win32k::bind(at);
            }
        }
        return st::SUCCESS;  // wherever it is: it has been relocated, and its header says so
    }
    bool replace = type & MEM_REPLACE_PLACEHOLDER;  // which only have to be aligned to pages
    if (replace && offset & (kPage - 1)) return st::MAPPED_ALIGNMENT;
    u64 aligned_off = replace ? offset : align_down(offset, kAllocationGranularity);
    if (!size) size = sec->size - offset;
    size += offset - aligned_off;
    bool shared = !(prot & (PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY));
    // Code that the translator kept is changed here as the one that it makes now is (unaligned.cpp), but not in the file.
    if (prot & 0xF0 && sec->host_path.find("/Windows/XtaCache/") != std::string::npos) sec->translated = true, shared = false;
    // A view may be longer than its section only when the rest is just reserved.
    u64 there = align_up(sec->size, kPage), committed = 0;
    if (aligned_off + size > there) {
        if (!(type & MEM_RESERVE) || sec->host_path.empty() || aligned_off >= there) return st::INVALID_VIEW_SIZE;
        committed = there - aligned_off;
    }
    s = AddressSpace::get().map_view(base, size, MEM_MAPPED | (type & MEM_REPLACE_PLACEHOLDER), prot, sec->fd, sec->fd_base + aligned_off, shared, sec, zero_bits, committed);
    if (!nt_success(s)) return s;
    size = align_up(size, kPage);
    offset = aligned_off;
    if (sec->translated) room_behind(base, size);
    return st::SUCCESS;
}

static NTSTATUS map_view(u64 sh, u64 ph, u64 base_ptr, u64 zero_bits, u64 offset_ptr, u64 size_ptr, u32 type, u32 prot) {
    auto other = ph == kCurrentProcess ? nullptr : remote_process(ph);
    if (ph != kCurrentProcess && !other) {
        auto o = handles().get(ph);
        if (!o || o.get() != &process()) return st::INVALID_HANDLE;
    }
    NTSTATUS s;
    auto sec = ref_as<Section>(sh, ObjType::Section, s);
    if (!sec) return s;
    u64 base = base_ptr ? *gp<u64>(base_ptr) : 0, offset = offset_ptr ? *gp<u64>(offset_ptr) : 0, size = size_ptr ? *gp<u64>(size_ptr) : 0;
    if (other) {
        ke::Message q, a;
        SpecHandle h;
        h.access = 0xF001F;
        if (!ke::encode_object(sec, h, q.fds)) return st::NOT_SUPPORTED;
        q.op = RpcOp::MapView;
        q.objects.push_back(h);
        u64 i = 0;
        for (u64 v : {base, offset, size, u64{type}, u64{prot}, zero_bits}) q.a[i++] = v;
        if (!ke::call(other->host_pid, q, a)) return st::PROCESS_IS_TERMINATING;
        s = a.status, base = a.a[0], offset = a.a[1], size = a.a[2];
    } else {
        s = map_section(sec, base, zero_bits, offset, size, type, prot);
    }
    if (!nt_success(s)) return s;
    const bool image = sec->image;
    if (base_ptr) *gp<u64>(base_ptr) = base;
    if (size_ptr) *gp<u64>(size_ptr) = size;
    if (offset_ptr && !image) *gp<u64>(offset_ptr) = offset;
    return s;
}

static NTSTATUS unmap_view(u64 ph, u64 at, bool keep) {
    if (auto other = ph == kCurrentProcess ? nullptr : remote_process(ph)) {
        ke::Message q, a;
        q.op = RpcOp::UnmapView;
        q.a[0] = at, q.a[1] = keep;
        return ke::call(other->host_pid, q, a) ? a.status : st::PROCESS_IS_TERMINATING;
    }
    return AddressSpace::get().unmap_view(at, keep);
}

NTSYS(NtMapViewOfSection) {
    return map_view(c.arg(0), c.arg(1), c.arg(2), c.arg(3), c.arg(5), c.arg(6), c.arg32(8), c.arg32(9));
}

NTSYS(NtMapViewOfSectionEx) {
    u64 highest = 0;
    for (u32 i = 0; c.arg(7) && i < c.arg32(8); ++i)  // MEM_EXTENDED_PARAMETER, as for NtAllocateVirtualMemoryEx
        if (const u64 at = c.arg(7) + 16 * i, val = *gp<u64>(at + 8); (*gp<u64>(at) & 0xFF) == 1 && val) highest = *gp<u64>(val + 8);
    return map_view(c.arg(0), c.arg(1), c.arg(2), highest, c.arg(3), c.arg(4), c.arg32(5), c.arg32(6));
}

NTSYS(NtExtendSection) {  // handle, size (in and out)
    NTSTATUS s;
    auto sec = ref_as<Section>(c.arg(0), ObjType::Section, s);
    if (!sec) return s;
    if (sec->host_path.empty() || sec->image) return st::SECTION_NOT_EXTENDED;
    u64 size = *gp<u64>(c.arg(1));
    s = AddressSpace::get().extend_section(*sec, size);
    if (nt_success(s)) *gp<u64>(c.arg(1)) = size;
    return s;
}

NTSYS(NtUnmapViewOfSection) { return unmap_view(c.arg(0), c.arg(1), false); }
NTSYS(NtUnmapViewOfSectionEx) { return unmap_view(c.arg(0), c.arg(1), c.arg32(2) & MEM_PRESERVE_PLACEHOLDER); }

NTSYS(NtQuerySection) {
    NTSTATUS s;
    auto sec = ref_as<Section>(c.arg(0), ObjType::Section, s);
    if (!sec) return s;
    u32 cls = c.arg32(1);
    u64 buf = c.arg(2), len = c.arg(3);
    u64* ret = out_ptr<u64>(c.arg(4));
    if (cls == 0) {  // SectionBasicInformation
        if (len < 0x18) return st::INFO_LENGTH_MISMATCH;
        *gp<u64>(buf) = 0;
        *gp<u32>(buf + 8) = sec->attrs;
        *gp<u32>(buf + 12) = 0;
        *gp<u64>(buf + 16) = sec->size;
        if (ret) *ret = 0x18;
        return st::SUCCESS;
    }
    if (cls == 1) {  // SectionImageInformation
        if (!sec->image) return st::SECTION_NOT_IMAGE;
        if (len < sizeof(SectionImageInformation)) return st::INFO_LENGTH_MISMATCH;
        auto info = image_information(sec->img);
        std::memcpy(gp<void>(buf), &info, sizeof(info));
        if (ret) *ret = sizeof(info);
        return st::SUCCESS;
    }
    PN_INFO("[section] NtQuerySection class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

NTSYS(NtAreMappedFilesTheSame) {
    auto a = AddressSpace::get().section_at(c.arg(0)), b = AddressSpace::get().section_at(c.arg(1));
    if (!a || !b) return st::INVALID_ADDRESS;
    struct stat sa, sb;
    if (fstat(a->fd, &sa) == 0 && fstat(b->fd, &sb) == 0 && sa.st_ino == sb.st_ino && sa.st_dev == sb.st_dev)
        return st::SUCCESS;
    return 0xC00001AC;  // STATUS_NOT_SAME_DEVICE-like: not the same file
}

}  // namespace pn
