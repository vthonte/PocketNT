// The process that has Android's Camera2 NDK. The kernel starts it when a Windows program
// enumerates or opens a camera (kernel/src/win32k/host.cpp), with the session's camera
// shared memory as descriptor 3; when nothing has run for a while it exits by itself.
//
// Frames are acquired from Camera2 as AIMAGE_FORMAT_YUV_420_888, converted to tightly-packed
// NV12 in the session's triple buffer, and waiters are woken via futex.
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <camera/NdkCameraCaptureSession.h>
#include <camera/NdkCameraDevice.h>
#include <camera/NdkCameraError.h>
#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraMetadata.h>
#include <camera/NdkCameraMetadataTags.h>
#include <dlfcn.h>
#include <errno.h>
#include <linux/futex.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "../common/camera.hpp"

using namespace camera;

namespace {

#define CAM_LOG(...) __android_log_print(ANDROID_LOG_INFO, "PocketNT-Cam", __VA_ARGS__)

Shared* g_shared = nullptr;
std::atomic<bool> g_session_failed{false};
std::atomic<bool> g_device_disconnected{false};

long futex(std::atomic<uint32_t>& w, int op, uint32_t val, const timespec* ts = nullptr) {
    return syscall(SYS_futex, reinterpret_cast<uint32_t*>(&w), op, val, ts, nullptr, 0);
}

uint64_t now_ns() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec);
}

void notify_tick() {
    g_shared->tick.fetch_add(1, std::memory_order_release);
    futex(g_shared->tick, FUTEX_WAKE, 0x7FFFFFFF);
}

void notify_wake() {
    g_shared->wake.fetch_add(1, std::memory_order_release);
    futex(g_shared->wake, FUTEX_WAKE, 1);
}

// Standalone native processes do not inherit Zygote's Binder thread pool; without starting
// libbinder's ProcessState thread pool, Camera2/BufferQueue callbacks never arrive.
void start_binder_thread_pool() {
    void* lib = dlopen("libbinder.so", RTLD_NOW);
    if (!lib) {
        CAM_LOG("dlopen libbinder.so failed: %s", dlerror());
        return;
    }
    struct NonTrivialSp {
        void* ptr;
        ~NonTrivialSp() {}
    };
    auto self_fn = reinterpret_cast<NonTrivialSp (*)()>(dlsym(lib, "_ZN7android12ProcessState4selfEv"));
    auto start_fn = reinterpret_cast<void (*)(void*)>(dlsym(lib, "_ZN7android12ProcessState15startThreadPoolEv"));
    if (!self_fn || !start_fn) {
        CAM_LOG("ProcessState symbols not found");
        return;
    }
    NonTrivialSp ps = self_fn();
    if (ps.ptr) {
        start_fn(ps.ptr);
        CAM_LOG("libbinder thread pool started");
    }
}

struct CameraMeta {
    std::string id;
    Info info{};
    std::vector<std::pair<uint32_t, uint32_t>> sizes;
};

std::pair<uint32_t, uint32_t> pick_size(const std::vector<std::pair<uint32_t, uint32_t>>& sizes,
                                        uint32_t want_w, uint32_t want_h) {
    if (sizes.empty()) return {kDefaultWidth, kDefaultHeight};
    if (!want_w || !want_h) {
        want_w = kDefaultWidth;
        want_h = kDefaultHeight;
    }
    std::pair<uint32_t, uint32_t> best = sizes[0];
    int64_t best_score = INT64_MAX;
    for (const auto& s : sizes) {
        if (s.first == want_w && s.second == want_h) return s;
        int64_t dw = int64_t(s.first) - int64_t(want_w);
        int64_t dh = int64_t(s.second) - int64_t(want_h);
        int64_t score = dw * dw + dh * dh;
        if (score < best_score) {
            best_score = score;
            best = s;
        }
    }
    return best;
}

