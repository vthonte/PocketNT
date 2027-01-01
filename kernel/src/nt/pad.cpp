// Game controllers. The app reads them from Android and sends each state as a line of input. Here each is what Windows makes of an
// Xbox 360 controller, two devices: the one that XInput finds, opens and asks, and a HID device for DirectInput and raw input.
#include "pad.hpp"

#include <poll.h>
#include <sys/timerfd.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../log.hpp"
#include "afd.hpp"
#include "wnf.hpp"
#include "../win32k/host.hpp"
#include "../win32k/session.hpp"
#include "../win32k/window.hpp"

namespace pn {

using namespace win32k;

namespace {

constexpr int kPads = 4;  // as many as XInput knows
constexpr u8 kIsHid = 16;
constexpr NTSTATUS kGone = 0xC000009D;  // STATUS_DEVICE_NOT_CONNECTED
constexpr u8 kXusb[16] = {0xE3, 0xF1, 0x87, 0xEC, 0x3B, 0xC1, 0x00, 0x41, 0xB5, 0xF7, 0x8B, 0x84, 0xD5, 0x42, 0x60, 0xCB};
constexpr const char16_t* kClass = u"#{ec87f1e3-c13b-4100-b5f7-8b84d54260cb}";

struct Pad {
    bool there = false;
    u32 packet = 0;
    u16 buttons = 0;
    u8 trigger[2] = {};
    i16 stick[4] = {};
    u8 motor[2] = {};
};
constexpr u32 kReport = 13;  // the bytes of a HID report, with the number of the report, which is 0
struct Report {
    u32 seq = 0;
    u8 data[kReport] = {};
};
// A program that wants to hear of interfaces: it waits for a WNF state, and then gets the events.
struct Watcher {
    u64 state = 0;
    bool all = false;
    u8 guid[16] = {};
    u32 count = 0;
    svector<u8> events;
};
struct Pads {
    svector<Watcher> watchers;
    Pad pad[kPads];
    Report past[kPads][256];  // what raw input still has to hand out
};
Pads& pads() { return shared_state<Pads>(SLOT_PADS); }

constexpr u8 kHid[16] = {0xB2, 0x55, 0x1E, 0x4D, 0x6F, 0xF1, 0xCF, 0x11, 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30};
constexpr const char16_t* kHidClass = u"#{4d1e55b2-f16f-11cf-88cb-001111000030}";

std::u16string digit(int i) { return std::u16string(1, char16_t(u'0' + i)); }
std::u16string hid_name(int i) { return u"VID_045E&PID_028E&IG_0" + digit(i); }
std::u16string path_of(int i, bool hid) {
    return hid ? u"HID#" + hid_name(i) + u"#PNT" + digit(i) + kHidClass : u"USB#VID_045E&PID_028E#PNT" + digit(i) + kClass;
}
std::u16string id_of(int i, bool hid) { return hid ? u"HID\\" + hid_name(i) + u"\\PNT" + digit(i) : u"USB\\VID_045E&PID_028E\\PNT" + digit(i); }

// ---- The HID device ----

// What HidP_* of hid.dll reads: a head, the capabilities and the collections.
#pragma pack(push, 1)
struct Capability {
    u16 page;
    u8 report, bit;
    u16 bits, count, byte, all_bits;
    u32 field;
    u16 next, collection, collection_page, collection_usage;
    u8 flags, zero[3];
    u32 tokens[8];
    u16 usage[2], strings[2], designators[2], index[2];
    u32 null;
    i32 logical[2], physical[2];
    u32 unit, exponent;
};
struct Preparsed {
    char magic[8];
    u16 usage, page, zero[2];
    struct {
        u16 first, count, last, bytes;
    } kind[3];  // input, output, feature
    u16 collections_at, collections;
    Capability cap[7];
    struct {
        u16 usage, page, parent, children, next, first;
        u32 type;
    } collection;
};
#pragma pack(pop)
static_assert(sizeof(Capability) == 104 && offsetof(Preparsed, cap) == 44);

const Preparsed& preparsed() {
    static const Preparsed all = [] {
        Preparsed p{};
        std::memcpy(p.magic, "HidP KDR", 8);
        p.usage = 5, p.page = 1;  // a gamepad
        p.kind[0] = {0, 7, 7, kReport};
        p.kind[1] = p.kind[2] = {7, 0, 7, 0};
        p.collections_at = sizeof p.cap, p.collections = 1;
        p.collection.usage = 5, p.collection.page = 1, p.collection.type = 1;  // an application
        u16 index = 0;
        auto cap = [&](int i, u16 page, u16 usage, u16 to, u16 byte, u8 bit, u16 bits, u16 count) -> Capability& {
            Capability& c = p.cap[i];
            c.page = page, c.bit = bit, c.bits = bits, c.count = count, c.byte = byte, c.all_bits = bits * count;
            c.field = 2, c.next = static_cast<u16>(byte + (bit + bits * count + 7) / 8);
            c.collection_page = 1, c.collection_usage = 5;
            c.flags = 8 | (to != usage ? 16 : 0);  // absolute, a range
            c.usage[0] = usage, c.usage[1] = to;
            c.index[0] = index, index += to - usage, c.index[1] = index++;
            return c;
        };
        constexpr u16 kAxes[5] = {0x30, 0x31, 0x33, 0x34, 0x32};  // X, Y, Rx, Ry, Z
        for (int i = 0; i < 5; ++i) {
            Capability& c = cap(i, 1, kAxes[i], kAxes[i], static_cast<u16>(1 + i * 2), 0, 16, 1);
            c.logical[1] = c.physical[1] = 0xFFFF;
        }
        cap(5, 9, 1, 10, 11, 0, 1, 10).flags |= 4;  // buttons
        Capability& hat = cap(6, 1, 0x39, 0x39, 12, 2, 4, 1);
        hat.field = 0x42, hat.null = 1, hat.logical[0] = 1, hat.logical[1] = 8, hat.physical[1] = 315, hat.unit = 0x14;
        return p;
    }();
    return all;
}

void make_report(const Pad& p, u8* r) {
    auto put = [&](int at, i32 v) { r[at] = static_cast<u8>(v), r[at + 1] = static_cast<u8>(v >> 8); };
    r[0] = 0;
    put(1, p.stick[0] + 32768), put(3, 32767 - p.stick[1]), put(5, p.stick[2] + 32768), put(7, 32767 - p.stick[3]);
    put(9, std::min(0xFFFF, 0x8000 + (p.trigger[0] - p.trigger[1]) * 0x80));  // the one lowers what the other raises
    // A, B, X, Y, the shoulders, back, start, the sticks
    constexpr u16 kOrder[10] = {0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200, 0x20, 0x10, 0x40, 0x80};
    u32 b = 0;
    for (int i = 0; i < 10; ++i) b |= (p.buttons & kOrder[i] ? 1u : 0u) << i;
    constexpr u8 kHat[16] = {0, 1, 5, 0, 7, 8, 6, 7, 3, 2, 4, 3, 0, 1, 5, 0};  // of up 1, down 2, left 4, right 8
    b |= u32(kHat[p.buttons & 15]) << 10;
    put(11, static_cast<i32>(b));
}

#pragma pack(push, 1)
struct State {
    u16 version;
    u8 there, unknown, input;
    u32 packet;
    u8 type, bytes;  // of the report as the controller sends it: from here on, with more
    u16 buttons;
    u8 trigger[2];
    i16 stick[4];
    u8 more[6];
};
struct Capabilities {
    u16 version;
    u8 type, subtype;
    u16 flags, vendor, product, revision;
    u32 serial;
    u16 buttons;
    u8 trigger[2];
    i16 stick[4];
    u8 more[6];
    u8 motor[2];
};
// The first forms of both: the state for xinput9_1_0.dll, which asks with one byte, and the capabilities for xinput1_1.dll to xinput1_3.dll, which
// games bring along. Capabilities of the first form do not say whose the controller is.
struct FirstState {
    u8 there, zero[2];
    u32 packet;
    u8 more;
    u16 buttons;
    u8 trigger[2];
    i16 stick[4];
};
struct FirstCapabilities {
    u16 version;
    u8 type, subtype;
    u16 buttons;
    u8 trigger[2];
    i16 stick[4];
    u8 more[6];
    u8 motor[2];
};
#pragma pack(pop)

State state_of(const Pad& p) {
    State s{};
    s.version = 0x101, s.there = 1, s.packet = p.packet, s.buttons = p.buttons;
    s.bytes = 20;  // Windows.Gaming.Input takes a state without it for one that says nothing
    std::memcpy(s.trigger, p.trigger, 2), std::memcpy(s.stick, p.stick, 8);
    return s;
}
static_assert(sizeof(State) == 29 && sizeof(Capabilities) == 36 && sizeof(FirstState) == 20 && sizeof(FirstCapabilities) == 24);

}  // namespace

static void tell_watchers(int i, bool there) {
    // The kind of event: GUID_DEVICE_INTERFACE_ARRIVAL and _REMOVAL
    const u8 kind[16] = {static_cast<u8>(there ? 4 : 5), 0x40, 0x3A, 0xCB, 0xF0, 0x46, 0xD0, 0x11, 0xB0, 0x8F, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3F};
    for (auto& w : pads().watchers)
        for (const bool hid : {false, true}) {
            const u8* guid = hid ? kHid : kXusb;
            if (!w.all && std::memcmp(w.guid, guid, 16)) continue;
            // {bytes, whether an answer is wanted, kind@0xC, CM_NOTIFY_EVENT_DATA@0x1C {0 for an interface, 0, class, its name}}
            const std::u16string name = u"\\\\?\\" + path_of(i, hid);
            std::vector<u8> e((0x34 + name.size() * 2 + 2 + 3) & ~size_t{3});
            *reinterpret_cast<u32*>(e.data()) = static_cast<u32>(e.size());
            std::memcpy(&e[0xC], kind, 16);
            std::memcpy(&e[0x24], guid, 16);
            std::memcpy(&e[0x34], name.data(), name.size() * 2);
            if (w.events.size() > 0x8000) w.events.clear(), w.count = 0;  // it does not look
            for (u8 b : e) w.events.push_back(b);
            ++w.count;
            const u32 bytes = static_cast<u32>(4 + w.events.size());
            wnf_publish(w.state, reinterpret_cast<const u8*>(&bytes), 4);
        }
}

NTSTATUS cm_notify(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info) {
    UserGuard g;
    if (code == 0x470800) {  // {the program@0, CM_NOTIFY_FILTER@0x208 {bytes, flags, type, 0, class or handle or device}} -> the state
        if (in_len < 0x228 || out_len < 8) return st::INVALID_PARAMETER;
        const u32 flags = *gp<u32>(in + 0x20C), type = *gp<u32>(in + 0x210);
        const u64 state = wnf_new_name(3, 4);
        *gp<u64>(out) = state, info = 8;
        if (type == 0) {
            Watcher w;
            w.state = state, w.all = flags & 1;
            std::memcpy(w.guid, gp<void>(in + 0x218), 16);
            pads().watchers.push_back(w);
        }
        f.state = std::shared_ptr<u64>(new u64(state), [](u64* p) {
            UserGuard g;
            std::erase_if(pads().watchers, [&](auto& w) { return w.state == *p; });
            wnf_forget(*p);
            delete p;
        });
        return st::SUCCESS;
    }
    if (code == 0x470804 && f.state) {  // {how many, the events}
        const u64 state = *std::static_pointer_cast<u64>(f.state);
        for (auto& w : pads().watchers) {
            if (w.state != state || !w.count) continue;
            const u32 bytes = static_cast<u32>(4 + w.events.size());
            if (out_len < bytes) return st::BUFFER_TOO_SMALL;
            *gp<u32>(out) = w.count;
            std::memcpy(gp<void>(out + 4), &*w.events.begin(), w.events.size());
            w.events.clear(), w.count = 0, info = bytes;
            return st::SUCCESS;
        }
        if (out_len >= 4) *gp<u32>(out) = 0, info = 4;
        return st::SUCCESS;
    }
    return st::INVALID_DEVICE_REQUEST;
}

void pad_line(const char* a) {
    int i = -1, v[7] = {};
    const int n = std::sscanf(a, "%d %d %d %d %d %d %d %d", &i, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]);
    if (i < 0 || i >= kPads || (n != 1 && n != 8)) return;
    Pad& p = pads().pad[i];
    if (n == 1) {
        if (!p.there) return;
        const u32 packet = p.packet;
        p = {};
        p.packet = packet + 1;
        raw_pad_came(i, false), tell_watchers(i, false), tell_of_devices();
        return;
    }
    const bool fresh = !p.there;
    p.there = true;
    p.buttons = static_cast<u16>(v[0]);
    for (int k = 0; k < 2; ++k) p.trigger[k] = static_cast<u8>(v[1 + k]);
    for (int k = 0; k < 4; ++k) p.stick[k] = static_cast<i16>(v[3 + k]);
    ++p.packet;
    Report& r = pads().past[i][p.packet % 256];
    r.seq = p.packet;
    make_report(p, r.data);
    if (fresh) raw_pad_came(i, true), tell_watchers(i, true), tell_of_devices();
    raw_pad(i, p.packet);
}

