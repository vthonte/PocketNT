// DirectComposition's kernel half: surfaces that swap chains present to, and channels, through which
// dcomp.dll describes a tree of visuals. No DWM draws that tree here. The process that made it
// does, into an overlay of its window that the session host puts on top of the window's surface.
#include "dcomp.hpp"

#include <linux/memfd.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

#include "../boot.hpp"
#include "../image.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "blend.hpp"
#include "draw.hpp"
#include "dxgk.hpp"
#include "gpu.hpp"
#include "internal.hpp"
#include "win32k.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

// Resource types and property numbers, as dcomp.dll of Windows 11 24H2 (26100.4349) sends them.
enum : u32 {
    kAnimation = 2, kSurfaceRef = 41, kEffectGroup = 57, kRectangleClip = 126, kRotate = 135, kScale = 139,
    kSection = 156, kTranslate = 176, kVisual = 182,
    // Of Windows.UI.Composition, 26H2 only: the number there and 2000.
    kColourBrush = 2022, kTransform = 2030, kFormula = 2058, kTracker = 2088, kBinding = 2089, kNineGrid = 2111, kProperties = 2122,
    kSprite = 2164, kSurfaceBrush = 2167,
};
// 26H2 has other numbers for some of the types, and the same for properties and commands.
u32 known_type(u32 t) {
    if (g_config.build < 26300 || t == kAnimation || t == kSurfaceRef) return t;
    switch (t) {
    case 56: return kEffectGroup;
    case 125: return kRectangleClip;
    case 134: return kRotate;
    case 138: return kScale;
    case 155: return kSection;
    case 174: return kTranslate;
    case 180: return kVisual;
    default: return t + 2000;
    }
}
namespace vis { enum : u32 {
    OffsetX = 1, OffsetY = 2, Transform = 4, Effect = 6, Clip = 7, Mode = 10, Content = 11, Matrix = 12, ClipRect = 13, Opacity = 26,
    Visible = 38, Root = 52,
    // Vectors of Windows.UI.Composition. The shares are of the parent's size, and the others come on top of them.
    Offset = 28, Size = 29, OffsetShare = 30, SizeShare = 31 }; }
// The anchor is a share of the visual's size; the scale and the angle are around the centre.
namespace turn { enum : u32 { Anchor = 1, Centre = 2, Angle = 5, Axis = 7, Scale = 8, Matrix = 9 }; }
// Insets are from the edges of what is clipped: four floats, and each by itself where an edge has its place.
namespace clip { enum : u32 { Left = 5, Top = 6, Right = 7, Bottom = 8, Insets = 17, IsInset = 21 }; }
// What a sprite is painted with, and for a brush made of a surface: where in the surface its picture is, in whole numbers (2 is the
// part of it that has changed). It is shown as large as it is, or as the sprite: exactly, inside of it or around it; what is left
// over is shared out by the two alignments.
namespace sprite { enum : u32 { Brush = 52 }; }
namespace brush { enum : u32 { Surface = 0, Part = 1, AlignX = 3, AlignY = 4, Stretch = 5 }; }
enum : i64 { kNone, kFill, kUniform, kUniformToFill };
constexpr i64 kInvert = 1;  // a visual's mode
namespace colour { enum : u32 { Rgba = 0 }; }
namespace nine { enum : u32 { Bottom = 0, Hollow = 2, Left = 3, Right = 5, Source = 7, Top = 8 }; }
// A drawn surface (type 116 of 26H2): its textures, and where in a section the geometry is.
namespace drawn { enum : u32 { Textures = 0, Section = 2, Offset = 3, Size = 4 }; }
// A formula gives a property of another resource its value, or a part of it ("Offset.X"), from the time it runs until it stops.
namespace formula { enum : u32 {
    Type = 0, Runs = 1, Target = 2, Property = 3, Part = 5, Stops = 6, Section = 10, Offset = 11, Size = 12, Sources = 13, Inputs = 14 }; }
// A tracker goes to X and Y, or that much further, within its limits if it is not free of them. Or it takes a scale, and a point of
// what it shows stays where it is. The limits are vectors, but come as numbers, at the places after theirs.
namespace tracker { enum : u32 {
    Position = 1, Scale = 2, X = 8, Free = 10, ByX = 14, ByFree = 16, Least = 23, Most = 26, Smallest = 29, Largest = 30, Zoom = 31,
    Zoomed = 32, ZoomX = 35, Rounds = 60 }; }
namespace anim { enum : u32 { Section = 0, Offset = 1, Size = 2 }; }

struct Surface : pn::Object {
    static constexpr char kKind[] = "composition surface";
    Surface() : pn::Object(pn::ObjType::Other) { kind = kKind; }
    std::mutex mu;
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Semaphore> slot;  // of the swap chain, see frame_slot_of
    const u64 id = [] {
        static std::atomic<u64> last{0};
        return ++last;
    }();
    u64 count = 0;
    static inline std::atomic<int> textured{0};  // those with a texture that the program draws on
    ~Surface() { set(nullptr); }
    // changed: where it is not like the one before.
    void set(std::shared_ptr<Frame> f, const Rect& changed = {}) {
        std::lock_guard lk(mu);
        textured += int(f && f->live) - int(frame && frame->live);
        if (f && !f->live) {
            const bool like = frame && frame->surface == id && frame->width == f->width && frame->height == f->height;
            f->surface = id;
            f->serial = ++count;
            for (size_t i = 0; i < std::size(f->recent); ++i)
                f->recent[i] = !like ? Rect{0, 0, f->width, f->height} : i ? unite(changed, frame->recent[i - 1]) : changed;
        }
        frame = std::move(f);
    }
    std::shared_ptr<Frame> get() {
        std::lock_guard lk(mu);
        return frame;
    }
};
struct Target : pn::Object {
    static constexpr char kKind[] = "composition target";
    Target() : pn::Object(pn::ObjType::Other) { kind = kKind; }
    u64 hwnd = 0;
};

// What a program made in a channel: a visual, a transform, a surface... Its properties are numbered.
struct Resource {
    using Ref = std::shared_ptr<Resource>;
    struct Moving {
        Ref how;
        u64 since;
    };
    u32 type = 0;
    std::shared_ptr<pn::Object> object;  // the kernel object it stands for
    std::map<u32, i64> ints;
    std::map<u32, float> floats;
    std::map<u32, std::vector<u8>> buffers;
    std::map<u32, Ref> refs;
    std::map<u32, std::vector<Ref>> lists;
    std::map<u32, Moving> moving;            // animated floats
    std::vector<Ref> children;               // from the bottom up
    std::shared_ptr<const u8> section;       // of the type kSection
    u64 section_size = 0;

    Ref ref(u32 k) const {
        auto it = refs.find(k);
        return it == refs.end() ? nullptr : it->second;
    }
    float number(u32 k, float otherwise, u64 now, bool& moves) const;
    i64 whole(u32 k, i64 otherwise) const {
        auto it = ints.find(k);
        return it == ints.end() ? otherwise : it->second;
    }
    // The numbers in a buffer, as many as `out` holds: false, and out as it was, without them.
    template <typename T>
    bool vector(u32 k, T& out) const {
        auto it = buffers.find(k);
        if (it == buffers.end() || it->second.size() < sizeof out) return false;
        std::memcpy(&out, it->second.data(), sizeof out);
        return true;
    }
    // The same to write to, four at least.
    float* numbers(u32 k) {
        auto& b = buffers[k];
        if (b.size() < 16) b.resize(16);
        return reinterpret_cast<float*>(b.data());
    }
    // A property for a formula, however it is kept.
    void tell(u32 k, float* to, u32 n) const {
        if (auto b = buffers.find(k); b != buffers.end()) std::memcpy(to, b->second.data(), std::min(b->second.size(), size_t(n) * 4));
        else if (auto f = floats.find(k); f != floats.end()) *to = f->second;
        else *to = whole(k, 0) != 0;
    }
    // The bytes a resource keeps in a section: {section, offset, size} at three properties.
    const u8* bytes(u32 sec, u32 offset, u32 size, u32& n) const {
        auto s = ref(sec);
        auto o = ints.find(offset), z = ints.find(size);
        if (!s || !s->section || o == ints.end() || z == ints.end()) return nullptr;
        u64 at = static_cast<u64>(o->second), len = static_cast<u64>(z->second);
        if (at > s->section_size || len > s->section_size - at) return nullptr;
        n = static_cast<u32>(len);
        return s->section.get() + at;
    }
};

