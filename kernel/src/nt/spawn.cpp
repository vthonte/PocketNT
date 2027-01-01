// NtCreateUserProcess: a new Windows process is a new host process (see spawn.hpp).
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fcntl.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <thread>

#include "../boot.hpp"
#include "../console.hpp"
#include "../file.hpp"
#include "../fs.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../spawn.hpp"
#include "../syscall.hpp"
#include "../win32k/host.hpp"
#include "disc.hpp"
#include "condrv.hpp"
#include "token.hpp"

namespace pn {

namespace {

// RTL_USER_PROCESS_PARAMETERS offsets.
constexpr u32 kFlags = 0x8, kConsoleHandle = 0x10, kStdIn = 0x20, kStdOut = 0x28, kStdErr = 0x30, kCurDir = 0x38,
              kDllPath = 0x50, kImagePath = 0x60, kCmdLine = 0x70, kEnvironment = 0x80, kStartingX = 0x88,
              kShowWindow = 0xA8, kTitle = 0xB0, kDesktop = 0xC0, kShellInfo = 0xD0, kRuntimeData = 0xE0,
              kEnvironmentSize = 0x3F0;

constexpr u32 PROCESS_CREATE_FLAGS_INHERIT_HANDLES = 0x4;
constexpr u32 THREAD_CREATE_FLAGS_CREATE_SUSPENDED = 0x1;
constexpr u32 kObjInherit = 0x2;  // OBJ_INHERIT

// PS_ATTRIBUTE numbers (the low 16 bits of the attribute value).
constexpr u32 PsAttributeToken = 2, PsAttributeClientId = 3, PsAttributeTebAddress = 4, PsAttributeImageName = 5, PsAttributeImageInfo = 6, PsAttributePriorityClass = 8, PsAttributeErrorMode = 9, PsAttributeStdHandleInfo = 10, PsAttributeHandleList = 11, PsAttributeProtectionLevel = 17, PsAttributeJobList = 19, PsAttributeMachineType = 28;

// PS_CREATE_INFO
constexpr u32 PsCreateFailOnFileOpen = 1, PsCreateFailOnSectionCreate = 2, PsCreateFailExeFormat = 3, PsCreateSuccess = 6;

// A UNICODE_STRING in parameters that are normalized (absolute pointers) or not (offsets).
std::string ustr_bytes(u64 pp, u32 off, bool normalized) {
    auto* us = gp<UnicodeString>(pp + off);
    if (!us->Length || !us->Buffer) return {};
    u64 b = normalized ? us->Buffer : pp + us->Buffer;
    return std::string(gp<char>(b), us->Length);
}

std::u16string ustr(u64 pp, u32 off, bool normalized) {
    std::string b = ustr_bytes(pp, off, normalized);
    return std::u16string(reinterpret_cast<const char16_t*>(b.data()), b.size() / 2);
}

void set_create_state(u64 ci, u32 state) {
    if (ci) *gp<u32>(ci + 8) = state;
}

// Waits for the child's exit report and makes the process and its thread signaled.
void reap(std::shared_ptr<Process> proc, std::shared_ptr<Thread> th) {
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, nullptr);  // Ctrl+C belongs to the Windows threads
    ExitMsg m{};
    size_t got = 0;
    while (got < sizeof(m)) {
        ssize_t n = ::read(proc->ctl, reinterpret_cast<char*>(&m) + got, sizeof(m) - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        got += static_cast<size_t>(n);
    }
    bool reported = got == sizeof(m) && m.magic == ExitMsg().magic;
    if (reported && console_enabled()) console_set_cursor(m.cursor_x, m.cursor_y);
    std::lock_guard lk(wait_mutex());
    u32 status = proc->exit_status;
    bool assumed = status == st::PENDING && !reported;
    if (status == st::PENDING) status = reported ? m.status : 0xC0000005;
    proc->exit_status = status;
    th->exit_status = status;
    th->exited = true;
    ::close(proc->ctl);
    proc->ctl = -1;
    PN_INFO("[process] child %d exited with 0x%x%s", proc->host_pid, status, assumed ? " (assumed: no valid exit report)" : "");
    wake_waiters();
}

}  // namespace

std::shared_ptr<Thread> remote_thread(const std::shared_ptr<Process>& p, u64 tid) {
    auto t = std::make_shared<Thread>();
    t->tid = tid;
    t->remote = p;
    return t;
}

std::shared_ptr<Thread> open_thread(u64 pid, u64 tid) {
    if (auto t = find_thread(tid)) return t;
    u64 of = ke::process_of_thread(tid);
    if (!of || (pid && of != pid)) return nullptr;
    auto p = ke::open_process(of);
    return p && p->remote ? remote_thread(p, tid) : nullptr;
}

std::shared_ptr<Process> remote_process(u64 handle) {
    if (handle == kCurrentProcess) return nullptr;
    auto o = handles().get(handle);
    if (!o || o->type != ObjType::Process) return nullptr;
    auto p = std::static_pointer_cast<Process>(o);
    return p->remote ? p : nullptr;
}

// Starts the kernel that runs the program, tells it what to run and waits until it is ready to. fds are its
// descriptors; the ones in `owned` are closed here.
static NTSTATUS start_child(const BootSpec& spec, std::vector<int> fds, const std::vector<int>& owned, const std::u16string& image_nt,
                            const Section& sec, std::shared_ptr<Process>& proc, std::shared_ptr<Thread>& th) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) return st::INSUFFICIENT_RESOURCES;
    fds[kChildCtlFd] = sv[1];
    int pid = spawn_child(fds);
    ::close(sv[1]);
    for (int d : owned) ::close(d);
    if (pid <= 0) {
        ::close(sv[0]);
        return st::INSUFFICIENT_RESOURCES;
    }
    int ctl = sv[0];
    std::string data = encode_spec(spec);
    u32 len = static_cast<u32>(data.size());
    data.insert(0, reinterpret_cast<const char*>(&len), sizeof(len));
    ReadyMsg ready{};
    bool ok = ::send(ctl, data.data(), data.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(data.size());
    size_t got = 0;
    while (ok && got < sizeof(ready)) {
        pollfd p{ctl, POLLIN, 0};
        int r = poll(&p, 1, 30000);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) {
            ok = false;
            break;
        }
        ssize_t n = ::read(ctl, reinterpret_cast<char*>(&ready) + got, sizeof(ready) - got);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            ok = false;
            break;
        }
        got += static_cast<size_t>(n);
    }
    if (!ok || ready.magic != ReadyMsg().magic) {
        ::kill(pid, SIGKILL);
        ::close(ctl);
        PN_INFO("[process] child %d for %s did not start", pid, narrow(image_nt).c_str());
        return 0xC0000142;  // STATUS_DLL_INIT_FAILED
    }

    proc = std::make_shared<Process>();
    proc->remote = true;
    proc->host_pid = pid;
    proc->pid = static_cast<u64>(pid) * 8;
    proc->session = token_session(spec.token);
    proc->peb = ready.peb;
    proc->params = ready.params;
    proc->main_tid = ready.tid;
    proc->image_path = image_nt;
    if (struct stat sb; fstat(sec.fd, &sb) == 0) {
        proc->image_dev = static_cast<u64>(sb.st_dev);
        proc->image_ino = static_cast<u64>(sb.st_ino);
    }
    proc->command_line = spec.cmdline;
    proc->ctl = ctl;
    proc->image = image_information(sec.img);
    proc->image.TransferAddress = sec.img.image_base + sec.img.entry_rva;
    ke::adopt_process(proc->pid, proc);
    th = std::make_shared<Thread>();
    th->tid = ready.tid;
    th->remote = proc;
    return st::SUCCESS;
}

