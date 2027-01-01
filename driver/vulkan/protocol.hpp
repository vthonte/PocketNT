// What the Windows side of the Vulkan driver (guest.cpp), the kernel (kernel/src/win32k/vulkan.cpp) and the program with the host's
// Vulkan (host.cpp) agree on.
//
// The two sides share memory with a page of its state and a number of channels. A thread takes a channel, writes a call into it, and
// waits for the answer in the same place: so several threads make calls at the same time, and one that compiles a shader for a second
// does not hold up the others. The commands of a command buffer are kept on the Windows side until it is complete.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace pntvk {

using u8 = uint8_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i32 = int32_t;

constexpr u32 kProtocolVersion = 2;
constexpr int kSocketFd = 3, kMemoryFd = 4;  // what the host's program gets from the kernel; 0 to 2 are the usual ones
constexpr u32 kHeaderBytes = 4096;
constexpr u32 kChannels = 16, kChannelBytes = 1u << 20;
constexpr u32 kSharedBytes = kHeaderBytes + kChannels * kChannelBytes;
constexpr u64 kMaxMapBytes = 8ull << 30;

struct Header {
    volatile u32 lost;   // the host's program has ended, or does not answer
    volatile u32 ready;  // it can be asked
    u32 version;
    u32 reserved;
};

struct Channel {
    volatile u32 asked;     // counts what the Windows side has sent, and
    volatile u32 answered;  // what the host has answered
    volatile u32 host_sleeps, guest_sleeps;  // in the kernel, until one of the above changes
    u32 size;               // of what is in `data`; kNext: the rest of an answer is asked for
    u32 more;               // it does not end there
    u32 pad[10];
    u8 data[kChannelBytes - 64];
};
static_assert(sizeof(Channel) == kChannelBytes);
constexpr u32 kNext = ~0u;

// D3DKMTEscape's data.
struct Escape {
    static constexpr u32 kMagic = 0x4B564E50;  // "PNVK"
    enum : u32 {
        Connect = 1,  // p: where the shared memory is
        Map = 2,      // a: the number that the host gave to memory of p bytes. p: where it is
        Wake = 3,     // a: which channel's `asked`
        Wait = 4,     // a: a channel, b: until its `answered` is not this, p: milliseconds
        Present = 5,  // p: a PresentWindow
    };
    u32 magic = kMagic;
    u32 op = 0;
    u32 a = 0;
    u32 b = 0;
    u64 p = 0;
};
static_assert(sizeof(Escape) == 24);

struct PresentWindow {
    u64 hwnd;
    u64 pixels;
    u32 width, height, pitch;
    u32 rgba;  // red comes first in memory, not blue
};
static_assert(sizeof(PresentWindow) == 32);

// The kernel asks the host for the descriptor of memory; the answer has its number, or 0 and no descriptor.
struct MapRequest {
    u64 size;
    u32 id;
    u32 reserved;
};

// What the host says of memory that a program maps.
struct MapReply {
    u64 size;
    u32 id;      // for Escape::Map; 0: it cannot be mapped
    u32 flush;   // the host wants to know of what is written there, and of what is to be read
};

}  // namespace pntvk