u32 pad_reports() { return kReport; }

bool pad_report(int i, u32 seq, u8* out) {
    if (i < 0 || i >= kPads || !session_has(SLOT_PADS)) return false;
    std::memcpy(out, pads().past[i][seq % 256].data, kReport);
    return true;
}

u32 pads_there() {
    u32 all = 0;
    for (int i = 0; i < kPads; ++i) all |= u32{pad_there(i)} << i;
    return all;
}

std::u16string pad_id(int i, bool hid) { return id_of(i, hid); }

bool pad_there(int i) { return i >= 0 && i < kPads && session_has(SLOT_PADS) && pads().pad[i].there; }

std::u16string pad_hid_path(int i) { return u"\\\\?\\" + path_of(i, true); }

const void* pad_preparsed(u32& bytes) { return bytes = sizeof(Preparsed), &preparsed(); }

std::u16string pad_interfaces(const u8* guid) {
    std::u16string all;
    const bool hid = !std::memcmp(guid, kHid, 16);
    if ((!hid && std::memcmp(guid, kXusb, 16)) || !session_has(SLOT_PADS)) return all;
    for (int i = 0; i < kPads; ++i)
        if (pads().pad[i].there) all += u"\\\\?\\" + path_of(i, hid) + u'\0';
    return all;
}