// An animation is a list of segments {type, 0, start:64 in 100 ns, four floats}.
float Resource::number(u32 k, float otherwise, u64 now, bool& moves) const {
    if (auto it = moving.find(k); it != moving.end()) {
        u32 n = 0;
        const u8* p = it->second.how ? it->second.how->bytes(anim::Section, anim::Offset, anim::Size, n) : nullptr;
        u64 t = (now - it->second.since) / 100;
        const u8* at = nullptr;
        for (u32 i = 0; p && i + 32 <= n; i += 32) {
            u64 start;
            std::memcpy(&start, p + i + 8, 8);
            if (start <= t) at = p + i;
        }
        if (at) {
            u32 type;
            u64 start;
            float v[4];
            std::memcpy(&type, at, 4);
            std::memcpy(&start, at + 8, 8);
            std::memcpy(v, at + 16, 16);
            float s = static_cast<float>(t - start) / 1e7f;
            if (type != 4) moves = true;
            if (type == 1) return ((v[0] * s + v[1]) * s + v[2]) * s + v[3];
            if (type == 2) return v[0] + v[1] * std::sin(v[2] * s + v[3]);
            if (type == 4) return v[0];
        }
    }
    auto it = floats.find(k);
    return it == floats.end() ? otherwise : it->second;
}

struct Matrix {
    float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
    // First this, then n.
    Matrix then(const Matrix& n) const {
        return {a * n.a + b * n.c, a * n.b + b * n.d, c * n.a + d * n.c, c * n.b + d * n.d,
                x * n.a + y * n.c + n.x, x * n.b + y * n.d + n.y};
    }
    bool operator==(const Matrix&) const = default;
};
struct Box {
    float l, t, r, b;
    bool empty() const { return !(l < r && t < b); }
    bool operator==(const Box&) const = default;
};

// One of the pictures that a tree of visuals comes to: `from` of a frame at `to` (local coordinates) through m, or all of one colour.
struct Picture {
    std::shared_ptr<const Frame> frame;  // only until it is drawn: what a window shows is not to keep a program's memory
    u32 colour = 0;
    bool inverts = false;  // what is there, by the colour
    Box from{0, 0, 1, 1}, to{};
    Matrix m;
    Box clip{};
    float opacity = 1;
    Stamp stamp{};
    bool opaque = false;
    Rect at;  // the pixels of the window it can cover
    bool same_but_for_pixels(const Picture& o) const {
        return colour == o.colour && inverts == o.inverts && from == o.from && to == o.to && m == o.m && clip == o.clip && opacity == o.opacity &&
               opaque == o.opaque && stamp.width == o.stamp.width && stamp.height == o.stamp.height;
    }
};

struct Channel : pn::Object {
    static constexpr char kKind[] = "composition channel";
    Channel() : pn::Object(pn::ObjType::Other) { kind = kKind; }
    std::mutex mu;
    u64 batch = 0, size = 0;
    u32 commits = 0;
    std::unordered_map<u32, Resource::Ref> resources;
    std::map<u64, Resource::Ref> roots;  // of the last commit, by window
    Resource::Ref get(u32 id) {
        auto it = resources.find(id);
        return it == resources.end() ? nullptr : it->second;
    }
    std::vector<Resource::Ref> counted;  // trackers and running formulas
    struct Binding {
        Resource::Ref one, other;
        u32 axes;  // 1: X, 2: Y, 4: the scale
    };
    std::vector<Binding> bindings;  // of trackers, by InteractionTracker.SetBindingMode
    std::shared_ptr<Event> done;    // hears of each commit
    std::vector<u32> sheet;  // a window's picture while it is drawn; only the part that is drawn means something
    std::map<u64, std::vector<Picture>> shown;  // what each window has, from the bottom up
    const u64 id = [] {
        static std::atomic<u32> last{0};
        return u64{current_pid()} << 32 | ++last;
    }();
    u32 run(u64 at, u64 end);
    void lead(Resource& r);
    bool draw();  // true: something in it moves
};

std::mutex g_mu;  // guards the list, never held with another lock taken inside
std::vector<std::weak_ptr<Channel>> g_channels;
std::condition_variable g_wake;
bool g_ticking = false, g_moving = false;
std::vector<std::shared_ptr<Event>> g_done;  // hear of the next frame

template <typename T>
std::shared_ptr<T> as(const std::shared_ptr<pn::Object>& o) {
    return o && o->kind == T::kKind ? std::static_pointer_cast<T>(o) : nullptr;
}
template <typename T>
std::shared_ptr<T> object_as(u64 h) {
    HandleEntry e;
    return h && nt_success(handles().entry(h, e)) ? as<T>(e.obj) : nullptr;
}

// ---- formulas and trackers ----------------------------------------------------------------

// The operations of a formula (ExpressionAnimation), by the numbers dcomp.dll gives them.
namespace op { enum : u32 {
    Vector = 4, Input = 9, Abs = 11, Negate, Add, Subtract, Multiply, Divide, Modulo, Min, Max, Clamp, Lerp = 24, Ceil = 41, Floor,
    Round, Root, Power, Square, If = 51, Equal = 53, Unequal, Less, AtMost, More, AtLeast, And, Or, Not, Vector2, Vector3, Vector4, Parts = 101 }; }

// Up to four numbers. A truth is 1 or 0.
struct Value {
    float v[4]{};
    u32 n = 1;
};

// One number of a result, from one of each value.
float result(u32 what, float x, float y, float z) {
    switch (what) {
    case op::Abs: return std::fabs(x);
    case op::Negate: return -x;
    case op::Add: return x + y;
    case op::Subtract: return x - y;
    case op::Multiply: return x * y;
    case op::Divide: return x / y;
    case op::Modulo: return std::fmod(x, y);
    case op::Min: return std::min(x, y);
    case op::Max: return std::max(x, y);
    case op::Clamp: return std::max(y, std::min(x, z));
    case op::Lerp: return x + (y - x) * z;
    case op::Ceil: return std::ceil(x);
    case op::Floor: return std::floor(x);
    case op::Round: return std::round(x);
    case op::Root: return std::sqrt(x);
    case op::Power: return std::pow(x, y);
    case op::Square: return x * x;
    case op::Equal: return x == y;
    case op::Unequal: return x != y;
    case op::Less: return x < y;
    case op::AtMost: return x <= y;
    case op::More: return x > y;
    case op::AtLeast: return x >= y;
    case op::And: return x && y;
    case op::Or: return x || y;
    case op::Not: return !x;
    }
    return 0;
}
u32 taken(u32 what) {  // how many values; 0 for an operation that is not known here
    if (what == op::Clamp || what == op::Lerp) return 3;
    if (what == op::Abs || what == op::Negate || (what >= op::Ceil && what <= op::Root) || what == op::Square || what == op::Not) return 1;
    return (what >= op::Add && what <= op::Max) || what == op::Power || (what >= op::Equal && what <= op::Or) ? 2 : 0;
}

// Several numbers of a vector, as in "Offset.XY": {how many:8, 2 bits for each, the last one lowest}.
u32 part(const u32* p, u32 i) { return p[1] >> 2 * ((p[0] & 0xFF) - 1 - i) & 3; }

// A formula as dcomp.dll has compiled it: operations take values from a stack and leave theirs there.
struct Formula {
    const Resource& r;
    const u8* code;
    std::vector<Value> s = {};