std::vector<CameraMeta> discover_cameras(ACameraManager* mgr) {
    std::vector<CameraMeta> out;
    ACameraIdList* list = nullptr;
    if (ACameraManager_getCameraIdList(mgr, &list) != ACAMERA_OK || !list) return out;
    for (int i = 0; i < list->numCameras && out.size() < kMaxCameras; ++i) {
        const char* id = list->cameraIds[i];
        ACameraMetadata* meta = nullptr;
        if (ACameraManager_getCameraCharacteristics(mgr, id, &meta) != ACAMERA_OK || !meta) continue;

        CameraMeta cm{};
        cm.id = id;
        snprintf(cm.info.id, sizeof cm.info.id, "%s", id);
        cm.info.facing = kFacingBack;
        cm.info.orientation = 0;
        cm.info.fps = kDefaultFps;

        ACameraMetadata_const_entry entry{};
        if (ACameraMetadata_getConstEntry(meta, ACAMERA_LENS_FACING, &entry) == ACAMERA_OK && entry.count > 0) {
            switch (entry.data.u8[0]) {
                case ACAMERA_LENS_FACING_FRONT: cm.info.facing = kFacingFront; break;
                case ACAMERA_LENS_FACING_EXTERNAL: cm.info.facing = kFacingExternal; break;
                default: cm.info.facing = kFacingBack; break;
            }
        }
        if (ACameraMetadata_getConstEntry(meta, ACAMERA_SENSOR_ORIENTATION, &entry) == ACAMERA_OK && entry.count > 0) {
            cm.info.orientation = static_cast<uint32_t>(std::max(0, entry.data.i32[0]));
        }
        if (ACameraMetadata_getConstEntry(meta, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &entry) == ACAMERA_OK) {
            for (uint32_t j = 0; j + 3 < entry.count; j += 4) {
                int32_t fmt = entry.data.i32[j];
                int32_t w = entry.data.i32[j + 1];
                int32_t h = entry.data.i32[j + 2];
                int32_t is_input = entry.data.i32[j + 3];
                if (is_input != 0 || fmt != AIMAGE_FORMAT_YUV_420_888) continue;
                if (w < 160 || h < 120 || static_cast<uint32_t>(w) > kMaxWidth || static_cast<uint32_t>(h) > kMaxHeight) continue;
                if ((w & 1) || (h & 1)) continue;
                cm.sizes.push_back({static_cast<uint32_t>(w), static_cast<uint32_t>(h)});
            }
        }
        ACameraMetadata_free(meta);

        // Deduplicate sizes while keeping order predictable.
        std::sort(cm.sizes.begin(), cm.sizes.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first < b.first : a.second < b.second;
        });
        cm.sizes.erase(std::unique(cm.sizes.begin(), cm.sizes.end()), cm.sizes.end());

        const auto chosen = pick_size(cm.sizes, kDefaultWidth, kDefaultHeight);
        cm.info.width = chosen.first;
        cm.info.height = chosen.second;

        const char* label = cm.info.facing == kFacingFront ? "Front Camera (Android)"
                          : cm.info.facing == kFacingExternal ? "External Camera (Android)"
                          : "Back Camera (Android)";
        snprintf(cm.info.name, sizeof cm.info.name, "%s", label);
        out.push_back(std::move(cm));
    }
    ACameraManager_deleteCameraIdList(list);

    // Put back camera first, front camera second, matching common webcam defaults.
    std::stable_sort(out.begin(), out.end(), [](const CameraMeta& a, const CameraMeta& b) {
        return a.info.facing < b.info.facing;
    });
    // Disambiguate names if multiple lenses share the same facing (e.g. ultrawide/telephoto).
    int facing_counts[3] = {};
    int facing_seen[3] = {};
    for (const auto& cm : out)
        if (cm.info.facing < 3) ++facing_counts[cm.info.facing];
    for (auto& cm : out) {
        if (cm.info.facing >= 3 || facing_counts[cm.info.facing] <= 1) continue;
        int n = ++facing_seen[cm.info.facing];
        if (n == 1) continue;
        const char* base = cm.info.facing == kFacingFront ? "Front Camera %d (Android)"
                         : cm.info.facing == kFacingExternal ? "External Camera %d (Android)"
                         : "Back Camera %d (Android)";
        snprintf(cm.info.name, sizeof cm.info.name, base, n);
    }
    return out;
}

