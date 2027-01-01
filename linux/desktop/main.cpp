// PocketNT as a program with a window on Linux: the desktop of Windows (docs/linux.md). Windows itself is run by the command beside this
// one, pocketnt, as a session whose display this is. What is said between them is in kernel/src/win32k/host.cpp; the picture is
// memory that both have.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../driver/sound/device.hpp"
#include "setup.hpp"
#include "text.hpp"
#include "tray.hpp"
#include "updates.hpp"

namespace {

constexpr int kMost = 3840;  // pixels each way that Windows' screen can have (kScreenMost in kernel/src/win32k/host.hpp)
constexpr int kShift = 0x10, kControl = 0x11, kAlt = 0x12, kStart = 0x5B;

using Lines = std::vector<std::string>;

// ---- keys ----

// The virtual key of Windows for a place on the keyboard, as on one for the US.
int key_at(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return 'A' + (s - SDL_SCANCODE_A);
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return '1' + (s - SDL_SCANCODE_1);
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return 0x70 + (s - SDL_SCANCODE_F1);
    if (s >= SDL_SCANCODE_F13 && s <= SDL_SCANCODE_F24) return 0x7C + (s - SDL_SCANCODE_F13);
    if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) return 0x61 + (s - SDL_SCANCODE_KP_1);
    switch (s) {
        case SDL_SCANCODE_0: return '0';
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 0x0D;
        case SDL_SCANCODE_ESCAPE: return 0x1B;
        case SDL_SCANCODE_BACKSPACE: return 0x08;
        case SDL_SCANCODE_TAB: return 0x09;
        case SDL_SCANCODE_SPACE: return 0x20;
        case SDL_SCANCODE_MINUS: return 0xBD;
        case SDL_SCANCODE_EQUALS: return 0xBB;
        case SDL_SCANCODE_LEFTBRACKET: return 0xDB;
        case SDL_SCANCODE_RIGHTBRACKET: return 0xDD;
        case SDL_SCANCODE_BACKSLASH: case SDL_SCANCODE_NONUSHASH: return 0xDC;
        case SDL_SCANCODE_SEMICOLON: return 0xBA;
        case SDL_SCANCODE_APOSTROPHE: return 0xDE;
        case SDL_SCANCODE_GRAVE: return 0xC0;
        case SDL_SCANCODE_COMMA: return 0xBC;
        case SDL_SCANCODE_PERIOD: return 0xBE;
        case SDL_SCANCODE_SLASH: return 0xBF;
        case SDL_SCANCODE_NONUSBACKSLASH: return 0xE2;
        case SDL_SCANCODE_CAPSLOCK: return 0x14;
        case SDL_SCANCODE_PRINTSCREEN: return 0x2C;
        case SDL_SCANCODE_SCROLLLOCK: return 0x91;
        case SDL_SCANCODE_PAUSE: return 0x13;
        case SDL_SCANCODE_INSERT: return 0x2D;
        case SDL_SCANCODE_HOME: return 0x24;
        case SDL_SCANCODE_PAGEUP: return 0x21;
        case SDL_SCANCODE_DELETE: return 0x2E;
        case SDL_SCANCODE_END: return 0x23;
        case SDL_SCANCODE_PAGEDOWN: return 0x22;
        case SDL_SCANCODE_RIGHT: return 0x27;
        case SDL_SCANCODE_LEFT: return 0x25;
        case SDL_SCANCODE_DOWN: return 0x28;
        case SDL_SCANCODE_UP: return 0x26;
        case SDL_SCANCODE_NUMLOCKCLEAR: return 0x90;
        case SDL_SCANCODE_KP_DIVIDE: return 0x6F;
        case SDL_SCANCODE_KP_MULTIPLY: return 0x6A;
        case SDL_SCANCODE_KP_MINUS: return 0x6D;
        case SDL_SCANCODE_KP_PLUS: return 0x6B;
        case SDL_SCANCODE_KP_0: return 0x60;
        case SDL_SCANCODE_KP_PERIOD: return 0x6E;
        case SDL_SCANCODE_APPLICATION: case SDL_SCANCODE_MENU: return 0x5D;
        case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return kShift;
        case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return kControl;
        case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return kAlt;
        case SDL_SCANCODE_LGUI: case SDL_SCANCODE_RGUI: return kStart;
        case SDL_SCANCODE_MUTE: return 0xAD;
        case SDL_SCANCODE_VOLUMEDOWN: return 0xAE;
        case SDL_SCANCODE_VOLUMEUP: return 0xAF;
        case SDL_SCANCODE_MEDIA_NEXT_TRACK: return 0xB0;
        case SDL_SCANCODE_MEDIA_PREVIOUS_TRACK: return 0xB1;
        case SDL_SCANCODE_MEDIA_STOP: return 0xB2;
        case SDL_SCANCODE_MEDIA_PLAY_PAUSE: return 0xB3;
        default: return 0;
    }
}
bool types(int key) { return key == ' ' || (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z') || key >= 0xBA; }

// Letters are where the layout has them, since programs name them in their menus.
int key_of(SDL_Scancode s) {
    const int k = key_at(s);
    if (!((k >= 'A' && k <= 'Z') || k >= 0xBA)) return k;
    const SDL_Keycode c = SDL_GetKeyFromScancode(s, SDL_KMOD_NONE, false);
    return c >= 'a' && c <= 'z' ? static_cast<int>(c) - 'a' + 'A' : k;
}

// ---- the session ----

struct Picture {
    unsigned char* memory = nullptr;
    size_t size = 0;
    int w = 0, h = 0, stride = 0, start = 0;
};

Uint32 g_event;  // code: see kinds; data1: what comes with it, to be deleted
enum Kind { kLine, kFrame, kEnded };
void post(Kind kind, int which, void* what) {
    SDL_Event e{};
    e.type = g_event, e.user.code = kind, e.user.windowID = static_cast<Uint32>(which), e.user.data1 = what;
    SDL_PushEvent(&e);
}

struct Session {
    int number = 0, fd = -1;
    pid_t kernel = -1;

    // The kernel's process, and a thread that hears it.
    bool begin(const std::string& home, const std::string& root, const std::string& log, int dpi) {
        static int count;
        number = ++count;
        const std::string name = "pocketnt.desktop." + std::to_string(getpid()) + "." + std::to_string(number);
        const std::string program = home + "/pocketnt", scale = std::to_string(dpi);
        const pid_t parent = getpid();
        kernel = fork();
        if (kernel < 0) return false;
        if (kernel == 0) {
            prctl(PR_SET_PDEATHSIG, SIGTERM);
            if (getppid() != parent) _exit(1);
            setpgid(0, 0);  // Ctrl+C in the terminal is for this program, which then ends Windows
            setenv("POCKETNT_DPI", scale.c_str(), 1);
            setenv("POCKETNT_DESKTOP_HOST", "1", 1);  // it shows icons of the tray, notifications and files
            dup2(open("/dev/null", O_RDONLY), 0);
            std::vector<const char*> v{program.c_str(), "--root", root.c_str(), "--no-console", "--log", log.c_str(), "--session", name.c_str()};
            if (getenv("POCKETNT_VERBOSE")) v.push_back("-v");
            v.push_back(nullptr);
            execv(v[0], const_cast<char**>(v.data()));
            _exit(127);
        }
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        name.copy(a.sun_path + 1, sizeof a.sun_path - 2);
        for (int i = 0; i < 3000 && fd < 0; ++i) {
            fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (connect(fd, reinterpret_cast<sockaddr*>(&a), static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + name.size())) == 0) break;
            close(fd), fd = -1;
            if (waitpid(kernel, nullptr, WNOHANG) == kernel) return kernel = -1, false;
            usleep(10000);
        }
        if (fd < 0) return false;
        std::thread([this, fd = fd, number = number] { follow(fd, number); }).detach();
        return true;
    }

    void send(const std::string& line) const {
        const std::string s = line + "\n";
        for (size_t at = 0; fd >= 0 && at < s.size();) {
            const ssize_t n = ::send(fd, s.data() + at, s.size() - at, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return;
            at += static_cast<size_t>(n);
        }
    }
    void run(const Lines& program) const {
        std::string s = "r";
        for (auto& p : program) s += "\t" + p;
        send(s);
    }
    void end() {
        if (fd >= 0) shutdown(fd, SHUT_RDWR), close(fd), fd = -1;
        if (kernel <= 0) return;
        kill(kernel, SIGTERM);
        for (int i = 0; i < 300 && waitpid(kernel, nullptr, WNOHANG) == 0; ++i) usleep(10000);
        if (kill(kernel, 0) == 0) kill(kernel, SIGKILL), waitpid(kernel, nullptr, 0);
        kernel = -1;
    }

private:
    static void follow(int fd, int number) {
        std::string line;
        int memory = -1;
        static char b[1 << 16];
        for (;;) {
            alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))];
            iovec io{b, sizeof b};
            msghdr m{};
            m.msg_iov = &io, m.msg_iovlen = 1, m.msg_control = control, m.msg_controllen = sizeof control;
            const ssize_t n = recvmsg(fd, &m, MSG_CMSG_CLOEXEC);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            if (const cmsghdr* c = CMSG_FIRSTHDR(&m); c && c->cmsg_type == SCM_RIGHTS) {
                if (memory >= 0) close(memory);
                std::memcpy(&memory, CMSG_DATA(c), sizeof memory);
            }
            for (const char *p = b, *end = b + n; p < end;) {
                const char* e = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
                line.append(p, e ? e : end);
                if (!e) break;
                p = e + 1;
                Picture q;
                if (std::sscanf(line.c_str(), "f %d %d %d %d", &q.w, &q.h, &q.stride, &q.start) == 4 && memory >= 0) {
                    struct stat st{};
                    fstat(memory, &st);
                    q.size = static_cast<size_t>(st.st_size);
                    void* at = q.size ? mmap(nullptr, q.size, PROT_READ, MAP_SHARED, memory, 0) : MAP_FAILED;
                    if (at != MAP_FAILED) q.memory = static_cast<unsigned char*>(at), post(kFrame, number, new Picture(q));
                } else post(kLine, number, new std::string(std::move(line)));
                line.clear();
            }
        }
        if (memory >= 0) close(memory);
        post(kEnded, number, nullptr);
    }
};

