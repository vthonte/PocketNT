// Handles, synchronization objects and waits.
#include <sched.h>
#include <unistd.h>

#include <chrono>
#include <string_view>

#include "../boot.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "alpc.hpp"
#include "afd.hpp"
#include "token.hpp"
#include "../win32k/session.hpp"
#include "accounts.hpp"

namespace pn {

extern std::atomic<u64> g_dbg_tid;
extern void dbg_log_tid(const char* tag, Call& c, const char* extra);

// ---- object names ---------------------------------------------------------------------------

// CSR gives Win32 the appropriate directory handle. Resolve links relative to
// that directory, including when a different process passed us the handle.
// Leave a final link intact for NtOpenSymbolicLinkObject and NtOpenDirectoryObject.
static NTSTATUS resolve_named_objects(std::u16string& path) {
    constexpr std::u16string_view global = u"\\BASENAMEDOBJECTS", sessions = u"\\SESSIONS\\",
                                  links = u"\\SESSIONS\\BNOLINKS";
    if (path.size() <= global.size() || path.front() != u'\\') return st::SUCCESS;
    const auto upper = upcase(path);
    std::u16string_view rest = upper;
    if (rest.starts_with(links)) rest.remove_prefix(links.size());
    else if (rest.starts_with(global)) rest.remove_prefix(global.size());
    else if (rest.starts_with(sessions)) {
        rest.remove_prefix(sessions.size());
        const auto slash = rest.find(u'\\');
        if (slash == rest.npos || !rest.substr(slash).starts_with(global)) return st::SUCCESS;
        const auto id = rest.substr(0, slash);
        rest.remove_prefix(slash + global.size());
        if (rest.empty() || rest.front() != u'\\') return st::SUCCESS;
        if (id == u"0") path.erase(0, sessions.size() + 1);
        else if (id != u"1") return st::OBJECT_PATH_NOT_FOUND;
    } else return st::SUCCESS;

    // Each link consumes a component of the original name. Use the same
    // targets as directory handles opened through NtOpenDirectoryObject.
    bool numbered = upper.starts_with(links);
    while (!rest.empty() && rest.front() == u'\\') {
        const auto end = rest.find(u'\\', 1);
        if (end == rest.npos) break;
        const auto part = rest.substr(1, end - 1);
        if (numbered) {
            if (part != u"0" && part != u"1") return st::OBJECT_PATH_NOT_FOUND;
        } else if (part != u"GLOBAL" && part != u"LOCAL" && part != u"SESSION") break;
        rest.remove_prefix(end);
        const auto length = path.size() - rest.size();
        auto link = Namespace::get().lookup(path.substr(0, length));
        if (!link || link->type != ObjType::SymbolicLink) return st::OBJECT_PATH_NOT_FOUND;
        path.replace(0, length, static_cast<SymbolicLink*>(link.get())->target);
        numbered = part == u"SESSION";
    }
    return st::SUCCESS;
}

static NTSTATUS object_path_raw(u64 attrs, std::u16string& out);
NTSTATUS object_path(u64 attrs, std::u16string& out) {
    NTSTATUS s = object_path_raw(attrs, out);
    return nt_success(s) ? resolve_named_objects(out) : s;
}

NTSTATUS new_object_path(u64 attrs, std::u16string& out) {
    const NTSTATUS s = object_path(attrs, out);
    if (nt_success(s) && attrs && read_ustr(gp<ObjectAttributes>(attrs)->ObjectName).empty()) out.clear();
    return s;
}

static NTSTATUS object_path_raw(u64 attrs, std::u16string& out) {
    out.clear();
    if (!attrs) return st::SUCCESS;
    auto& as = AddressSpace::get();
    if (!as.readable(attrs, sizeof(ObjectAttributes))) return st::ACCESS_VIOLATION;
    auto* oa = gp<ObjectAttributes>(attrs);
    if (oa->ObjectName) {
        if (!as.readable(oa->ObjectName, sizeof(UnicodeString))) return st::ACCESS_VIOLATION;
        auto* us = gp<UnicodeString>(oa->ObjectName);
        if (us->Length && !as.readable(us->Buffer, us->Length)) {
            PN_INFO("[object] name buffer %llx (%u bytes) is not readable", (unsigned long long)us->Buffer, us->Length);
            return st::ACCESS_VIOLATION;
        }
    }
    std::u16string name = read_ustr(oa->ObjectName);
    if (oa->RootDirectory) {
        auto root = handles().get(oa->RootDirectory);
        if (!root) return st::INVALID_HANDLE;
        std::u16string base = root->name;
        if (root->type == ObjType::File) {
            extern std::u16string file_nt_path(Object*);
            base = file_nt_path(root.get());
        }
        if (name.empty()) {
            out = base;
            return st::SUCCESS;
        }
        if (base.empty() || base.back() != u'\\') base += u'\\';
        out = base + name;
        return st::SUCCESS;
    }
    out = name;
    return st::SUCCESS;
}

// Creates or opens a named object of type T. `make` builds a new object.
// Programs that want Windows' services first look at the events these signal when they are up.
static void event_of_services(const std::u16string& path) {
    std::u16string upper = upcase(path);
    // Whoever asks for lsass' event does not wait for it but goes on without lsass; and the service
    // manager answers before it has started everything, which in Windows happens before anyone logs on.
    const char16_t* wait_for = upper == u"\\BASENAMEDOBJECTS\\SVCCTRLSTARTEVENT_A3752DX" ? u"\\BaseNamedObjects\\SC_AutoStartComplete"
                               : upper == u"\\SECURITY\\LSA_AUTHENTICATION_INITIALIZED" ? u"\\SECURITY\\LSA_AUTHENTICATION_INITIALIZED"
                               // Whoever asks about sessions waits for this one, for as long as it takes.
                               : upper == u"\\BASENAMEDOBJECTS\\TERMSRVREADYEVENT" ? u"\\BaseNamedObjects\\TermSrvReadyEvent"
                                                                                      : nullptr;
    if (!wait_for || !win32k::want_services()) return;
    for (int i = 0; i < 500; ++i) {
        {
            std::lock_guard lk(wait_mutex());
            ke::Guard g;
            ke::Cell* cell = ke::find_name(wait_for);
            if (cell && cell->state) return;
        }
        ::usleep(15000);
    }
    PN_INFO("[object] %s: Windows' services did not come up", narrow(path).c_str());
}

template <typename T, typename Make>
static NTSTATUS create_named(Call& c, u64 handle_out, u32 access, u64 attrs, ObjType type, Make make,
                             bool open_only = false) {
    std::u16string path;
    NTSTATUS s = open_only ? object_path(attrs, path) : new_object_path(attrs, path);
    if (!nt_success(s)) return s;
    if (!path.empty()) PN_TRACE("    object %s", narrow(path).c_str());
    if (type == ObjType::Event && !path.empty()) event_of_services(path);
    u32 oattr = attrs ? gp<ObjectAttributes>(attrs)->Attributes : 0;
    std::shared_ptr<Object> obj;
    NTSTATUS result = st::SUCCESS;
    if (path.empty()) {
        if (open_only) return st::OBJECT_PATH_SYNTAX_BAD;
        obj = make();
    } else {
        std::lock_guard lk(wait_mutex());
        ke::Guard g;
        obj = Namespace::get().lookup(path);  // the kernel's own
        if (!obj)
            if (ke::Cell* cell = ke::find_name(path)) {
                if (cell->type != type) return st::OBJECT_TYPE_MISMATCH;
                obj = ke::proxy(cell);
            }
        if (obj) {
            if (obj->type != type) return st::OBJECT_TYPE_MISMATCH;
            if (!open_only && !(oattr & OBJ_OPENIF)) return st::OBJECT_NAME_COLLISION;
            result = open_only ? st::SUCCESS : st::OBJECT_NAME_EXISTS;
        } else {
            if (open_only) return st::OBJECT_NAME_NOT_FOUND;
            obj = make();
            if (ke::share(obj)) {
                ke::set_name(obj->cell, path);
            } else {  // a type that stays in this process
                std::shared_ptr<Object> ex;
                Namespace::get().insert(path, obj, ex);
            }
        }
    }
    put_word(handle_out, handles().insert(obj, access, oattr));
    (void)c;
    return result;
}

NTSTATUS close_handle(u64 h, bool moved) {
    HandleEntry e;
    handles().entry(h, e);
    const NTSTATUS s = handles().close(h);
    // What waits on the file ends now: once this returns, the program may use the memory for something else.
    if (e.obj && e.obj->type == ObjType::File && static_cast<File*>(e.obj.get())->sock && !handles().holds(e.obj.get()))
        afd_close(std::static_pointer_cast<File>(e.obj), moved);
    return s;
}

NTSYS(NtClose) {
    u64 h = c.arg(0);
    if (h == kCurrentProcess || h == kCurrentThread) return st::SUCCESS;
    HandleEntry e;
    if (handles().entry(h, e) && e.attributes & OBJ_PROTECT_CLOSE) return st::HANDLE_NOT_CLOSABLE;
    NTSTATUS s = close_handle(h);
    if (e.obj && e.obj->type == ObjType::Port) alpc_closed(e.obj);
    return s;
}

// ---- jobs (the rest is in job.cpp) -----------------------------------------------------------

NTSYS(NtCreateJobObject) {
    return create_named<Generic>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Job, [] {
        auto job = std::make_shared<Generic>(ObjType::Job);
        ke::share(job);
        return job;
    });
}