    bool run(u32 at, u32 end) {  // false: something in it is not known here
        while (at + 4 <= end) {
            u32 p[4]{};
            std::memcpy(p, code + at, std::min(end - at, 16u));
            const u32 what = p[0], n = taken(what), vector = what >= op::Vector2 && what <= op::Vector4 ? what - op::Vector2 + 2 : 0;
            at += 4;
            if (what <= op::Vector) {  // so many numbers, or a truth
                Value v{{}, std::max(what, 1u)};
                if (at + v.n * 4 > end) return false;
                std::memcpy(v.v, code + at, v.n * 4);
                if (!what) v.v[0] = p[1] & 0xFF ? 1 : 0;
                at += v.n * 4;
                s.push_back(v);
            } else if (what == op::Input) {
                auto in = r.buffers.find(formula::Inputs);
                auto from = r.lists.find(formula::Sources);
                if (in == r.buffers.end() || from == r.lists.end() || p[1] >= in->second.size() / 20) return false;
                u32 q[5];  // {property, type: how many numbers:28 and what they are, 2, 0, whose}
                std::memcpy(q, in->second.data() + p[1] * 20, 20);
                if (q[4] >= from->second.size() || !from->second[q[4]] || q[1] >> 4 > 4) return false;
                at += 4;
                s.push_back({{}, q[1] >> 4});
                from->second[q[4]]->tell(q[0], s.back().v, s.back().n);
            } else if (what == op::If) {  // {length of what counts if it is so, and if not}
                if (s.empty() || p[1] > end - at - 8 || p[2] > end - at - 8 - p[1]) return false;
                const bool is = s.back().v[0];
                s.pop_back();
                at += 8;
                if (!(is ? run(at, at + p[1]) : run(at + p[1], at + p[1] + p[2]))) return false;
                at += p[1] + p[2];
            } else if (what == op::Parts) {
                if (s.empty() || (p[2] & 0xFF) > 4) return false;
                const Value v = s.back();
                s.back().n = p[2] & 0xFF;
                for (u32 i = 0; i < s.back().n; ++i) s.back().v[i] = v.v[part(p + 2, i)];
                at += 12;
            } else if (vector || n) {
                if (s.size() < vector + n) return false;
                const Value* v = &s[s.size() - vector - n];
                Value out{{}, std::max(vector, 1u)};
                for (u32 i = 0; i < n; ++i) out.n = std::max(out.n, v[i].n);
                auto of = [&](u32 k, u32 i) { return k < n ? v[k].v[v[k].n == 1 ? 0 : i] : 0; };  // one number goes with each of several
                for (u32 i = 0; i < out.n; ++i) out.v[i] = vector ? v[i].v[0] : result(what, of(0, i), of(1, i), of(2, i));
                s.resize(s.size() - vector - n);
                s.push_back(out);
            } else {
                PN_TRACE("[dcomp] operation %u of a formula is not known", what);
                return false;
            }
        }
        return true;
    }
};

// Counts a formula and puts the result where it belongs. True if that is new.
bool count(const Resource& r) {
    auto to = r.ref(formula::Target);
    u32 size = 0;
    Formula f{r, r.bytes(formula::Section, formula::Offset, formula::Size, size)};
    if (!to || !f.code || !f.run(0, size) || f.s.size() != 1) return false;
    const Value& v = f.s[0];
    const u32 k = u32(r.whole(formula::Property, 0)), type = u32(r.whole(formula::Type, 0));
    u32 parts[3];
    const bool some = r.vector(formula::Part, parts);
    if (type == 0x11) return std::exchange(to->ints[k], v.v[0] != 0) != (v.v[0] != 0);
    float* at = type == 0x12 && !some && to->type != kProperties ? &to->floats[k] : to->numbers(k);
    bool changed = false;
    for (u32 i = 0; i < v.n; ++i)
        if (!std::isnan(v.v[i])) changed |= std::exchange(at[some ? part(parts + 1, i) : i], v.v[i]) != v.v[i];
    return changed;
}

// Where a tracker (InteractionTracker) is. Nobody moves it here but the program, which hears of the mouse itself.
bool follow(Resource& r) {
    const float *least = r.numbers(tracker::Least), *most = r.numbers(tracker::Most);
    float* at = r.numbers(tracker::Position);
    bool changed = false;
    for (u32 i = 0; i < 2; ++i) {
        float x = r.floats[tracker::X + i];
        if (!r.whole(tracker::Free, 0)) x = std::max(least[i], std::min(x, most[i]));
        changed |= std::exchange(at[i], x) != x;
    }
    return changed;
}
// It is asked to go somewhere, that much further, or to take a scale, if `last` is the number that comes last.
bool ask(Resource& r, u32 last) {
    if (last == tracker::Free) return true;
    if (last != tracker::ByFree && last != tracker::Zoomed) return false;
    follow(r);
    auto& f = r.floats;
    const float *at = r.numbers(tracker::Position), to = std::max(f[tracker::Smallest], std::min(f[tracker::Zoom], f[tracker::Largest]));
    const float by = last == tracker::Zoomed ? to / std::exchange(f[tracker::Scale], to) : 1;
    for (u32 i = 0; i < 2; ++i)
        f[tracker::X + i] = last == tracker::Zoomed ? (at[i] + f[tracker::ZoomX + i]) * by - f[tracker::ZoomX + i] : at[i] + f[tracker::ByX + i];
    r.ints[tracker::Free] = last == tracker::ByFree && r.ints[last];
    return true;
}
// Those that are bound to it go there too, and those bound to them.
void Channel::lead(Resource& r) {
    for (auto& b : bindings) {
        Resource* const to = b.one.get() == &r ? b.other.get() : b.other.get() == &r ? b.one.get() : nullptr;
        bool moved = false;
        for (u32 i = 0; to && i < 3; ++i)
            if (const u32 k = i < 2 ? tracker::X + i : tracker::Scale; b.axes >> i & 1 && std::isfinite(r.floats[k]))
                moved |= std::exchange(to->floats[k], r.floats[k]) != r.floats[k];
        if (moved) lead(*to);
    }
}

