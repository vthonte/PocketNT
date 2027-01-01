// Window hooks: SetWindowsHookEx, the chains, and calling them. A hook is called on the thread
// the thing happens to, through user32's dispatchers, which also build the CWPSTRUCTs.
//
// A hook for one thread of another program whose function is in a DLL is carried there: that thread loads the DLL when the
// hook is first called, if both programs are for the same processor. This is how UI Automation gets into programs. Hooks for
// all threads are only called in the process that set them.
// WH_KEYBOARD_LL and WH_MOUSE_LL are called on the thread that set them, for what goes to every program.
#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <utility>

#include "../boot.hpp"
#include "../log.hpp"
#include "../nls.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

struct WindowHook {
    u32 id, owner, tid, pid;  // tid 0: every thread of the process
    i32 type;
    bool ansi;
    u64 proc;             // from the DLL's start if there is one
    u8 processor;         // of the process that set it
    bool text;            // of a program that does something with characters, not with keys alone
    char16_t dll[260];    // for a thread of another process
};
struct WindowHooks {
    svector<WindowHook> v;  // the newest last
    u32 next = 1;
    std::atomic<u32> version{1};
};
WindowHooks& hooks() { return shared_state<WindowHooks>(SLOT_WINDOW_HOOKS); }

constexpr u32 bit(i32 type) { return 1u << (type + 1); }
constexpr u64 handle_of(u32 id) { return 0x470000ull + id; }

u8 own_processor() { return g_wow ? 1 : g_ec ? 2 : 0; }
bool runs_here(const WindowHook& h) { return h.pid == current_pid() || (h.tid && h.dll[0] && h.processor == own_processor()); }

// Where the hook's function is in this process; 0 if its DLL cannot be loaded.
u64 function_of(Call& c, const WindowHook& h) {
    if (!h.dll[0]) return h.proc;
    static std::mutex lock;
    static std::map<std::u16string, u64> loaded;  // for good
    {
        std::lock_guard lk(lock);
        if (auto it = loaded.find(h.dll); it != loaded.end()) return it->second + h.proc;
    }
    thread_local bool busy = false;  // loading it may send messages, for which the hook would be called
    if (busy) return 0;
    busy = true;
    const u64 module = client_load_library(c, h.dll, u"");
    busy = false;
    if (module) {
        std::lock_guard lk(lock);
        loaded[h.dll] = module;
    }
    if (!module) PN_INFO("[win32k] hook %d: %s did not load", h.type, narrow(h.dll).c_str());
    return module ? module + h.proc : 0;
}

// The hook that comes after `after` in the thread's chain (0: the first). The thread's own come
// first, then those for all threads; of each kind the newest first.
const WindowHook* next_in_chain(u32 tid, i32 type, u32 after) {
    auto& v = hooks().v;
    bool global = false, found = !after;
    if (after)
        for (auto& h : v)
            if (h.id == after) global = !h.tid;
    for (int pass = global; pass < 2; ++pass)
        for (size_t i = v.size(); i--;) {
            const WindowHook& h = v[i];
            if (h.type != type || (h.tid == 0) != (pass == 1) || (h.tid && h.tid != tid) || !runs_here(h)) continue;
            if (found || (pass > static_cast<int>(global)) || h.id < after) return &h;
        }
    return nullptr;
}

// CBTACTIVATESTRUCT and the rest are the same for both kinds of hook; the strings of a window
// being made are not.
struct AnsiCreate {
    u64 at = 0;
    HeapBlock text[2];
    CreateStruct cs;
    struct { u64 cs, after; } cbt;
    explicit AnsiCreate(u64 lp) {
        cs = *gp<CreateStruct>(*gp<u64>(lp));
        u64* names[2] = {&cs.lpszName, &cs.lpszClass};
        for (int i = 0; i < 2; ++i) {
            if (*names[i] < 0x10000 || *gp<u16>(*names[i]) == 0xFFFF) continue;
            std::string s = cp_from_utf16(g_config.acp, std::u16string(gp<char16_t>(*names[i])));
            text[i].alloc(s.size() + 1);
            std::memcpy(gp<void>(text[i].p), s.c_str(), s.size() + 1);
            *names[i] = text[i].p;
        }
        cbt = {reinterpret_cast<u64>(&cs), *gp<u64>(lp + 8)};
        at = reinterpret_cast<u64>(&cbt);
    }
};