NTSTATUS start_console_host(const std::shared_ptr<File>& server) {
    const std::u16string image = u"\\??\\C:\\Windows\\System32\\conhost.exe";
    NTSTATUS s;
    auto sec = open_image_section(image, s);
    if (!sec) return s;
    BootSpec spec;
    spec.child = true;
    spec.parent_pid = process().pid;
    spec.token = token_state(process_token().get());
    spec.image = image.substr(4);
    spec.cmdline = image + u" 0x4";  // the handle of the server object
    spec.cwd = u"C:\\Windows";
    spec.console = ~0ull;
    spec.console_windows = true;
    SpecHandle h;
    h.value = 4;
    h.access = 0x1F01FF;
    std::vector<int> own;
    if (!ke::encode_object(server, h, own)) return st::INSUFFICIENT_RESOURCES;
    h.fd = 0;
    spec.handles.push_back(h);
    std::shared_ptr<Process> proc;
    std::shared_ptr<Thread> th;
    s = start_child(spec, {0, 1, 2, -1, own[0]}, own, image, *sec, proc, th);
    if (!nt_success(s)) return s;
    std::thread(reap, proc, th).detach();
    resume_remote(*th);
    PN_INFO("[process] started the console host as child %d", proc->host_pid);
    return st::SUCCESS;
}

