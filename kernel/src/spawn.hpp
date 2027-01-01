// Child processes.
//
// Every Windows process is a host process running its own copy of this kernel. A new one is
// started by a zygote: a copy of the kernel forked at startup, before the seccomp filter and
// any threads exist, that forks and executes a fresh kernel on request. The parent describes
// the new process in a BootSpec, sent over a control socket together with the file
// descriptors behind the handles the child inherits. Inherited handles keep their values.
//
// The control socket then carries: the child's "ready" report (PEB, parameters, thread id),
// the parent's "resume" for the initial thread, and the child's exit status at the end.
#pragma once
#include <string>
#include <vector>

#include "console.hpp"
#include "nt.hpp"

namespace pn {

struct SpecHandle {
    u64 value = 0;
    u32 access = 0, attributes = 0;
    // 0: a file on a passed descriptor, 1: a console object, 2: an object with a cell,
    // 3: a section on a passed descriptor, 4: a token, 5: a registry key, 6: a thread, 7: a directory
    u8 kind = 0;
    u8 con = 0;   // ConKind of a console object
    u8 dev = 0;   // Device of a file
    bool directory = false;
    int fd = -1;  // index of the descriptor among the inherited ones
    u32 options = 0;
    u64 cell = 0;           // kind 2; 6: its process's
    u64 size = 0;           // of a section; 6: the thread id
    u32 prot = 0, sec = 0, grantable = ~0u;  // of a section
    std::u16string nt_path;
    std::string host_path;
};

struct BootSpec {
    std::u16string image;  // DOS path of the program
    std::u16string cmdline, cwd, dll_path, title, desktop, shell_info;
    std::string runtime_data;    // RuntimeData bytes (the C runtime's inherited descriptor table)
    std::u16string environment;  // the whole block with its terminating NULs; empty: the default
    std::string window;          // parameters 0x88..0xAC as is: StartingX .. ShowWindowFlags
    u32 process_flags = 0;
    u32 error_mode = 1;  // Process::error_mode
    u16 machine = 0;  // asked for; 0: what the program is first
    u64 std_in = 0, std_out = 0, std_err = 0, console = 0;
    std::vector<SpecHandle> handles;
    // Set for a child: the parent's console state, so both agree on the screen.
    bool child = false;
    u64 parent_pid = 0;
    u64 token = 0;  // token_state()
    u64 protection = 0;  // PS_PROTECTION: what the service manager started it as. Services ask; nothing is kept from others.
    int cursor_x = -1, cursor_y = -1;
    u16 attr = 7;
    u32 in_cp = 0, out_cp = 0, in_mode = 0, out_mode = 0;
    std::u16string con_title;
    u32 console_flags = 0;  // of the parameters: how kernelbase is to use the console, that of a pseudoconsole above all
    bool console_windows = false;  // consoles are windows here (g_config.console_windows)
    ConsoleState console_state() const { return {cursor_x, cursor_y, attr, in_cp, out_cp, in_mode, out_mode, con_title}; }
};

std::string encode_handle(const SpecHandle& h);
bool decode_handle(const std::string& data, size_t& at, SpecHandle& h);
// Data and descriptors over a Unix socket.
bool send_fds(int sock, const void* data, size_t len, const std::vector<int>& fds);
ssize_t recv_fds(int sock, void* data, size_t len, std::vector<int>& fds);
std::string encode_spec(const BootSpec& s);
bool decode_spec(const std::string& data, BootSpec& s);

// Starts the zygote, which starts the session's processes: once, by the one that makes the session, before the
// seccomp filter and before any thread.
void zygote_start();
// kernel_args are the options every child kernel gets (root, log, verbosity...).
void spawn_init(const std::vector<std::string>& kernel_args);

// Starts a child kernel. fds: its stdin, stdout, stderr, its end of the control
// socket, then the inherited descriptors. Returns the host pid, or -1.
int spawn_child(const std::vector<int>& fds);
// Starts the process with the Vulkan driver, with these as its descriptors 0, 1 and 2.
bool gpu_available();
bool gpu_tried();  // the app, or the Mac's program, has made sure that it works before it started this
int spawn_gpu(const std::vector<int>& fds);
// Runs pntgpu --info, which asks the Vulkan driver what the phone's GPU is and writes it to
// descriptor 1 before ending. `fds` are its descriptors 0, 1 and 2.
int spawn_gpu_info(const std::vector<int>& fds);
// Starts the program with the host's Vulkan (pntvk), for a Windows program that draws with Vulkan itself.
bool vulkan_available();
bool vulkan_offered();  // whether programs are told of it: not with POCKETNT_VULKAN=0
int spawn_vulkan(const std::vector<int>& fds);

// ---- in a child ----

// Reads the BootSpec from the control socket (fd 3). False if this is not a child.
bool child_read_spec(BootSpec& s);
bool is_child();
void child_report_ready(u64 peb, u64 params, u64 tid);
void child_wait_resume();
void child_report_exit(u32 status);

// Calls into another process's kernel (ke.hpp).
enum class RpcOp : u32 {
    Allocate = 1, Free, Protect, Query, CloseHandle,
    TakeHandle,  // (handle, options): describes one of its handles
    GiveHandle,  // an object: puts it in its table
    ConsoleReference,  // its console, for a process that attaches to it
    ConsoleControl,    // (event): runs its console control handlers
    MapView,           // a section, (base, offset, size, type, prot, zero_bits)
    UnmapView,         // (address, keep the placeholder)
};

// Descriptor numbers in a child: 0-2 the terminal, then these, then the inherited ones.
constexpr int kChildCtlFd = 3, kChildFirstInheritedFd = 4;

// Control messages.
struct ReadyMsg {
    u32 magic = 0x59444552;  // "REDY"
    u32 pad = 0;
    u64 peb = 0, params = 0, tid = 0;
};
struct ExitMsg {
    u32 magic = 0x54495845;  // "EXIT"
    u32 status = 0;
    int32_t cursor_x = -1, cursor_y = -1;
};

// A process' priority class: 1 idle, 5 below normal, 2 normal (nt/process.cpp).
u8 priority_class(int host_pid);
void set_priority_class(int host_pid, u8 cls);

}  // namespace pn