void write_nv12_from_image(AImage* img, uint32_t cam_index) {
    int32_t w = 0, h = 0;
    if (AImage_getWidth(img, &w) != AMEDIA_OK || AImage_getHeight(img, &h) != AMEDIA_OK) return;
    w &= ~1;
    h &= ~1;
    if (w <= 0 || h <= 0) return;
    uint32_t uw = static_cast<uint32_t>(w), uh = static_cast<uint32_t>(h);
    if (uw > kMaxWidth || uh > kMaxHeight) return;
    uint32_t total = uw * uh * 3 / 2;
    if (total > kMaxFrameBytes) return;

    uint8_t *y_data = nullptr, *u_data = nullptr, *v_data = nullptr;
    int y_len = 0, u_len = 0, v_len = 0;
    int y_stride = 0, u_stride = 0, v_stride = 0;
    int y_pstride = 1, u_pstride = 1, v_pstride = 1;
    if (AImage_getPlaneData(img, 0, &y_data, &y_len) != AMEDIA_OK ||
        AImage_getPlaneData(img, 1, &u_data, &u_len) != AMEDIA_OK ||
        AImage_getPlaneData(img, 2, &v_data, &v_len) != AMEDIA_OK) return;
    AImage_getPlaneRowStride(img, 0, &y_stride);
    AImage_getPlaneRowStride(img, 1, &u_stride);
    AImage_getPlaneRowStride(img, 2, &v_stride);
    AImage_getPlanePixelStride(img, 0, &y_pstride);
    AImage_getPlanePixelStride(img, 1, &u_pstride);
    AImage_getPlanePixelStride(img, 2, &v_pstride);
    if (!y_data || !u_data || !v_data || y_stride <= 0 || u_stride <= 0 || v_stride <= 0 ||
        y_pstride <= 0 || u_pstride <= 0 || v_pstride <= 0) return;

    int64_t ts = 0;
    if (AImage_getTimestamp(img, &ts) != AMEDIA_OK || ts <= 0) ts = static_cast<int64_t>(now_ns());

    uint64_t next_seq = g_shared->frame_seq.load(std::memory_order_relaxed) + 1;
    FrameSlot* dst = slot(g_shared, static_cast<uint32_t>(next_seq));
    // Mark slot as in-progress while copying.
    dst->seq.store(0, std::memory_order_release);

    uint8_t* out_y = dst->data;
    for (uint32_t r = 0; r < uh; ++r) {
        const uint8_t* src_row = y_data + size_t(r) * size_t(y_stride);
        if (y_pstride == 1) {
            memcpy(out_y + size_t(r) * uw, src_row, uw);
        } else {
            uint8_t* dst_row = out_y + size_t(r) * uw;
            for (uint32_t c = 0; c < uw; ++c) dst_row[c] = src_row[size_t(c) * size_t(y_pstride)];
        }
    }

    uint8_t* out_uv = dst->data + size_t(uw) * size_t(uh);
    uint32_t half_h = uh / 2;
    uint32_t half_w = uw / 2;
    for (uint32_t r = 0; r < half_h; ++r) {
        const uint8_t* su = u_data + size_t(r) * size_t(u_stride);
        const uint8_t* sv = v_data + size_t(r) * size_t(v_stride);
        uint8_t* duv = out_uv + size_t(r) * uw;
        for (uint32_t c = 0; c < half_w; ++c) {
            duv[c * 2] = su[size_t(c) * size_t(u_pstride)];
            duv[c * 2 + 1] = sv[size_t(c) * size_t(v_pstride)];
        }
    }

    dst->timestamp_ns.store(static_cast<uint64_t>(ts), std::memory_order_relaxed);
    dst->width.store(uw, std::memory_order_relaxed);
    dst->height.store(uh, std::memory_order_relaxed);
    dst->stride.store(uw, std::memory_order_relaxed);
    dst->format.store(kFormatNv12, std::memory_order_relaxed);
    dst->bytes.store(total, std::memory_order_relaxed);
    dst->cam_index.store(cam_index, std::memory_order_relaxed);
    dst->seq.store(next_seq, std::memory_order_release);
    g_shared->frame_seq.store(next_seq, std::memory_order_release);
    notify_tick();
}