// ---- the app ----

struct App {
    std::string home, root, log;
    SDL_Window* window = nullptr;
    SDL_Renderer* to = nullptr;
    SDL_Texture* texture = nullptr;
    std::unique_ptr<Session> session;
    Picture picture;
    bool test = std::getenv("POCKETNT_APP_TEST") != nullptr;
    std::vector<Lines> later;  // programs to start once the shell is there
    bool asking = false;  // whether to turn Windows off at once
    bool there = false, ended = false, again = false, seen = true, dirty = true, leaving = false;
    Uint64 asked = 0;  // when Windows was asked to shut down
    std::string wait = "Starting Windows…";
    // size
    int w = 0, h = 0;      // of the screen that Windows is to have
    double by = 1;         // its pixels for a unit of the window
    Uint64 resize_at = 0;  // when it is to be told
    // input
    int buttons = 0, x = 0, y = 0;
    double wheel[2] = {}, moved[2] = {};
    bool held = false, focused = false;
    int down[SDL_SCANCODE_COUNT] = {};
    Uint32 expected = 0;  // the character that was sent with a key: it comes once more as text
    SDL_Rect caret{};
    std::string marked;  // text of an input method that is not final yet
    SDL_Cursor* cursors[SDL_SYSTEM_CURSOR_COUNT] = {};
    // clipboard
    std::string clip;
    SDL_Gamepad* pads[4] = {};
    void tray_update(const std::string& s) {
        if (test) return;
        const size_t tab = s.find('\t');
        std::string tip = tab != s.npos ? s.substr(tab + 1) : "";
        unsigned long long hwnd = 0;
        unsigned id = 0;
        int sz = 0, off = 0;
        if (std::sscanf(s.c_str(), "T %llu %u %d %n", &hwnd, &id, &sz, &off) != 3) return;
        const size_t end = tab != s.npos ? tab : s.size();
        std::vector<uint32_t> px;
        if (sz > 0 && sz <= 256 && off > 0 && end >= static_cast<size_t>(off) + static_cast<size_t>(sz) * static_cast<size_t>(sz) * 8) {
            px.resize(static_cast<size_t>(sz) * static_cast<size_t>(sz));
            auto hex = [](char c) -> uint32_t { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0; };
            const char* p = s.c_str() + off;
            for (uint32_t& v : px) {
                uint32_t u = 0;
                for (int i = 0; i < 8; ++i) u = (u << 4) | hex(*p++);
                v = u;
            }
        }
        tray::update(hwnd, id, sz, std::move(px), std::move(tip));
    }
    void tray_remove(const std::string& s) {
        unsigned long long hwnd = 0;
        unsigned id = 0;
        if (std::sscanf(s.c_str(), "t %llu %u", &hwnd, &id) == 2) tray::remove(hwnd, id);
    }

    void send(const std::string& s) const { if (session) session->send(s); }
    template <class... T> void send(const char* format, T... v) const {
        char s[128];
        std::snprintf(s, sizeof s, format, v...);
        send(std::string(s));
    }

    // ---- size ----

    int dpi() const {
        const double scale = static_cast<double>(SDL_GetWindowDisplayScale(window));
        return static_cast<int>(std::clamp(96 * (scale > 0 ? scale : 1) * std::min(1.0, fit()) + 0.5, 96.0, 480.0));
    }
    // How much smaller Windows' screen has to be than the window.
    double fit() const {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(window, &pw, &ph);
        return std::min(1.0, static_cast<double>(kMost) / std::max({pw, ph, 1}));
    }
    std::string size() {
        int pw = 0, ph = 0, ww = 0, wh = 0;
        SDL_GetWindowSizeInPixels(window, &pw, &ph), SDL_GetWindowSize(window, &ww, &wh);
        w = static_cast<int>(pw * fit()), h = static_cast<int>(ph * fit());
        by = ww > 0 ? static_cast<double>(w) / ww : 1;
        return seen ? "z " + std::to_string(w) + " " + std::to_string(h) + " " + std::to_string(dpi()) : "z 0 0";
    }
    void see(bool now) {
        if (seen == now) return;
        seen = now, send(size()), dirty = true;
    }

    // ---- start and end ----