NTSYS(NtOpenJobObject) {
    return create_named<Generic>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Job, [] { return std::shared_ptr<Generic>(); }, true);
}

// ---- events, mutants, semaphores -----------------------------------------------------------

NTSYS(NtCreateEvent) {
    bool manual = c.arg32(3) == 0;  // NotificationEvent
    bool state = c.flag(4);
    // The visual style loads without Windows' services, which take seconds to start.
    if (c.arg(2) && win32k::theme_loader()) state = true;
    return create_named<Event>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Event,
                               [&] { return std::make_shared<Event>(manual, state); });
}

NTSYS(NtOpenEvent) {
    return create_named<Event>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Event,
                               [] { return std::shared_ptr<Event>(); }, true);
}

static NTSTATUS event_op(Call& c, int op, bool tells = true) {  // 0 set, 1 reset, 2 pulse; tells what it was, by the second argument
    NTSTATUS s;
    auto ev = ref_as<Event>(c.arg(0), ObjType::Event, s);
    if (!ev) return s;
    std::lock_guard lk(wait_mutex());
    if (tells && c.arg(1)) *gp<u32>(c.arg(1)) = ev->get();
    ev->set(op != 1);
    if (op == 0 && making_accounts()) accounts_event(ev->name);
    if (op == 2) ev->set(false);  // who waited has it already (wake_object)
    return st::SUCCESS;
}

