// Visual styles: the hook by which uxtheme.dll takes part in every process' default window
// behaviour, and the news that the style changed. host.cpp has the style loaded when a program first
// looks for it.
#include <atomic>
#include <cstddef>
#include <cstring>
#include <functional>
#include <utility>

#include "../image.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "draw.hpp"
#include "internal.hpp"
#include "menu.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {
struct ApiHook {
    char16_t dll[260], init[64];
    bool set;
};
ApiHook& api_hook() { return shared_state<ApiHook>(SLOT_API_HOOK); }

template <size_t N>
bool copy_string(char16_t (&to)[N], u64 us) {
    if (!us) return false;
    std::u16string s = read_ustr(us);
    if (s.empty() || s.size() >= N) return false;
    std::memcpy(to, s.c_str(), (s.size() + 1) * 2);
    return true;
}
constexpr u32 kSrvApiHook = 0x10;  // SERVERINFO's flag that makes user32 ask for the hook

}  // namespace

// Has user32 load a DLL, and call its function `init` if there is a name. The program holds the DLL from then on.
u64 client_load_library(Call& c, const char16_t* dll, const char16_t* init) {
    struct {
        u32 size, capture;
        u64 count, pad[3];
        UnicodeString dll, init;
        char16_t text[330];
    } in{};
    static_assert(offsetof(decltype(in), dll) == 0x28);
    // The callback runs in this address space and can read the strings where they are. A 32-bit one only sees what is low.
    const u64 low = g_wow ? heap_alloc(sizeof in.text) : 0;
    char16_t* to = low ? gp<char16_t>(low) : in.text;
    for (auto [us, text] : {std::pair{&in.dll, dll}, std::pair{&in.init, init}}) {
        const size_t n = std::char_traits<char16_t>::length(text);
        if (!n) continue;
        std::memcpy(to, text, (n + 1) * 2);
        us->Length = static_cast<u16>(n * 2);
        us->MaximumLength = us->Length + 2;
        us->Buffer = reinterpret_cast<u64>(to);
        to += n + 1;
    }
    std::vector<u8> out;
    user_callback(c, CB_ClientLoadLibrary, &in, sizeof in, &out);
    if (low) heap_free(low);
    u64 module = 0;
    if (out.size() >= 8) std::memcpy(&module, out.data(), 8);
    return module;
}

// NtUserRegisterUserApiHook(dll, init function, dll for 32 bits, its function), all UNICODE_STRING*
NTSYS(NtUserRegisterUserApiHook) {
    UserGuard g;
    ApiHook& h = api_hook();
    if (h.set) return 0;
    if (!copy_string(h.dll, c.arg(0)) || !copy_string(h.init, c.arg(1))) return 0;
    PN_TRACE("    user api hook %s %s", narrow(h.dll).c_str(), narrow(h.init).c_str());
    h.set = true;
    *gp<u32>(server_info()) |= kSrvApiHook;
    return 1;
}

NTSYS(NtUserUnregisterUserApiHook) {
    UserGuard g;
    if (session_has(SLOT_API_HOOK)) api_hook().set = false;
    *gp<u32>(server_info()) &= ~kSrvApiHook;
    return 1;
}

// user32 calls this from its entry points until the hook is in the process.
NTSYS(NtUserLoadUserApiHook) {
    ApiHook h;
    {
        UserGuard g;
        if (!session_has(SLOT_API_HOOK) || !api_hook().set) return 0;
        h = api_hook();
    }
    thread_local bool busy = false;
    if (busy) return 0;
    busy = true;
    const u64 module = client_load_library(c, h.dll, h.init);
    busy = false;
    return module != 0;
}

// Programs ask uxtheme for dark menus (SetPreferredAppMode), and nobody else hears of it. Two exports of it without names tell
// what has come of that: ShouldAppsUseDarkMode, from the program's wish and the user's setting, and IsDarkModeAllowedForApp.
bool wants_dark_menus(Call& c) {
    // Another thread may free uxtheme meanwhile, or be still loading it. So the program loads it once more, for good.
    static std::atomic<u64> held;
    if (!held && loaded_dll(u"UXTHEME.DLL")) held = client_load_library(c, u"uxtheme.dll", u"");
    if (!held) return false;
    for (u32 ordinal : {139u, 132u}) {
        const u64 ask = pe_export(held, ordinal);
        if (!ask || !(call_client_proc(c, nullptr, ask, false, 0, 0, 0) & 0xFF)) return false;  // the answer is a byte
    }
    return true;
}

// uxtheme's news of another style, in place of the messages winlogon's side would send.
NTSYS(NtUserBroadcastThemeChangeEvent) {
    UserGuard g;
    std::function<void(Window*)> tell = [&](Window* w) {
        post_message(w, 0x31A /*WM_THEMECHANGED*/, ~0ull, 1);
        for (Window* k = w->first_child(); k; k = k->next()) tell(k);
    };
    for (Window* w = desktop()->first_child(); w; w = w->next()) tell(w);
    return 1;
}

// Draws a picture in nine pieces: the corners as they are, the edges and the middle stretched or
// tiled to fit.
namespace {
enum : u32 { DS_STRETCH = 1, DS_TILE = 2, DS_ALPHA = 4, DS_COLORKEY = 8, DS_MIRROR = 0x10 };

struct NineGrid {
    Rect clip, src;
    u32 options;
    i32 left, right, top, bottom;
    u32 key;
};
static_assert(sizeof(NineGrid) == 56);

u32 over(u32 p, u32 q) {  // p's colours are multiplied by its alpha already
    u32 a = p >> 24;
    if (a == 255) return p;
    if (!a && !p) return q;
    u32 out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        u32 v = (p >> sh & 255) + ((q >> sh & 255) * (255 - a) + 127) / 255;
        out |= std::min(v, 255u) << sh;
    }
    return out;
}