    bool begin() {
        there = ended = again = false, asked = 0;
        wait = "Starting Windows…", dirty = true;
        draw();
        std::rename(log.c_str(), (log + ".last").c_str());  // one log for each start, and that of the last one
        session = std::make_unique<Session>();
        if (!session->begin(home, root, log, dpi())) {
            session->end();
            return fail("Windows does not start. " + log + " has the kernel's log.");
        }
        send(size()), send(std::string("g"));
        session->run({"pntshell.exe"});
        return true;
    }
    bool fail(const std::string& why) {
        if (test) std::fprintf(stderr, "failed: %s\n", why.c_str());
        else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PocketNT", why.c_str(), window);
        leaving = true;
        return false;
    }
    // Without the shell, Explorer takes itself for the desktop, and ends.
    void run(const Lines& program) {
        if (there) session->run(program);
        else later.push_back(program);
    }
    void open(const std::string& path) {
        std::string s = "Z:" + path;
        std::replace(s.begin(), s.end(), '/', '\\');
        run({"pntshell.exe", "open", s});
    }
    // Windows shuts down as from Start: programs may ask what to do with work that is not saved, and stop it.
    void close_window() {
        if (!there) {
            leaving = true;
            return;
        }
        if (asked && SDL_GetTicks() - asked < 15000) {
            asking = dirty = true;
            let_go(), SDL_SetCursor(SDL_GetDefaultCursor()), SDL_ShowCursor();
            return;
        }
        asked = SDL_GetTicks();
        session->run({"pntshell.exe", "end"});
    }