// What processor a program is for, from its headers. 0 if it is no program.
static u16 machine_of(const std::u16string& nt_path) {
    ResolvedPath rp;
    if (!nt_success(resolve_nt_path(nt_path, rp)) || !rp.exists) return 0;
    const int fd = disc_fill(rp.host) ? ::open(rp.host.c_str(), O_RDONLY | O_CLOEXEC) : -1;
    if (fd < 0) return 0;
    u8 dos[0x40], pe[6];
    u32 at = 0;
    bool ok = pread(fd, dos, sizeof dos, 0) == sizeof dos && dos[0] == 'M' && dos[1] == 'Z';
    if (ok) std::memcpy(&at, dos + 0x3C, 4);
    ok = ok && pread(fd, pe, sizeof pe, at) == sizeof pe && !std::memcmp(pe, "PE\0", 4);
    ::close(fd);
    return ok ? static_cast<u16>(pe[4] | pe[5] << 8) : 0;
}

// The user started a 32-bit program: the app says so in words. Windows' own message only says that it is
// "not valid", and many installers of 64-bit programs are 32-bit programs themselves.
static void wrong_machine(const std::u16string& nt_path, u16 machine) {
    static std::mutex mu;
    static std::u16string last;
    static u64 when = 0;
    if (machine != 0x14C) return;
    const u64 now = interrupt_time_100ns();
    {
        std::lock_guard lk(mu);  // who starts a program may try more than once
        if (nt_path == last && now - when < 50'000'000) return;
        last = nt_path;
        when = now;
    }
    std::u16string shown = nt_path.rfind(u"\\??\\", 0) == 0 ? nt_path.substr(4) : nt_path;
    win32k::tell_display("x86 " + narrow(shown));
}