// Runs a batch of commands and tells how many there were. A command is its number, the resource it
// is about, and arguments; most have one size.
u32 Channel::run(u64 at, u64 end) {
    constexpr u8 kSize[24] = {24, 8, 16, 24, 8, 16, 24, 24, 12, 16, 12, 24, 16, 24, 16, 16, 16, 16, 16, 16, 20, 72, 16, 12};
    u32 n = 0;
    while (at + 8 <= end) {
        const u32* p = gp<u32>(at);
        u32 op = p[0], id = p[1], size = op < 24 ? kSize[op] : 0;
        if (g_verbose >= 2) {
            std::string words;
            char b[12];
            for (u64 q = at + 4; q + 4 <= end && q < at + 48; q += 4) words += (std::snprintf(b, sizeof b, " %x", *gp<u32>(q)), b);
            logf("[dcomp] command %u:%s", op, words.c_str());
        }
        if (!size || at + size > end) {
            PN_INFO("[dcomp] command %u is not known", op);
            break;
        }
        u64 more = op == 14 ? u64(p[3]) * 8 : op == 15 ? (u64(p[3]) + 3) & ~3ull : op == 17 ? u64(p[3]) * 4 : 0;
        if (more > end - at - size) break;
        ++n;
        if (!op) {  // one that is too large for the batch: {0, -, where it is:8, size}
            n += run(*gp<u64>(at + 8), *gp<u64>(at + 8) + p[4]);
        } else if (op == 2 || op == 3) {
            auto r = std::make_shared<Resource>();
            r->type = known_type(p[op == 2 ? 2 : 4]);
            if (op == 3) {
                HandleEntry e;
                if (nt_success(handles().entry(*gp<u64>(at + 8), e))) r->object = e.obj;
            }
            resources[id] = r;
            if (r->type == kTracker) {
                r->floats[tracker::Scale] = r->floats[tracker::Smallest] = r->floats[tracker::Largest] = 1, r->ints[tracker::Rounds] = 1;
                counted.push_back(r);
            }
        } else if (op == 4) {
            std::erase(counted, get(id));
            std::erase_if(bindings, [r = get(id)](auto& b) { return b.one == r || b.other == r; });
            resources.erase(id);
        } else if (auto r = get(id)) {
            const bool visual = r->type == kVisual || r->type == kSprite;
            switch (op) {
            case 11:
                r->ints[p[2]] = *gp<i64>(at + 16);
                if (r->type == kFormula && p[2] == formula::Runs) counted.push_back(r);
                if (r->type == kFormula && p[2] == formula::Stops) std::erase(counted, r);
                if (r->type == kTracker && ask(*r, p[2])) lead(*r);
                break;
            case 12:
                r->floats[p[2]] = *gp<float>(at + 12);
                if (const u32 i = p[2] - tracker::Least; r->type == kTracker && i < 6 && i % 3) r->numbers(p[2] - i % 3)[i % 3 - 1] = r->floats[p[2]];
                r->moving.erase(p[2]);
                break;
            case 13: {
                HandleEntry e;
                if (nt_success(handles().entry(*gp<u64>(at + 16), e))) r->object = e.obj;
                break;
            }
            case 15:
                if (r->type == kProperties && p[3] > 12) {  // {number, place, type, value}
                    r->buffers[p[4]].assign(gp<u8>(at + 28), gp<u8>(at + 16) + p[3]);
                    break;
                }
                r->buffers[p[2]].assign(gp<u8>(at + 16), gp<u8>(at + 16) + p[3]);
                if (u32 b[3]; r->type == kBinding && r->vector(0, b)) {  // {tracker, tracker, axes}: one resource for all of them
                    auto one = get(b[0]), other = get(b[1]);
                    std::erase_if(bindings, [&](auto& q) { return (q.one == one && q.other == other) || (q.one == other && q.other == one); });
                    if (one && other && b[2]) bindings.push_back({one, other, b[2]});
                }
                if (visual && p[2] == vis::Matrix) r->refs.erase(vis::Transform);
                if (visual && p[2] == vis::ClipRect) r->refs.erase(vis::Clip);
                break;
            case 16:
                r->refs[p[2]] = get(p[3]);
                if (visual && p[2] == vis::Transform) r->buffers.erase(vis::Matrix);
                if (visual && p[2] == vis::Clip) r->buffers.erase(vis::ClipRect);
                break;
            case 17: {
                auto& l = r->lists[p[2]];
                l.clear();
                for (u32 i = 0; i < p[3]; ++i) l.push_back(get(p[4 + i]));
                break;
            }
            case 18: r->moving[p[2]] = {get(p[3]), display_clock()}; break;
            case 20: {  // a child, in front of or behind another; without one, at the back or the front
                auto k = get(p[2]), by = get(p[4]);
                if (!k || k == r) break;
                auto& l = r->children;
                std::erase(l, k);
                auto it = std::find(l.begin(), l.end(), by);
                if (!by || it == l.end()) l.insert(p[3] ? l.begin() : l.end(), k);
                else l.insert(p[3] ? it + 1 : it, k);
                break;
            }
            case 23:  // a child, or all of them
                if (p[2]) std::erase(r->children, get(p[2]));
                else r->children.clear();
                break;
            default: PN_TRACE("[dcomp] command %u of %u (type %u) is not used", op, id, r->type);
            }
        }
        at += size + more;
    }
    return n;
}

// ---- drawing ------------------------------------------------------------------------------

Box moved(const Box& q, const Matrix& m) {
    float px[4] = {q.l, q.r, q.l, q.r}, py[4] = {q.t, q.t, q.b, q.b};
    Box o{1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < 4; ++i) {
        float X = px[i] * m.a + py[i] * m.c + m.x, Y = px[i] * m.b + py[i] * m.d + m.y;
        o = {std::min(o.l, X), std::min(o.t, Y), std::max(o.r, X), std::max(o.b, Y)};
    }
    return o;
}
Box within(const Box& p, const Box& q) { return {std::max(p.l, q.l), std::max(p.t, q.t), std::min(p.r, q.r), std::min(p.b, q.b)}; }

// What a tree comes to is collected first, and then drawn where the window is not as it was.
struct Canvas {
    u32* px;
    i32 w, h;
    u64 now;
    bool moves = false;
    std::vector<Picture> all;
    Rect part;  // that is drawn
    std::vector<u32> line = std::vector<u32>(size_t(w));  // a row of a picture, stretched
    std::vector<i32> column = std::vector<i32>(size_t(w));  // which of its pixels each one is, or -1
    float of(const Resource& r, u32 k, float otherwise = 0) { return r.number(k, otherwise, now, moves); }
};

// The pixels whose middle is in a box.
Rect pixels(const Canvas& cv, const Box& q) {
    const Box at = within(q, {0, 0, float(cv.w), float(cv.h)});
    return {i32(std::ceil(at.l - .5f)), i32(std::ceil(at.t - .5f)), i32(std::ceil(at.r - .5f)), i32(std::ceil(at.b - .5f))};
}

u32 scaled(u32 p, u32 k) {  // k of 256
    return ((p & 0xFF00FF) * k >> 8 & 0xFF00FF) | ((p >> 8 & 0xFF00FF) * k & 0xFF00FF00);
}

void picture(Canvas& cv, Picture p) {
    if (p.to.r <= p.to.l || p.to.b <= p.to.t || std::fabs(p.m.a * p.m.d - p.m.b * p.m.c) < 1e-9f || p.opacity <= 0) return;
    p.at = pixels(cv, within(moved(p.to, p.m), p.clip));
    if (p.at.empty()) return;
    if (p.frame) p.stamp = p.frame->stamp(), p.opaque = p.frame->opaque;
    cv.all.push_back(std::move(p));
}

// Where these pixels of a picture's frame are in the window.
Rect place_of(const Picture& p, const Rect& c) {
    const float x = (p.to.r - p.to.l) / (p.from.r - p.from.l), y = (p.to.b - p.to.t) / (p.from.b - p.from.t);
    if (!(std::fabs(x) < 1e5f && std::fabs(y) < 1e5f)) return p.at;  // a colour, or nearly: one pixel is everywhere
    // One of the frame's pixels more on each side, as its first ones are also what is seen up to one before them, and one of
    // the window's, for what is rounded.
    Box q = moved({p.to.l + (float(c.left - 1) - p.from.l) * x, p.to.t + (float(c.top - 1) - p.from.t) * y,
                   p.to.l + (float(c.right + 1) - p.from.l) * x, p.to.t + (float(c.bottom + 1) - p.from.t) * y}, p.m);
    q = within(q, {float(p.at.left) - 2, float(p.at.top) - 2, float(p.at.right) + 2, float(p.at.bottom) + 2});
    if (q.empty()) return {};
    return intersect(p.at, Rect{i32(std::floor(q.l)) - 1, i32(std::floor(q.t)) - 1, i32(std::ceil(q.r)) + 1, i32(std::ceil(q.b)) + 1});
}

// Where the window is not as it was, when it has these pictures instead of those.
Rect difference(const std::vector<Picture>& was, const std::vector<Picture>& now) {
    Rect out;
    for (size_t i = 0; i < std::max(was.size(), now.size()); ++i) {
        const Picture *a = i < was.size() ? &was[i] : nullptr, *b = i < now.size() ? &now[i] : nullptr;
        if (a && b && a->same_but_for_pixels(*b)) {
            if (const Rect c = b->frame ? b->frame->changed_since(a->stamp) : Rect{}; !c.empty()) out = unite(out, place_of(*b, c));
            continue;
        }
        if (a) out = unite(out, a->at);
        if (b) out = unite(out, b->at);
    }
    return out;
}