// The same structures as a 32-bit program has them, where it can reach them.
struct CreateStruct32 {
    u32 lpCreateParams, hInstance, hMenu, hwndParent;
    i32 cy, cx, y, x, style;
    u32 lpszName, lpszClass, dwExStyle;
};
struct AnsiCreate32 {
    HeapBlock text[2], room{8 + sizeof(CreateStruct32)};
    explicit AnsiCreate32(u64 lp) {
        auto* cs = gp<CreateStruct32>(room.p + 8);
        *cs = *gp<CreateStruct32>(*gp<u32>(lp));
        gp<u32>(room.p)[0] = static_cast<u32>(room.p + 8);
        gp<u32>(room.p)[1] = gp<u32>(lp)[1];
        u32* names[2] = {&cs->lpszName, &cs->lpszClass};
        for (int i = 0; i < 2; ++i) {
            if (*names[i] < 0x10000 || *gp<u16>(*names[i]) == 0xFFFF) continue;
            const std::string s = cp_from_utf16(g_config.acp, std::u16string(gp<char16_t>(*names[i])));
            text[i].alloc(s.size() + 1);
            std::memcpy(gp<void>(text[i].p), s.c_str(), s.size() + 1);
            *names[i] = static_cast<u32>(text[i].p);
        }
    }
};

class Narrow {
    HeapBlock room{64}, text[2];
    enum { None, Create, Message } kind = None;
    u64 wide = 0;

public:
    u64 lp;
    Narrow(i32 type, u32 code, u64 from) : wide(from), lp(from) {
        if (!from) return;
        u32* to = gp<u32>(room.p);
        if (type == WH_CBT && code == HCBT_CREATEWND) {
            kind = Create;
            const CreateStruct& cs = *gp<CreateStruct>(*gp<u64>(from));
            to[0] = static_cast<u32>(room.p + 8);
            to[1] = *gp<u32>(from + 8);
            u32 names[2];
            const u64 given[2] = {cs.lpszName, cs.lpszClass};
            for (int i = 0; i < 2; ++i) {
                names[i] = static_cast<u32>(given[i]);
                if (given[i] < 0x10000) continue;
                const char16_t* s = gp<char16_t>(given[i]);
                const u64 bytes = *s == 0xFFFF ? 4 : (std::char_traits<char16_t>::length(s) + 1) * 2;
                text[i].alloc(bytes);
                std::memcpy(gp<void>(text[i].p), s, bytes);
                names[i] = static_cast<u32>(text[i].p);
            }
            *gp<CreateStruct32>(room.p + 8) = {static_cast<u32>(cs.lpCreateParams), static_cast<u32>(cs.hInstance), static_cast<u32>(cs.hMenu),
                                               static_cast<u32>(cs.hwndParent), cs.cy, cs.cx, cs.y, cs.x, cs.style, names[0], names[1], cs.dwExStyle};
        } else if (type == WH_CBT && code == HCBT_ACTIVATE) {
            to[0] = *gp<u32>(from), to[1] = *gp<u32>(from + 8);
        } else if (type == WH_MOUSE) {  // MOUSEHOOKSTRUCTEX: the place, the window, what was hit, more, the wheel
            to[0] = *gp<u32>(from), to[1] = *gp<u32>(from + 4), to[2] = *gp<u32>(from + 8), to[3] = *gp<u32>(from + 16);
            to[4] = *gp<u32>(from + 24), to[5] = *gp<u32>(from + 32);
        } else if (type == WH_GETMESSAGE || type == WH_MSGFILTER || type == WH_SYSMSGFILTER) {
            kind = Message;
            to[0] = *gp<u32>(from), to[1] = *gp<u32>(from + 8), to[2] = *gp<u32>(from + 0x10), to[3] = *gp<u32>(from + 0x18);
            to[4] = *gp<u32>(from + 0x20), to[5] = *gp<u32>(from + 0x24), to[6] = *gp<u32>(from + 0x28);
        } else {
            return;
        }
        lp = room.p;
    }
    // What the hook may change.
    void back() const {
        const u32* in = gp<u32>(room.p);
        if (kind == Create) {
            CreateStruct& cs = *gp<CreateStruct>(*gp<u64>(wide));
            const CreateStruct32& now = *gp<CreateStruct32>(room.p + 8);
            cs.x = now.x, cs.y = now.y, cs.cx = now.cx, cs.cy = now.cy;
        } else if (kind == Message) {
            // Only what is new: a handle or a parameter may have had more bits.
            auto put = [&](u64 at, u32 v) { if (*gp<u32>(wide + at) != v) *gp<u64>(wide + at) = v; };
            put(0, in[0]);
            *gp<u32>(wide + 8) = in[1];
            put(0x10, in[2]);
            put(0x18, in[3]);
        }
    }
};

