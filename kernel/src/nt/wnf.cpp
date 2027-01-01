// The Windows Notification Facility: states with a name (a number) that hold a little data and that
// anyone can publish and subscribe to. Services say through them that they are ready.
//
// A process registers one event. When a state it subscribed to changes, the event is set, and ntdll
// collects what is new with NtGetCompleteWnfStateSubscription. Data scopes are not kept apart: there
// is one user and one session. States that Windows keeps across restarts begin empty here, but for those of its first setup.
#include <unistd.h>

#include <algorithm>

#include "../ke.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "nsi.hpp"
#include "wnf.hpp"

namespace pn {

using namespace win32k;

namespace {

constexpr u32 kDataAvailable = 1;
constexpr u32 kMaxData = 0x1000;
constexpr u64 kNameKey = 0x41C64E6DA3BC0074ull;  // names go around scrambled with this
// How well connected the network is, 8 bytes: flags (0x20: the internet), what it costs (NLM_CONNECTION_COST, 1: nothing).
// GetNetworkConnectivityHint reads it. The service that says it goes by tables of the network store's that there are not.
constexpr u64 kConnectivity = 0x418B0223A3BC2075ull;
constexpr u32 kConnected[2] = {0x20, 1};
bool online() {
    auto all = interfaces();
    return std::any_of(all.begin(), all.end(), [](auto& i) { return i.gateway; });
}
// Windows' first setup is over, 4 bytes each, as a PC has them. OOBEComplete goes by the first.
constexpr u64 kSetupOver[] = {0x0D83063EA3BC2475ull, 0x41960B29A3BC0C75ull};
constexpr NTSTATUS kNoMoreEntries = 0x8000001A;

struct WnfState {
    u32 stamp = 0;  // how often it was published
    svector<u8> data;
};

struct Subscription {
    u64 id = 0, name = 0, pid = 0;
    u32 seen = 0;  // the last stamp that was delivered
    u32 events = 0;
};

struct Shared {
    smap<u64, WnfState> states;
    svector<Subscription> subscriptions;
    u64 next_id = 1;
    u32 next_name = 1;
    Shared() {
        for (u64 name : kSetupOver) states[name] = {1, {1, 0, 0, 0}};
    }
};

Shared& shared() { return shared_state<Shared>(SLOT_WNF); }  // the ke lock guards it; call before taking that

struct DeliveryDescriptor {
    u64 SubscriptionId, StateName;
    u32 ChangeStamp, StateDataSize, EventMask;
    u8 TypeId[16];
    u32 StateDataOffset;
};
static_assert(sizeof(DeliveryDescriptor) == 0x30);

std::shared_ptr<Event>& own_event() {
    static auto* e = new std::shared_ptr<Event>;
    return *e;
}

u32 stamp_of(Shared& sh, u64 name) {
    auto& states = sh.states;
    auto it = states.find(name);
    return it == states.end() ? 0 : it->second.stamp;
}

bool pending(Shared& sh, const Subscription& s) { return (s.events & kDataAvailable) && stamp_of(sh, s.name) > s.seen; }

void notify_self() {
    std::shared_ptr<Event> event;
    {
        ke::Guard g;
        event = own_event();
    }
    if (!event) return;
    std::lock_guard lk(wait_mutex());
    event->set(true);
}

}  // namespace

// NtSetWnfProcessNotificationEvent(event)
NTSYS(NtSetWnfProcessNotificationEvent) {
    NTSTATUS s;
    auto event = ref_as<Event>(c.arg(0), ObjType::Event, s);
    if (!event) return s;
    std::lock_guard lk(wait_mutex());
    if (!ke::share(event)) return st::INVALID_PARAMETER;
    ke::Guard g;
    own_event() = event;
    for (ke::Cell* p : ke::processes())
        if (p->host_pid == getpid()) p->wnf_event = event->cell;
    return st::SUCCESS;
}

NTSTATUS wnf_publish(u64 name, const u8* data, u32 size, const u32* stamp) {
    bool self = false;
    u32 new_stamp = 0;
    int matched = 0, no_evt = 0;
    {
        Shared& sh = shared();
        ke::Guard g;
        WnfState& state = sh.states[name];
        if (stamp && *stamp != state.stamp) return st::UNSUCCESSFUL;
        state.data.assign(data, data + size);
        new_stamp = ++state.stamp;
        PN_TRACE("    state %llx: %u bytes, change %u", (unsigned long long)name, size, state.stamp);

        auto live = ke::processes();
        std::erase_if(sh.subscriptions, [&](const Subscription& s) {
            return std::none_of(live.begin(), live.end(), [&](ke::Cell* p) { return p->pid == s.pid; });
        });
        for (ke::Cell* p : live) {
            const bool want = std::any_of(sh.subscriptions.begin(), sh.subscriptions.end(),
                                          [&](const Subscription& s) { return s.pid == p->pid && s.name == name && pending(sh, s); });
            if (!want) continue;
            if (!p->wnf_event) { no_evt++; continue; }
            matched++;
            if (p->host_pid == getpid()) {
                self = true;
            } else {
                p->wnf_event->state = true;
                ke::changed(p->wnf_event);
            }
        }
    }
    if ((name >> 32) == 0x41c64e6dull && (size >= 16 || name == 0x41c64e6da3a1d845ull)) {
        std::string hx;
        char b[16];
        for (u32 i = 0; i + 4 <= std::min<u32>(size, 64); i += 4) {
            u32 v; std::memcpy(&v, data + i, 4);
            std::snprintf(b, sizeof(b), "%08x ", v); hx += b;
        }
        PN_INFO("[wnf] pub %llx stamp=%u sz=%u matched=%d no_evt=%d self=%d data=%s",
                (unsigned long long)name, new_stamp, size, matched, no_evt, (int)self, hx.c_str());
    }
    if (self) notify_self();
    return st::SUCCESS;
}

u64 wnf_new_name(u32 lifetime, u32 scope) {
    Shared& sh = shared();
    ke::Guard g;
    const u64 name = (1 | (lifetime & 3) << 4 | (scope & 15) << 6 | static_cast<u64>(sh.next_name++) << 11) ^ kNameKey;
    sh.states[name];
    return name;
}

void wnf_forget(u64 name) {
    Shared& sh = shared();
    ke::Guard g;
    sh.states.erase(name);
}

u64 wnf_name(u32 number) { return static_cast<u32>((1 | number << 11) ^ kNameKey); }

void wnf_set(u64 name, const void* data, u32 size) {
    auto* bytes = static_cast<const u8*>(data);
    {
        Shared& sh = shared();
        ke::Guard g;
        const WnfState& state = sh.states[name];
        if (state.stamp && std::equal(state.data.begin(), state.data.end(), bytes, bytes + size)) return;
    }
    wnf_publish(name, bytes, size);
}

// NtUpdateWnfStateData(name, data, size, type, scope, matching stamp, check stamp)
NTSYS(NtUpdateWnfStateData) {
    const u64 name = *gp<u64>(c.arg(0));
    const u32 size = c.arg(1) ? c.arg32(2) : 0, stamp = c.arg32(5);
    if (size > kMaxData) return st::INVALID_PARAMETER;
    const bool replace = name == kConnectivity && size == sizeof kConnected && !*gp<u32>(c.arg(1)) && online();
    return wnf_publish(name, replace ? reinterpret_cast<const u8*>(kConnected) : gp<u8>(c.arg(1)), size, c.arg32(6) ? &stamp : nullptr);
}

// NtQueryWnfStateData(name, type, scope, stamp*, buffer, size*)
NTSYS(NtQueryWnfStateData) {
    if (!c.arg(5) || !c.arg(3)) return st::INVALID_PARAMETER;
    const bool connected = *gp<u64>(c.arg(0)) == kConnectivity && *gp<u32>(c.arg(5)) >= sizeof kConnected && online();
    Shared& sh = shared();
    ke::Guard g;
    auto& states = sh.states;
    auto it = states.find(*gp<u64>(c.arg(0)));
    u32 room = *gp<u32>(c.arg(5)), size = it == states.end() ? 0 : static_cast<u32>(it->second.data.size());
    *gp<u32>(c.arg(5)) = size;
    *gp<u32>(c.arg(3)) = it == states.end() ? 0 : it->second.stamp;
    if (!size && connected) {  // asked before the service has said it
        *gp<u32>(c.arg(5)) = sizeof kConnected;
        std::memcpy(gp<void>(c.arg(4)), kConnected, sizeof kConnected);
        return st::SUCCESS;
    }
    if (size > room) return st::BUFFER_TOO_SMALL;
    if (size) std::memcpy(gp<void>(c.arg(4)), it->second.data.data(), size);
    return st::SUCCESS;
}

// NtQueryWnfStateNameInformation(name, class, scope, buffer, size): 0 whether the name exists,
// 1 whether it has subscribers, 2 whether all of them have seen the latest data
NTSYS(NtQueryWnfStateNameInformation) {
    if (c.arg32(4) < 4 || !c.arg(3)) return st::BUFFER_TOO_SMALL;
    u64 name = *gp<u64>(c.arg(0));
    Shared& sh = shared();
    ke::Guard g;
    bool any = false, waiting = false;
    for (const Subscription& s : sh.subscriptions)
        if (s.name == name) any = true, waiting |= pending(sh, s);
    if ((name >> 32) == 0x41c64e6dull) {
        PN_INFO("[wnf] qinfo %llx cls=%u any=%d wait=%d", (unsigned long long)name, c.arg32(1), (int)any, (int)waiting);
    }
    switch (c.arg32(1)) {
        case 0: *gp<u32>(c.arg(3)) = sh.states.count(name) || any; return st::SUCCESS;
        case 1: *gp<u32>(c.arg(3)) = any; return st::SUCCESS;
        case 2: *gp<u32>(c.arg(3)) = !waiting; return st::SUCCESS;
    }
    return st::INVALID_PARAMETER;
}

// NtSubscribeWnfStateChange(name, seen stamp, events, id*). Once per process and name; again to change it.
NTSYS(NtSubscribeWnfStateChange) {
    u64 name = *gp<u64>(c.arg(0)), pid = static_cast<u64>(getpid()) * 8;
    u32 seen = c.arg32(1), events = c.arg32(2);
    bool now;
    {
        Shared& sh = shared();
        ke::Guard g;
        auto it = std::find_if(sh.subscriptions.begin(), sh.subscriptions.end(),
                               [&](const Subscription& s) { return s.pid == pid && s.name == name; });
        if (it == sh.subscriptions.end()) {
            sh.subscriptions.push_back({sh.next_id++, name, pid, 0, 0});
            it = std::prev(sh.subscriptions.end());
        }
        it->seen = seen;
        it->events = events;
        if (c.arg(3)) *gp<u64>(c.arg(3)) = it->id;
        now = pending(sh, *it);
        PN_TRACE("    subscribes to %llx after change %u, events 0x%x", (unsigned long long)name, it->seen, it->events);
    }
    if ((name >> 32) == 0x41c64e6dull || (events & ~1u)) {
        PN_INFO("[wnf] sub %llx seen=%u events=0x%x now=%d", (unsigned long long)name, seen, events, (int)now);
    }
    if (now) notify_self();
    return st::SUCCESS;
}

NTSYS(NtUnsubscribeWnfStateChange) {
    u64 name = *gp<u64>(c.arg(0)), pid = static_cast<u64>(getpid()) * 8;
    Shared& sh = shared();
    ke::Guard g;
    std::erase_if(sh.subscriptions, [&](const Subscription& s) { return s.pid == pid && s.name == name; });
    return st::SUCCESS;
}

// NtGetCompleteWnfStateSubscription(old name*, old id*, old events, old status, descriptor, size):
// says how the last delivery went and gets the next one.
NTSYS(NtGetCompleteWnfStateSubscription) {
    u64 pid = static_cast<u64>(getpid()) * 8;
    Shared& sh = shared();
    ke::Guard g;
    if (c.arg(1) && c.arg32(3) >> 31) {  // deliver it again
        u64 id = *gp<u64>(c.arg(1));
        for (Subscription& s : sh.subscriptions)
            if (s.id == id && s.pid == pid && s.seen) --s.seen;
    }
    if (!c.arg(4)) return st::SUCCESS;
    for (Subscription& s : sh.subscriptions) {
        if (s.pid != pid || !pending(sh, s)) continue;
        const WnfState& state = sh.states[s.name];
        u32 size = static_cast<u32>(state.data.size());
        if (c.arg32(5) < sizeof(DeliveryDescriptor) + size) return st::BUFFER_TOO_SMALL;
        auto* d = gp<DeliveryDescriptor>(c.arg(4));
        *d = {s.id, s.name, state.stamp, size, kDataAvailable, {}, sizeof(DeliveryDescriptor)};
        if (size) std::memcpy(d + 1, state.data.data(), size);
        s.seen = state.stamp;
        if ((s.name >> 32) == 0x41c64e6dull) {
            PN_INFO("[wnf] deliver %llx stamp=%u sz=%u", (unsigned long long)s.name, state.stamp, size);
        }
        return st::SUCCESS;
    }
    return kNoMoreEntries;
}

// NtCreateWnfStateName(name*, lifetime, scope, permanent data, type, max size, security)
NTSYS(NtCreateWnfStateName) {
    *gp<u64>(c.arg(0)) = wnf_new_name(c.arg32(1), c.arg32(2));
    return st::SUCCESS;
}

NTSYS(NtDeleteWnfStateName) {
    wnf_forget(*gp<u64>(c.arg(0)));
    return st::SUCCESS;
}

NTSYS(NtDeleteWnfStateData) {
    Shared& sh = shared();
    ke::Guard g;
    auto it = sh.states.find(*gp<u64>(c.arg(0)));
    if (it != sh.states.end()) it->second.data.clear();
    return st::SUCCESS;
}

}  // namespace pn
