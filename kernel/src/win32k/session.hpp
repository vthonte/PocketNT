// The session: what every process on one desktop shares.
//
// win32k's state (windows, classes, menus, message queues, atoms, input, window surfaces)
// lives in one memfd that every kernel process of the session maps at the same address, so
// pointers into it mean the same everywhere and user32 can read its part in place. One
// recursive lock guards all of it, as win32k's own user lock does: it is taken for every
// win32k system service and let go while a service calls out to user mode or waits.
//
// A session starts with the first pocketnt. It forks the session host, a process without
// Windows code that composes the screen, takes input from outside and cleans up after
// processes that died. The host lives as long as any process of the session does.
#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "../nt.hpp"

namespace pn::win32k {

// Creates the session, or joins the one this process was started into. Call first in main,
// before the zygote starts and while there is one thread. In the session host this does not
// return. socket: serve programs that connect to this abstract socket (see host.cpp).
void session_init(int screen_w, int screen_h, const std::string& socket, const std::vector<std::string>& kernel_args);
// Descriptors of the session that a child kernel keeps (fixed numbers).
constexpr int kSessionFd = 180, kLivenessFd = 181, kFrameFd = 182, kSoundFd = 183, kZygoteFd = 184, kTimeFd = 185,
              kCameraFd = 186, kSessionFdEnd = 187;
// After AddressSpace::init: records the mapping, so Windows code sees it as memory.
void session_register();

// A window of CoreMessaging's gets message 0x60 with 0 once nothing else is left in its thread's queue: it does what could wait.
void tell_when_idle(u64 window);
void tell_of_devices();  // all windows: there are more or fewer than before (WM_DEVICECHANGE)

// ---- shared memory ------------------------------------------------------------------------

// Below 4 GB, since 32-bit programs read it too. Some Android has something of its own there, so the first process looks for
// a free place (session.cpp), and the others are told which. Not far up: with 39 bits of addresses, browsers need the whole
// of it for blocks of 64 GB.
extern u64 g_session_base;
constexpr u64 kSessionSize = 768ull << 20;
inline bool in_session(u64 p) { return p >= g_session_base && p < g_session_base + kSessionSize; }

u64 shm_alloc(u64 size);  // zeroed, 16-byte aligned; whole pages for large blocks
void shm_free(u64 p);     // ignores what shm_alloc did not return
// True if a part of a block is zeros for sure, as nobody has written to its whole pages yet. Reading them would give them memory, asking does not.
bool shm_untouched(const void* at, u64 size);

template <typename T>
struct ShmAlloc {
    using value_type = T;
    ShmAlloc() = default;
    template <typename U>
    ShmAlloc(const ShmAlloc<U>&) {}
    T* allocate(size_t n) { return reinterpret_cast<T*>(shm_alloc(n * sizeof(T))); }
    void deallocate(T* p, size_t) { shm_free(reinterpret_cast<u64>(p)); }
    template <typename U>
    bool operator==(const ShmAlloc<U>&) const { return true; }
};
using sstring = std::basic_string<char16_t, std::char_traits<char16_t>, ShmAlloc<char16_t>>;
template <typename T>
using svector = std::vector<T, ShmAlloc<T>>;
template <typename T>
using sdeque = std::deque<T, ShmAlloc<T>>;
template <typename K, typename V, typename C = std::less<K>>
using smap = std::map<K, V, C, ShmAlloc<std::pair<const K, V>>>;

inline std::u16string str(const sstring& s) { return std::u16string(s.data(), s.size()); }
inline sstring sstr(const std::u16string& s) { return sstring(s.data(), s.size()); }

template <typename T, typename... A>
T* shm_new(A&&... a) { return new (reinterpret_cast<void*>(shm_alloc(sizeof(T)))) T(std::forward<A>(a)...); }
template <typename T>
void shm_delete(T* p) {
    if (!p) return;
    p->~T();
    shm_free(reinterpret_cast<u64>(p));
}

// A recursive lock in shared memory that survives the death of the thread that holds it.
struct ShmLock {
    // The host thread that holds it, in the top bit whether others wait, 0 if it is free. All in one word: a thread that
    // is killed at any moment has either not taken the lock, or is known to have it.
    std::atomic<u32> word{0};
    u32 depth = 0;
    void lock();
    void unlock();
    bool mine() const;
};

// ---- the user lock ------------------------------------------------------------------------

void user_lock();
void user_lock_for(u32 service);  // for a system service, which the log names if it holds others up
void user_unlock();
bool user_lock_held();  // by this thread
// For callbacks and waits: gives the lock up entirely, and takes it back as deep as it was.
u32 user_unlock_all();
void user_relock(u32 depth);
// Before a process ends: from here on only the calling thread gets the session's locks.
void last_thread();
// Ends another process at once, but not while it changes the session's memory. With user_lock(), not while it draws either.
void kill_process(int host_pid);
struct UserGuard {
    UserGuard() { user_lock(); }
    ~UserGuard() { user_unlock(); }
    UserGuard(const UserGuard&) = delete;
};
// Stands where a module's own mutex would: all shared state has the one lock.
struct UserMutex {
    void lock() { user_lock(); }
    void unlock() { user_unlock(); }
};

// An event for processes to wait on. Read seq under the lock, then wait without it.
struct ShmEvent {
    std::atomic<u32> seq{0};
    void notify_all();
    // Until notified after `seen` was read, or the timeout.
    void wait(u32 seen, u64 timeout_ms);
};

// ---- the session's root -------------------------------------------------------------------

// Each module keeps its shared state in a slot, made on first use (under the lock).
enum Slot {
    SLOT_SHARED, SLOT_USER_ATOMS, SLOT_GLOBAL_ATOMS, SLOT_CLASSES, SLOT_WINDOWS, SLOT_QUEUES, SLOT_MENUS,
    SLOT_CURSORS, SLOT_INPUT, SLOT_CARET, SLOT_ACCELS, SLOT_SCROLL, SLOT_CLIPBOARD, SLOT_DISPLAY, SLOT_HOOKS, SLOT_MSGMAPS,
    SLOT_SOCKETS, SLOT_KE, SLOT_ALPC, SLOT_REGISTRY, SLOT_LOGONS, SLOT_SESSION_DIBS, SLOT_API_HOOK, SLOT_PROC_HANDLES,
    SLOT_WNF, SLOT_WINDOW_HOOKS, SLOT_GPU_INFO, SLOT_PIPES, SLOT_PIPE_WRITES, SLOT_DEVICES, SLOT_PADS, SLOT_GPU_STATS,
    SLOT_KEYBOARD, SLOT_COUNT,
};
u64& session_slot(int i);
template <typename T>
T& shared_state(Slot i) {
    u64& p = session_slot(i);
    if (!p) {
        UserGuard g;
        if (!p) p = reinterpret_cast<u64>(shm_new<T>());
    }
    return *reinterpret_cast<T*>(p);
}

bool session_has(Slot i);  // whether the slot's state exists yet
bool process_alive(u32 pid);  // a Windows process id of the session
u64 now_ms();
u64 session_id();   // random, the same in all its processes

// Programs share the session's host and Windows' own services (lsass, services.exe and what that
// starts), which the host starts when a program first wants one. False: this process is one of them.
bool want_services();
void want_event_log();  // after want_services
void want_workstation();
void want_translations();
bool has_translations();
bool want_scheduler();  // whether it runs by now
void want_service(const std::u16string& name);  // one that has a trigger (nt/triggers.cpp)
void user_manager_starts();
bool user_manager_ready();  // it does not start just now
bool want_user_manager();   // whether it runs by now
// Waits until the desktop's visual style is loaded, which the host has UXInit.dll do when a program
// first looks for it. Without a theme in the image it does nothing.
void want_theme();
bool theme_loader();  // whether this process is the one doing it
bool on_desktop();    // the display is that of a Linux desktop, which has a tray, notifications and a file manager of its own

// A thread or a process of the session ended: its windows, classes, menus... go (window.cpp).
void thread_gone(u32 tid);
void process_gone(u32 pid);
bool desktop_or_station(u64 handle);  // whether it is the handle of one
void leaving();  // before process_gone for this process: its other threads get no user lock any more

}  // namespace pn::win32k