// What a hook is called with; for the two about window procedures, a message.
struct HookCall {
    u32 code = 0;
    u64 wp = 0, lp = 0;
    u64 pwnd = 0, result = 0;
};

u64 call_next(Call& c, const HookCall& a, i32 only = -100);

u64 call_one(Call& c, const WindowHook& h, const HookCall& a) {
    W32Thread& t = w32(c);
    const i32 type = h.type;
    const u64 proc = function_of(c, h);
    if (!proc) {
        const u32 before = std::exchange(t.hook, h.id);
        const u64 r = call_next(c, a, type);
        t.hook = before;
        return r;
    }
    struct {
        u64 first;
        u32 second, pad;
        u64 third, fourth, extra, pfn;
    } in{};
    if (type == WH_CALLWNDPROC || type == WH_CALLWNDPROCRET)
        in = {a.pwnd, a.code, 0, a.wp, a.lp, proc, client_pfn(c, type == WH_CALLWNDPROC ? PFN_HookCwp : PFN_HookCwpRet, h.ansi)};
    else
        in = {(a.code & 0xFFFF) | u32(type) << 16, static_cast<u32>(a.wp), 0, a.lp, proc, 0, client_pfn(c, PFN_DispatchHook, h.ansi)};
    std::unique_ptr<AnsiCreate> ansi;
    std::unique_ptr<AnsiCreate32> ansi32;
    if (g_wow && type == WH_CBT && a.code == HCBT_CREATEWND && h.ansi) {
        ansi32 = std::make_unique<AnsiCreate32>(a.lp);
        in.third = ansi32->room.p;
    } else if (type == WH_CBT && a.code == HCBT_CREATEWND && h.ansi) {
        ansi = std::make_unique<AnsiCreate>(a.lp);
        in.third = ansi->at;
    }
    const u64 info = c.th->teb + ci::Teb;
    const u32 before = t.hook;
    const u64 before_lp = t.hook_lp, current = *gp<u64>(info + ci::phkCurrent), result = *gp<u64>(info + ci::hookResult);
    t.hook = h.id;
    t.hook_lp = ansi || ansi32 ? a.lp : 0;
    *gp<u64>(info + ci::phkCurrent) = info;  // CallNextHookEx only looks whether there is one
    if (type == WH_CALLWNDPROCRET) *gp<u64>(info + ci::hookResult) = a.result;
    std::vector<u8> out;
    NTSTATUS s;
    if (g_wow && type != WH_CALLWNDPROC && type != WH_CALLWNDPROCRET) {
        // The first of fnDWORD's is a pointer to a window, which 32-bit programs have in 64 bits, too: the rest would be off by one.
        const struct { u32 code, pad; u64 wp, proc, pfn, none, lp; } narrow{static_cast<u32>(in.first), 0, in.second, in.fourth, in.pfn, 0, in.third};
        s = user_callback(c, CB_fnHkINDWORD, &narrow, sizeof narrow, &out);
    } else {
        s = user_callback(c, CB_fnDWORD, &in, sizeof in, &out);
    }
    // Where the window goes may be changed by the hook.
    if (ansi) {
        auto& cs = *gp<CreateStruct>(*gp<u64>(a.lp));
        cs.x = ansi->cs.x, cs.y = ansi->cs.y, cs.cx = ansi->cs.cx, cs.cy = ansi->cs.cy;
    } else if (ansi32) {
        auto &cs = *gp<CreateStruct32>(*gp<u32>(a.lp)), &now = *gp<CreateStruct32>(ansi32->room.p + 8);
        cs.x = now.x, cs.y = now.y, cs.cx = now.cx, cs.cy = now.cy;
    }
    t.hook = before;
    t.hook_lp = before_lp;
    *gp<u64>(info + ci::phkCurrent) = current;
    *gp<u64>(info + ci::hookResult) = result;
    if (!nt_success(s)) PN_INFO("[win32k] hook %d: callback failed (0x%x)", type, s);
    u64 r = 0;
    if (out.size() >= 8) std::memcpy(&r, out.data(), 8);
    return r;
}