bool pad_property(const std::u16string& name, const u8* key, u32 id, u32* head, u32 room) {
    constexpr u32 kString = 0x12, kStrings = 0x2012, kGuid = 0xD, kBool = 0x11, kNumber = 7;  // DEVPROP_TYPE_*
    constexpr u8 kSelf[16] = {0xC8, 0x4F, 0xC3, 0x78, 0x4A, 0x10, 0xCA, 0x4A, 0x9E, 0xA4, 0x52, 0x4D, 0x52, 0x99, 0x6E, 0x57};
    constexpr u8 kInterface[16] = {0x6E, 0x51, 0x6E, 0x02, 0x14, 0xB8, 0x4B, 0x41, 0x83, 0xCD, 0x85, 0x6D, 0x6F, 0xEF, 0x48, 0x22};
    constexpr u8 kDevice[16] = {0x4E, 0x25, 0x5C, 0xA4, 0x1C, 0xDF, 0xFD, 0x4E, 0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0};
    constexpr u8 kStatus[16] = {0xC5, 0xA6, 0x40, 0x43, 0xFA, 0x93, 0x06, 0x47, 0x97, 0x2C, 0x7B, 0x64, 0x80, 0x08, 0xA5, 0xA7};
    constexpr u8 kXnaClass[16] = {0x65, 0xA3, 0x1C, 0xD6, 0xF4, 0x5A, 0x86, 0x44, 0x99, 0x8B, 0x9D, 0xB4, 0x73, 0x4C, 0x6C, 0xA3};
    constexpr u8 kHidSetup[16] = {0xA0, 0x17, 0x5A, 0x74, 0xD3, 0x74, 0xD0, 0x11, 0xB6, 0xFE, 0x00, 0xA0, 0xC9, 0x0F, 0x57, 0xDA};
    constexpr u8 kContainer[16] = {0x06, 0xD2, 0x7E, 0x8C, 0x8A, 0x3F, 0x27, 0x48, 0xB3, 0xAB, 0xAE, 0x9E, 0x1F, 0xAE, 0xFC, 0x6C};
    const std::u16string upper = upcase(name);
    int which = -1;
    bool hid = false;
    for (int k = 0; k < kPads * 2; ++k)
        if (pad_there(k / 2) && (upper == upcase(id_of(k / 2, k & 1)) || (upper.size() > 4 && upper.substr(4) == upcase(path_of(k / 2, k & 1)))))
            which = k / 2, hid = k & 1;
    if (which < 0) return false;
    if (!key) {  // CM_DRP_*, the same by their older numbers, with the types of the registry
        constexpr u32 kOld[][2] = {{1, 2}, {2, 3}, {3, 4}, {5, 6}, {8, 9}, {9, 10}, {0xC, 13}, {0xD, 14}, {0x17, 24}};
        for (auto& o : kOld) {
            if (o[0] != id) continue;
            if (id == 9) {
                head[2] = sizeof kPadClass, head[3] = 1;
                if (room < 16 + sizeof kPadClass) return head[1] = static_cast<u32>(st::BUFFER_TOO_SMALL), true;
                return std::memcpy(head + 4, hid ? kPadHidClass : kPadClass, sizeof kPadClass), true;
            }
            pad_property(name, kDevice, o[1], head, room);
            head[3] = head[3] == kStrings ? 7 : 1;
            return true;
        }
        return head[1] = 0xC0000225, true;
    }
    u32 type = 0;
    std::vector<u8> value;
    auto bytes = [&](u32 t, const void* p, size_t n) { type = t, value.assign(static_cast<const u8*>(p), static_cast<const u8*>(p) + n); };
    auto text = [&](u32 t, std::u16string s) { s += u'\0', bytes(t, s.data(), s.size() * 2); };
    const u8 yes = 0xFF;
    const u32 zero = 0, running = 0x180200A;  // DN_DRIVER_LOADED, DN_STARTED and that it can be removed
    if (!std::memcmp(key, kSelf, 16) && id == 256) text(kString, id_of(which, hid));
    else if (!std::memcmp(key, kInterface, 16) && id == 3) bytes(kBool, &yes, 1);
    else if (!std::memcmp(key, kInterface, 16) && id == 4) bytes(kGuid, hid ? kHid : kXusb, 16);
    else if (!std::memcmp(key, kStatus, 16) && id == 2) bytes(kNumber, &running, 4);
    else if (!std::memcmp(key, kStatus, 16) && id == 3) bytes(kNumber, &zero, 4);
    else if (!std::memcmp(key, kStatus, 16) && id == 8) text(kString, hid ? id_of(which, false) : u"USB\\ROOT_HUB30\\PNT");
    else if (!std::memcmp(key, kStatus, 16) && id == 9 && !hid) text(kStrings, id_of(which, true) + u'\0');
    else if (!std::memcmp(key, kContainer, 16) && id == 2) {
        const u8 own[16] = {'P', 'o', 'c', 'k', 'e', 't', 'N', 0x4E, 0x80, 'p', 'a', 'd', 0, 0, 0, static_cast<u8>(which)};
        bytes(kGuid, own, 16);
    } else if (!std::memcmp(key, kDevice, 16)) {
        auto list = [&](std::initializer_list<const char16_t*> all) {
            std::u16string s;
            for (auto* one : all) s += one, s += u'\0';
            text(kStrings, s);
        };
        if (id == 2 || (id == 14 && !hid)) text(kString, hid ? u"HID-compliant game controller" : u"Xbox 360 Controller for Windows");
        else if (id == 3 && hid) list({(u"HID\\" + hid_name(which)).c_str(), u"HID_DEVICE_SYSTEM_GAME", u"HID_DEVICE_UP:0001_U:0005", u"HID_DEVICE"});
        else if (id == 3) list({u"USB\\VID_045E&PID_028E&REV_0114", u"USB\\VID_045E&PID_028E"});
        else if (id == 4 && !hid) list({u"USB\\MS_COMP_XUSB10", u"USB\\Class_FF&SubClass_5D&Prot_01"});
        else if (id == 6 && !hid) text(kString, u"xusb22");
        else if (id == 9) text(kString, hid ? u"HIDClass" : u"XnaComposite");
        else if (id == 10) bytes(kGuid, hid ? kHidSetup : kXnaClass, 16);
        else if (id == 13) text(kString, u"Microsoft");
        else if (id == 24) text(kString, hid ? u"HID" : u"USB");
    }
    if (!type) return head[1] = 0xC0000225, true;  // STATUS_NOT_FOUND
    head[2] = static_cast<u32>(value.size()), head[3] = type;
    if (room < 16 + value.size()) return head[1] = static_cast<u32>(st::BUFFER_TOO_SMALL), true;
    std::memcpy(head + 4, value.data(), value.size());
    return true;
}

