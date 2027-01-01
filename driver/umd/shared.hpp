// What the drivers for Direct3D 10 to 12 (main.cpp) and Direct3D 9 (d3d9.cpp) have in common.
#pragma once
#include <string.h>

#include <vector>

#include "client.hpp"

using namespace gpu;

enum Table { Images, Buffers, Views, Shaders, Layouts, Blends, Depths, Rasters, Samplers, Queries, Contexts };

struct FormatInfo {
    u8 bytes, block;
};
inline FormatInfo format_info(u32 f) {
    static constexpr u8 k[] = {0, 16, 16, 16, 16, 12, 12, 12, 12, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
                               4, 4, 4, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 4, 4, 4};
    if (f < sizeof k) return {k[f], 1};
    if (f >= 70 && f <= 84) return {u8(f <= 72 || (f >= 79 && f <= 81) ? 8 : 16), 4};
    if (f >= 94 && f <= 99) return {16, 4};
    return {u8(f == 85 || f == 86 || f == 115 ? 2 : 4), 1};
}
inline u32 max_u(u32 a, u32 b) { return a > b ? a : b; }
inline u32 min_u(u32 a, u32 b) { return a < b ? a : b; }


struct Surface {  // of a resource that is shown: a copy the kernel can read
    Slice memory;
    UINT allocation = 0;
    u32 pitch = 0;
    u32 serial = 0;  // the submission that has the frame written there
    gpu::DirectFrame* direct = nullptr;  // behind the memory
};

inline void copy_rows(u8* to, u32 to_row, u32 to_slice, const u8* from, u32 from_row, u32 from_slice, u32 bytes, u32 rows, u32 slices) {
    for (u32 z = 0; z < slices; ++z, to += to_slice, from += from_slice) {
        if (to_row == from_row && bytes == to_row) {
            memcpy(to, from, size_t(bytes) * rows);
            continue;
        }
        for (u32 y = 0; y < rows; ++y) memcpy(to + size_t(y) * to_row, from + size_t(y) * from_row, bytes);
    }
}

struct AllocationInfo { UINT handle; const void* memory; void* data; UINT size, source, flags; };
struct AllocateArgs { const void* data; UINT size; HANDLE resource; UINT kernel_resource, count; AllocationInfo* infos; };
// Images that several devices use: how many do, and which of those that had this number it is. One that no device uses is
// kept for as long as the kernel knows its allocation: a handle to it can still be opened. Under the client's lock.
struct Shares {
    struct One { u32 image, colors, serial, users, allocation; };
    std::vector<One> all;
    u32 serial = 0;
    u32 add(u32 image, u32 colors = 0) {
        all.push_back({image, colors, ++serial, 1, 0});
        return serial;
    }
    One* find(u32 image) {
        for (auto& o : all)
            if (o.image == image) return &o;
        return nullptr;
    }
    bool open(u32 image, u32 which) {
        One* o = find(image);
        if (!o || o->serial != which) return false;
        ++o->users;
        return true;
    }
    template <typename U>  // the lock, with a device's commands
    void sweep(U& u) {
        for (size_t i = 0; i < all.size();)
            if (One o = all[i]; !o.users && !(o.allocation && u.c.known(o.allocation))) {
                u.object(Op::DestroyImage, o.image);
                u.c.free_id(Images, o.image);
                if (o.colors) u.object(Op::DestroyImage, o.colors), u.c.free_id(Images, o.colors);
                all.erase(all.begin() + long(i));
            } else {
                ++i;
            }
    }
};
inline Shares g_shares;
struct SharedTexture {
    UINT what[8];
    UINT process, image, colors, serial, dimension, depth, mips, layers, samples, bind;
};
struct OpenedAllocation { UINT handle; const SharedTexture* data; UINT size; };  // D3DDDI_OPENALLOCATIONINFO, and how its successor begins

inline LONGLONG ticks() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
inline int microseconds_since(LONGLONG then) {  // a second at the most
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    const LONGLONG us = (ticks() - then) * 1000000 / f.QuadPart;
    return us < 1000000 ? int(us) : 1000000;
}

// When a device's next frame may begin.
struct Pace {
    UINT kept;      // how long the last present kept the program once its frame was sent, in microseconds
    int spare[4];   // of the last frames: how much longer it could have, before the GPU had to wait for the next frame
    UINT presents;

    void before(Client& c) {
        const LONGLONG came = ticks();
        const u32 ago = c.shown();
        // The program came that long before the GPU was free, or after it. With the time the last present kept it, that is how long a
        // present can keep the program without the GPU waiting for the next frame.
        spare[presents++ % 4] = int(kept) + (ago ? -int(min_u(ago, 1000000)) : microseconds_since(came));
    }
    // A program that is faster than the GPU would record its next frame at once and then wait above to send it: no more frames a
    // second, and each one a frame older when it is seen. So it is kept here for as long as it would wait there, by the least of
    // the last four frames, less an eighth and a millisecond as frames differ: its next frame is recorded as late as the GPU
    // allows, with the newest input. A program that is slower than the GPU is not kept.
    void after(Client& c, LONGLONG sent) {
        int keep = spare[0];
        for (int s : spare) keep = s < keep ? s : keep;
        keep -= keep / 8 + 1000 + microseconds_since(sent);
        if (keep > 0) c.shown(u32(keep));
        kept = UINT(microseconds_since(sent));
    }
};