struct ActiveStream {
    uint32_t cam_index = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    AImageReader* reader = nullptr;
    ANativeWindow* window = nullptr;
    ACameraDevice* device = nullptr;
    ACaptureRequest* request = nullptr;
    ACameraOutputTarget* target = nullptr;
    ACaptureSessionOutput* output = nullptr;
    ACaptureSessionOutputContainer* outputs = nullptr;
    ACameraCaptureSession* session = nullptr;

    ~ActiveStream() { close(); }

    void close() {
        if (session) {
            ACameraCaptureSession_stopRepeating(session);
            ACameraCaptureSession_close(session);
            session = nullptr;
        }
        if (request) {
            ACaptureRequest_free(request);
            request = nullptr;
        }
        if (target) {
            ACameraOutputTarget_free(target);
            target = nullptr;
        }
        if (output) {
            ACaptureSessionOutput_free(output);
            output = nullptr;
        }
        if (outputs) {
            ACaptureSessionOutputContainer_free(outputs);
            outputs = nullptr;
        }
        if (device) {
            ACameraDevice_close(device);
            device = nullptr;
        }
        if (reader) {
            AImageReader_delete(reader);
            reader = nullptr;
            window = nullptr;
        }
    }

    static void on_image(void* ctx, AImageReader* r) {
        auto* self = static_cast<ActiveStream*>(ctx);
        AImage* img = nullptr;
        media_status_t mr = AImageReader_acquireLatestImage(r, &img);
        if (mr != AMEDIA_OK || !img) return;
        write_nv12_from_image(img, self->cam_index);
        AImage_delete(img);
    }

    static void on_device_disconnected(void*, ACameraDevice*) {
        CAM_LOG("device disconnected");
        g_device_disconnected.store(true, std::memory_order_release);
        notify_wake();
    }

    static void on_device_error(void*, ACameraDevice*, int error) {
        CAM_LOG("device error: %d", error);
        g_device_disconnected.store(true, std::memory_order_release);
        notify_wake();
    }

    static void on_session_closed(void*, ACameraCaptureSession*) {}
    static void on_session_ready(void*, ACameraCaptureSession*) {}
    static void on_session_active(void*, ACameraCaptureSession*) {}

