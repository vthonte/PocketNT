// The wave driver of winmm (waveOut, waveIn, PlaySound): wodMessage and widMessage, on the same
// streams as WASAPI. Drivers32 in the registry names it.
#include "stream.hpp"

#include <mmsystem.h>
#include <mmddk.h>

#include <algorithm>
#include <deque>
#include <mutex>

namespace {

using Callback = BOOL(WINAPI*)(DWORD_PTR, DWORD, HDRVR, DWORD, DWORD_PTR, DWORD_PTR, DWORD_PTR);

struct Wave {
    Wave(bool recording, const Format& format, const WAVEOPENDESC& d, DWORD flags)
        : recording(recording), desc(d), callback_type(HIWORD(flags & CALLBACK_TYPEMASK)), format(format) {}

    static DWORD WINAPI start(void* p) { return static_cast<Wave*>(p)->run(), 0; }
    bool open() {
        if (!stream.open(recording, format)) return false;
        wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        thread = CreateThread(nullptr, 0, start, this, 0, nullptr);
        SetThreadPriority(thread, THREAD_PRIORITY_TIME_CRITICAL);
        return true;
    }
    void close() {
        {
            std::lock_guard lk(mu);
            quit = true;
        }
        SetEvent(wake);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
        CloseHandle(wake);
        stream.close();
    }

    void tell(UINT message, WAVEHDR* h) {
        static const Callback call = [] {
            HMODULE m = GetModuleHandleW(L"pntwinmm1.dll");  // Windows' winmmbase.dll (kernel/src/fs.cpp)
            FARPROC p = m ? GetProcAddress(m, "DriverCallback") : nullptr;
            if (!p && (m = GetModuleHandleW(L"winmm.dll"))) p = GetProcAddress(m, "DriverCallback");
            return reinterpret_cast<Callback>(reinterpret_cast<void*>(p));
        }();
        if (call && desc.dwCallback) call(desc.dwCallback, callback_type, reinterpret_cast<HDRVR>(desc.hWave), message, desc.dwInstance, reinterpret_cast<DWORD_PTR>(h), 0);
    }

    // A buffer is given back without the lock: the program may well hand in the next from there.
    void give_back(std::vector<WAVEHDR*>& done) {
        for (WAVEHDR* h : done) {
            h->dwFlags = (h->dwFlags & ~WHDR_INQUEUE) | WHDR_DONE;
            tell(recording ? WIM_DATA : WOM_DONE, h);
        }
        done.clear();
    }

    void run() {
        std::vector<WAVEHDR*> done;
        for (;;) {
            bool busy;
            {
                std::lock_guard lk(mu);
                if (quit) return;
                recording ? fill(done) : feed(done);
                busy = running && !queue.empty();
            }
            give_back(done);
            if (busy) stream.wait();
            else WaitForSingleObject(wake, INFINITE);
        }
    }

    // Playing: keeps a tenth of a second ahead.
    void feed(std::vector<WAVEHDR*>& done) {
        if (!running) return;
        const WORD align = format.align;
        UINT64 played = stream.played();
        while (next < queue.size() && stream.written() - std::min(played, stream.written()) < format.rate / 10) {
            Item& i = queue[next];
            WAVEHDR* h = i.header;
            if (!i.at && (h->dwFlags & WHDR_BEGINLOOP) && !looping) loop_from = next, loops = std::max<DWORD>(h->dwLoops, 1), looping = true;
            UINT32 frames = std::min<UINT32>((h->dwBufferLength - i.at) / align, format.rate / 20);
            if (frames) stream.write(reinterpret_cast<BYTE*>(h->lpData) + i.at, frames);
            i.at += frames * align;
            if (h->dwBufferLength - i.at >= align) continue;
            if (looping && (h->dwFlags & WHDR_ENDLOOP)) {
                if (--loops) {
                    for (size_t k = loop_from; k <= next; ++k) queue[k].at = 0;
                    next = loop_from;
                    continue;
                }
                looping = false;
            }
            i.end = stream.written();
            ++next;
        }
        while (next && queue.front().end <= played) {
            // Of a loop, the buffers before its end are played only when it is over.
            if (looping && loop_from == 0) break;
            done.push_back(queue.front().header);
            queue.pop_front();
            --next;
            if (looping) --loop_from;
        }
    }