// For a window laid out from the right: the clip comes with its sides swapped, and the picture is drawn as in a mirror.
void mirror(Dc& from, NineGrid& n) {
    if (n.clip.left > n.clip.right) std::swap(n.clip.left, n.clip.right);
    const Rect all{0, 0, from.surface->width, from.surface->height}, r = intersect(n.src, all);
    auto turned = std::make_shared<Bitmap>();
    turned->width = r.width();
    turned->height = r.height();
    turned->bpp = 32;
    turned->pixels = Pixels(size_t(r.width()) * r.height());
    for (i32 y = 0; y < r.height(); ++y) {
        const u32* in = from.surface->row(r.top + y) + r.left;
        std::reverse_copy(in, in + r.width(), turned->row(y));
    }
    from.surface = turned;
    n.src = Rect{0, 0, r.width(), r.height()};
    std::swap(n.left, n.right);
}

void draw_nine(Dc& d, Dc& from, const Rect& to, const NineGrid& n) {
    std::vector<Rect> clips = d.clips;
    Rect limit = on_surface(d, n.clip);
    for (Rect& r : d.clips) r = intersect(r, limit);
    std::erase_if(d.clips, [](const Rect& r) { return r.empty(); });

    u32 key = to_pixel(n.key & 0xFFFFFF);
    PixelOp blend = over, keyed = [key](u32 p, u32 q) { return (p & 0xFFFFFF) == key ? q : p; };
    const PixelOp* op = n.options & DS_ALPHA ? &blend : n.options & DS_COLORKEY ? &keyed : nullptr;

    // Where each of the three columns and rows starts; margins shrink together when they do not fit.
    auto split = [](i32 lo, i32 hi, i32 a, i32 b, i32 (&at)[4], bool shrink) {
        if (shrink && a + b > hi - lo) {
            i32 room = std::max(hi - lo, 0);
            a = a * room / (a + b);
            b = room - a;
        }
        at[0] = lo, at[1] = lo + a, at[2] = hi - b, at[3] = hi;
    };
    i32 sx[4], sy[4], tx[4], ty[4];
    split(n.src.left, n.src.right, n.left, n.right, sx, false);
    split(n.src.top, n.src.bottom, n.top, n.bottom, sy, false);
    split(to.left, to.right, n.left, n.right, tx, true);
    split(to.top, to.bottom, n.top, n.bottom, ty, true);
    if (!d.clips.empty())
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                i32 w = tx[i + 1] - tx[i], h = ty[j + 1] - ty[j], sw = sx[i + 1] - sx[i], sh = sy[j + 1] - sy[j];
                if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) continue;
                if (!(n.options & DS_TILE)) {
                    blit(d, tx[i], ty[j], w, h, &from, sx[i], sy[j], sw, sh, 0xCC0020, op);
                    continue;
                }
                for (i32 y = 0; y < h; y += sh)
                    for (i32 x = 0; x < w; x += sw) {
                        i32 cw = std::min(sw, w - x), ch = std::min(sh, h - y);
                        blit(d, tx[i] + x, ty[j] + y, cw, ch, &from, sx[i], sy[j], cw, ch, 0xCC0020, op);
                    }
            }
    d.clips = std::move(clips);
}
}  // namespace

// NtGdiDrawStream(hdc, size, stream): what uxtheme draws with. After a signature and a zero come
// commands: 0 the target {hdc, rectangle}, 1 the picture {bitmap}, 9 a nine-grid.
NTSYS(NtGdiDrawStream) {
    u32 count = c.arg32(1) / 4;
    const u32* p = gp<u32>(c.arg(2));
    if (count < 2 || p[0] != 0x44727753) return 0;
    std::shared_ptr<Dc> d;
    Rect to{};
    Dc from;
    for (u32 i = 1; i < count;) {
        u32 what = p[i++], left = count - i;
        if (what == 0 && left >= 5) {
            d = dc_get(p[i]);
            std::memcpy(&to, p + i + 1, sizeof to);
            i += 5;
            PN_TRACE("    to %d,%d %d,%d", to.left, to.top, to.right, to.bottom);
        } else if (what == 1 && left >= 1) {
            from.surface = gdi_get_as<Bitmap>(p[i], GDI_BITMAP);
            if (from.surface && from.surface->shadow) from.surface->load();
            i += 1;
        } else if (what == 9 && left >= sizeof(NineGrid) / 4) {
            NineGrid n;
            std::memcpy(&n, p + i, sizeof n);
            i += sizeof n / 4;
            if (!d || !from.surface) return 0;
            const auto picture = from.surface;
            if (n.options & DS_MIRROR && !d->mirrored()) mirror(from, n);  // on a mirrored DC every picture is
            // The nine-grid has the place of the whole picture, the target what of it is to be drawn.
            const Rect whole = std::exchange(n.clip, to);
            draw_nine(*d, from, whole, n);
            from.surface = picture;
        } else {
            PN_INFO("[gdi] draw stream command %u is unknown", what);
            return 0;
        }
    }
    return 1;
}

}  // namespace pn::win32k