NTSYS(NtSetEvent) { return event_op(c, 0); }
NTSYS(NtResetEvent) { return event_op(c, 1); }
NTSYS(NtPulseEvent) { return event_op(c, 2); }
NTSYS(NtClearEvent) {
    NTSTATUS s;
    auto ev = ref_as<Event>(c.arg(0), ObjType::Event, s);
    if (!ev) return s;
    std::lock_guard lk(wait_mutex());
    ev->set(false);
    return st::SUCCESS;
}
NTSYS(NtSetEventBoostPriority) { return event_op(c, 0, false); }
NTSYS(NtSetEventEx) { return event_op(c, 0, false); }  // (event, lock): the lock is a hint, as for NtAlertThreadByThreadIdEx. wow64.dll's way to wake

NTSYS(NtQueryEvent) {
    NTSTATUS s;
    auto ev = ref_as<Event>(c.arg(0), ObjType::Event, s);
    if (!ev) return s;
    if (c.arg32(1) != 0 || c.arg32(3) < 8) return st::INVALID_INFO_CLASS;
    std::lock_guard lk(wait_mutex());
    *gp<u32>(c.arg(2)) = ev->manual ? 0 : 1;
    *gp<u32>(c.arg(2) + 4) = ev->get();
    if (c.arg(4)) *gp<u32>(c.arg(4)) = 8;
    return st::SUCCESS;
}

NTSYS(NtCreateMutant) {
    bool owned = c.flag(3);
    u64 me = c.th->tid;
    return create_named<Mutant>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Mutant, [&] {
        auto m = std::make_shared<Mutant>();
        if (owned) {
            m->owner = me;
            m->recursion = 1;
        }
        return m;
    });
}

NTSYS(NtOpenMutant) {
    return create_named<Mutant>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Mutant,
                                [] { return std::shared_ptr<Mutant>(); }, true);
}

NTSYS(NtReleaseMutant) {
    NTSTATUS s;
    auto m = ref_as<Mutant>(c.arg(0), ObjType::Mutant, s);
    if (!m) return s;
    std::lock_guard lk(wait_mutex());
    return m->drop(c.th->tid, out_ptr<i32>(c.arg(1))) ? st::SUCCESS : st::MUTANT_NOT_OWNED;
}

NTSYS(NtCreateSemaphore) {
    int32_t init = static_cast<int32_t>(c.arg32(3)), max = static_cast<int32_t>(c.arg32(4));
    if (max <= 0 || init < 0 || init > max) return st::INVALID_PARAMETER;
    return create_named<Semaphore>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Semaphore, [&] {
        auto sem = std::make_shared<Semaphore>(init, max);
        if (max == 40 && c.th) c.th->chain_slot = sem;
        return sem;
    });
}

NTSYS(NtOpenSemaphore) {
    return create_named<Semaphore>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::Semaphore,
                                   [] { return std::shared_ptr<Semaphore>(); }, true);
}

NTSYS(NtReleaseSemaphore) {
    NTSTATUS s;
    auto sem = ref_as<Semaphore>(c.arg(0), ObjType::Semaphore, s);
    if (!sem) return s;
    int32_t n = static_cast<int32_t>(c.arg32(1));
    std::lock_guard lk(wait_mutex());
    return sem->add(n, out_ptr<i32>(c.arg(2))) ? st::SUCCESS : st::SEMAPHORE_LIMIT_EXCEEDED;
}