    // Recording.
    void fill(std::vector<WAVEHDR*>& done) {
        if (!running) return;
        stream.recorded();
        while (!queue.empty()) {
            WAVEHDR* h = queue.front().header;
            UINT32 room = (h->dwBufferLength - h->dwBytesRecorded) / format.align;
            UINT32 n = stream.read(reinterpret_cast<BYTE*>(h->lpData) + h->dwBytesRecorded, room);
            h->dwBytesRecorded += n * format.align;
            if (n < room) break;
            done.push_back(h);
            queue.pop_front();
        }
    }

    MMRESULT add(WAVEHDR* h) {
        if (!(h->dwFlags & WHDR_PREPARED)) return WAVERR_UNPREPARED;
        std::lock_guard lk(mu);
        if (h->dwFlags & WHDR_INQUEUE) return WAVERR_STILLPLAYING;
        h->dwFlags = (h->dwFlags & ~WHDR_DONE) | WHDR_INQUEUE;
        if (recording) h->dwBytesRecorded = 0;
        queue.push_back({h, 0, 0});
        if (!recording && !paused) run_stream(true);
        SetEvent(wake);
        return MMSYSERR_NOERROR;
    }
    void run_stream(bool on) {
        if (on == running) return;
        running = on;
        on ? stream.start() : stream.stop();
        if (on) SetEvent(wake);
    }
    void pause(bool on) {
        std::lock_guard lk(mu);
        paused = on;
        run_stream(!on && (recording || !queue.empty()));
    }
    void reset() {
        std::vector<WAVEHDR*> done;
        {
            std::lock_guard lk(mu);
            run_stream(false);
            stream.reset();
            for (Item& i : queue) done.push_back(i.header);
            queue.clear();
            next = 0;
            looping = paused = false;
        }
        give_back(done);
    }
    void stop() {  // recording: the buffer being filled comes back with what it has
        std::vector<WAVEHDR*> done;
        {
            std::lock_guard lk(mu);
            fill(done);
            run_stream(false);
            if (!queue.empty() && queue.front().header->dwBytesRecorded) {
                done.push_back(queue.front().header);
                queue.pop_front();
            }
        }
        give_back(done);
    }
    MMRESULT position(MMTIME* t) {
        UINT64 n = recording ? stream.taken() : stream.played();
        switch (t->wType) {
            case TIME_SAMPLES: t->u.sample = static_cast<DWORD>(n); break;
            case TIME_MS: t->u.ms = static_cast<DWORD>(n * 1000 / format.rate); break;
            default:
                t->wType = TIME_BYTES;
                t->u.cb = static_cast<DWORD>(n * format.align);
        }
        return MMSYSERR_NOERROR;
    }