u64 call_next(Call& c, const HookCall& a, i32 only) {
    W32Thread& t = w32(c);
    auto& v = hooks().v;
    auto it = std::find_if(v.begin(), v.end(), [&](const WindowHook& h) { return h.id == t.hook; });
    if (!t.hook || it == v.end() || (only != -100 && it->type != only)) return 0;
    const WindowHook* n = next_in_chain(t.tid, it->type, t.hook);
    if (!n) return 0;
    WindowHook h = *n;
    return call_one(c, h, a);
}

u64 first_hook(Call& c, i32 type, const HookCall& a) {
    const WindowHook* n = next_in_chain(w32(c).tid, type, 0);
    if (!n) return 0;
    WindowHook h = *n;  // the hook may be gone when it returns
    if (g_wow && type != WH_CALLWNDPROC && type != WH_CALLWNDPROCRET) {
        const Narrow narrow(type, a.code, a.lp);
        HookCall b = a;
        b.lp = narrow.lp;
        const u64 r = call_one(c, h, b);
        narrow.back();
        return r;
    }
    return call_one(c, h, a);
}

void changed() { ++hooks().version; }

u64 add_hook(Call& c, i32 type, u64 proc, u32 tid, bool ansi, u64 module = 0, u64 name = 0) {
    if (type < WH_MSGFILTER || type > WH_MOUSE_LL || !proc) {
        set_last_error(c, proc ? 1426 /*ERROR_INVALID_HOOK_FILTER*/ : 1427 /*ERROR_INVALID_FILTER_PROC*/);
        return 0;
    }
    W32Thread& t = w32(c);
    WindowHooks& all = hooks();
    bool text = false;
    if (type == WH_KEYBOARD_LL) {
        // Remote Desktop sends characters to the other computer, too. It is a control, which other programs have in their windows.
        const auto section = AddressSpace::get().section_at(proc);
        text = section && upcase(section->nt_path).ends_with(u"\\MSTSCAX.DLL");
        PN_INFO("[input] a hook for all keys, in %s", section ? narrow(section->nt_path).c_str() : "?");
    }
    all.v.push_back(WindowHook{all.next++, t.tid, tid, static_cast<u32>(current_pid()), type, ansi, proc, own_processor(), text, {}});
    if (tid && module && name && proc > module && !find_thread(tid)) {
        const std::u16string dll = read_ustr(name);
        if (WindowHook& h = all.v.back(); !dll.empty() && dll.size() < std::size(h.dll)) {
            std::memcpy(h.dll, dll.c_str(), (dll.size() + 1) * 2);
            h.proc = proc - module;
        }
    }
    if (type == WH_KEYBOARD_LL) std::memcpy(queue_of(t.tid).keys, input_state().keys, sizeof(queue_of(t.tid).keys));
    changed();
    PN_TRACE("    hook %d for thread %u", type, tid);
    return handle_of(all.v.back().id);
}

}  // namespace