// NtQuerySemaphore(SemaphoreHandle, SemaphoreInformationClass, SemaphoreInformation, Length, ReturnLength): how many are
// left, and of how many. Programs whose modules share something by a semaphore's count read it back with this.
NTSYS(NtQuerySemaphore) {
    NTSTATUS s;
    auto sem = ref_as<Semaphore>(c.arg(0), ObjType::Semaphore, s);
    if (!sem) return s;
    if (c.arg32(1) != 0) return st::INVALID_INFO_CLASS;
    if (c.arg32(3) != 8) return st::INFO_LENGTH_MISMATCH;
    std::lock_guard lk(wait_mutex());
    *gp<i32>(c.arg(2)) = sem->value();
    *gp<i32>(c.arg(2) + 4) = sem->max;
    if (c.arg(4)) *gp<u32>(c.arg(4)) = 8;
    return st::SUCCESS;
}

// ---- waiting ------------------------------------------------------------------------------

using Clock = std::chrono::steady_clock;

// Converts an NT timeout (NULL = infinite, negative = relative, positive = absolute) to a
// deadline. Returns false for an infinite wait.
// SleepEx(INFINITE) asks for the most negative number there is: in nanoseconds it became 0, and the thread that
// .NET keeps for its timers spun. What is longer than a hundred years is a hundred years.
bool deadline_of(u64 timeout_ptr, Clock::time_point& out) {
    if (!timeout_ptr) return false;
    constexpr int64_t longest = 864000000000ll * 36500;
    int64_t t = *gp<int64_t>(timeout_ptr);
    int64_t rel_100ns = t < 0 ? -std::max(t, -longest) : std::max<int64_t>(0, t - static_cast<int64_t>(system_time_100ns()));
    out = Clock::now() + std::chrono::nanoseconds(std::min(rel_100ns, longest) * 100);
    return true;
}

static std::shared_ptr<Object> wait_object(u64 h, NTSTATUS& s) {
    s = st::SUCCESS;
    if (h == kCurrentProcess) return process_ref();
    if (h == kCurrentThread) return t_self ? find_thread(t_self->tid) : nullptr;
    auto o = handles().get(h);
    if (!o) {
        s = st::INVALID_HANDLE;
        return nullptr;
    }
    if (!o->waitable()) {
        // File handles and others: Windows waits on their internal event, which is
        // signaled whenever no I/O is pending. All our I/O completes synchronously.
        if (o->type == ObjType::File) return o;
        s = st::OBJECT_TYPE_MISMATCH;
        return nullptr;
    }
    return o;
}

static NTSTATUS wait_objects(Call& c, const std::vector<std::shared_ptr<Object>>& objs, bool all, bool alertable,
                             u64 timeout_ptr, bool poll = false) {
    Clock::time_point deadline;
    bool timed = deadline_of(timeout_ptr, deadline);
    if (poll) {
        timed = true;
        deadline = Clock::now();
    }
    Thread* me = c.th;
    std::unique_lock lk(wait_mutex());
    Waiter waiter;
    waiter.objects = &objs;
    waiter.takes = true;
    waiter.all = all;
    waiter.thread = me;
    for (;;) {
        if (me && ends_in_call(*me)) return st::THREAD_IS_TERMINATING;
        if (alertable && me && !me->apcs.empty()) {
            waiter.leave();
            lk.unlock();
            if (deliver_apc(c.uc, st::USER_APC)) c.replaced = true;
            return st::USER_APC;
        }
        if (alertable && me && me->alerted) {
            me->alerted = false;
            return st::ALERTED;
        }
        NTSTATUS result;
        if (take_signaled(objs, all, me, result)) return result;
        if (timed) {
            if (Clock::now() >= deadline) return st::TIMEOUT;
            waiter.wait(lk, &deadline);
        } else {
            waiter.wait(lk);
        }
        if (waiter.taken) return waiter.result;
    }
}

bool resolve_wait_objects(const u64* hs, u32 n, std::vector<std::shared_ptr<Object>>& out) {
    out.clear();
    out.reserve(n);
    for (u32 i = 0; i < n; ++i) {
        NTSTATUS s;
        auto o = wait_object(hs[i], s);
        if (!o) return false;
        out.push_back(std::move(o));
    }
    return true;
}

NTSTATUS poll_objects(Call& c, const std::vector<std::shared_ptr<Object>>& objs, bool all, bool alertable) {
    return wait_objects(c, objs, all, alertable, 0, true);
}

