// File objects.
#pragma once
#include <unistd.h>

#include <mutex>
#include <string>
#include <vector>

#include "object.hpp"

namespace pn {

constexpr u32 FILE_SYNCHRONOUS_IO_ALERT = 0x10;
constexpr u32 FILE_SYNCHRONOUS_IO_NONALERT = 0x20;
constexpr u32 FILE_DIRECTORY_FILE = 0x1;
constexpr u32 FILE_NON_DIRECTORY_FILE = 0x40;
constexpr u32 FILE_DELETE_ON_CLOSE = 0x1000;
constexpr u32 FILE_OPEN_FOR_BACKUP_INTENT = 0x4000;
constexpr u32 FILE_OPEN_REPARSE_POINT = 0x200000;

enum class Device : u8 { Disk, Null, Pipe, Console, Random, Ksec, Afd, Nsi, Mount, CmApi, CmNotify, DevQuery, Pcw, ConDrv, Sound, Camera, Android, Mmcss, Redirector, Filters, Pad, Packets };

struct Call;
struct PipeInstance;
struct Endpoint;
struct Thread;

struct File : Object {
    File() : Object(ObjType::File) {}
    ~File() override;
    int fd = -1;
    bool owns_fd = true;
    Device dev = Device::Disk;
    u8 con = 0;  // ConKind, for console driver objects
    std::string host_path;
    std::u16string nt_path;
    bool directory = false;
    bool link = false;     // a junction or symbolic link itself, not what it leads to
    bool whole = false;    // a drive, not its root directory (nt/volume.cpp)
    bool disk = false;     // ... or rather the disk that it is on
    bool changed = false;  // something was written through it
    u32 access = 0;
    u32 options = 0;
    bool delete_on_close = false;
    bool pipe_dir = false;               // \Device\NamedPipe\ itself
    std::shared_ptr<PipeInstance> pipe;  // the server end of a named pipe instance
    bool messages = false;               // a pipe that keeps messages apart
    bool read_messages = false;          // ... and shows it to who reads from this end
    bool no_wait = false;                // PIPE_NOWAIT: calls at this end of the pipe return at once
    std::string rest;                    // of a message that did not fit

    std::shared_ptr<Endpoint> sock;      // nt/afd.cpp
    std::shared_ptr<void> state;         // what a driver keeps for a handle (nt/pcw.cpp)

    // Overlapped requests (under wait_mutex()): the completion port their packets go to, and whether
    // the last one is finished, which is what a wait on the file itself waits for.
    std::shared_ptr<Object> port;
    u64 port_key = 0;
    u8 port_flags = 0;  // 1: no packet for a request that succeeds at once
    bool io_done = true;
    std::shared_ptr<Object> wait_on;     // a console input handle: the event of its console host
    bool waitable() const override { return wait_on || directory || dev == Device::Afd || dev == Device::Pipe; }
    bool signaled(Thread*) const override { return wait_on ? wait_on->signaled(nullptr) : io_done; }
    bool shared() const override { return wait_on != nullptr || Object::shared(); }

    std::mutex mu;
    // The current offset is the host descriptor's, which duplicates share, in other processes too.
    u64 pos() const { off_t p = ::lseek(fd, 0, SEEK_CUR); return p < 0 ? 0 : static_cast<u64>(p); }
    void set_pos(u64 p) { ::lseek(fd, static_cast<off_t>(p), SEEK_SET); }

    // Byte ranges locked through this handle (nt/lock.cpp).
    struct Locked { u64 at, len; bool exclusive; };
    std::vector<Locked> locks;

    // Directory enumeration state.
    bool listed = false;
    std::vector<std::string> entries;
    size_t next_entry = 0;
    std::u16string mask;

    bool synchronous() const { return options & (FILE_SYNCHRONOUS_IO_ALERT | FILE_SYNCHRONOUS_IO_NONALERT); }
};

NTSTATUS errno_status(int e);
struct FileStat {
    u64 created, written, changed, accessed, allocated, size, id;
    u32 attributes;
};
bool file_stat(const std::string& path, FileStat& out);
// Takes the parts `what` names from the descriptor (nt/security.cpp).
void set_file_security(const std::string& path, u64 descriptor, u32 what);
// Directory change requests (nt/notify.cpp); true if there was one to end.
bool notify_cancel(File& f, u64 iosb, Thread* th, bool closing);
// Ends a request that finished within its call: IOSB, event, APC or completion packet.
void complete_io(Call& c, u64 event, u64 iosb, NTSTATUS s, u64 info);
std::shared_ptr<File> make_fd_file(int fd, bool owns, Device dev);

// Share modes and sections of files, across processes (nt/lock.cpp). share_open() asks whether a file may
// be opened like this next to those who have it open, and if so takes note of it on fd.
NTSTATUS share_open(int fd, u32 access, u32 share);
void section_open(int fd, bool image);   // fd is a section's own open file
void section_closed(int fd);
void release_files();                    // the process ends: before anyone hears of it
bool file_has_section(int fd);           // a file that has one cannot be deleted
bool file_can_be_replaced(const std::string& host_path);

// Named pipes (nt/pipe.cpp). `name` is what follows \Device\NamedPipe\.
NTSTATUS pipe_open(const std::u16string& name, u32 access, u32 options, std::shared_ptr<File>& out);
bool pipe_file_info(File* f, u32 cls, u64 buf, u32 len, u32& written, NTSTATUS& s);
std::string pipe_encode(const File& f, int& channel);  // for a child that inherits it; what to send in place of the descriptor, or -1
void pipe_decode(File& f, const std::string& s);
std::string pipe_security(const File& f);  // the descriptor of its name, for all its instances and clients; empty: none was given
bool set_pipe_security(const File& f, const std::string& descriptor);  // false: it is no pipe with a name
std::string new_security(u64 descriptor);  // what a new object gets that its maker gave this descriptor
std::u16string pipe_name(const File& f);  // from the backslash on, which is all that an anonymous one has

}  // namespace pn