// (ProcessHandle, ThreadHandle, ProcessDesiredAccess, ThreadDesiredAccess, ProcessObjectAttributes,
//  ThreadObjectAttributes, ProcessFlags, ThreadFlags, ProcessParameters, CreateInfo, AttributeList)
NTSYS(NtCreateUserProcess) {
    u32 paccess = c.arg32(2), taccess = c.arg32(3);
    u32 pflags = c.arg32(6), tflags = c.arg32(7);
    u64 pp = c.arg(8), ci = c.arg(9), al = c.arg(10);
    if (!pp) return st::INVALID_PARAMETER;

    // The attribute list: the image name in, the client id and image information out.
    std::u16string image_nt;
    u64 client_id = 0, image_info = 0, teb_out = 0;
    std::shared_ptr<Object> token;
    std::vector<u64> list;  // the handles to inherit, if not all that can be
    bool listed = false;
    u16 machine = 0;  // the view that is wanted of a program with two
    u32 std_info = 0, std_subsystem = 0;
    u32 error_mode = process().error_mode;
    u8 protection = 0;
    std::vector<std::shared_ptr<Object>> jobs;
    u8 priority = priority_class(getpid());
    if (priority == 2) priority = 0;  // only what stays behind passes that on
    if (al) {
        u64 total = *gp<u64>(al);
        for (u64 a = al + 8; a + 32 <= al + total; a += 32) {
            u64 attr = *gp<u64>(a), size = *gp<u64>(a + 8), val = *gp<u64>(a + 16);
            switch (attr & 0xFFFF) {
                case PsAttributeImageName:
                    image_nt.assign(gp<char16_t>(val), size / 2);
                    break;
                case PsAttributeToken:
                    token = handles().get(val);
                    if (token && token->type != ObjType::Token) token = nullptr;
                    break;
                case PsAttributeClientId:
                    if (size >= 16) client_id = val;
                    break;
                case PsAttributeImageInfo:
                    if (size >= sizeof(SectionImageInformation)) image_info = val;
                    break;
                case PsAttributeTebAddress:
                    if (size >= 8) teb_out = val;
                    break;
                case PsAttributeMachineType:
                    machine = static_cast<u16>(val);
                    break;
                case PsAttributeProtectionLevel:  // a PS_PROTECTION, by value
                    protection = static_cast<u8>(val);
                    break;
                case PsAttributePriorityClass:
                    if (size) priority = *gp<u8>(val);
                    break;
                case PsAttributeErrorMode:
                    if (size >= 4) error_mode = *gp<u32>(val);
                    break;
                case PsAttributeStdHandleInfo:
                    if (size >= 8) std_info = *gp<u32>(val), std_subsystem = *gp<u32>(val + 4);
                    break;
                case PsAttributeHandleList:
                    listed = true;
                    for (u64 k = 0; k + 8 <= size; k += 8) list.push_back(*gp<u64>(val + k));
                    break;
                case PsAttributeJobList:
                    for (u64 k = 0; k + 8 <= size; k += 8) {
                        auto o = handles().get(*gp<u64>(val + k));
                        if (!o || o->type != ObjType::Job) return st::INVALID_HANDLE;
                        jobs.push_back(o);
                    }
                    break;
                default:
                    PN_TRACE("    process attribute %llx size %llx value %llx", (unsigned long long)attr,
                             (unsigned long long)size, (unsigned long long)val);
                    break;
            }
        }
    }
    while (!image_nt.empty() && image_nt.back() == 0) image_nt.pop_back();
    if (image_nt.empty()) return st::INVALID_PARAMETER;
    // A 32-bit program that starts our shell, as for a package, means the copy in SysWOW64. That is for ARM64, too, and would take the DLLs
    // beside it, which are for x86.
    if (upcase(image_nt) == u"\\??\\C:\\WINDOWS\\SYSWOW64\\PNTSHELL.EXE") image_nt = u"\\??\\C:\\Windows\\System32\\pntshell.exe";

    // The image must be one we can run.
    NTSTATUS s;
    auto sec = open_image_section(image_nt, s);
    if (!sec) {
        // STATUS_INVALID_IMAGE_NOT_MZ: a file that is no program. CreateProcess then looks whether it is one for cmd.exe.
        set_create_state(ci, s == 0xC000012F                  ? PsCreateFailOnSectionCreate
                             : s == st::INVALID_IMAGE_FORMAT ? PsCreateFailExeFormat
                                                             : PsCreateFailOnFileOpen);
        if (ci && s != st::INVALID_IMAGE_FORMAT) *gp<u64>(ci + 0x10) = 0;  // FileHandle
        const u16 machine = s == st::INVALID_IMAGE_FORMAT ? machine_of(image_nt) : 0;
        PN_INFO("[process] cannot start (0x%x, machine %x) %s", s, machine, narrow(image_nt).c_str());
        if (machine) wrong_machine(image_nt, machine);
        return s;
    }
    if (sec->img.x86() ? !x86_allowed() : !sec->img.runs() && !(x64_allowed() && (sec->img.machine == IMAGE_FILE_MACHINE_AMD64 || sec->img.machine == IMAGE_FILE_MACHINE_ARM64))) {
        set_create_state(ci, PsCreateFailExeFormat);
        PN_INFO("[process] cannot start (for another processor, machine %x) %s", sec->img.machine, narrow(image_nt).c_str());
        wrong_machine(image_nt, sec->img.machine);
        return st::INVALID_IMAGE_FORMAT;
    }

    // What the child is told.
    bool normalized = *gp<u32>(pp + kFlags) & 1;
    BootSpec spec;
    spec.child = true;
    spec.parent_pid = process().pid;
    spec.token = token_state(token ? token.get() : process_token().get());
    if (pflags & 0x40) spec.protection = protection;  // PROCESS_CREATE_FLAGS_PROTECTED_PROCESS
    spec.image = image_nt.rfind(u"\\??\\", 0) == 0 ? image_nt.substr(4) : image_nt;
    spec.cmdline = ustr(pp, kCmdLine, normalized);
    // PocketNT does not share DxgkSharedResource textures between processes, so keep Chromium's
    // VideoCaptureService on CPU shared-memory frames instead of failing on GPU memory buffers.
    if (spec.cmdline.find(u"--utility-sub-type=video_capture.mojom.VideoCaptureService") != std::u16string::npos) {
        const std::u16string flag = u"--video-capture-use-gpu-memory-buffer";
        if (size_t at = spec.cmdline.find(flag); at != std::u16string::npos) {
            size_t end = at + flag.size();
            if (at > 0 && spec.cmdline[at - 1] == u' ') --at;
            spec.cmdline.erase(at, end - at);
        }
        const std::u16string disable_gmb = u"--disable-gpu-memory-buffer-video-frames";
        if (spec.cmdline.find(disable_gmb) == std::u16string::npos) {
            spec.cmdline += u" ";
            spec.cmdline += disable_gmb;
        }
    }
    // On Linux desktops, redirect `explorer.exe /select,<path>` ("Show in Folder") to the host file manager
    // while leaving plain `explorer.exe` untouched so Windows File Explorer still works normally.
    if (win32k::on_desktop() && upcase(spec.image).ends_with(u"\\EXPLORER.EXE") && !spec.cmdline.empty()) {
        const std::u16string& args = spec.cmdline;
        size_t pos = 0;
        while (pos < args.size() && args[pos] == u' ') ++pos;
        if (pos < args.size() && args[pos] == u'"') {
            pos = args.find(u'"', pos + 1);
            pos = pos == std::u16string::npos ? args.size() : pos + 1;
        } else {
            pos = args.find(u' ', pos);
            pos = pos == std::u16string::npos ? args.size() : pos;
        }
        while (pos < args.size() && args[pos] == u' ') ++pos;
        std::u16string rest = args.substr(pos);
        const std::u16string up = upcase(rest);
        if (up.starts_with(u"/SELECT,") || up.starts_with(u"/SELECT ")) {
            rest.erase(0, 8);
            while (!rest.empty() && (rest.front() == u' ' || rest.front() == u'"')) rest.erase(rest.begin());
            while (!rest.empty() && (rest.back() == u' ' || rest.back() == u'"')) rest.pop_back();
            ResolvedPath rp;
            if (!rest.empty() && nt_success(resolve_nt_path(dos_to_nt(rest), rp)) && !rp.host.empty()) {
                char real[4096];
                const std::string host = ::realpath(rp.host.c_str(), real) ? std::string(real) : rp.host;
                if (win32k::tell_display("reveal " + host)) return 0xC0000120;  // STATUS_CANCELLED
            }
        }
    }
    spec.cwd = ustr(pp, kCurDir, normalized);
    spec.dll_path = ustr(pp, kDllPath, normalized);
    spec.title = ustr(pp, kTitle, normalized);
    spec.desktop = ustr(pp, kDesktop, normalized);
    spec.shell_info = ustr(pp, kShellInfo, normalized);
    spec.runtime_data = ustr_bytes(pp, kRuntimeData, normalized);
    spec.window.assign(gp<char>(pp + kStartingX), kShowWindow + 4 - kStartingX);
    spec.process_flags = pflags;
    spec.error_mode = error_mode;
    spec.machine = machine;
    if (u64 env = *gp<u64>(pp + kEnvironment)) {
        if (!normalized) env += pp;
        u64 bytes = *gp<u64>(pp + kEnvironmentSize);
        if (!bytes) {  // find the double NUL
            u64 e = env;
            while (*gp<char16_t>(e) || *gp<char16_t>(e + 2)) e += 2;
            bytes = e - env + 4;
        }
        spec.environment.assign(gp<char16_t>(env), bytes / 2);
    }
    spec.std_in = *gp<u64>(pp + kStdIn);
    spec.std_out = *gp<u64>(pp + kStdOut);
    spec.std_err = *gp<u64>(pp + kStdErr);
    // A program for the console that is started without a word about its standard handles, and without inheriting any, gets ours.
    // The low two bits: 0 never, 1 if it is for this subsystem, 2 always; then a bit for each handle that is none to pass on.
    if ((std_info & 3) == 2 || ((std_info & 3) == 1 && sec->img.subsystem == std_subsystem)) {
        // A 32-bit program has set them in its own PEB, for example when it got a console, and the other one knows nothing of it.
        const u64 mine = g_wow ? *gp<u32>(process().peb + kWowPeb + 0x10) : *gp<u64>(process().peb + 0x20);  // ProcessParameters
        auto handle = [&](u64 at, u64 at32) { return g_wow ? static_cast<u64>(static_cast<i64>(*gp<i32>(mine + at32))) : *gp<u64>(mine + at); };
        if (!(std_info & 4)) spec.std_in = handle(kStdIn, 0x18);
        if (!(std_info & 8)) spec.std_out = handle(kStdOut, 0x1C);
        if (!(std_info & 16)) spec.std_err = handle(kStdErr, 0x20);
    }
    spec.console = *gp<u64>(pp + kConsoleHandle);
    spec.console_flags = *gp<u32>(pp + 0x18);
    spec.console_windows = g_config.console_windows;
    if (!spec.console_windows) {  // the host of a pseudoconsole, or a program in one
        auto hosted = [](const std::shared_ptr<Object>& o) { return o && o->type == ObjType::File && static_cast<File&>(*o).dev == Device::ConDrv; };
        spec.console_windows = hosted(handles().get(spec.console));
        for (u64 h : list) spec.console_windows |= hosted(handles().get(h));
    }
    if (console_enabled()) {
        ConsoleState cs = console_state();
        spec.cursor_x = cs.cx;
        spec.cursor_y = cs.cy;
        spec.attr = cs.attr;
        spec.in_cp = cs.in_cp;
        spec.out_cp = cs.out_cp;
        spec.in_mode = cs.in_mode;
        spec.out_mode = cs.out_mode;
        spec.con_title = cs.title;
    }

    // Handles that go along: inheritable ones when asked, the std handles and the console always.
    std::vector<int> fds = {0, 1, 2, -1};
    std::vector<int> owned;  // descriptors we dup'ed for the child
    std::vector<u64> seen;
    auto pass = [&](u64 value) {
        if (!value || value >= 0xFFFFFFFFull || std::find(seen.begin(), seen.end(), value) != seen.end()) return;
        seen.push_back(value);
        HandleEntry e;
        if (!handles().entry(value, e)) return;
        SpecHandle h;
        h.value = value;
        h.access = e.access;
        h.attributes = e.attributes;
        std::vector<int> own;
        if (!ke::encode_object(e.obj, h, own)) {
            PN_TRACE("    handle %llx (%s) is not passed on", (unsigned long long)value, type_name(e.obj->type));
            return;
        }
        for (int d : own) {
            h.fd = static_cast<int>(fds.size()) - kChildFirstInheritedFd;
            owned.push_back(d);
            fds.push_back(d);
        }
        spec.handles.push_back(std::move(h));
    };
    if (pflags & PROCESS_CREATE_FLAGS_INHERIT_HANDLES)
        for (auto& [value, e] : handles().snapshot())
            if (e.attributes & kObjInherit && (!listed || std::find(list.begin(), list.end(), value) != list.end())) pass(value);
    pass(spec.std_in);
    pass(spec.std_out);
    pass(spec.std_err);
    pass(spec.console);

    std::shared_ptr<Process> proc;
    std::shared_ptr<Thread> th;
    s = start_child(spec, fds, owned, image_nt, *sec, proc, th);
    if (!nt_success(s)) return s;
    if (priority) set_priority_class(proc->host_pid, priority);
    if (proc->cell) {
        ke::Guard g;
        ke::Job* mine = process().cell->job;
        bool breaks_away = mine && (mine->flags() & 0x1000 /*SILENT_BREAKAWAY_OK*/ || (pflags & 1 && mine->flags() & 0x800));
        if (mine && !breaks_away) ke::join(proc->cell, mine);
        for (auto& o : jobs)
            if (!ke::in_job(proc->cell, o->cell->job)) ke::join(proc->cell, o->cell->job);
    }

    put_word(c.arg(0), handles().insert(proc, paccess ? paccess : 0x1FFFFF));
    put_word(c.arg(1), handles().insert(th, taccess ? taccess : 0x1FFFFF));
    if (client_id) {
        *gp<u64>(client_id) = proc->pid;
        *gp<u64>(client_id + 8) = th->tid;
    }
    if (image_info) std::memcpy(gp<void>(image_info), &proc->image, sizeof(proc->image));
    if (teb_out) *gp<u64>(teb_out) = 0;
    if (ci) {
        set_create_state(ci, PsCreateSuccess);
        std::memset(gp<void>(ci + 0x10), 0, 0x48);
        *gp<u64>(ci + 0x28) = proc->params;  // UserProcessParametersNative
        *gp<u32>(ci + 0x34) = 1;             // CurrentParameterFlags: normalized
        *gp<u64>(ci + 0x38) = proc->peb;     // PebAddressNative
    }
    std::thread(reap, proc, th).detach();
    if (!(tflags & THREAD_CREATE_FLAGS_CREATE_SUSPENDED)) resume_remote(*th);
    PN_INFO("[process] started %s as child %d: %s", narrow(spec.image).c_str(), proc->host_pid, narrow(spec.cmdline).c_str());
    return st::SUCCESS;
}

bool resume_remote(Process& p) {
    std::lock_guard lk(wait_mutex());
    if (p.remote_started || p.ctl < 0) return false;
    p.remote_started = true;
    char go = 1;
    ::send(p.ctl, &go, 1, MSG_NOSIGNAL);
    return true;
}

void resume_remote(Thread& th) {
    if (th.remote) resume_remote(*th.remote);
}

}  // namespace pn