NTSYS(NtWaitForSingleObject) {
    NTSTATUS s;
    auto o = wait_object(c.arg(0), s);
    if (!o) return s;
    if (c.th && c.th->tid == g_dbg_tid.load(std::memory_order_relaxed)) {
        char buf[64]; std::snprintf(buf, sizeof(buf), "t=%d to=%lld", (int)o->type, (long long)(c.arg(2) ? *gp<i64>(c.arg(2)) : 0));
        dbg_log_tid("wfso", c, buf);
    }
    {
        static int is_ss = -1;
        static auto boot_t = std::chrono::steady_clock::now();
        static std::atomic<int> wn{0};
        if (is_ss < 0) {
            const auto& ip = process().image_path;
            is_ss = (ip.find(u"SystemSettings") != std::u16string::npos) ? 1
                  : (ip.find(u"sihost") != std::u16string::npos) ? 2 : 0;
        }
        if (is_ss && wn < 80) {
            i64 to = c.arg(2) ? *gp<i64>(c.arg(2)) : 0;
            bool long_to = !c.arg(2) || to <= -40000000LL;
            if (long_to && std::chrono::steady_clock::now() - boot_t > std::chrono::seconds(is_ss == 2 ? 2 : 4)) {
                bool sig = false;
                { std::lock_guard lk(wait_mutex()); sig = o->signaled(c.th); }
                if (!sig) {
                    wn++;
                    std::string stk;
#ifndef __x86_64__
                    u64 fp = c.x(29), lr = c.x(30);
                    char fb[32];
                    std::snprintf(fb, sizeof(fb), "%llx ", (unsigned long long)lr);
                    stk += fb;
                    for (int i = 0; i < 10 && fp >= 0x10000 && (fp & 7) == 0; ++i) {
                        u64 next = *gp<u64>(fp), ret = *gp<u64>(fp + 8);
                        if (!ret) break;
                        std::snprintf(fb, sizeof(fb), "%llx ", (unsigned long long)ret);
                        stk += fb;
                        if (next <= fp || next - fp > 0x100000) break;
                        fp = next;
                    }
#endif
                    PN_INFO("[ss-wait%d] tid=%llu type=%d to=%lld stk: %s",
                            is_ss, (unsigned long long)(c.th ? c.th->tid : 0), (int)o->type, (long long)to, stk.c_str());
                }
            }
        }
    }
    auto t0 = std::chrono::steady_clock::now();
    std::vector<std::shared_ptr<Object>> v{o};
    s = wait_objects(c, v, false, c.flag(1), c.arg(2));
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    if (ms >= 10000 && ms <= 60000) {
        std::string stk;
#ifndef __x86_64__
        u64 fp = c.x(29), lr = c.x(30);
        char fb[32];
        std::snprintf(fb, sizeof(fb), "%llx ", (unsigned long long)lr);
        stk += fb;
        for (int i = 0; i < 16 && fp >= 0x10000 && (fp & 7) == 0; ++i) {
            u64 next = *gp<u64>(fp), ret = *gp<u64>(fp + 8);
            if (!ret) break;
            std::snprintf(fb, sizeof(fb), "%llx ", (unsigned long long)ret);
            stk += fb;
            if (next <= fp || next - fp > 0x100000) break;
            fp = next;
        }
#endif
        PN_INFO("[sync-slow] tid=%llu waited=%lldms s=%x type=%d stk: %s",
                (unsigned long long)(c.th ? c.th->tid : 0), (long long)ms, s, (int)o->type, stk.c_str());
    }
    // 16 is the most frames that a device can have under way (IDXGIDevice1::SetMaximumFrameLatency).
    if (s == st::SUCCESS && c.th && o->type == ObjType::Semaphore && static_cast<Semaphore*>(o.get())->max == 16)
        c.th->frame_slot = std::static_pointer_cast<Semaphore>(o);
    return s;
}

template <typename Handle>
static NTSTATUS wait_for_multiple(Call& c) {
    u32 n = c.arg32(0);
    if (!n || n > 64) return st::INVALID_PARAMETER;
    std::vector<std::shared_ptr<Object>> v;
    for (u32 i = 0; i < n; ++i) {
        NTSTATUS s;
        auto o = wait_object(static_cast<u64>(static_cast<i64>(gp<Handle>(c.arg(1))[i])), s);
        if (!o) return s;
        v.push_back(o);
    }
    return wait_objects(c, v, c.arg32(2) == 0, c.flag(3), c.arg(4));
}

NTSYS(NtWaitForMultipleObjects) {
    if (c.th && c.th->tid == g_dbg_tid.load(std::memory_order_relaxed)) {
        char buf[64]; std::snprintf(buf, sizeof(buf), "n=%u to=%lld", c.arg32(0), (long long)(c.arg(4) ? *gp<i64>(c.arg(4)) : 0));
        dbg_log_tid("wfmo", c, buf);
    }
    return wait_for_multiple<i64>(c);
}

NTSYS(NtWaitForMultipleObjects32) { return wait_for_multiple<i32>(c); }  // of a 32-bit program: so are the handles in its array

