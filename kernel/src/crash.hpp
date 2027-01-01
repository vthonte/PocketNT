// Why a program ended: for each that ends by a mistake, a few lines that say which one it was, what happened and where, by the names of
// its libraries. They go to the log, and to a file of their own (POCKETNT_CRASHES) that neither the log's limit nor the next start takes
// away, since most people send a log only after they have started Windows again.
#pragma once
#include <ucontext.h>

#include <string>

#include "nt.hpp"

namespace pn {

struct Process;
namespace ke { struct Cell; }

// What the processor has raised in a program's code. The program may go on, or hand itself to a program that ends it, as Chrome does: so
// this is only kept, where the others can read it, too.
void crash_seen(ucontext_t* uc, const ExceptionRecord& rec);
// This process ends now, because of `how`, with this status. rec: the exception that nobody handled, if it was one.
void crash_ends(ucontext_t* uc, const char* how, u32 status, const ExceptionRecord* rec = nullptr);
// This process ends another one with an error for its status.
void crash_ended(const Process& p, u32 status);
// A process is gone without a word. ke's lock is held.
void crash_vanished(const ke::Cell& c);
// This kernel made a mistake, and the process ends.
void crash_kernel(const char* what);
void crash_ready();  // before the program runs: its name is known
// What a fast fail's code means.
std::string crash_fast_fail(u64 code);
// Writes into the log how memory goes down and who has it. Does not return.
[[noreturn]] void watch_memory();

}  // namespace pn