bool pad_motors(int i, u8& strong, u8& weak) {
    if (i >= kPads || !session_has(SLOT_PADS) || !pads().pad[i].there) return false;
    strong = pads().pad[i].motor[0], weak = pads().pad[i].motor[1];
    return true;
}

bool pad_open(const std::u16string& name, File& f) {
    for (int k = 0; k < kPads * 2; ++k) {
        if (!pad_there(k / 2) || upcase(name) != upcase(path_of(k / 2, k & 1))) continue;
        f.con = static_cast<u8>(k / 2 | (k & 1 ? kIsHid : 0));
        // Who reads a report or waits for a state wants the next one, and that comes from another process: this looks for it.
        attach_watch(f, timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
        f.state = std::make_shared<u32>(pads().pad[k / 2].packet - (k & 1 ? 0 : 1));  // the first state is told at once
        return true;
    }
    return false;
}

static void clock(File& f, bool on) {
    const itimerspec t{{0, on ? 4000000 : 0}, {0, on ? 4000000 : 0}};
    timerfd_settime(watch_fd(f), 0, &t, nullptr);
}

NTSTATUS pad_read(Call& c, const std::shared_ptr<File>& f, u64 to, u32 len) {
    if (!(f->con & kIsHid)) return st::INVALID_DEVICE_REQUEST;
    if (len < kReport) return st::INVALID_PARAMETER;
    clock(*f, true);
    return submit_io(c, f, POLLIN, [w = std::weak_ptr<File>(f), to](NTSTATUS& s, u64& info, NTSTATUS end) {
        const auto f = w.lock();
        if (!f) return s = end ? end : kGone, true;
        drain_watch(*f);
        const int i = f->con & 15;
        u32& seen = *std::static_pointer_cast<u32>(f->state);
        const Pad& p = pads().pad[i];
        s = end;
        if (!end && !p.there) s = kGone;
        if (!end && p.there) {
            if (p.packet == seen) return false;
            if (p.packet - seen > 64) seen = p.packet - 1;  // it has not looked for long
            pad_report(i, ++seen, gp<u8>(to));
            s = st::SUCCESS, info = kReport;
        }
        clock(*f, false);
        return true;
    });
}

// The state as soon as it is another than the last that was told: Windows.Gaming.Input asks for nothing else.
NTSTATUS pad_wait(Call& c, const std::shared_ptr<File>& f, u64 to, u32 len) {
    if (f->con & kIsHid) return st::INVALID_DEVICE_REQUEST;
    if (len < sizeof(State)) return st::BUFFER_TOO_SMALL;
    clock(*f, true);
    return submit_io(c, f, POLLIN, [w = std::weak_ptr<File>(f), to](NTSTATUS& s, u64& info, NTSTATUS end) {
        const auto f = w.lock();
        if (!f) return s = end ? end : kGone, true;
        drain_watch(*f);
        const Pad& p = pads().pad[f->con % kPads];
        u32& seen = *std::static_pointer_cast<u32>(f->state);
        s = end;
        if (!end && !p.there) s = kGone;
        if (!end && p.there) {
            if (p.packet == seen) return false;
            const State now = state_of(p);
            seen = now.packet;
            std::memcpy(gp<void>(to), &now, sizeof now);
            s = st::SUCCESS, info = sizeof now;
        }
        clock(*f, false);
        return true;
    });
}

NTSTATUS hid_ioctl(int i, u32 code, u64 out, u32 out_len, u64& info) {
    auto give = [&](const void* p, size_t n) {
        if (out_len < n) return st::BUFFER_TOO_SMALL;
        std::memcpy(gp<void>(out), p, info = n);
        return st::SUCCESS;
    };
    auto text = [&](const std::u16string& s) { return give(s.c_str(), s.size() * 2 + 2); };
    switch (code) {
    case 0xB01A8: {  // of the collection: {bytes of its description, polled, vendor, product, version}
        const u16 is[6] = {sizeof(Preparsed), 0, 0, 0x045E, 0x028E, 0x0114};
        return give(is, sizeof is);
    }
    case 0xB0193: return give(&preparsed(), sizeof(Preparsed));
    case 0xB01BA: return text(u"Microsoft");
    case 0xB01BE: return text(u"Controller (XBOX 360 For Windows)");
    case 0xB01A2: {  // what it is like now
        u8 r[kReport];
        make_report(pads().pad[i], r);
        return give(r, sizeof r);
    }
    case 0xB01A0: {  // how many reports are kept for a reader
        const u32 is = 64;
        return give(&is, sizeof is);
    }
    case 0xB01A4: case 0xB0197: return st::SUCCESS;
    case 0xB019C: return st::INVALID_DEVICE_REQUEST;  // how often to poll it: it is not polled, and DirectInput would wait for a report at once
    }
    PN_INFO("[pad] HID request %x not supported, %u bytes out", code, out_len);
    return st::INVALID_DEVICE_REQUEST;
}

NTSTATUS pad_ioctl(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info) {
    UserGuard g;
    Pad& p = pads().pad[f.con % kPads];
    if (!p.there) return kGone;
    if (f.con & kIsHid) return hid_ioctl(f.con & 15, code, out, out_len, info);
    auto give = [&](const auto& what) {
        if (out_len < sizeof what) return st::BUFFER_TOO_SMALL;
        std::memcpy(gp<void>(out), &what, info = sizeof what);
        return st::SUCCESS;
    };
    switch (code) {
    case 0x80006000: {  // what it is: {version, how many controllers, 5 bytes, vendor, product}
        const u8 is[12] = {3, 1, 1, 0, 0, 0, 0, 0, 0x5E, 0x04, 0x8E, 0x02};
        return give(is);
    }
    case 0x8000E00C: {
        if (out_len >= sizeof(FirstState) && out_len < sizeof(State)) {
            FirstState s{};
            s.there = 1, s.packet = p.packet, s.buttons = p.buttons;
            std::memcpy(s.trigger, p.trigger, 2), std::memcpy(s.stick, p.stick, 8);
            return give(s);
        }
        return give(state_of(p));
    }
    case 0x8000E004: {
        auto can = [&](auto s) {
            s.type = 1, s.subtype = 1, s.buttons = 0xF7FF;
            for (auto& t : s.trigger) t = 255;
            for (auto& t : s.stick) t = static_cast<i16>(0xFFC0);
            s.motor[0] = s.motor[1] = 255;
            return s;
        };
        if (out_len >= sizeof(FirstCapabilities) && out_len < sizeof(Capabilities)) {
            FirstCapabilities s{};
            s.version = 0x101;
            return give(can(s));
        }
        Capabilities s{};
        s.version = 0x102, s.flags = 1 /* it can shake */, s.vendor = 0x45E, s.product = 0x28E, s.revision = 0x114;
        return give(can(s));
    }
    case 0x8000E008: {  // which quarter of its ring is lit
        const u8 is[3] = {1, 1, static_cast<u8>(6 + f.con)};
        return give(is);
    }
    case 0x8000E018: {  // its battery: it has a cable, and that is full
        const u8 is[4] = {2, 1, 1, 3};
        return give(is);
    }
    case 0x8000A010: {  // {which, light, the strong motor, the weak one, 1 to set the light and 2 the motors}
        if (in_len < 5) return st::INVALID_PARAMETER;
        const u8* a = gp<u8>(in);
        if ((a[4] & 2) && (p.motor[0] != a[2] || p.motor[1] != a[3])) {
            p.motor[0] = a[2], p.motor[1] = a[3];
            display().ev.notify_all();
        }
        return st::SUCCESS;
    }
    }
    PN_INFO("[pad] request %x not supported, %u bytes in (%x), %u out", code, in_len, in_len >= 4 ? *gp<u32>(in) : 0, out_len);
    return st::INVALID_DEVICE_REQUEST;
}

}  // namespace pn