NTSYS(NtSignalAndWaitForSingleObject) {
    auto sig = handles().get(c.arg(0));
    if (!sig) return st::INVALID_HANDLE;
    {
        std::lock_guard lk(wait_mutex());
        if (sig->type == ObjType::Event) static_cast<Event*>(sig.get())->set(true);
        else if (sig->type == ObjType::Semaphore) static_cast<Semaphore*>(sig.get())->add(1, nullptr);
        else if (sig->type == ObjType::Mutant) static_cast<Mutant*>(sig.get())->drop(c.th->tid, nullptr);
    }
    NTSTATUS s;
    auto o = wait_object(c.arg(1), s);
    if (!o) return s;
    std::vector<std::shared_ptr<Object>> v{o};
    return wait_objects(c, v, false, c.flag(2), c.arg(3));
}

NTSYS(NtDelayExecution) {
    std::vector<std::shared_ptr<Object>> none;
    Clock::time_point deadline;
    if (!deadline_of(c.arg(1), deadline)) {
        // An infinite sleep still wakes for APCs when alertable.
    } else if (*gp<int64_t>(c.arg(1)) == 0) {
        // SleepEx(0, TRUE) runs queued APCs even though it does not wait.
        if (c.flag(0)) {
            NTSTATUS s = poll_objects(c, none, false, true);
            if (s != st::TIMEOUT) return s;
        }
        sched_yield();
        return st::SUCCESS;
    }
    NTSTATUS s = wait_objects(c, none, false, c.flag(0), c.arg(1));
    return s == st::TIMEOUT ? st::SUCCESS : s;
}

NTSYS(NtYieldExecution) {
    sched_yield();
    return st::SUCCESS;
}

// Keyed-event-free wake-ups used by critical sections, SRW locks and condition variables.
NTSYS(NtWaitForAlertByThreadId) {
    if (c.th && c.th->tid == g_dbg_tid.load(std::memory_order_relaxed)) {
        char buf[64]; std::snprintf(buf, sizeof(buf), "addr=%llx to=%lld", (unsigned long long)c.arg(0), (long long)(c.arg(1) ? *gp<i64>(c.arg(1)) : 0));
        dbg_log_tid("wfabt", c, buf);
    }
    Clock::time_point deadline;
    bool timed = deadline_of(c.arg(1), deadline);
    Thread* me = c.th;
    std::unique_lock lk(wait_mutex());
    Waiter waiter;
    waiter.alert = me;
    for (;;) {
        if (ends_in_call(*me)) return st::THREAD_IS_TERMINATING;
        if (me->id_alert) {
            me->id_alert = false;
            return st::ALERTED;
        }
        if (timed) {
            if (Clock::now() >= deadline) return st::TIMEOUT;
            waiter.wait(lk, &deadline);
        } else {
            waiter.wait(lk);
        }
    }
}

NTSYS(NtAlertThreadByThreadId) {
    auto th = find_thread(c.arg(0));
    if (!th) return st::INVALID_CID;
    std::lock_guard lk(wait_mutex());
    th->id_alert = true;
    wake_alerted(*th);
    return st::SUCCESS;
}

// (ThreadId, Lock): the lock is a hint for priority inheritance; waking the thread is what matters.
NTSYS(NtAlertThreadByThreadIdEx) {
    auto th = find_thread(c.arg(0));
    if (!th) return st::INVALID_CID;
    std::lock_guard lk(wait_mutex());
    th->id_alert = true;
    wake_alerted(*th);
    return st::SUCCESS;
}

NTSYS(NtAlertMultipleThreadByThreadId) {
    u64 ids = c.arg(0);
    u32 n = c.arg32(1);
    std::lock_guard lk(wait_mutex());
    for (u32 i = 0; i < n; ++i)
        if (auto th = find_thread(gp<u64>(ids)[i])) th->id_alert = true, wake_alerted(*th);
    return st::SUCCESS;
}

// ---- keyed events ---------------------------------------------------------------------------

struct KeyedEvent : Object {
    KeyedEvent() : Object(ObjType::KeyedEvent) {}
    std::vector<std::pair<u64, Thread*>> waiting;   // key, waiter
    std::vector<std::pair<u64, Thread*>> released;  // key, releaser waiting for a waiter
};

NTSYS(NtCreateKeyedEvent) {
    return create_named<KeyedEvent>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::KeyedEvent,
                                    [] { return std::make_shared<KeyedEvent>(); });
}
NTSYS(NtOpenKeyedEvent) {
    return create_named<KeyedEvent>(c, c.arg(0), c.arg32(1), c.arg(2), ObjType::KeyedEvent,
                                    [] { return std::shared_ptr<KeyedEvent>(); }, true);
}