    struct Item {
        WAVEHDR* header;
        DWORD at;    // bytes that went into the stream
        UINT64 end;  // the stream's frame after its last
    };
    const bool recording;
    const WAVEOPENDESC desc;
    const DWORD callback_type;
    const Format format;
    Stream stream;
    std::mutex mu;
    std::deque<Item> queue;
    size_t next = 0;  // the first in the queue that is not completely in the stream
    size_t loop_from = 0;
    DWORD loops = 0;
    bool looping = false, running = false, paused = false, quit = false;
    HANDLE wake = nullptr, thread = nullptr;
};

DWORD g_volume = 0xFFFFFFFF;

void set_volume(Wave* w) { w->stream.gain(LOWORD(g_volume) / 65535.0f, HIWORD(g_volume) / 65535.0f); }

MMRESULT open(bool recording, DWORD_PTR user, const WAVEOPENDESC* d, DWORD flags) {
    Format f;
    if (!f.parse(reinterpret_cast<const WAVEFORMATEX*>(d->lpFormat))) return WAVERR_BADFORMAT;
    if (flags & WAVE_FORMAT_QUERY) return MMSYSERR_NOERROR;
    auto* w = new Wave(recording, f, *d, flags);
    if (!w->open()) {
        delete w;
        return MMSYSERR_ALLOCATED;
    }
    if (!recording) set_volume(w);
    *reinterpret_cast<Wave**>(user) = w;
    w->tell(recording ? WIM_OPEN : WOM_OPEN, nullptr);
    return MMSYSERR_NOERROR;
}

MMRESULT close(Wave* w) {
    {
        std::lock_guard lk(w->mu);
        if (!w->queue.empty()) return WAVERR_STILLPLAYING;
    }
    w->close();
    w->tell(w->recording ? WIM_CLOSE : WOM_CLOSE, nullptr);
    delete w;
    return MMSYSERR_NOERROR;
}

// Which endpoint of WASAPI's a wave device is.
MMRESULT endpoint(bool recording, UINT message, DWORD_PTR p1, DWORD_PTR p2) {
    const wchar_t* id = recording ? L"{0.0.1.00000000}.{5e1f7a10-6d4c-4b0e-9a35-706e74730002}" : L"{0.0.0.00000000}.{5e1f7a10-6d4c-4b0e-9a35-706e74730001}";
    DWORD bytes = (lstrlenW(id) + 1) * sizeof(wchar_t);
    if (message == DRV_QUERYFUNCTIONINSTANCEIDSIZE) return *reinterpret_cast<DWORD*>(p1) = bytes, MMSYSERR_NOERROR;
    if (p2 < bytes) return MMSYSERR_MOREDATA;
    memcpy(reinterpret_cast<void*>(p1), id, bytes);
    return MMSYSERR_NOERROR;
}

// winmm does not pass that question on to a driver that Drivers32 names, and answers with an empty name itself. Programs
// that look for the endpoint then (Qt's) find no device at all, so waveOutMessage and waveInMessage are ours.
MMRESULT ask(bool recording, void* device, UINT message, DWORD_PTR p1, DWORD_PTR p2) {
    using Message = MMRESULT(WINAPI*)(void*, UINT, DWORD_PTR, DWORD_PTR);
    static const HMODULE own = LoadLibraryW(L"pntwinmm1.dll");
    static const Message messages[] = {reinterpret_cast<Message>(GetProcAddress(own, "waveOutMessage")),
                                       reinterpret_cast<Message>(GetProcAddress(own, "waveInMessage"))};
    MMRESULT r = messages[recording](device, message, p1, p2);
    if (r || (message != DRV_QUERYFUNCTIONINSTANCEID && message != DRV_QUERYFUNCTIONINSTANCEIDSIZE)) return r;
    // The first device is ours: Drivers32 has "wave" before the others. The mapper is no endpoint.
    return device ? r : endpoint(recording, message, p1, p2);
}

constexpr DWORD kFormats = 0xFFFFF;  // 11 to 96 kHz, 8 and 16 bits, mono and stereo

}  // namespace