    bool open(ACameraManager* mgr, const CameraMeta& cm, uint32_t idx, uint32_t want_w, uint32_t want_h, uint32_t want_fps) {
        cam_index = idx;
        auto chosen = pick_size(cm.sizes, want_w, want_h);
        width = chosen.first;
        height = chosen.second;

        g_device_disconnected.store(false, std::memory_order_relaxed);
        g_session_failed.store(false, std::memory_order_relaxed);

        media_status_t mr = AImageReader_newWithUsage(static_cast<int32_t>(width), static_cast<int32_t>(height),
                                                      AIMAGE_FORMAT_YUV_420_888, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,
                                                      8, &reader);
        if (mr != AMEDIA_OK || !reader) {
            fprintf(stderr, "[camera] AImageReader_new(%ux%u): %d\n", width, height, mr);
            g_shared->last_error.store(kErrOpenFailed, std::memory_order_release);
            return false;
        }
        AImageReader_ImageListener listener{this, on_image};
        AImageReader_setImageListener(reader, &listener);
        if (AImageReader_getWindow(reader, &window) != AMEDIA_OK || !window) {
            fprintf(stderr, "[camera] AImageReader_getWindow failed\n");
            g_shared->last_error.store(kErrOpenFailed, std::memory_order_release);
            close();
            return false;
        }

        ACameraDevice_StateCallbacks dev_cb{};
        dev_cb.context = this;
        dev_cb.onDisconnected = on_device_disconnected;
        dev_cb.onError = on_device_error;
        camera_status_t cr = ACameraManager_openCamera(mgr, cm.id.c_str(), &dev_cb, &device);
        if (cr != ACAMERA_OK || !device) {
            CAM_LOG("openCamera(%s) failed: %d", cm.id.c_str(), cr);
            if (cr == ACAMERA_ERROR_PERMISSION_DENIED) {
                g_shared->perm_needed.store(1, std::memory_order_release);
                g_shared->last_error.store(kErrPermissionDenied, std::memory_order_release);
            } else {
                g_shared->last_error.store(kErrOpenFailed, std::memory_order_release);
            }
            close();
            return false;
        }

        if (ACaptureSessionOutputContainer_create(&outputs) != ACAMERA_OK ||
            ACaptureSessionOutput_create(window, &output) != ACAMERA_OK ||
            ACaptureSessionOutputContainer_add(outputs, output) != ACAMERA_OK ||
            ACameraDevice_createCaptureRequest(device, TEMPLATE_PREVIEW, &request) != ACAMERA_OK ||
            ACameraOutputTarget_create(window, &target) != ACAMERA_OK ||
            ACaptureRequest_addTarget(request, target) != ACAMERA_OK) {
            fprintf(stderr, "[camera] failed to build capture request\n");
            g_shared->last_error.store(kErrOpenFailed, std::memory_order_release);
            close();
            return false;
        }

        int32_t fps = static_cast<int32_t>(std::clamp<uint32_t>(want_fps ? want_fps : kDefaultFps, 10, 30));
        // Only force an AE FPS range if the device advertises it; otherwise keep the sensor default.
        ACameraMetadata* meta = nullptr;
        if (ACameraManager_getCameraCharacteristics(mgr, cm.id.c_str(), &meta) == ACAMERA_OK && meta) {
            ACameraMetadata_const_entry ranges{};
            if (ACameraMetadata_getConstEntry(meta, ACAMERA_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, &ranges) == ACAMERA_OK) {
                int32_t best_lo = 0, best_hi = 0;
                for (uint32_t j = 0; j + 1 < ranges.count; j += 2) {
                    int32_t lo = ranges.data.i32[j], hi = ranges.data.i32[j + 1];
                    if (hi == fps && (!best_hi || lo < best_lo)) best_lo = lo, best_hi = hi;
                }
                if (best_hi) {
                    int32_t chosen_range[2] = {best_lo, best_hi};
                    ACaptureRequest_setEntry_i32(request, ACAMERA_CONTROL_AE_TARGET_FPS_RANGE, 2, chosen_range);
                }
            }
            ACameraMetadata_free(meta);
        }

        ACameraCaptureSession_stateCallbacks ses_cb{this, on_session_closed, on_session_ready, on_session_active};
        cr = ACameraDevice_createCaptureSession(device, outputs, &ses_cb, &session);
        if (cr != ACAMERA_OK || !session) {
            fprintf(stderr, "[camera] createCaptureSession: %d\n", cr);
            g_shared->last_error.store(kErrOpenFailed, std::memory_order_release);
            close();
            return false;
        }

        cr = ACameraCaptureSession_setRepeatingRequest(session, nullptr, 1, &request, nullptr);
        if (cr != ACAMERA_OK) {
            fprintf(stderr, "[camera] setRepeatingRequest: %d\n", cr);
            g_shared->last_error.store(kErrOpenFailed, std::memory_order_release);
            close();
            return false;
        }

        g_shared->perm_needed.store(0, std::memory_order_release);
        g_shared->last_error.store(kErrNone, std::memory_order_release);
        CAM_LOG("opened camera %s (%ux%u@%u)", cm.id.c_str(), width, height, fps);
        return true;
    }
};

}  // namespace