static NTSTATUS keyed(Call& c, bool release) {
    NTSTATUS s;
    auto ke = ref_as<KeyedEvent>(c.arg(0), ObjType::KeyedEvent, s);
    if (!ke) return s;
    u64 key = c.arg(1);
    Clock::time_point deadline;
    bool timed = deadline_of(c.arg(3), deadline);
    auto& mine = release ? ke->released : ke->waiting;
    auto& other = release ? ke->waiting : ke->released;
    std::unique_lock lk(wait_mutex());
    for (auto it = other.begin(); it != other.end(); ++it) {
        if (it->first == key) {
            other.erase(it);
            wake_waiters();
            // The partner sees its entry gone and returns.
            return st::SUCCESS;
        }
    }
    mine.emplace_back(key, c.th);
    auto present = [&] {
        for (auto& e : mine)
            if (e.first == key && e.second == c.th) return true;
        return false;
    };
    while (present()) {
        if (timed) {
            if (wait_cv().wait_until(lk, deadline) == std::cv_status::timeout && present()) {
                for (auto it = mine.begin(); it != mine.end(); ++it)
                    if (it->first == key && it->second == c.th) {
                        mine.erase(it);
                        break;
                    }
                return st::TIMEOUT;
            }
        } else {
            wait_cv().wait(lk);
        }
    }
    return st::SUCCESS;
}

NTSYS(NtWaitForKeyedEvent) { return keyed(c, false); }
NTSYS(NtReleaseKeyedEvent) { return keyed(c, true); }

// ---- handle services -------------------------------------------------------------------------

constexpr u32 DUPLICATE_CLOSE_SOURCE = 1, DUPLICATE_SAME_ACCESS = 2;

NTSYS(NtDuplicateObject) {
    // (SourceProcessHandle, SourceHandle, TargetProcessHandle, TargetHandle, DesiredAccess,
    //  HandleAttributes, Options)
    u64 src = c.arg(1);
    u64 out = c.arg(3);
    u32 options = c.arg32(6);
    u64 dst = c.arg(2);
    auto src_proc = remote_process(c.arg(0));
    auto dst_proc = dst ? remote_process(dst) : nullptr;
    std::shared_ptr<Object> obj;
    HandleEntry e;
    if (src_proc) {
        ke::Message q, a;
        q.a[0] = src;
        if (!dst || !out) {  // only closing it there: how cmd drops the pipe ends its children have
            if (!(options & DUPLICATE_CLOSE_SOURCE)) return st::INVALID_PARAMETER;
            q.op = RpcOp::CloseHandle;
            return ke::call(src_proc->host_pid, q, a) ? a.status : st::PROCESS_IS_TERMINATING;
        }
        q.op = RpcOp::TakeHandle;
        q.a[1] = options & DUPLICATE_CLOSE_SOURCE;
        if (!ke::call(src_proc->host_pid, q, a)) return st::PROCESS_IS_TERMINATING;
        if (!nt_success(a.status)) return a.status;
        obj = ke::decode_object(a.objects[0], a.fds);
        for (int fd : a.fds)
            if (fd >= 0) ::close(fd);
        if (!obj) return st::INVALID_HANDLE;
        e.access = a.objects[0].access;
    } else if (src == kCurrentProcess) {
        obj = process_ref();
        e.access = 0x1FFFFF;
    } else if (src == kCurrentThread) {
        obj = find_thread(c.th->tid);
        e.access = 0x1FFFFF;
    } else if (handles().entry(src, e)) {
        obj = e.obj;
    } else {
        return st::INVALID_HANDLE;
    }
    u32 access = (options & DUPLICATE_SAME_ACCESS) ? e.access : c.arg32(4);
    // A handle may get more rights than the one it comes from had if the object's security allows them.
    // Programs that share memory for reading only rely on that it does not.
    if (obj->type == ObjType::Section) {
        access = generic_rights(access, kSectionRights);
        if (access & ~generic_rights(e.access, kSectionRights) & ~obj->grantable & 0xFFFF) return st::ACCESS_DENIED;
    }
    NTSTATUS result = st::SUCCESS;
    if (dst_proc) {
        ke::Message q, a;
        SpecHandle h;
        h.access = access;
        h.attributes = c.arg32(5);
        if (!ke::encode_object(obj, h, q.fds)) {
            PN_INFO("[object] a %s cannot go to another process", type_name(obj->type));
            result = st::NOT_SUPPORTED;
        } else {
            q.op = RpcOp::GiveHandle;
            q.objects.push_back(h);
            if (!ke::call(dst_proc->host_pid, q, a)) result = st::PROCESS_IS_TERMINATING;
            else result = a.status;
            if (nt_success(result) && out) *gp<u64>(out) = a.a[0];
        }
    } else if (out) {
        put_word(out, handles().insert(obj, access, c.arg32(5)));
    }
    if ((options & DUPLICATE_CLOSE_SOURCE) && !src_proc) close_handle(src, dst_proc != nullptr);
    return result;
}