extern "C" DWORD WINAPI PntWodMessage(UINT, UINT message, DWORD_PTR user, DWORD_PTR p1, DWORD_PTR p2) {
    auto* w = reinterpret_cast<Wave*>(user);
    switch (message) {
        case DRVM_INIT: case DRVM_EXIT: case DRVM_ENABLE: case DRVM_DISABLE: case DRVM_INIT_EX: return MMSYSERR_NOERROR;
        case WODM_GETNUMDEVS: return 1;
        case WODM_GETDEVCAPS: {
            WAVEOUTCAPSW c{};
            c.wMid = MM_MICROSOFT, c.wPid = MM_MSFT_WDMAUDIO_WAVEOUT, c.vDriverVersion = 0x0A00;
            lstrcpyW(c.szPname, L"Speakers (Android)");
            c.dwFormats = kFormats, c.wChannels = 2;
            c.dwSupport = WAVECAPS_VOLUME | WAVECAPS_LRVOLUME | WAVECAPS_SAMPLEACCURATE;
            memcpy(reinterpret_cast<void*>(p1), &c, std::min<size_t>(p2, sizeof c));
            return MMSYSERR_NOERROR;
        }
        case WODM_OPEN: return open(false, user, reinterpret_cast<const WAVEOPENDESC*>(p1), static_cast<DWORD>(p2));
        case WODM_CLOSE: return close(w);
        case WODM_WRITE: return w->add(reinterpret_cast<WAVEHDR*>(p1));
        case WODM_PAUSE: return w->pause(true), MMSYSERR_NOERROR;
        case WODM_RESTART: return w->pause(false), MMSYSERR_NOERROR;
        case WODM_RESET: return w->reset(), MMSYSERR_NOERROR;
        case WODM_BREAKLOOP: {
            std::lock_guard lk(w->mu);
            if (w->looping) w->loops = 1;
            return MMSYSERR_NOERROR;
        }
        case WODM_GETPOS: return w->position(reinterpret_cast<MMTIME*>(p1));
        case WODM_GETVOLUME: return *reinterpret_cast<DWORD*>(p1) = g_volume, MMSYSERR_NOERROR;
        case WODM_SETVOLUME:
            g_volume = static_cast<DWORD>(p1);
            if (w) set_volume(w);
            return MMSYSERR_NOERROR;
    }
    return MMSYSERR_NOTSUPPORTED;  // preparing a header too: winmm then does it itself
}

extern "C" DWORD WINAPI PntWidMessage(UINT, UINT message, DWORD_PTR user, DWORD_PTR p1, DWORD_PTR p2) {
    auto* w = reinterpret_cast<Wave*>(user);
    switch (message) {
        case DRVM_INIT: case DRVM_EXIT: case DRVM_ENABLE: case DRVM_DISABLE: case DRVM_INIT_EX: return MMSYSERR_NOERROR;
        case WIDM_GETNUMDEVS: return 1;
        case WIDM_GETDEVCAPS: {
            WAVEINCAPSW c{};
            c.wMid = MM_MICROSOFT, c.wPid = MM_MSFT_WDMAUDIO_WAVEIN, c.vDriverVersion = 0x0A00;
            lstrcpyW(c.szPname, L"Microphone (Android)");
            c.dwFormats = kFormats, c.wChannels = 2;
            memcpy(reinterpret_cast<void*>(p1), &c, std::min<size_t>(p2, sizeof c));
            return MMSYSERR_NOERROR;
        }
        case WIDM_OPEN: return open(true, user, reinterpret_cast<const WAVEOPENDESC*>(p1), static_cast<DWORD>(p2));
        case WIDM_CLOSE: return close(w);
        case WIDM_ADDBUFFER: return w->add(reinterpret_cast<WAVEHDR*>(p1));
        case WIDM_START: return w->pause(false), MMSYSERR_NOERROR;
        case WIDM_STOP: return w->stop(), MMSYSERR_NOERROR;
        case WIDM_RESET: return w->reset(), MMSYSERR_NOERROR;
        case WIDM_GETPOS: return w->position(reinterpret_cast<MMTIME*>(p1));
    }
    return MMSYSERR_NOTSUPPORTED;
}

extern "C" LRESULT WINAPI PntDriverProc(DWORD_PTR, HDRVR, UINT message, LPARAM, LPARAM) {
    switch (message) {
        case DRV_LOAD: case DRV_FREE: case DRV_OPEN: case DRV_CLOSE: case DRV_ENABLE: case DRV_DISABLE: case DRV_INSTALL: case DRV_REMOVE: return 1;
    }
    return 0;
}

extern "C" MMRESULT WINAPI PntWaveOutMessage(HWAVEOUT h, UINT message, DWORD_PTR p1, DWORD_PTR p2) { return ask(false, h, message, p1, p2); }
extern "C" MMRESULT WINAPI PntWaveInMessage(HWAVEIN h, UINT message, DWORD_PTR p1, DWORD_PTR p2) { return ask(true, h, message, p1, p2); }