int main() {
    void* p = mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_SHARED, 3, 0);
    if (p == MAP_FAILED) return 1;
    g_shared = static_cast<Shared*>(p);
    signal(SIGPIPE, SIG_IGN);

    g_shared->wanted.store(0, std::memory_order_release);
    g_shared->alive.store(1, std::memory_order_release);

    start_binder_thread_pool();
    ACameraManager* mgr = ACameraManager_create();
    std::vector<CameraMeta> cams;
    if (mgr) {
        cams = discover_cameras(mgr);
        uint32_t n = static_cast<uint32_t>(std::min<size_t>(cams.size(), kMaxCameras));
        for (uint32_t i = 0; i < n; ++i) g_shared->cameras[i] = cams[i].info;
        g_shared->count.store(n, std::memory_order_release);
        CAM_LOG("discovered %u cameras", n);
    } else {
        g_shared->count.store(0, std::memory_order_release);
        g_shared->last_error.store(kErrNoCamera, std::memory_order_release);
        CAM_LOG("ACameraManager_create failed");
    }
    g_shared->enum_ready.store(1, std::memory_order_release);
    notify_tick();

    ActiveStream stream;
    bool streaming = false;
    uint64_t last_active = now_ns(), last_look = 0, retry_at = 0;

    for (;;) {
        uint32_t seen = g_shared->wake.load(std::memory_order_acquire);
        uint64_t now = now_ns();

        bool any_running = false;
        uint32_t wanted_cam = g_shared->active_cam.load(std::memory_order_relaxed);
        uint32_t want_w = g_shared->req_width.load(std::memory_order_relaxed);
        uint32_t want_h = g_shared->req_height.load(std::memory_order_relaxed);
        uint32_t want_fps = g_shared->req_fps.load(std::memory_order_relaxed);

        for (ClientSlot& c : g_shared->clients) {
            uint32_t pid = c.pid.load(std::memory_order_acquire);
            if (!pid) continue;
            if (now - last_look > 1000000000ull && kill(static_cast<pid_t>(pid), 0) != 0 && errno == ESRCH) {
                c.running.store(0, std::memory_order_release);
                c.pid.compare_exchange_strong(pid, 0);
                continue;
            }
            if (c.running.load(std::memory_order_acquire)) {
                any_running = true;
                wanted_cam = c.cam.load(std::memory_order_relaxed);
                want_w = c.width.load(std::memory_order_relaxed);
                want_h = c.height.load(std::memory_order_relaxed);
                want_fps = c.fps.load(std::memory_order_relaxed);
            }
        }
        if (now - last_look > 1000000000ull) last_look = now;
        g_shared->running.store(any_running ? 1 : 0, std::memory_order_release);

        if (any_running) last_active = now;

        if (g_device_disconnected.exchange(false) || g_session_failed.exchange(false)) {
            stream.close();
            streaming = false;
            retry_at = now + 1000000000ull;
        }

        if (streaming && !any_running) {
            stream.close();
            streaming = false;
        }

        if (any_running && !cams.empty() && wanted_cam < cams.size()) {
            const auto target_size = pick_size(cams[wanted_cam].sizes, want_w, want_h);
            bool need_reopen = !streaming || stream.cam_index != wanted_cam ||
                               stream.width != target_size.first || stream.height != target_size.second;
            if (need_reopen && now >= retry_at) {
                if (streaming) {
                    stream.close();
                    streaming = false;
                }
                if (mgr && stream.open(mgr, cams[wanted_cam], wanted_cam, want_w, want_h, want_fps)) {
                    streaming = true;
                } else {
                    retry_at = now + 2000000000ull;  // retry after permission prompt or busy camera clears
                }
            }
        } else if (any_running && cams.empty() && mgr && now >= retry_at) {
            cams = discover_cameras(mgr);
            uint32_t n = static_cast<uint32_t>(std::min<size_t>(cams.size(), kMaxCameras));
            for (uint32_t i = 0; i < n; ++i) g_shared->cameras[i] = cams[i].info;
            g_shared->count.store(n, std::memory_order_release);
            CAM_LOG("re-discovered %u cameras", n);
            if (cams.empty()) {
                g_shared->perm_needed.store(1, std::memory_order_release);
                g_shared->last_error.store(kErrNoCamera, std::memory_order_release);
                retry_at = now + 2000000000ull;
            }
        }

        if (!any_running && now - last_active > 15000000000ull) {
            stream.close();
            g_shared->alive.store(0, std::memory_order_release);
            bool still_running = false;
            for (ClientSlot& c : g_shared->clients)
                still_running |= c.pid.load(std::memory_order_acquire) && c.running.load(std::memory_order_acquire);
            if (!still_running) break;
            g_shared->alive.store(1, std::memory_order_release);
        }

        timespec ts{0, 250000000};
        futex(g_shared->wake, FUTEX_WAIT, seen, &ts);
    }

    if (mgr) ACameraManager_delete(mgr);
    return 0;
}
