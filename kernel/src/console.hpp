#pragma once
// The console driver (\Device\ConDrv) and a built-in console host.
//
// kernelbase talks to its console through condrv file objects: a reference to the
// console, a connection, and input/output handles; every console API arrives as an
// IOCTL_CONDRV_ISSUE_USER_IO. We serve them directly, rendering to the host terminal
// (UTF-8, VT sequences) and reading the host terminal for input.
#include "file.hpp"

namespace pn {

enum class ConKind : u8 { None, Reference, Connect, Input, Output, Server, CurrentIn, CurrentOut };

// What a child process takes over from its parent's console.
struct ConsoleState {
    int cx = -1, cy = -1;  // cursor
    u16 attr = 7;
    u32 in_cp = 0, out_cp = 0, in_mode = 0, out_mode = 0;
    std::u16string title;
};

// True when the host terminal should be presented as a Windows console.
bool console_enabled();
void console_off();  // a child of a pseudoconsole: the terminal is not its console
void console_init(bool force, const ConsoleState* inherited = nullptr);
// A console nobody sees, for console programs without a terminal: its screen and input exist, but the
// standard handles stay the files and pipes they are.
void console_init_hidden(const ConsoleState* inherited);
// Starts the thread that passes on Ctrl+C, where there is one. It starts Windows threads, so it has to come after trap_init().
void console_watch();
ConsoleState console_state();
// The cursor moved while another process drew on the shared terminal.
void console_set_cursor(int x, int y);
// Restores the terminal. Called on process exit.
void console_shutdown();
bool console_forced();  // console handles even for std handles that are not terminals
std::shared_ptr<File> console_file(ConKind kind);

bool is_console_path(const std::u16string& upcased_path);
NTSTATUS console_open(const std::u16string& path, u32 access, u32 options, std::shared_ptr<File>& out);
NTSTATUS console_ioctl(Call& c, File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info);
NTSTATUS console_read(Call& c, File& f, u64 buf, u32 len, u64& done);
NTSTATUS console_write(Call& c, File& f, u64 buf, u32 len, u64& done);

}  // namespace pn