    // The question before that, over the picture. While it is there, mouse and keys are for it.
    static constexpr float kAskWide = 520, kAskHigh = 170;
    SDL_FRect answer(int which, float k, float w, float h) const {  // where the button is: 0 Cancel, 1 Turn Off
        return {(w + kAskWide * k) / 2 - static_cast<float>(2 - which) * 130 * k - 6 * k, (h + kAskHigh * k) / 2 - 50 * k, 120 * k, 34 * k};
    }
    bool answered(const SDL_Event& e) {
        if (!asking) return false;
        if (e.type == SDL_EVENT_KEY_DOWN && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_RETURN)) asking = false, dirty = true;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            int pw = 0, ph = 0, ww = 1;
            SDL_GetWindowSizeInPixels(window, &pw, &ph), SDL_GetWindowSize(window, &ww, nullptr);
            const float f = static_cast<float>(pw) / static_cast<float>(ww);
            const SDL_FPoint at{e.button.x * f, e.button.y * f};
            for (int i : {0, 1}) {
                const SDL_FRect r = answer(i, scale(), static_cast<float>(pw), static_cast<float>(ph));
                if (SDL_PointInRectFloat(&at, &r)) asking = false, dirty = true, leaving = i == 1;
            }
        }
        return (e.type >= SDL_EVENT_KEY_DOWN && e.type < SDL_EVENT_JOYSTICK_AXIS_MOTION) && e.type != SDL_EVENT_KEY_UP && e.type != SDL_EVENT_MOUSE_BUTTON_UP;
    }
    float scale() const { return std::max(1.0f, SDL_GetWindowDisplayScale(window)); }

    // ---- what the session says ----

    static SDL_SystemCursor shape(int n) {
        switch (n) {
            case 32513: return SDL_SYSTEM_CURSOR_TEXT;
            case 32514: return SDL_SYSTEM_CURSOR_WAIT;
            case 32515: return SDL_SYSTEM_CURSOR_CROSSHAIR;
            case 32642: return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
            case 32643: return SDL_SYSTEM_CURSOR_NESW_RESIZE;
            case 32644: return SDL_SYSTEM_CURSOR_EW_RESIZE;
            case 32645: return SDL_SYSTEM_CURSOR_NS_RESIZE;
            case 32646: return SDL_SYSTEM_CURSOR_MOVE;
            case 32648: return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
            case 32649: return SDL_SYSTEM_CURSOR_POINTER;
            case 32650: return SDL_SYSTEM_CURSOR_PROGRESS;
            default: return SDL_SYSTEM_CURSOR_DEFAULT;
        }
    }
    void hold(bool now) {
        if (now == held) return;
        held = now, moved[0] = moved[1] = 0;
        SDL_SetWindowRelativeMouseMode(window, now);
    }
    void frame(const Picture& p) {
        if (picture.memory) munmap(picture.memory, picture.size);
        picture = p;
        if (texture) SDL_DestroyTexture(texture);
        texture = SDL_CreateTexture(to, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, p.w, p.h);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
        changed({0, 0, p.w, p.h});
    }
    void changed(const SDL_Rect& r) {
        const SDL_Rect all{0, 0, picture.w, picture.h};
        SDL_Rect part;
        if (!texture || !SDL_GetRectIntersection(&r, &all, &part)) return;
        SDL_UpdateTexture(texture, &part, picture.memory + picture.start + part.y * picture.stride + part.x * 4, picture.stride);
        dirty = true;
    }
    void says(const std::string& s) {
        int a, b, c, d;
        const char* l = s.c_str();
        if (std::sscanf(l, "d %d %d %d %d", &a, &b, &c, &d) == 4) {
            changed({a, b, c, d});
            return send(std::string("g"));  // it has been copied: the next one may be drawn
        }
        if (test) std::printf("< %.300s\n", l), std::fflush(stdout);
        if (std::sscanf(l, "q %d", &a) == 1) {
            if (!a) SDL_HideCursor();
            else {
                SDL_Cursor*& k = cursors[shape(a)];
                if (!k) k = SDL_CreateSystemCursor(shape(a));
                SDL_SetCursor(k), SDL_ShowCursor();
            }
        } else if (std::sscanf(l, "m %d", &a) == 1) hold(a && focused);
        else if (std::sscanf(l, "i %d %d %d %d", &a, &b, &c, &d) == 4) {
            caret = {a, b, c, d};
            const SDL_Rect r{static_cast<int>(a / by), static_cast<int>(b / by), std::max(1, static_cast<int>(c / by)), std::max(1, static_cast<int>(d / by))};
            SDL_SetTextInputArea(window, &r, 0);
            dirty |= !marked.empty();
        } else if (std::sscanf(l, "j %d %d %d", &a, &b, &c) == 3) {
            if (a >= 0 && a < 4 && pads[a]) SDL_RumbleGamepad(pads[a], static_cast<Uint16>(b * 257), static_cast<Uint16>(c * 257), b || c ? 60000 : 0);
        } else if (s.starts_with("h ")) {
            there = true, wait.clear(), dirty = true;
            give_clipboard();
            for (auto& p : later) session->run(p);
            later.clear();
        } else if (s.starts_with("p ")) {
            std::string t;
            for (size_t i = 2; i < s.size(); ++i) {
                if (s[i] == '\\' && i + 1 < s.size()) t += s[++i] == 'n' ? '\n' : s[i];
                else t += s[i];
            }
            clip = t;
            SDL_SetClipboardText(t.c_str());
        } else if (s.starts_with("I ")) take_picture(s);
        else if (s.starts_with("T ")) tray_update(s);
        else if (s.starts_with("t ")) tray_remove(s);
        else if (s.starts_with("N ")) show_notification(s);
        else if (s.starts_with("y ")) s == "y 1" ? SDL_DisableScreenSaver() : SDL_EnableScreenSaver();
        else if (s.starts_with("s open http://") || s.starts_with("s open https://") || s.starts_with("s open mailto:")) SDL_OpenURL(l + 7);
        else if (s.starts_with("s open /")) runs(l + 7) ? reveal_path(l + 7) : void(SDL_OpenURL(file_uri(l + 7).c_str()));
        else if (s.starts_with("s reveal /")) reveal_path(l + 9);
        else if (s.starts_with("x ")) ended = true, again = s != "x 0";
    }

    void show_notification(const std::string& s) const {
        if (test) return;
        const size_t tab = s.find('\t', 2);
        std::string title = tab != s.npos ? s.substr(2, tab - 2) : s.substr(2);
        std::string body = tab != s.npos ? s.substr(tab + 1) : "";
        if (title.empty()) title = "PocketNT";
        const std::string icon = home + "/pocketnt.png";
        std::thread([icon, title = std::move(title), body = std::move(body)] {
            const pid_t pid = fork();
            if (pid == 0) {
                const int devnull = ::open("/dev/null", O_WRONLY);
                if (devnull >= 0) dup2(devnull, 1), dup2(devnull, 2), close(devnull);
                execlp("gdbus", "gdbus", "call", "--session", "--dest", "org.freedesktop.Notifications",
                       "--object-path", "/org/freedesktop/Notifications", "--method", "org.freedesktop.Notifications.Notify",
                       "--", "PocketNT", "0", icon.c_str(), title.c_str(), body.c_str(), "[]", "{}", "5000", static_cast<char*>(nullptr));
                _exit(127);
            }
            if (pid > 0) waitpid(pid, nullptr, 0);
        }).detach();
    }

    // Whether the computer would start something of the file's own when it opens it. A program in Windows can ask for any file: such a one
    // is only shown in its folder, and who wants to start it does so there.
    static bool runs(const std::string& path) {
        char real[PATH_MAX];
        struct stat st{};
        if (!realpath(path.c_str(), real) || stat(real, &st) != 0) return true;
        if (S_ISDIR(st.st_mode)) return false;
        if (!S_ISREG(st.st_mode) || (st.st_mode & 0111)) return true;
        std::string name = real;
        const size_t dot = name.find_last_of("./");
        if (dot == name.npos || name[dot] == '/') return true;  // the computer looks into it for what it is
        std::string end = name.substr(dot + 1);
        for (char& c : end) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        static constexpr const char* kShown[] = {"txt", "log", "md", "csv", "pdf", "rtf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "odt", "ods", "odp", "epub",
                                                 "png", "jpg", "jpeg", "gif", "bmp", "webp", "tif", "tiff", "heic", "avif", "svg", "ico", "mp3", "wav", "flac", "ogg",
                                                 "opus", "m4a", "aac", "wma", "mp4", "mkv", "webm", "mov", "avi", "wmv", "m4v", "zip", "7z", "rar", "tar", "gz", "xz", "iso"};
        return std::none_of(std::begin(kShown), std::end(kShown), [&](const char* k) { return end == k; });
    }
    static std::string file_uri(const std::string& path) {
        std::string out = "file://";
        static const char kHex[] = "0123456789ABCDEF";
        for (unsigned char c : path) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' || c == '/')
                out += static_cast<char>(c);
            else out += '%', out += kHex[c >> 4], out += kHex[c & 15];
        }
        return out;
    }
    static void reveal_path(const std::string& path) {
        const std::string uri = file_uri(path);
        const size_t slash = path.rfind('/');
        const std::string parent = slash != path.npos && slash > 0 ? path.substr(0, slash) : "/";
        std::thread([uri, parent] {
            const std::string arg = "['" + uri + "']";
            const pid_t pid = fork();
            if (pid == 0) {
                const int devnull = ::open("/dev/null", O_WRONLY);
                if (devnull >= 0) dup2(devnull, 1), dup2(devnull, 2), close(devnull);
                execlp("gdbus", "gdbus", "call", "--session", "--dest", "org.freedesktop.FileManager1",
                       "--object-path", "/org/freedesktop/FileManager1", "--method", "org.freedesktop.FileManager1.ShowItems",
                       arg.c_str(), "", static_cast<char*>(nullptr));
                _exit(127);
            }
            int status = 0;
            if (pid < 0 || waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
                SDL_OpenURL(file_uri(parent).c_str());
        }).detach();
    }

    // ---- the clipboard ----

    void give_clipboard() {
        if (!there) return;
        if (SDL_HasClipboardText()) {
            char* t = SDL_GetClipboardText();
            const std::string s = t ? t : "";
            SDL_free(t);
            if (s.empty() || s == clip || s.size() > 1 << 20) return;
            clip = s;
            std::string line = "p ";
            for (size_t i = 0; i < s.size(); ++i) {
                if (s[i] == '\\') line += "\\\\";
                else if (s[i] == '\n') line += "\\n";
                else if (s[i] != '\r') line += s[i];
                else if (i + 1 >= s.size() || s[i + 1] != '\n') line += "\\n";
            }
            return send(line);
        }
        size_t n = 0;
        void* png = SDL_HasClipboardData("image/png") ? SDL_GetClipboardData("image/png", &n) : nullptr;
        if (!png) return;
        const std::string mark = "png " + std::to_string(n) + " " + std::to_string(SDL_murmur3_32(png, n, 0));
        SDL_Surface* s = mark == clip ? nullptr : SDL_LoadPNG_IO(SDL_IOFromConstMem(png, n), true);
        SDL_free(png);
        clip = mark;
        if (!s) return;
        SDL_Surface* v = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ARGB8888);
        SDL_DestroySurface(s);
        if (v && static_cast<Sint64>(v->w) * v->h <= 4 << 20) {
            const Uint32 head[10] = {40, static_cast<Uint32>(v->w), static_cast<Uint32>(v->h), 1 | 32 << 16, 0, static_cast<Uint32>(v->w * v->h * 4)};
            std::string line = "I ";
            const auto add = [&](const void* p, size_t k) {
                for (size_t i = 0; i < k; ++i) for (int d : {4, 0}) line += "0123456789abcdef"[static_cast<const Uint8*>(p)[i] >> d & 15];
            };
            line.reserve(100 + static_cast<size_t>(v->w) * static_cast<size_t>(v->h) * 8);
            add(head, sizeof head);
            for (int row = v->h - 1; row >= 0; --row) add(static_cast<Uint8*>(v->pixels) + row * v->pitch, static_cast<size_t>(v->w) * 4);
            send(line);
        }
        SDL_DestroySurface(v);
    }
    // A picture as Windows has it there, a DIB, in hexadecimal. With 14 bytes in front it is a BMP file.
    void take_picture(const std::string& s) {
        const size_t n = (s.size() - 2) / 2;
        if (n < 40) return;
        std::vector<Uint8> d(14 + n);
        const auto digit = [](char c) { return static_cast<Uint8>(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); };
        for (size_t i = 0; i < n; ++i) d[14 + i] = static_cast<Uint8>(digit(s[2 + 2 * i]) << 4 | digit(s[3 + 2 * i]));
        Uint32 header, compression;
        std::memcpy(&header, &d[14], 4), std::memcpy(&compression, &d[30], 4);
        const Uint32 size = static_cast<Uint32>(d.size()), start = 14 + header + (header == 40 && compression == 3 ? 12 : 0);
        d[0] = 'B', d[1] = 'M', std::memcpy(&d[2], &size, 4), std::memcpy(&d[10], &start, 4);
        SDL_Surface* v = SDL_LoadBMP_IO(SDL_IOFromConstMem(d.data(), d.size()), true);
        SDL_IOStream* out = SDL_IOFromDynamicMem();
        if (v && out && SDL_SavePNG_IO(v, out, false)) {
            struct Kept { std::vector<Uint8> png; };
            auto* k = new Kept;
            k->png.resize(static_cast<size_t>(SDL_TellIO(out)));
            SDL_SeekIO(out, 0, SDL_IO_SEEK_SET), SDL_ReadIO(out, k->png.data(), k->png.size());
            clip = "png " + std::to_string(k->png.size()) + " " + std::to_string(SDL_murmur3_32(k->png.data(), k->png.size(), 0));
            const char* type = "image/png";
            SDL_SetClipboardData([](void* p, const char*, size_t* size) -> const void* { auto* q = static_cast<Kept*>(p); return *size = q->png.size(), q->png.data(); },
                [](void* p) { delete static_cast<Kept*>(p); }, k, &type, 1);
        }
        if (out) SDL_CloseIO(out);
        SDL_DestroySurface(v);
    }

    // ---- mouse and keys ----

    void mouse(double dx = 0, double dy = 0) {
        if (!held) return send("m %d %d %d", x, y, buttons);
        moved[0] += dx * by, moved[1] += dy * by;
        const int ix = static_cast<int>(moved[0]), iy = static_cast<int>(moved[1]);
        moved[0] -= ix, moved[1] -= iy;
        send("m %d %d %d %d %d", x, y, buttons, ix, iy);
    }
    void at(float px, float py) {
        if (!held) x = static_cast<int>(static_cast<double>(px) * by), y = static_cast<int>(static_cast<double>(py) * by);
    }
    void press(int key, bool now) { send("k %d %d", key, now); }
    void type(const std::string& s) {
        for (size_t at = 0; at < s.size();) {
            const size_t end = std::min(s.find('\n', at), s.size());
            if (end > at) send("t " + s.substr(at, end - at));
            if (end < s.size()) press(0x0D, true), press(0x0D, false);
            at = end + 1;
        }
    }
    void full_screen() { SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)); }
    void key(const SDL_KeyboardEvent& e) {
        const bool plain = !(e.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI | SDL_KMOD_LALT));
        // Full screen, where all keys are for Windows, also those that the system has for itself.
        if (e.down && e.scancode == SDL_SCANCODE_RETURN && e.mod & SDL_KMOD_CTRL && e.mod & SDL_KMOD_ALT) {
            if (!e.repeat) full_screen();
            return;
        }
        if (e.key == SDLK_MODE || e.key == SDLK_LEVEL5_SHIFT) return;  // AltGr: what it makes of a key comes as text
        int& k = down[e.scancode];
        if (!e.down) {
            if (k) press(k, false);
            k = 0;
            return;
        }
        if (!k) k = key_of(e.scancode);
        if (!k) return;
        if (!plain || !types(k)) return press(k, true);
        // With the character that the layout has there. A key that has none, or a dead one, comes as text later.
        const SDL_Keycode c = SDL_GetKeyFromScancode(e.scancode, e.mod, false);
        if (e.mod & SDL_KMOD_MODE || c < 32 || c > 0xFFFF || c == 127) {
            k = 0;
            return;
        }
        expected = c;
        send("k %d 1 %d", k, static_cast<int>(c));
    }
    void letters(const char* s) {
        const char* p = s;
        const Uint32 c = SDL_StepUTF8(&p, nullptr);
        const bool same = expected && c == expected && !*p;
        expected = 0;
        if (!same) type(s);
    }
    void let_go() {
        for (int& k : down) if (k) press(k, false), k = 0;
        hold(false);
        if (buttons) buttons = 0, mouse();
        marked.clear(), dirty = true;
    }

    // ---- game controllers ----

    void pad(int i) {
        SDL_Gamepad* g = pads[i];
        static const struct { SDL_GamepadButton b; int bit; } kButtons[] = {{SDL_GAMEPAD_BUTTON_DPAD_UP, 1}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, 2}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, 4},
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 8}, {SDL_GAMEPAD_BUTTON_START, 0x10}, {SDL_GAMEPAD_BUTTON_BACK, 0x20}, {SDL_GAMEPAD_BUTTON_LEFT_STICK, 0x40},
            {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 0x80}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0x100}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0x200}, {SDL_GAMEPAD_BUTTON_GUIDE, 0x400},
            {SDL_GAMEPAD_BUTTON_SOUTH, 0x1000}, {SDL_GAMEPAD_BUTTON_EAST, 0x2000}, {SDL_GAMEPAD_BUTTON_WEST, 0x4000}, {SDL_GAMEPAD_BUTTON_NORTH, 0x8000}};
        int b = 0;
        for (auto& k : kButtons) if (SDL_GetGamepadButton(g, k.b)) b |= k.bit;
        const auto axis = [&](SDL_GamepadAxis a) { return static_cast<int>(SDL_GetGamepadAxis(g, a)); };
        const auto up = [&](SDL_GamepadAxis a) { return std::min(32767, -axis(a)); };
        send("j %d %d %d %d %d %d %d %d", i, b, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >> 7, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >> 7, axis(SDL_GAMEPAD_AXIS_LEFTX),
            up(SDL_GAMEPAD_AXIS_LEFTY), axis(SDL_GAMEPAD_AXIS_RIGHTX), up(SDL_GAMEPAD_AXIS_RIGHTY));
    }
    void pad_event(const SDL_Event& e) {
        const SDL_JoystickID id = e.gdevice.which;  // at the same place in all of them
        if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
            for (int i = 0; i < 4; ++i)
                if (!pads[i]) {
                    if ((pads[i] = SDL_OpenGamepad(id))) pad(i);
                    return;
                }
            return;
        }
        for (int i = 0; i < 4; ++i) {
            if (!pads[i] || SDL_GetGamepadID(pads[i]) != id) continue;
            if (e.type != SDL_EVENT_GAMEPAD_REMOVED) return pad(i);
            SDL_CloseGamepad(pads[i]), pads[i] = nullptr;
            send("j %d", i);
        }
    }

    // ---- events ----

    void take(const SDL_Event& e) {
        if (answered(e)) return;
        switch (e.type) {
            case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: if (e.type == SDL_EVENT_QUIT && SDL_HasEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED)) break; close_window(); break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                // While the user pulls at the window, Windows follows ten times a second, as each size has programs lay themselves out anew.
                if (!resize_at) resize_at = SDL_GetTicks() + 100;
                dirty = true;
                break;
            case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_WINDOW_OCCLUDED: case SDL_EVENT_WINDOW_HIDDEN: if (!test) see(false); break;
            case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_SHOWN: if (!test) see(true); dirty = true; break;
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: SDL_SetWindowKeyboardGrab(window, true); break;
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: SDL_SetWindowKeyboardGrab(window, false); break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: focused = true, give_clipboard(), send(std::string("f")); break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: focused = false, let_go(); break;
            case SDL_EVENT_CLIPBOARD_UPDATE: if (!e.clipboard.owner && focused) give_clipboard(); break;
            case SDL_EVENT_MOUSE_MOTION: at(e.motion.x, e.motion.y), mouse(static_cast<double>(e.motion.xrel), static_cast<double>(e.motion.yrel)); break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: {
                const int b = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_RIGHT ? 2 : e.button.button == SDL_BUTTON_MIDDLE ? 4 : 0;
                buttons = e.button.down ? buttons | b : buttons & ~b;
                if (b) at(e.button.x, e.button.y), mouse();
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL: {
                const double add[2] = {static_cast<double>(e.wheel.y) * 120, static_cast<double>(e.wheel.x) * 120};
                for (int i = 0; i < 2; ++i) {
                    wheel[i] += add[i];
                    const int d = static_cast<int>(wheel[i]);
                    if (d) wheel[i] -= d, send("%c %d", "wh"[i], d);
                }
                break;
            }
            case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: key(e.key); break;
            case SDL_EVENT_TEXT_INPUT: marked.clear(), dirty = true, letters(e.text.text); break;
            case SDL_EVENT_TEXT_EDITING: marked = e.edit.text ? e.edit.text : "", dirty = true; break;
            case SDL_EVENT_DROP_FILE: if (e.drop.data) open(e.drop.data); break;
            case SDL_EVENT_GAMEPAD_ADDED: case SDL_EVENT_GAMEPAD_REMOVED: case SDL_EVENT_GAMEPAD_AXIS_MOTION: case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP:
                pad_event(e);
                break;
            case SDL_EVENT_RENDER_TARGETS_RESET: case SDL_EVENT_RENDER_DEVICE_RESET: if (picture.memory) changed({0, 0, picture.w, picture.h}); break;
            default:
                if (e.type != g_event) break;
                if (!session || e.user.windowID != static_cast<Uint32>(session->number)) {  // of the one before
                    if (e.user.code == kFrame) munmap(static_cast<Picture*>(e.user.data1)->memory, static_cast<Picture*>(e.user.data1)->size), delete static_cast<Picture*>(e.user.data1);
                    else if (e.user.code == kLine) delete static_cast<std::string*>(e.user.data1);
                } else if (e.user.code == kLine) {
                    const std::unique_ptr<std::string> s(static_cast<std::string*>(e.user.data1));
                    says(*s);
                } else if (e.user.code == kFrame) {
                    const std::unique_ptr<Picture> p(static_cast<Picture*>(e.user.data1));
                    frame(*p);
                } else {
                    session->end();
                    if (again) begin();
                    else if (ended || asked) leaving = true;
                    else fail("Windows has ended. " + log + " has the kernel's log.");
                }
        }
    }

    void draw() {
        dirty = false;
        SDL_SetRenderDrawColor(to, 0, 0, 0, 255), SDL_RenderClear(to);
        int pw = 0, ph = 0;
        SDL_GetRenderOutputSize(to, &pw, &ph);
        const float k = scale();
        if (texture) {
            // Until Windows has the new size, the picture stays where it is, without being stretched.
            const float f = static_cast<float>(1 / fit());
            const SDL_FRect r{0, 0, static_cast<float>(picture.w) * f, static_cast<float>(picture.h) * f};
            SDL_RenderTexture(to, texture, nullptr, &r);
        }
        if (!wait.empty()) {
            const float size = 20 * k, wide = text::draw(nullptr, 0, 0, size, {}, wait);
            text::draw(to, (static_cast<float>(pw) - wide) / 2, static_cast<float>(ph) / 2 - size, size, {255, 255, 255, 255}, wait);
        }
        if (!marked.empty()) {
            const float f = static_cast<float>(1 / fit()), size = std::clamp(static_cast<float>(caret.h) * f * 0.85f, 14 * k, 48 * k), wide = text::draw(nullptr, 0, 0, size, {}, marked);
            const SDL_FRect r{std::max(0.0f, std::min(static_cast<float>(caret.x) * f, static_cast<float>(pw) - wide)), std::min(static_cast<float>(caret.y) * f, static_cast<float>(ph) - size), wide + 2 * k, size * 1.25f};
            SDL_SetRenderDrawColor(to, 255, 255, 255, 255), SDL_RenderFillRect(to, &r);
            text::draw(to, r.x, r.y, size, {20, 20, 20, 255}, marked);
            const SDL_FRect under{r.x, r.y + r.h - 2 * k, r.w, k};
            SDL_SetRenderDrawColor(to, 20, 20, 20, 255), SDL_RenderFillRect(to, &under);
        }
        if (asking) {
            const float w = static_cast<float>(pw), h = static_cast<float>(ph), x0 = (w - kAskWide * k) / 2, y0 = (h - kAskHigh * k) / 2;
            const auto fill = [&](const SDL_FRect& r, Uint8 red, Uint8 green, Uint8 blue, Uint8 a = 255) { SDL_SetRenderDrawColor(to, red, green, blue, a), SDL_RenderFillRect(to, &r); };
            SDL_SetRenderDrawBlendMode(to, SDL_BLENDMODE_BLEND);
            fill({0, 0, w, h}, 0, 0, 0, 90), fill({x0, y0, kAskWide * k, kAskHigh * k}, 250, 251, 253);
            text::draw(to, x0 + 24 * k, y0 + 18 * k, 20 * k, {32, 40, 52, 255}, "Turn off Windows at once?");
            text::draw(to, x0 + 24 * k, y0 + 54 * k, 14 * k, {96, 106, 122, 255}, "What is not saved in its programs is lost. If one of them asks whether");
            text::draw(to, x0 + 24 * k, y0 + 74 * k, 14 * k, {96, 106, 122, 255}, "to save something, answer it instead, and Windows shuts down.");
            for (int i : {0, 1}) {
                const SDL_FRect r = answer(i, k, w, h);
                const char* const name = i ? "Turn Off" : "Cancel";
                i ? fill(r, 226, 232, 240) : fill(r, 20, 120, 220);
                text::draw(to, r.x + (r.w - text::draw(nullptr, 0, 0, 15 * k, {}, name)) / 2, r.y + 7 * k, 15 * k, i ? SDL_Color{32, 40, 52, 255} : SDL_Color{255, 255, 255, 255}, name);
            }
        }
        SDL_RenderPresent(to);
    }

    // ---- tests (scripts/test_linux_app.sh): POCKETNT_APP_TEST=1, and one command in each line of the input ----

    void test_line(const std::string& line) {
        const size_t space = line.find(' ');
        const std::string verb = line.substr(0, space), rest = space == line.npos ? "" : line.substr(space + 1);
        int a = 0, b = 0, c = 0;
        std::sscanf(rest.c_str(), "%d %d %d", &a, &b, &c);
        if (verb == "send") send(rest);
        else if (verb == "run") {
            Lines p;
            for (size_t at = 0; at <= rest.size();) {
                const size_t end = std::min(rest.find('|', at), rest.size());
                p.push_back(rest.substr(at, end - at)), at = end + 1;
            }
            run(p);
        } else if (verb == "save") {
            SDL_Surface* s = picture.memory ? SDL_CreateSurfaceFrom(picture.w, picture.h, SDL_PIXELFORMAT_XRGB8888, picture.memory + picture.start, picture.stride) : nullptr;
            std::printf("save %s %d %d\n", s && SDL_SavePNG(s, rest.c_str()) ? "ok" : "failed", picture.w, picture.h);
            SDL_DestroySurface(s);
        } else if (verb == "window") {  // what the window itself shows
            draw();
            SDL_Surface* s = SDL_RenderReadPixels(to, nullptr);
            std::printf("window %s\n", s && SDL_SavePNG(s, rest.c_str()) ? "ok" : "failed");
            SDL_DestroySurface(s);
        } else if (verb == "size") SDL_SetWindowSize(window, a, b);
        else if (verb == "seen") see(a != 0);
        else if (verb == "front") give_clipboard(), send(std::string("f"));
        else if (verb == "copy") {
            std::string s = rest;
            std::replace(s.begin(), s.end(), '|', '\n');
            SDL_SetClipboardText(s.c_str());
        } else if (verb == "paste") {
            char* t = SDL_GetClipboardText();
            std::string s = t ? t : "";
            SDL_free(t), std::replace(s.begin(), s.end(), '\n', '|');
            std::printf("clipboard %s\n", s.c_str());
        } else if (verb == "quit") close_window();
        else if (verb == "text") letters(rest.c_str());
        else if (verb == "mark") marked = rest, dirty = true;
        else if (verb == "key") {  // scancode, modifiers
            SDL_KeyboardEvent e{};
            e.scancode = static_cast<SDL_Scancode>(a), e.mod = static_cast<SDL_Keymod>(b), e.key = SDL_GetKeyFromScancode(e.scancode, e.mod, true);
            const int with = b & SDL_KMOD_CTRL ? kControl : b & SDL_KMOD_SHIFT ? kShift : b & SDL_KMOD_ALT ? kAlt : 0;
            if (with) press(with, true);
            for (bool now : {true, false}) e.down = now, key(e);
            if (with) press(with, false);
        } else if (verb == "click") {
            x = a, y = b, mouse(), buttons = 1, mouse(), buttons = 0, mouse();
        } else std::printf("? %s\n", line.c_str());
        std::fflush(stdout);
    }
};