// Draws what of a picture is in the canvas' part.
void put(Canvas& cv, const Picture& p) {
    const Rect r = intersect(p.at, cv.part);
    if (r.empty()) return;
    auto [x0, y0, x1, y1] = r;
    if (p.inverts) {  // as a text cursor does it
        for (i32 y = y0; y < y1; ++y)
            for (i32 x = x0; x < x1; ++x) cv.px[size_t(y) * cv.w + x] ^= scaled(p.colour, u32(p.opacity * 256)) & 0xFFFFFF;
        return;
    }
    const Frame plain_colour{1, 1, {}, nullptr, reinterpret_cast<const u8*>(&p.colour)};
    const Frame& f = p.frame ? *p.frame : plain_colour;
    const auto& [l, t, right, bottom] = p.to;
    const Box &from = p.from, &to = p.to;
    const Matrix& m = p.m;
    float w = right - l, h = bottom - t, det = m.a * m.d - m.b * m.c;
    u32 k = static_cast<u32>(std::lround(std::min(p.opacity, 1.f) * 256)), solid = f.opaque ? 0xFF000000 : 0;
    float sx = (from.r - from.l) / w, sy = (from.b - from.t) / h;
    bool plain = m.a == 1 && m.d == 1 && m.b == 0 && m.c == 0 && std::fabs(sx - 1) < 1e-4f && std::fabs(sy - 1) < 1e-4f;
    if (plain) {
        i32 dx = i32(std::lround(from.l - to.l - m.x)), dy = i32(std::lround(from.t - to.t - m.y));
        x0 = std::max(x0, -dx), x1 = std::min(x1, f.width - dx), y0 = std::max(y0, -dy), y1 = std::min(y1, f.height - dy);
        for (i32 y = y0; y < y1; ++y) {
            if (x0 >= x1) break;
            const u32* s = f.row(y + dy) + (x0 + dx);
            u32* d = cv.px + size_t(y) * cv.w + x0;
            if (k == 256) over_row(d, s, x1 - x0, solid);
            else
                for (i32 x = 0; x < x1 - x0; ++x) d[x] = over_one(scaled(s[x] | solid, k), d[x]);
        }
        return;
    }
    if (m.b == 0 && m.c == 0) {  // upright: a row is stretched once, for all that show it
        for (i32 x = x0; x < x1; ++x) {
            const float u = (float(x) + .5f - m.x) / m.a - to.l;
            const i32 px = i32(from.l + u * sx);
            cv.column[size_t(x)] = u < 0 || u >= w || px < 0 || px >= f.width ? -1 : px;
        }
        for (i32 y = y0, last = -1; y < y1; ++y) {
            const float v = (float(y) + .5f - m.y) / m.d - to.t;
            const i32 py = i32(from.t + v * sy);
            if (v < 0 || v >= h || py < 0 || py >= f.height) continue;
            if (py != last) {
                const u32* s = f.row(last = py);
                for (i32 x = x0; x < x1; ++x) {
                    const i32 px = cv.column[size_t(x)];
                    cv.line[size_t(x)] = px < 0 ? 0 : scaled(s[px] | solid, k);
                }
            }
            over_row(cv.px + size_t(y) * cv.w + x0, cv.line.data() + x0, x1 - x0);
        }
        return;
    }
    for (i32 y = y0; y < y1; ++y)
        for (i32 x = x0; x < x1; ++x) {
            float X = float(x) + .5f - m.x, Y = float(y) + .5f - m.y;
            float u = (X * m.d - Y * m.c) / det - to.l, v = (Y * m.a - X * m.b) / det - to.t;
            if (u < 0 || v < 0 || u >= w || v >= h) continue;
            i32 px = i32(from.l + u * sx), py = i32(from.t + v * sy);
            if (px < 0 || py < 0 || px >= f.width || py >= f.height) continue;
            u32 s = f.row(py)[px] | solid;
            u32& d = cv.px[size_t(y) * cv.w + x];
            d = over_one(k == 256 ? s : scaled(s, k), d);
        }
}

// w and h: the size of what is transformed.
Matrix transform_of(const Resource& t, Canvas& cv, float w, float h) {
    auto n = [&](u32 k, float d = 0) { return cv.of(t, k, d); };
    switch (t.type) {
    case kTranslate: return {1, 0, 0, 1, n(1), n(2)};
    case kScale: {
        float sx = n(1, 1), sy = n(2, 1), cx = n(3), cy = n(4);
        return {sx, 0, 0, sy, cx - cx * sx, cy - cy * sy};
    }
    case kRotate: {
        float r = n(1) * 3.14159265f / 180, cx = n(2), cy = n(3), c = std::cos(r), s = std::sin(r);
        return {c, s, -s, c, cx - cx * c + cy * s, cy - cx * s - cy * c};
    }
    case kTransform: {
        float anchor[2]{}, centre[2]{}, scale[2]{1, 1}, axis[3]{0, 0, 1}, f[16]{1, 0, 0, 0, 0, 1};
        t.vector(turn::Anchor, anchor), t.vector(turn::Centre, centre), t.vector(turn::Scale, scale), t.vector(turn::Axis, axis);
        t.vector(turn::Matrix, f);
        const float r = axis[2] < 0 ? -n(turn::Angle) : n(turn::Angle), c = std::cos(r), s = std::sin(r);
        return Matrix{f[0], f[1], f[4], f[5], f[12] - anchor[0] * w - centre[0], f[13] - anchor[1] * h - centre[1]}
            .then({scale[0], 0, 0, scale[1]})
            .then({c, s, -s, c, centre[0], centre[1]});
    }
    }
    return {};
}

// Calls f(frame, rectangle of the surface, matrix from there into the frame) for all there is of a surface.
template <typename F>
void pieces(const Resource& r, F&& f) {
    auto frame = [](const Resource* t) {
        auto s = t ? as<Surface>(t->object) : nullptr;
        return s ? s->get() : nullptr;
    };
    if (r.type == kSurfaceRef) {
        if (auto all = frame(&r)) f(all, Box{0, 0, float(all->width), float(all->height)}, Matrix{});
        return;
    }
    // A drawn one: 60 bytes, then 144 for each texture {.., 16: where its rectangles are, how many, .., 40: which it is}, then 148 for
    // each rectangle {where it is, .., 64: the matrix into the texture, 0 to 1}.
    u32 n = 0;
    const u8* p = r.bytes(drawn::Section, drawn::Offset, drawn::Size, n);
    auto textures = r.lists.find(drawn::Textures);
    if (!p || textures == r.lists.end()) return;
    auto word = [&](u64 at) {
        u32 w = 0;
        if (at + 4 <= n) std::memcpy(&w, p + at, 4);
        return w;
    };
    const u64 rectangles = 60 + u64(word(16));
    for (u64 g = 60; g < rectangles && g < n; g += 144) {
        const u32 which = word(g + 40);
        auto t = which < textures->second.size() ? frame(textures->second[which].get()) : nullptr;
        for (u32 i = 0; t && i < word(g + 20); ++i) {
            const u64 at = rectangles + word(g + 16) + u64(i) * 148;
            if (at + 148 > n) return;
            Box where;
            Matrix into;
            std::memcpy(&where, p + at, sizeof where);
            std::memcpy(&into, p + at + 64, sizeof into);
            f(t, where, into.then({float(t->width), 0, 0, float(t->height), 0, 0}));
        }
    }
}

// Draws `part` of a surface at `to`.
void surface(Canvas& cv, const Resource& r, const Box& part, const Box& to, const Matrix& m, const Box& clip, float opacity) {
    const float x = (to.r - to.l) / (part.r - part.l), y = (to.b - to.t) / (part.b - part.t);
    const Matrix place{x, 0, 0, y, to.l - part.l * x, to.t - part.t * y};
    pieces(r, [&](const std::shared_ptr<Frame>& f, const Box& where, const Matrix& into) {
        const Box q = within(where, part);
        if (!q.empty()) picture(cv, {.frame = f, .from = moved(q, into), .to = moved(q, place), .m = m, .clip = clip, .opacity = opacity});
    });
}