void update_hooks(W32Thread& t) {
    if (!session_has(SLOT_WINDOW_HOOKS)) return;
    WindowHooks& all = hooks();
    u32 version = all.version.load(std::memory_order_acquire);
    if (t.hooks_seen == version) return;
    UserGuard g;
    t.hooks_seen = version;
    t.hooks = 0;
    for (const WindowHook& h : all.v)
        if (runs_here(h) && (!h.tid || h.tid == t.tid)) t.hooks |= bit(h.type);
    // user32 sends messages past the kernel as long as no hook wants them.
    *gp<u32>(t.teb + ci::Teb + ci::fsHooks) = t.hooks;
}

bool hooked(Call& c, i32 type) { return (w32(c).hooks & bit(type)) != 0; }

u64 call_hooks(Call& c, i32 type, u32 code, u64 wp, u64 lp) {
    return hooked(c, type) ? first_hook(c, type, HookCall{code, wp, lp}) : 0;
}

void call_message_hooks(Call& c, i32 type, Window* w, u32 msg, u64 wp, u64 lp, u64 result) {
    if (hooked(c, type)) first_hook(c, type, HookCall{msg, wp, lp, w->pwnd, result});
}

u64 next_message_hook(Call& c, i32 type, Window* w, u32 msg, u64 wp, u64 lp) {
    return call_next(c, HookCall{msg, wp, lp, w->pwnd, *gp<u64>(c.th->teb + ci::Teb + ci::hookResult)}, type);
}

void window_hooks_gone(u32 tid) {
    if (!session_has(SLOT_WINDOW_HOOKS)) return;
    if (std::erase_if(hooks().v, [&](const WindowHook& h) { return h.owner == tid || h.tid == tid; })) changed();
}

// NtUserSetWindowsHookEx(hmod, module's name, tid, type, proc, flags: 2 ANSI) -> hook
NTSYS(NtUserSetWindowsHookEx) { return add_hook(c, static_cast<i32>(c.arg32(3)), c.arg(4), c.arg32(2), (c.arg32(5) & 2) != 0, c.arg(0), c.arg(1)); }

// NtUserSetWindowsHookAW(type, proc, flags): the old form, for the calling thread
NTSYS(NtUserSetWindowsHookAW) { return add_hook(c, static_cast<i32>(c.arg32(0)), c.arg(1), w32(c).tid, (c.arg32(2) & 2) != 0); }

NTSYS(NtUserUnhookWindowsHookEx) {
    if (!std::erase_if(hooks().v, [&](const WindowHook& h) { return handle_of(h.id) == c.arg(0) && h.pid == static_cast<u32>(current_pid()); })) {
        set_last_error(c, 1404);  // ERROR_INVALID_HOOK_HANDLE
        return 0;
    }
    changed();
    return 1;
}

// NtUserUnhookWindowsHook(type, proc)
NTSYS(NtUserUnhookWindowsHook) {
    if (!std::erase_if(hooks().v, [&](const WindowHook& h) { return h.type == static_cast<i32>(c.arg32(0)) && h.proc == c.arg(1) && h.owner == w32(c).tid; }))
        return 0;
    changed();
    return 1;
}

// NtUserCallNextHookEx(code, wParam, lParam, ansi)
NTSYS(NtUserCallNextHookEx) {
    u64 wide = w32(c).hook_lp;  // the strings as the next hook may want them
    return call_next(c, HookCall{c.arg32(0), c.arg(1), wide ? wide : c.arg(2)});
}

// NtUserCallMsgFilter(MSG*, code): a program's own loop shows a message to the filters
NTSYS(NtUserCallMsgFilter) { return call_message_filter(c, c.arg32(1), c.arg(0)); }