// ---- one window for each Windows ----

// Whoever starts this again gives the files to the one that runs.
int only_one(const std::string& root, const Lines& files, bool& given) {
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    const std::string name = "pocketnt.window." + std::to_string(getuid()) + "." + std::to_string(std::hash<std::string>{}(root));
    name.copy(a.sun_path + 1, sizeof a.sun_path - 2);
    const auto length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    given = false;
    if (bind(fd, reinterpret_cast<sockaddr*>(&a), length) == 0 && listen(fd, 8) == 0) return fd;
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), length) == 0) {
        std::string s;
        for (auto& f : files) s += f + "\n";
        if (s.empty()) s = "\n";
        given = write(fd, s.data(), s.size()) == static_cast<ssize_t>(s.size());
    }
    close(fd);
    return -1;
}

// An entry in the menu of the desktop, for this user.
int menu(const std::string& home, bool add) {
    const char *data = std::getenv("XDG_DATA_HOME"), *user = std::getenv("HOME");
    const std::string folder = (data && *data ? data : std::string(user ? user : "") + "/.local/share") + "/applications";
    const std::string path = folder + "/com.pocketnt.linux.desktop";
    if (!add) return unlink(path.c_str()) == 0 || errno == ENOENT ? 0 : (std::perror(path.c_str()), 1);
    for (size_t at = 1; at != std::string::npos; at = folder.find('/', at + 1)) mkdir(folder.substr(0, at).c_str(), 0755);
    mkdir(folder.c_str(), 0755);
    std::ofstream f(path);
    std::string quoted;
    for (char c : home) quoted += std::strchr("\"`$\\", c) ? std::string("\\\\") + c : std::string(1, c);
    f << "[Desktop Entry]\nType=Application\nName=PocketNT\nComment=Programs of Windows\nExec=\"" << quoted << "/pocketnt-desktop\" %F\nIcon=" << home
      << "/pocketnt.png\nCategories=System;Emulator;\nMimeType=application/x-ms-dos-executable;application/vnd.microsoft.portable-executable;application/x-msi;\nStartupWMClass=com.pocketnt.linux\n";
    if (!f.flush()) return std::perror(path.c_str()), 1;
    std::printf("PocketNT is in the menu now (%s).\n", path.c_str());
    return 0;
}