// Paints a rectangle of that size with a brush. The clip is inside of it.
void paint(Canvas& cv, const Resource& b, float w, float h, const Matrix& m, const Box& clip, float opacity, bool inverts) {
    const auto cut = b.type == kNineGrid ? b.ref(nine::Source) : nullptr;  // another brush, whose picture this one cuts up
    const Resource& of = cut ? *cut : b;
    const auto s = of.type == kSurfaceBrush ? of.ref(brush::Surface) : nullptr;
    float q[4]{};
    if (!s && !(of.type == kColourBrush && of.vector(colour::Rgba, q) && q[3] > 0)) return;
    auto byte = [](float v) { return u32(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    const u32 one = byte(q[3]) << 24 | byte(q[0] * q[3]) << 16 | byte(q[1] * q[3]) << 8 | byte(q[2] * q[3]);
    if (!s && inverts) return picture(cv, {.colour = one, .inverts = true, .to = clip, .clip = clip, .opacity = opacity});
    auto draw = [&](const Box& from, const Box& to) {
        if (s) surface(cv, *s, from, to, m, clip, opacity);
        else picture(cv, {.colour = one, .to = to, .m = m, .clip = clip, .opacity = opacity});
    };
    i32 from[4]{};
    if (s && !of.vector(brush::Part, from))
        pieces(*s, [&](const std::shared_ptr<Frame>&, const Box& all, const Matrix&) { from[2] = i32(all.r), from[3] = i32(all.b); });
    const Box part{float(from[0]), float(from[1]), float(from[2]), float(from[3])};
    if (cut) {  // corners as they are, edges stretched along the sides, the middle both ways
        const float l = cv.of(b, nine::Left), t = cv.of(b, nine::Top), r = cv.of(b, nine::Right), d = cv.of(b, nine::Bottom);
        const float fx[4]{part.l, part.l + l, part.r - r, part.r}, fy[4]{part.t, part.t + t, part.b - d, part.b};
        const float x[4]{0, l, w - r, w}, y[4]{0, t, h - d, h};
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i)
                if (i != 1 || j != 1 || !b.whole(nine::Hollow, 0)) draw({fx[i], fy[j], fx[i + 1], fy[j + 1]}, {x[i], y[j], x[i + 1], y[j + 1]});
        return;
    }
    if (!s) return draw({}, {0, 0, w, h});
    const float pw = part.r - part.l, ph = part.b - part.t;
    if (pw <= 0 || ph <= 0) return;
    float x = w / pw, y = h / ph;
    switch (b.whole(brush::Stretch, kUniform)) {
    case kNone: x = y = 1; break;
    case kUniform: x = y = std::min(x, y); break;
    case kUniformToFill: x = y = std::max(x, y); break;
    }
    const float left = (w - pw * x) * cv.of(b, brush::AlignX, .5f), top = (h - ph * y) * cv.of(b, brush::AlignY, .5f);
    draw(part, {left, top, left + pw * x, top + ph * y});
}

constexpr Box kAll{-1e6f, -1e6f, 1e6f, 1e6f};

// w and h: the size of the parent.
void visual(Canvas& cv, const Resource& v, const Matrix& parent, float w, float h, Box clip, float opacity, int depth) {
    if (depth > 64 || !v.whole(vis::Visible, 1)) return;
    float size[2]{}, share[2]{}, offset[2]{}, offset_share[2]{};
    v.vector(vis::Size, size), v.vector(vis::SizeShare, share), v.vector(vis::Offset, offset), v.vector(vis::OffsetShare, offset_share);
    const float x = w * offset_share[0] + offset[0], y = h * offset_share[1] + offset[1];
    w = w * share[0] + size[0], h = h * share[1] + size[1];
    Matrix m;
    if (float f[16]; v.vector(vis::Matrix, f)) m = {f[0], f[1], f[4], f[5], f[12], f[13]};
    else if (auto t = v.ref(vis::Transform)) m = transform_of(*t, cv, w, h);
    m.x += x + cv.of(v, vis::OffsetX);
    m.y += y + cv.of(v, vis::OffsetY);
    m = m.then(parent);
    if (Box b; v.vector(vis::ClipRect, b)) {
        clip = within(clip, moved(b, m));
    } else if (auto r = v.ref(vis::Clip); r && r->type == kRectangleClip) {
        const bool inset = r->whole(clip::IsInset, 0);
        b = inset ? Box{} : kAll;
        r->vector(clip::Insets, b);
        b = {cv.of(*r, clip::Left, b.l), cv.of(*r, clip::Top, b.t), cv.of(*r, clip::Right, b.r), cv.of(*r, clip::Bottom, b.b)};
        clip = within(clip, moved(inset ? Box{b.l, b.t, w - b.r, h - b.b} : b, m));
    }
    opacity *= cv.of(v, vis::Opacity, 1);
    if (auto e = v.ref(vis::Effect); e && e->type == kEffectGroup) opacity *= cv.of(*e, 1, 1);
    if (opacity <= 0 || clip.empty()) return;
    if (v.type == kSprite) {
        const Box in = within(clip, moved({0, 0, w, h}, m));
        if (auto b = v.ref(sprite::Brush); b && !in.empty()) paint(cv, *b, w, h, m, in, opacity, v.whole(vis::Mode, 0) == kInvert);
    }
    if (auto r = v.ref(vis::Content)) surface(cv, *r, kAll, kAll, m, clip, opacity);
    for (auto& k : v.children)
        if (k) visual(cv, *k, m, w, h, clip, opacity, depth + 1);
}

bool Channel::draw() {
    UserGuard user;  // first, as in every service that comes here
    std::lock_guard lk(mu);
    std::erase_if(shown, [&](auto& s) { return !roots.contains(s.first) || !window(s.first); });
    size_t max_need = 0;
    for (auto& [hwnd, root] : roots) {
        if (!root) continue;
        Window* w = window(hwnd);
        if (!w) continue;
        i32 cx = w->client().width(), cy = w->client().height();
        if (cx <= 0 || cy <= 0 || cx > 8192 || cy > 8192) continue;
        max_need = std::max(max_need, size_t(cx) * size_t(cy));
    }
    if (max_need == 0) {
        if (!sheet.empty()) std::vector<u32>().swap(sheet);
        return false;
    }
    if (sheet.capacity() > max_need * 4 && sheet.capacity() > (256u << 10))
        std::vector<u32>(max_need, 0).swap(sheet);
    // Trackers and formulas. One may build on another, so until nothing changes any more.
    bool changed = true;
    for (int round = 0; changed && round < 8; ++round) {
        changed = false;
        for (auto& r : counted) changed |= r->type == kTracker ? follow(*r) : count(*r);
    }
    for (auto& r : counted)  // what a limit has cut off does not come back when the limit moves
        for (u32 i = 0; i < 2 && r->type == kTracker; ++i) r->floats[tracker::X + i] = r->numbers(tracker::Position)[i];
    bool moves = false;
    for (auto& [hwnd, root] : roots) {
        if (!root) continue;
        Window* w = window(hwnd);
        if (!w) continue;
        i32 cx = w->client().width(), cy = w->client().height();
        if (cx <= 0 || cy <= 0 || cx > 8192 || cy > 8192) continue;
        if (sheet.size() < size_t(cx) * size_t(cy)) sheet.resize(size_t(cx) * size_t(cy));
        Canvas cv{sheet.data(), cx, cy, display_clock()};
        visual(cv, *root, {}, float(cx), float(cy), {0, 0, float(cx), float(cy)}, 1, 0);
        moves |= cv.moves;
        const auto [before, first] = shown.try_emplace(hwnd);
        // Do not let an empty sibling channel (e.g. an unsupported backdrop effect) wipe another channel's overlay.
        if (cv.all.empty() && w->over_by && w->over_by != id) continue;
        bool all = w->over_w != cx || w->over_h != cy || !w->over;
        if (all) {
            if (w->over) shm_free(reinterpret_cast<u64>(w->over));
            w->over = gp<u32>(shm_alloc(u64(cx) * u64(cy) * 4));
            w->over_w = cx;
            w->over_h = cy;
        }
        w->top()->overlays = true;
        cv.part = all || first || w->over_by != id ? Rect{0, 0, cx, cy} : difference(before->second, cv.all);
        w->over_by = id;
        // Drawn aside first: only what is different from before goes to the screen.
        size_t first_put = 0;
        if (!cv.all.empty() && !cv.part.empty()) {
            auto& p0 = cv.all[0];
            if (!p0.inverts && p0.frame && p0.at.left <= cv.part.left && p0.at.top <= cv.part.top &&
                p0.at.right >= cv.part.right && p0.at.bottom >= cv.part.bottom) {
                const float pw = p0.to.r - p0.to.l, ph = p0.to.b - p0.to.t;
                const u32 k = static_cast<u32>(std::lround(std::min(p0.opacity, 1.f) * 256));
                const float sx = pw > 0 ? (p0.from.r - p0.from.l) / pw : 0, sy = ph > 0 ? (p0.from.b - p0.from.t) / ph : 0;
                if (k == 256 && p0.m.a == 1 && p0.m.d == 1 && p0.m.b == 0 && p0.m.c == 0 &&
                    std::fabs(sx - 1) < 1e-4f && std::fabs(sy - 1) < 1e-4f) {
                    const i32 dx = i32(std::lround(p0.from.l - p0.to.l - p0.m.x));
                    const i32 dy = i32(std::lround(p0.from.t - p0.to.t - p0.m.y));
                    const Frame& f = *p0.frame;
                    if (-dx <= cv.part.left && f.width - dx >= cv.part.right &&
                        -dy <= cv.part.top && f.height - dy >= cv.part.bottom) {
                        const i32 w = cv.part.width();
                        const u32 solid = f.opaque ? 0xFF000000 : 0;
                        for (i32 y = cv.part.top; y < cv.part.bottom; ++y) {
                            const u32* s = f.row(y + dy) + (cv.part.left + dx);
                            u32* d = cv.px + size_t(y) * cx + cv.part.left;
                            if (solid) over_row(d, s, w, solid);
                            else std::memcpy(d, s, size_t(w) * 4);
                        }
                        p0.frame = nullptr;
                        first_put = 1;
                    }
                }
            }
        }
        if (first_put == 0)
            for (i32 y = cv.part.top; y < cv.part.bottom; ++y) std::fill_n(cv.px + size_t(y) * cx + cv.part.left, cv.part.width(), 0);
        for (size_t i = first_put; i < cv.all.size(); ++i) {
            put(cv, cv.all[i]);
            cv.all[i].frame = nullptr;
        }
        before->second = std::move(cv.all);
        Rect r{cx, cy, 0, 0};
        for (i32 y = cv.part.top; y < cv.part.bottom; ++y) {
            const u32* now = sheet.data() + size_t(y) * cx;
            u32* was = w->over + size_t(y) * cx;
            i32 a = cv.part.left, b = cv.part.right;
            if (!all) {
                if (std::memcmp(now + a, was + a, size_t(b - a) * 4) == 0) continue;
                while (now[a] == was[a]) ++a;
                while (now[b - 1] == was[b - 1]) --b;
            }
            std::memcpy(was + a, now + a, size_t(b - a) * 4);
            r = {std::min(r.left, a), std::min(r.top, y), std::max(r.right, b), y + 1};
        }
        if (r.bottom > r.top) damage({w->client().left + r.left, w->client().top + r.top, w->client().left + r.right, w->client().top + r.bottom});
    }
    return moves;
}

// Draws everything again; while something moves, sixty times a second. `done` hears of it with the next of these frames.
void redraw(std::shared_ptr<Event> done = nullptr) {
    std::vector<std::shared_ptr<Channel>> all;
    {
        std::lock_guard lk(g_mu);
        std::erase_if(g_channels, [](auto& c) { return c.expired(); });
        for (auto& c : g_channels)
            if (auto s = c.lock()) all.push_back(s);
    }
    bool moves = false;
    for (auto& c : all) moves |= c->draw();
    std::lock_guard lk(g_mu);
    g_moving = moves;
    if (done) g_done.push_back(std::move(done));
    if (!moves && g_done.empty()) return;
    g_wake.notify_all();
    if (g_ticking) return;
    g_ticking = true;
    std::thread([] {
        for (;;) {
            std::unique_lock lk(g_mu);
            g_wake.wait(lk, [] { return g_moving || !g_done.empty(); });
            lk.unlock();
            std::this_thread::sleep_for(std::chrono::nanoseconds(picture_time() - display_clock() % picture_time()));
            lk.lock();
            const bool moving = g_moving;
            const auto told = std::exchange(g_done, {});
            lk.unlock();
            {
                std::lock_guard waits(wait_mutex());
                for (auto& e : told) e->set(true);
            }
            if (moving) redraw();
        }
    }).detach();
}

// The same on a thread of its own, as DWM does it: a program that has presented goes on with its next frame. What comes
// while it draws is drawn once, afterwards.
void redraw_soon() {
    static auto& mu = *new std::mutex;
    static auto& cv = *new std::condition_variable;
    static bool wanted = false, there = false;
    std::lock_guard lk(mu);
    wanted = true;
    cv.notify_one();
    if (there) return;
    there = true;
    std::thread([] {
        for (;;) {
            {
                std::unique_lock lk(mu);
                cv.wait(lk, [] { return wanted; });
                wanted = false;
            }
            redraw();
        }
    }).detach();
}

}  // namespace

