#pragma once
#include <vector>

#include "../../../driver/common/protocol.hpp"
#include "../nt.hpp"

namespace pn::win32k {

// Per-process GPU memory and engine running time tracked across the session for PCW counters.
struct GpuProcessStats {
    u32 pid = 0;
    u32 pad = 0;
    u64 dedicated_bytes = 0;
    u64 shared_bytes = 0;
    u64 committed_bytes = 0;
    u64 engine_100ns[3] = {};  // 0: 3D, 1: Copy, 2: Compute
};

// What the driver for the phone's GPU (driver/umd) asks of the kernel.
NTSTATUS gpu_escape(::gpu::Escape& e);
bool gpu_remote_info(::gpu::DeviceInfo& info);  // asks the computer around this Linux (macos/)
// The number of what was submitted last, whether the GPU has finished a submission (or is gone), and a wait for that.
u32 gpu_submitted();
bool gpu_done(u32 serial);
bool gpu_lost();  // the Vulkan process has ended: what it was drawing is not whole
void gpu_wait(u32 serial);

struct DirectSwapWire {
    u32 swap_id = 0;
    u32 width = 0;
    u32 height = 0;
    u32 count = 0;
    u64 hwnd = 0;
};

bool gpu_direct_supported();
bool gpu_direct_take_frame(u64 memory, u32 bytes, u32 mips, ::gpu::DirectFrame& f);  // whether what is presented went there directly
bool gpu_direct_read(const ::gpu::DirectFrame& f);  // waits for a copy in memory
u32 gpu_direct_ensure(u32 width, u32 height, u64 hwnd);
void gpu_direct_disable(u32 width, u32 height, u64 hwnd);
bool gpu_direct_turn(u64 hwnd);  // one window at a time has its frames shown that way

bool gpu_enabled();
u32 gpu_luid_low();
u32 gpu_luid_high();
void gpu_stats_add_memory(u32 pid, u64 dedicated, u64 shared, u64 committed);
void gpu_stats_sub_memory(u32 pid, u64 dedicated, u64 shared, u64 committed);
void gpu_stats_add_time(u32 pid, u32 engine, u64 time_100ns);
void gpu_stats_process_gone(u32 pid);
std::vector<GpuProcessStats> gpu_stats_snapshot();

}  // namespace pn::win32k