std::string state_folder() {
    const char* state = std::getenv("XDG_STATE_HOME");
    std::string s = state && *state ? state : std::string(std::getenv("HOME") ? std::getenv("HOME") : "/tmp") + "/.local/state";
    for (const char* part : {"", "/pocketnt"}) mkdir((s += part).c_str(), 0700);
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    // The kernel starts the sound of a session under this name, which is a link to this program.
    if (std::string(argv[0]).ends_with("pntsound")) return sound_main();
    App app;
    char self[4096];
    const ssize_t n = readlink("/proc/self/exe", self, sizeof self);
    app.home = std::string(self, n > 0 ? static_cast<size_t>(n) : 0);
    app.home.resize(app.home.rfind('/'));
    const char* chosen = std::getenv("POCKETNT_ROOT");
    app.root = chosen && *chosen ? chosen : app.home + "/rootfs";
    Lines files;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--root" && i + 1 < argc) app.root = argv[++i];
        else if (a == "--menu") return menu(app.home, true);
        else if (a == "--no-menu") return menu(app.home, false);
        else if (a == "--updates" || a == "--no-updates") return updates::turn(state_folder(), a == "--updates"), 0;
        else if (a == "--version") return std::printf("PocketNT %s\n", updates::mine().c_str()), 0;
        else if (a.starts_with("-")) {
            std::printf("usage: pocketnt-desktop [--root DIR] [FILE...]\n  FILE         a program or a document to open in Windows\n"
                        "  --root DIR   the Windows to use (default: POCKETNT_ROOT, or rootfs beside this program)\n"
                        "  --menu       adds PocketNT to the menu of your desktop, --no-menu removes it\n"
                        "  --no-updates does not ask GitHub once a day for a new version, --updates does again\n"
                        "  --version    says which one this is\n");
            return a == "-h" || a == "--help" ? 0 : 2;
        } else if (char* full = realpath(a.c_str(), nullptr)) files.push_back(full), std::free(full);
        else return std::perror(a.c_str()), 1;
    }
    if (app.root[0] != '/')
        if (char* here = getcwd(nullptr, 0)) app.root = std::string(here) + "/" + app.root, std::free(here);
    signal(SIGPIPE, SIG_IGN);
    // Desktop launchers often start with a soft limit of 1024 descriptors; raise it so pocketnt and the Windows
    // programs it runs do not hit EMFILE while loading DLLs or databases.
    rlimit nofile{};
    if (getrlimit(RLIMIT_NOFILE, &nofile) == 0 && nofile.rlim_cur < nofile.rlim_max) {
        const rlim_t want = std::min<rlim_t>(nofile.rlim_max, 65536);
        if (want > nofile.rlim_cur) nofile.rlim_cur = want, setrlimit(RLIMIT_NOFILE, &nofile);
    }
    bool given;
    const int door = only_one(app.root, files, given);
    if (given) return 0;

    SDL_SetAppMetadata("PocketNT", nullptr, "com.pocketnt.linux");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) return std::fprintf(stderr, "pocketnt-desktop: there is no screen: %s\n", SDL_GetError()), 1;
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    const std::string state = state_folder();
    app.log = state + "/kernel.log";
    g_event = SDL_RegisterEvents(2);

    SDL_Rect room{0, 0, 1280, 800};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &room);
    app.window = SDL_CreateWindow("PocketNT", std::min(1280, room.w * 9 / 10), std::min(800, room.h * 9 / 10), SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    app.to = app.window ? SDL_CreateRenderer(app.window, nullptr) : nullptr;
    if (!app.to) return app.fail(std::string("The window cannot be made: ") + SDL_GetError()), 1;
    SDL_SetWindowMinimumSize(app.window, 640, 400);
    SDL_SetRenderVSync(app.to, 1);
    SDL_Surface* icon = SDL_LoadPNG((app.home + "/pocketnt.png").c_str());
    if (icon) SDL_SetWindowIcon(app.window, icon);
    SDL_Tray* tray = nullptr;
    SDL_TrayEntry* tray_toggle = nullptr;
    if (!app.test && (tray = SDL_CreateTray(icon, "PocketNT"))) {
        if (SDL_TrayMenu* tm = SDL_CreateTrayMenu(tray)) {
            const auto push = [](void* p, SDL_TrayEntry*) {
                SDL_Event e{};
                e.type = g_event + 1, e.user.code = static_cast<Sint32>(reinterpret_cast<intptr_t>(p));
                SDL_PushEvent(&e);
            };
            if ((tray_toggle = SDL_InsertTrayEntryAt(tm, -1, "Hide", SDL_TRAYENTRY_BUTTON))) SDL_SetTrayEntryCallback(tray_toggle, push, reinterpret_cast<void*>(3));
            if (SDL_TrayEntry* f = SDL_InsertTrayEntryAt(tm, -1, "Full screen (Ctrl+Alt+Enter)", SDL_TRAYENTRY_BUTTON)) SDL_SetTrayEntryCallback(f, push, reinterpret_cast<void*>(6));
            SDL_InsertTrayEntryAt(tm, -1, nullptr, SDL_TRAYENTRY_BUTTON);
            if (SDL_TrayEntry* q = SDL_InsertTrayEntryAt(tm, -1, "Quit", SDL_TRAYENTRY_BUTTON)) SDL_SetTrayEntryCallback(q, push, reinterpret_cast<void*>(4));
        }
    }
    if (icon) SDL_DestroySurface(icon);
    app.focused = SDL_GetWindowFlags(app.window) & SDL_WINDOW_INPUT_FOCUS;

    struct stat st{};
    if (stat(app.root.c_str(), &st) != 0 && !setup::install(app.window, app.to, app.home, app.root)) return SDL_Quit(), app.test ? 1 : 0;
    if (!setup::update(app.home, app.root)) return app.fail("The Windows that is installed did not get the drivers of this version."), 1;
    for (auto& f : files) app.open(f);
    if (door >= 0) std::thread([door] {
        for (int c; (c = accept4(door, nullptr, nullptr, SOCK_CLOEXEC)) >= 0; close(c)) {
            std::string s;
            char b[4096];
            for (ssize_t k; (k = read(c, b, sizeof b)) > 0;) s.append(b, static_cast<size_t>(k));
            SDL_Event e{};
            e.type = g_event + 1, e.user.code = 0, e.user.data1 = new std::string(s);
            SDL_PushEvent(&e);
        }
    }).detach();
    if (app.test) std::thread([] {
        char* line = nullptr;
        size_t size = 0;
        for (ssize_t k; (k = getline(&line, &size, stdin)) > 0;) {
            SDL_Event e{};
            e.type = g_event + 1, e.user.code = 1, e.user.data1 = new std::string(line, static_cast<size_t>(k - (line[k - 1] == '\n')));
            SDL_PushEvent(&e);
        }
    }).detach();
    if (!app.test) tray::start([](uint64_t hwnd, uint32_t id, int action) {
        SDL_Event e{};
        e.type = g_event + 1, e.user.code = 5;
        e.user.data1 = new std::string("T " + std::to_string(hwnd) + " " + std::to_string(id) + " " + std::to_string(action));
        SDL_PushEvent(&e);
    });
    SDL_StartTextInput(app.window);
    app.begin();
    if (!app.test || std::getenv("POCKETNT_PRETEND_LATEST")) updates::look(state, [](const std::string& version) {
        SDL_Event e{};
        e.type = g_event + 1, e.user.code = 2, e.user.data1 = new std::string(version);
        SDL_PushEvent(&e);
    });
    while (!app.leaving) {
        SDL_Event e;
        const int most = app.resize_at ? std::max<int>(1, static_cast<int>(app.resize_at) - static_cast<int>(SDL_GetTicks())) : 1000;
        if (!app.dirty && !SDL_WaitEventTimeout(nullptr, most)) { /* the time has come */ }
        while (!app.leaving && SDL_PollEvent(&e)) {
            if (e.type != g_event + 1) {
                app.take(e);
                continue;
            }
            const std::unique_ptr<std::string> s(static_cast<std::string*>(e.user.data1));
            if (e.user.code == 2) {
                if (app.test) std::printf("new version %s\n", s->c_str()), std::fflush(stdout);
                else updates::offer(app.window, state, *s);
                continue;
            }
            if (e.user.code == 5) {  // the icon of a program in the tray
                SDL_ShowWindow(app.window), SDL_RaiseWindow(app.window);
                if (tray_toggle) SDL_SetTrayEntryLabel(tray_toggle, "Hide");
                app.send(*s);
                continue;
            }
            if (e.user.code == 1) {
                app.test_line(*s);
                continue;
            }
            if (e.user.code == 3) {
                if (SDL_GetWindowFlags(app.window) & SDL_WINDOW_HIDDEN) {
                    SDL_ShowWindow(app.window), SDL_RaiseWindow(app.window);
                    if (tray_toggle) SDL_SetTrayEntryLabel(tray_toggle, "Hide");
                } else {
                    SDL_HideWindow(app.window);
                    if (tray_toggle) SDL_SetTrayEntryLabel(tray_toggle, "Show");
                }
                continue;
            }
            if (e.user.code == 6) {
                SDL_ShowWindow(app.window), SDL_RaiseWindow(app.window);
                if (tray_toggle) SDL_SetTrayEntryLabel(tray_toggle, "Hide");
                app.full_screen();
                continue;
            }
            if (e.user.code == 4) {
                if (SDL_GetWindowFlags(app.window) & SDL_WINDOW_HIDDEN) SDL_ShowWindow(app.window), SDL_RaiseWindow(app.window);
                app.close_window();
                continue;
            }
            for (size_t at = 0; at < s->size();) {
                const size_t end = std::min(s->find('\n', at), s->size());
                if (end > at) app.open(s->substr(at, end - at));
                at = end + 1;
            }
            SDL_ShowWindow(app.window), SDL_RaiseWindow(app.window);
            if (tray_toggle) SDL_SetTrayEntryLabel(tray_toggle, "Hide");
        }
        if (app.resize_at && SDL_GetTicks() >= app.resize_at) app.resize_at = 0, app.send(app.size());
        if (app.dirty && !app.leaving) app.draw();
    }
    if (app.session) app.session->end();
    if (tray) SDL_DestroyTray(tray);
    tray::stop();
    SDL_Quit();
    return 0;
}