std::shared_ptr<Frame> shown_frame(u64 surface) {
    auto s = object_as<Surface>(surface);
    return s ? s->get() : nullptr;
}
bool show_frame(u64 surface, std::shared_ptr<Frame> f, const Rect& changed) {
    auto s = object_as<Surface>(surface);
    if (!s) return false;
    s->set(std::move(f), changed);
    // A texture of surfaces is read where the program draws on it, which it does not while this runs.
    Surface::textured ? redraw() : redraw_soon();
    return true;
}
// A program may wait until its swap chain takes another frame (IDXGISwapChain2::GetFrameLatencyWaitableObject): for a semaphore,
// up to 40, that DXGI makes just before the chain's surface, on the same thread. No present names it.
std::shared_ptr<Semaphore> frame_slot_of(u64 surface) {
    auto s = object_as<Surface>(surface);
    return s ? s->slot : nullptr;
}

// ---- the services -------------------------------------------------------------------------

// NtCreateCompositionSurfaceHandle(OBJECT_ATTRIBUTES*, access, handle* out)
NTSYS(NtCreateCompositionSurfaceHandle) {
    if (!c.arg(2)) return st::INVALID_PARAMETER;
    auto s = std::make_shared<Surface>();
    if (c.th) s->slot = std::exchange(c.th->chain_slot, {}).lock();
    put_word(c.arg(2), handles().insert(s, c.arg32(1)));
    return st::SUCCESS;
}
// The texture behind a handle of Direct3D's, as it is whenever one looks, or null.
static std::shared_ptr<Frame> shared_texture(u64 handle) {
    NTSTATUS s;
    for (auto& o : dxgk::shared_objects(handle, s))
        for (auto& t : o->whole)
            if (t->memory) return std::make_shared<Frame>(Frame{i32(t->what.width), i32(t->what.height), {}, t, gp<u8>(t->memory), t->what.pitch});
    return nullptr;
}
// NtBindCompositionSurface(surface, 1, 0, 0, ?, {.., how many textures@0x9C (32 bits: 0x94), a handle for each}*). A swap chain has
// several, and presents them; a single one is what the surfaces of a DirectComposition device are in.
NTSYS(NtBindCompositionSurface) {
    auto s = object_as<Surface>(c.arg(0));
    if (!s) return st::INVALID_HANDLE;
    if (u64 p = c.arg(5)) {
        p += programs_own(p) ? 0x94 : 0x9C;
        if (*gp<u32>(p) != 1) return st::SUCCESS;
        s->set(shared_texture(get_word(p + 4)));
    }
    return st::SUCCESS;
}
NTSYS(NtUnBindCompositionSurface) { return object_as<Surface>(c.arg(0)) ? st::SUCCESS : st::INVALID_HANDLE; }

// NtTokenManagerCreateCompositionTokenHandle({surface, area}*, how many, ...): that is where the program has drawn. dcomp.dll never
// asks for the token itself.
NTSYS(NtTokenManagerCreateCompositionTokenHandle) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    return object_as<Surface>(get_word(c.arg(0))) ? st::SUCCESS : st::INVALID_HANDLE;
}