NTSYS(NtCompareObjects) {
    auto object = [&](u64 h) {
        return h == kCurrentProcess ? process_ref() : h == kCurrentThread ? std::shared_ptr<Object>(find_thread(c.th->tid)) : handles().get(h);
    };
    auto a = object(c.arg(0)), b = object(c.arg(1));
    if (!a || !b) return st::INVALID_HANDLE;
    return a == b ? st::SUCCESS : 0xC00001AC;  // STATUS_NOT_SAME_OBJECT
}

NTSYS(NtQueryObject) {
    u64 h = c.arg(0);
    u32 cls = c.arg32(1);
    u64 buf = c.arg(2);
    u32 len = c.arg32(3);
    u32* ret = out_ptr<u32>(c.arg(4));
    std::shared_ptr<Object> obj;
    HandleEntry e{};
    if (h == kCurrentProcess) obj = process_ref();
    else if (h == kCurrentThread) obj = find_thread(c.th->tid);
    else if (handles().entry(h, e)) obj = e.obj;
    if (!obj) return st::INVALID_HANDLE;
    auto put_name = [&](const std::u16string& name, u32 extra_header) -> NTSTATUS {
        u32 need = sizeof(UnicodeString) + extra_header + static_cast<u32>(name.size() * 2 + 2);
        if (ret) *ret = need;
        if (len < need) return st::INFO_LENGTH_MISMATCH;
        std::memset(gp<void>(buf), 0, need);
        auto* us = gp<UnicodeString>(buf);
        us->Length = static_cast<u16>(name.size() * 2);
        us->MaximumLength = static_cast<u16>(name.size() * 2 + 2);
        us->Buffer = buf + sizeof(UnicodeString) + extra_header;
        std::memcpy(gp<void>(us->Buffer), name.data(), name.size() * 2);
        return st::SUCCESS;
    };
    switch (cls) {
        case 0: {  // ObjectBasicInformation
            if (ret) *ret = 0x38;
            if (len < 0x38) return st::INFO_LENGTH_MISMATCH;
            if (!buf) return st::ACCESS_VIOLATION;
            std::memset(gp<void>(buf), 0, 0x38);
            *gp<u32>(buf + 0) = e.attributes;
            *gp<u32>(buf + 4) = obj->type == ObjType::File ? file_rights(e.access) : obj->type == ObjType::Key ? key_rights(e.access) : e.access;
            *gp<u32>(buf + 8) = 1;  // HandleCount
            *gp<u32>(buf + 12) = 2;  // PointerCount
            return st::SUCCESS;
        }
        case 1: {  // ObjectNameInformation
            std::u16string name = obj->name;
            if (obj->type == ObjType::File) {
                extern std::u16string file_device_path(Object*);
                name = file_device_path(obj.get());
            }
            const NTSTATUS s = put_name(name, 0);
            // Of files the file system tells the name, and says in its own way that there is more of it.
            return s == st::INFO_LENGTH_MISMATCH && obj->type == ObjType::File && len >= sizeof(UnicodeString) ? st::BUFFER_OVERFLOW : s;
        }
        case 2: {  // ObjectTypeInformation: a UNICODE_STRING name then fixed fields
            std::u16string tn = widen(type_name(obj->type));
            return put_name(tn, 0x58);
        }
        case 4: {  // ObjectHandleFlagInformation
            if (ret) *ret = 2;
            if (len < 2) return st::INFO_LENGTH_MISMATCH;
            if (!buf) return st::ACCESS_VIOLATION;
            gp<u8>(buf)[0] = (e.attributes & OBJ_INHERIT) != 0;
            gp<u8>(buf)[1] = (e.attributes & OBJ_PROTECT_CLOSE) != 0;
            return st::SUCCESS;
        }
    }
    PN_INFO("[object] NtQueryObject class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

// NtSetInformationObject(Handle, Class, Information, Length)
NTSYS(NtSetInformationObject) {
    if (c.arg32(1) != 4) {  // ObjectHandleFlagInformation {Inherit, ProtectFromClose}
        PN_INFO("[object] NtSetInformationObject class %u not supported", c.arg32(1));
        return st::INVALID_INFO_CLASS;
    }
    if (c.arg32(3) < 2) return st::INFO_LENGTH_MISMATCH;
    HandleEntry e;
    if (!handles().entry(c.arg(0), e)) return st::INVALID_HANDLE;
    const u8* flags = gp<u8>(c.arg(2));
    u32 a = e.attributes & ~(OBJ_INHERIT | OBJ_PROTECT_CLOSE);
    if (flags[0]) a |= OBJ_INHERIT;
    if (flags[1]) a |= OBJ_PROTECT_CLOSE;
    return handles().set_attributes(c.arg(0), a) ? st::SUCCESS : st::INVALID_HANDLE;
}

}  // namespace pn