bool call_message_filter(Call& c, u32 code, u64 msg) {
    return call_hooks(c, WH_SYSMSGFILTER, code, 0, msg) || call_hooks(c, WH_MSGFILTER, code, 0, msg);
}

static const WindowHook* ll_hook(i32 type) {
    if (!session_has(SLOT_WINDOW_HOOKS)) return nullptr;
    const auto& v = hooks().v;
    for (size_t i = v.size(); i--;) {
        if (v[i].type != type) continue;
        if (Queue* q = find_queue(v[i].owner); q && !hung(*q)) return &v[i];
    }
    return nullptr;
}

static u32 ll_owner(i32 type) {
    const WindowHook* h = ll_hook(type);
    return h ? h->owner : 0;
}
u32 ll_key_hook_owner() { return ll_owner(WH_KEYBOARD_LL); }
u32 ll_mouse_hook_owner() { return ll_owner(WH_MOUSE_LL); }

bool ll_key_hook_wants_text() {
    const WindowHook* h = ll_hook(WH_KEYBOARD_LL);
    return h && h->text;
}

u64 call_ll_key_hooks(Call& c, const LlKey& k) {
    W32Thread& t = w32(c);
    if (t.ll_key_depth >= 4) return 0;
    update_hooks(t);
    if (!hooked(c, WH_KEYBOARD_LL)) return 0;
    Queue& q = queue_of(t.tid);
    set_key(q.keys, static_cast<u8>(k.vk), !(k.flags & 0x80));
    HeapBlock kb(g_wow ? 20 : 24);
    *gp<u32>(kb.p + 0x00) = k.vk;
    *gp<u32>(kb.p + 0x04) = k.scan;
    *gp<u32>(kb.p + 0x08) = k.flags;
    *gp<u32>(kb.p + 0x0C) = k.time;
    if (g_wow) *gp<u32>(kb.p + 0x10) = static_cast<u32>(k.extra);
    else *gp<u64>(kb.p + 0x10) = k.extra;
    ++t.ll_key_depth;
    u64 r = first_hook(c, WH_KEYBOARD_LL, HookCall{0 /*HC_ACTION*/, k.msg, kb.p});
    --t.ll_key_depth;
    return r;
}

void deliver_ll_keys(Call& c, Queue& q) {
    while (!q.ll_keys.empty()) {
        LlKey k = q.ll_keys.front();
        q.ll_keys.pop_front();
        if (!call_ll_key_hooks(c, k)) deliver_legacy_key(k);
    }
}

u64 call_ll_mouse_hooks(Call& c, const LlMouse& m) {
    W32Thread& t = w32(c);
    if (t.ll_mouse_depth >= 4) return 0;
    update_hooks(t);
    if (!hooked(c, WH_MOUSE_LL)) return 0;
    HeapBlock at(g_wow ? 24 : 32);  // MSLLHOOKSTRUCT
    gp<i32>(at.p)[0] = m.x;
    gp<i32>(at.p)[1] = m.y;
    *gp<u32>(at.p + 0x08) = m.data;
    *gp<u32>(at.p + 0x0C) = m.flags;
    *gp<u32>(at.p + 0x10) = m.time;
    if (g_wow) *gp<u32>(at.p + 0x14) = static_cast<u32>(m.extra);
    else *gp<u64>(at.p + 0x18) = m.extra;
    ++t.ll_mouse_depth;
    const u64 r = first_hook(c, WH_MOUSE_LL, HookCall{0 /*HC_ACTION*/, m.msg, at.p});
    --t.ll_mouse_depth;
    return r;
}

void deliver_ll_mice(Call& c, Queue& q) {
    while (!q.ll_mice.empty()) {
        const LlMouse m = q.ll_mice.front();
        q.ll_mice.pop_front();
        if (!call_ll_mouse_hooks(c, m)) deliver_mouse(m);
    }
}

}  // namespace pn::win32k