// NtDCompositionCreateChannel(handle* out, size* in out, batch** out)
NTSYS(NtDCompositionCreateChannel) {
    if (!c.arg(0) || !c.arg(1) || !c.arg(2)) return st::INVALID_PARAMETER;
    auto ch = std::make_shared<Channel>();
    ch->size = std::clamp<u64>(get_word(c.arg(1)), 0x1000, 0x100000);
    NTSTATUS s = AddressSpace::get().allocate(ch->batch, ch->size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!nt_success(s)) return s;
    {
        std::lock_guard lk(g_mu);
        g_channels.push_back(ch);
    }
    put_word(c.arg(1), ch->size);
    put_word(c.arg(2), ch->batch);
    put_word(c.arg(0), handles().insert(ch, 0x1F0003));
    return st::SUCCESS;
}
NTSYS(NtDCompositionDestroyChannel) {
    auto ch = object_as<Channel>(c.arg(0));
    if (!ch) return st::INVALID_HANDLE;
    {
        std::lock_guard lk(ch->mu);
        ch->roots.clear();
        ch->counted.clear();
        ch->bindings.clear();
        ch->resources.clear();
    }
    handles().close(c.arg(0));
    return st::SUCCESS;
}

// NtDCompositionProcessChannelBatchBuffer(channel, size, commands done* out, resources deleted* out)
NTSYS(NtDCompositionProcessChannelBatchBuffer) {
    auto ch = object_as<Channel>(c.arg(0));
    if (!ch) return st::INVALID_HANDLE;
    std::lock_guard lk(ch->mu);
    u32 n = ch->run(ch->batch, ch->batch + std::min<u64>(c.arg32(1), ch->size));
    if (c.arg(2)) *gp<u32>(c.arg(2)) = n;
    if (c.arg(3)) *gp<u8>(c.arg(3)) = 0;
    return st::SUCCESS;
}

// NtDCompositionCreateAndBindSharedSection(channel, resource, size, section handle* out): where
// segments of animations and geometry go.
NTSYS(NtDCompositionCreateAndBindSharedSection) {
    auto ch = object_as<Channel>(c.arg(0));
    if (!ch) return st::INVALID_HANDLE;
    u64 size = align_up(c.arg(2), kPage);
    if (!size || size > 0x4000000 || !c.arg(3)) return st::INVALID_PARAMETER;
    auto sec = std::make_shared<Section>();
    sec->size = size;
    sec->prot = PAGE_READWRITE;
    sec->attrs = 0x8000000;  // SEC_COMMIT
    sec->fd = static_cast<int>(syscall(SYS_memfd_create, "dcomp", MFD_CLOEXEC));
    if (sec->fd < 0 || ftruncate(sec->fd, static_cast<off_t>(size)) != 0) return st::NO_MEMORY;
    void* view = mmap(nullptr, size, PROT_READ, MAP_SHARED, sec->fd, 0);
    if (view == MAP_FAILED) return st::NO_MEMORY;
    std::shared_ptr<const u8> keep(static_cast<const u8*>(view), [size](const u8* p) { munmap(const_cast<u8*>(p), size); });
    std::lock_guard lk(ch->mu);
    auto r = ch->get(c.arg32(1));
    if (!r) return st::INVALID_PARAMETER;
    r->section = std::move(keep);
    r->section_size = size;
    put_word(c.arg(3), handles().insert(sec, 0xF001F));
    return st::SUCCESS;
}

// NtDCompositionCommitChannel(channel, batch id* out, ?* out, ...)
NTSYS(NtDCompositionCommitChannel) {
    auto ch = object_as<Channel>(c.arg(0));
    if (!ch) return st::INVALID_HANDLE;
    std::shared_ptr<Event> done;
    {
        std::lock_guard lk(ch->mu);
        ++ch->commits;
        for (auto& [id, r] : ch->resources)
            if (auto t = as<Target>(r->object)) ch->roots[t->hwnd] = r->ref(vis::Root);
        if (c.arg(1)) *gp<u32>(c.arg(1)) = ch->commits;
        if (c.arg(2)) *gp<u32>(c.arg(2)) = 0;
        done = ch->done;
    }
    redraw(std::move(done));
    return st::SUCCESS;
}

// NtDCompositionGetBatchId(channel, which, id* out)
NTSYS(NtDCompositionGetBatchId) {
    auto ch = object_as<Channel>(c.arg(0));
    if (!ch) return st::INVALID_HANDLE;
    if (c.arg(2)) *gp<u32>(c.arg(2)) = ch->commits;
    return st::SUCCESS;
}
NTSYS(NtDCompositionWaitForChannel) { return st::SUCCESS; }  // a commit is drawn before it returns
// NtDCompositionSetChannelCommitCompletionEvent(channel, event): it hears of every commit from now on, with the next frame.
NTSYS(NtDCompositionSetChannelCommitCompletionEvent) {
    auto ch = object_as<Channel>(c.arg(0));
    if (!ch) return st::INVALID_HANDLE;
    NTSTATUS s = st::SUCCESS;
    auto ev = ref_as<Event>(c.arg(1), pn::ObjType::Event, s);
    std::lock_guard lk(ch->mu);
    ch->done = ev;
    return s;
}
NTSYS(NtDCompositionSynchronize) { return st::SUCCESS; }

// NtDCompositionGetFrameStatistics({last frame, rate {Hz, 1}, now, frequency, next frame}* out, ...)
NTSYS(NtDCompositionGetFrameStatistics) {
    if (u64 p = c.arg(0)) {
        u64 now = performance_counter(), second = performance_frequency(), frame = second / refresh_rate();
        *gp<u64>(p) = now / frame * frame;
        *gp<u32>(p + 8) = refresh_rate();
        *gp<u32>(p + 0xC) = 1;
        *gp<u64>(p + 0x10) = now;
        *gp<u64>(p + 0x18) = second;
        *gp<u64>(p + 0x20) = (now / frame + 1) * frame;
    }
    return st::SUCCESS;
}

// NtUserCreateDCompositionHwndTarget(hwnd, topmost, handle* out)
NTSYS(NtUserCreateDCompositionHwndTarget) {
    if (!window(c.arg(0)) || !c.arg(2)) return 0;
    auto t = std::make_shared<Target>();
    t->hwnd = c.arg(0);
    put_word(c.arg(2), handles().insert(t, 0x1F0003));
    return 1;
}
NTSYS(NtUserDestroyDCompositionHwndTarget) { return 1; }

// NtUserGetResizeDCompositionSynchronizationObject(hwnd, handle* out): return a signaled event handle so callers
// coordinating DComp resize do not receive STATUS_NOT_IMPLEMENTED / an uninitialized handle.
NTSYS(NtUserGetResizeDCompositionSynchronizationObject) {
    if (!window(c.arg(0)) || !c.arg(1)) return 0;
    put_word(c.arg(1), handles().insert(std::make_shared<Event>(true, true), 0x1F0003));
    return 1;
}

// NtCreateCompositionInputSink({size, for whom...}*, handle* out): takes the input of what is composed in a window. Here the
// window gets it anyway.
NTSYS(NtCreateCompositionInputSink) {
    if (!c.arg(1)) return st::INVALID_PARAMETER;
    put_word(c.arg(1), handles().insert(std::make_shared<Generic>(pn::ObjType::Other), 0x1F0003));
    return st::SUCCESS;
}

// NtDCompositionSetChannelConnectionId(channel, ...): associates a composition channel with a connection id.
NTSYS(NtDCompositionSetChannelConnectionId) {
    return object_as<Channel>(c.arg(0)) ? st::SUCCESS : st::INVALID_HANDLE;
}

// NtQueryCompositionInputSinkLuid(sink, LUID* out, ...): returns the adapter LUID used for composition.
NTSYS(NtQueryCompositionInputSinkLuid) {
    if (!c.arg(1)) return st::INVALID_PARAMETER;
    *gp<u32>(c.arg(1)) = gpu_enabled() ? gpu_luid_low() : 0x9A5E;
    *gp<u32>(c.arg(1) + 4) = gpu_luid_high();
    return st::SUCCESS;
}

// NtCompositionSetDropTarget(sink, ...): registers a drop target on a composition input sink.
NTSYS(NtCompositionSetDropTarget) { return st::SUCCESS; }

}  // namespace pn::win32k
