// The camera device. A handle talks to the session's shared camera memory (driver/common/camera.hpp),
// which the Android Camera2 daemon (driver/camera_host) fills with NV12 frames. The session host
// launches the daemon on demand when a program first enumerates or opens a camera.
#include "camera.hpp"

#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstring>

#include "../../../driver/common/camera.hpp"
#include "../log.hpp"
#include "../win32k/session.hpp"
#include "../win32k/window.hpp"

namespace pn {
namespace {

using camera::ClientSlot, camera::FrameHeader, camera::FrameSlot, camera::Shared;

Shared* shared() {
    static Shared* s = [] {
        void* p = mmap(nullptr, camera::kSize, PROT_READ | PROT_WRITE, MAP_SHARED, win32k::kCameraFd, 0);
        return p == MAP_FAILED ? nullptr : static_cast<Shared*>(p);
    }();
    return s;
}

long futex(std::atomic<u32>& w, int op, u32 val, const timespec* ts = nullptr) {
    return syscall(SYS_futex, reinterpret_cast<u32*>(&w), op, val, ts, nullptr, 0);
}

void wake_daemon(Shared* all) {
    all->wake.fetch_add(1, std::memory_order_release);
    futex(all->wake, FUTEX_WAKE, 1);
    if (!all->alive.load(std::memory_order_acquire) && !all->wanted.exchange(1))
        win32k::display().ev.notify_all();
}

struct Open {
    int slot = -1;
    ~Open() {
        if (slot < 0) return;
        Shared* all = shared();
        if (!all) return;
        ClientSlot& c = all->clients[slot];
        c.running.store(0, std::memory_order_release);
        c.pid.store(0, std::memory_order_release);
        wake_daemon(all);
    }
};

int take_slot(Shared* all) {
    const u32 me = static_cast<u32>(getpid());
    for (u32 i = 0; i < camera::kMaxClients; ++i) {
        ClientSlot& c = all->clients[i];
        u32 nobody = 0;
        if (!c.pid.compare_exchange_strong(nobody, me)) continue;
        c.running.store(0, std::memory_order_release);
        c.cam.store(0, std::memory_order_relaxed);
        c.width.store(camera::kDefaultWidth, std::memory_order_relaxed);
        c.height.store(camera::kDefaultHeight, std::memory_order_relaxed);
        c.fps.store(camera::kDefaultFps, std::memory_order_relaxed);
        return static_cast<int>(i);
    }
    return -1;
}

bool read_latest_frame(Shared* all, u64 after_seq, u64 out, u32 out_len, u64& info) {
    if (out_len < sizeof(FrameHeader)) return false;
    const u64 latest = all->frame_seq.load(std::memory_order_acquire);
    if (latest == 0 || latest <= after_seq) {
        FrameHeader empty{};
        std::memcpy(gp<void>(out), &empty, sizeof empty);
        info = sizeof empty;
        return true;
    }

    // Try newest slot first, falling back briefly if the writer is overwriting it.
    for (u32 attempt = 0; attempt < 3; ++attempt) {
        const u64 want = all->frame_seq.load(std::memory_order_acquire);
        if (want == 0 || want <= after_seq) break;
        FrameSlot* fs = camera::slot(all, static_cast<u32>(want));
        const u64 seq1 = fs->seq.load(std::memory_order_acquire);
        if (seq1 == 0 || seq1 <= after_seq) continue;

        FrameHeader h{};
        h.seq = seq1;
        h.timestamp_ns = fs->timestamp_ns.load(std::memory_order_relaxed);
        h.width = fs->width.load(std::memory_order_relaxed);
        h.height = fs->height.load(std::memory_order_relaxed);
        h.stride = fs->stride.load(std::memory_order_relaxed);
        h.format = fs->format.load(std::memory_order_relaxed);
        h.bytes = fs->bytes.load(std::memory_order_relaxed);
        h.cam_index = fs->cam_index.load(std::memory_order_relaxed);

        if (h.bytes > camera::kMaxFrameBytes || out_len < sizeof(FrameHeader) + h.bytes) {
            // Return header only so caller knows required dimensions/size.
            std::memcpy(gp<void>(out), &h, sizeof h);
            info = sizeof h;
            return false;
        }
        std::memcpy(gp<u8>(out) + sizeof(FrameHeader), fs->data, h.bytes);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (fs->seq.load(std::memory_order_acquire) == seq1) {
            std::memcpy(gp<void>(out), &h, sizeof h);
            info = sizeof(FrameHeader) + h.bytes;
            return true;
        }
    }
    FrameHeader empty{};
    std::memcpy(gp<void>(out), &empty, sizeof empty);
    info = sizeof empty;
    return true;
}

}  // namespace

void camera_open(File& f) {
    f.state = std::make_shared<Open>();
    PN_INFO("[camera] device opened");
}

NTSTATUS camera_ioctl(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info) {
    Shared* all = shared();
    auto* open = static_cast<Open*>(f.state.get());
    if (!all || !open) return st::OBJECT_NAME_NOT_FOUND;

    camera::Request r{};
    if (in && in_len) std::memcpy(&r, gp<void>(in), std::min<u32>(in_len, sizeof r));

    switch (code) {
        case camera::kEnum: {
            if (!out || out_len < sizeof(camera::EnumResult)) return st::BUFFER_TOO_SMALL;
            if (!all->alive.load(std::memory_order_acquire)) {
                wake_daemon(all);
                // Wait briefly on first enumeration so Camera2 populates the list.
                const u64 deadline = win32k::now_ms() + 3000;
                while (!all->enum_ready.load(std::memory_order_acquire) && win32k::now_ms() < deadline) {
                    const u32 seen = all->tick.load(std::memory_order_acquire);
                    timespec ts{0, 50'000'000};
                    futex(all->tick, FUTEX_WAIT, seen, &ts);
                }
            }
            camera::EnumResult res{};
            res.count = std::min<u32>(all->count.load(std::memory_order_acquire), camera::kMaxCameras);
            res.alive = all->alive.load(std::memory_order_acquire);
            res.enum_ready = all->enum_ready.load(std::memory_order_acquire);
            res.perm_needed = all->perm_needed.load(std::memory_order_acquire);
            res.last_error = all->last_error.load(std::memory_order_acquire);
            for (u32 i = 0; i < res.count; ++i) res.cameras[i] = all->cameras[i];
            std::memcpy(gp<void>(out), &res, sizeof res);
            info = sizeof res;
            PN_INFO("[camera] enum -> count=%u alive=%u ready=%u perm=%u err=%u", res.count, res.alive, res.enum_ready, res.perm_needed, res.last_error);
            return st::SUCCESS;
        }
        case camera::kOpen: {
            if (open->slot < 0) {
                open->slot = take_slot(all);
                if (open->slot < 0) return st::NO_MEMORY;
            }
            const u32 w = r.width ? std::min<u32>(r.width, camera::kMaxWidth) : camera::kDefaultWidth;
            const u32 h = r.height ? std::min<u32>(r.height, camera::kMaxHeight) : camera::kDefaultHeight;
            const u32 fps = r.fps ? std::clamp<u32>(r.fps, 10, 30) : camera::kDefaultFps;
            ClientSlot& c = all->clients[open->slot];
            c.cam.store(r.cam, std::memory_order_relaxed);
            c.width.store(w, std::memory_order_relaxed);
            c.height.store(h, std::memory_order_relaxed);
            c.fps.store(fps, std::memory_order_relaxed);
            c.running.store(1, std::memory_order_release);

            all->active_cam.store(r.cam, std::memory_order_relaxed);
            all->req_width.store(w, std::memory_order_relaxed);
            all->req_height.store(h, std::memory_order_relaxed);
            all->req_fps.store(fps, std::memory_order_relaxed);
            all->running.store(1, std::memory_order_release);
            // Signal permission prompt request up front if needed.
            wake_daemon(all);
            win32k::display().ev.notify_all();
            PN_INFO("[camera] open cam=%u %ux%u@%u (slot=%d)", r.cam, w, h, fps, open->slot);
            info = 0;
            return st::SUCCESS;
        }
        case camera::kStop: {
            if (open->slot >= 0) {
                all->clients[open->slot].running.store(0, std::memory_order_release);
                wake_daemon(all);
            }
            info = 0;
            return st::SUCCESS;
        }
        case camera::kWaitFrame: {
            const u32 seen = all->tick.load(std::memory_order_acquire);
            if (all->frame_seq.load(std::memory_order_acquire) <= r.after_seq) {
                timespec ts{0, 100'000'000};
                futex(all->tick, FUTEX_WAIT, seen, &ts);
            }
            [[fallthrough]];
        }
        case camera::kReadFrame: {
            if (!out || out_len < sizeof(FrameHeader)) return st::BUFFER_TOO_SMALL;
            if (!read_latest_frame(all, r.after_seq, out, out_len, info))
                return st::BUFFER_TOO_SMALL;
            if (info > sizeof(FrameHeader) && r.after_seq == 0)
                PN_INFO("[camera] delivered first frame (%llu bytes)", (unsigned long long)info);
            return st::SUCCESS;
        }
        case camera::kStatus: {
            if (!out || out_len < sizeof(camera::Status)) return st::BUFFER_TOO_SMALL;
            camera::Status st_out{};
            st_out.frame_seq = all->frame_seq.load(std::memory_order_acquire);
            st_out.alive = all->alive.load(std::memory_order_acquire);
            st_out.running = all->running.load(std::memory_order_acquire);
            st_out.active_cam = all->active_cam.load(std::memory_order_relaxed);
            st_out.width = all->req_width.load(std::memory_order_relaxed);
            st_out.height = all->req_height.load(std::memory_order_relaxed);
            st_out.fps = all->req_fps.load(std::memory_order_relaxed);
            st_out.perm_needed = all->perm_needed.load(std::memory_order_acquire);
            st_out.last_error = all->last_error.load(std::memory_order_acquire);
            std::memcpy(gp<void>(out), &st_out, sizeof st_out);
            info = sizeof st_out;
            return st::SUCCESS;
        }
    }
    return st::INVALID_DEVICE_REQUEST;
}

u32 camera_count() {
    Shared* all = shared();
    if (!all || !all->enum_ready.load(std::memory_order_acquire)) return 0;
    return std::min<u32>(all->count.load(std::memory_order_acquire), camera::kMaxCameras);
}

std::u16string camera_name(u32 index) {
    Shared* all = shared();
    if (!all || index >= camera_count()) return {};
    return widen(all->cameras[index].name);
}

std::u16string camera_id(u32 index) {
    return u"ROOT\\CAMERA\\" + widen(std::to_string(index));
}

std::u16string camera_interface_path(u32 index, const std::u16string& category) {
    return u"\\\\?\\ROOT#CAMERA#" + widen(std::to_string(index)) + u"#" + category;
}

}  // namespace pn
