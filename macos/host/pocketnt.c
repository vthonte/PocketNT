// pocketnt on a Mac with an Apple chip (docs/macos.md). Windows needs a Linux, which runs here in a small virtual machine
// of its own (machine.c). This program has the machine run the kernel of PocketNT and passes on input, output, signals and
// the exit code, as if it ran here. The first one starts the machine, and all others use the same: a disk can belong to one
// Linux only. It turns itself off when nobody has used it for a while.
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "client.h"

// ---- the program there ----

static int g_host = -1;
static pthread_mutex_t g_sending = PTHREAD_MUTEX_INITIALIZER;

static void send_frame(uint32_t type, const void* p, size_t n) {
    const struct pnt_frame f = {type, (uint32_t)n};
    pthread_mutex_lock(&g_sending);
    if (write_all(g_host, &f, sizeof f) && n) write_all(g_host, p, n);
    pthread_mutex_unlock(&g_sending);
}

static struct termios g_saved;
static volatile sig_atomic_t g_raw;

static void restore_terminal(void) {
    if (g_raw) tcsetattr(0, TCSANOW, &g_saved);
    g_raw = 0;
}

static void make_raw(void) {
    struct termios t = g_saved;
    cfmakeraw(&t);
    if (tcsetattr(0, TCSANOW, &t) == 0) g_raw = 1;
}

// What came from the machine is taken from it at once, always, and written by a thread of its own: a reader here that
// waits must not make the other programs there wait. The machine sends no more than PNT_WINDOW ahead.
struct piece {
    struct piece* next;
    int fd;
    uint32_t size;
    char data[];
};
static struct piece *g_first, **g_last = &g_first;
static pthread_mutex_t g_pieces = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_changed = PTHREAD_COND_INITIALIZER;
static bool g_no_more;

static void* write_pieces(void* unused) {
    bool gone[3] = {false, false, false};
    for (;;) {
        pthread_mutex_lock(&g_pieces);
        while (!g_first && !g_no_more) pthread_cond_wait(&g_changed, &g_pieces);
        struct piece* p = g_first;
        if (p && !(g_first = p->next)) g_last = &g_first;
        pthread_mutex_unlock(&g_pieces);
        if (!p) return NULL;
        // Nobody reads it any more: what would end a program here ends the one there.
        if (!gone[p->fd] && !write_all(p->fd, p->data, p->size)) {
            gone[p->fd] = true;
            const uint32_t s = SIGTERM;
            if (errno == EPIPE) send_frame(PNT_SIGNAL, &s, sizeof s);
        }
        send_frame(PNT_TAKEN, &p->size, sizeof p->size);
        free(p);
    }
}

static int g_signals[2];  // a byte for each signal; 0: the program has taken input
static void on_signal(int s) {
    const int e = errno;
    const char c = (char)s;
    (void)!write(g_signals[1], &c, 1);
    errno = e;
}

static struct pnt_size terminal_size(void) {
    struct winsize w = {0};
    for (int i = 0; i < 3 && !w.ws_col; i++) ioctl(i, TIOCGWINSZ, &w);
    return (struct pnt_size){w.ws_row, w.ws_col};
}

static bool g_terminal[3];
static _Atomic size_t g_on_way;  // input that the program has not taken yet

// Input, signals and the time, for the machine. The other direction has a thread of its own: were it to wait here, both
// sides could wait for each other.
static void* send_all(void* unused) {
    static char buffer[64 << 10];
    bool reading = true;
    int64_t difference = (int64_t)(now() - awake());
    for (;;) {
        struct pollfd p[2] = {{g_signals[0], POLLIN, 0}, {reading && g_on_way < PNT_WINDOW ? 0 : -1, POLLIN, 0}};
        poll(p, 2, 10000);
        // The Mac has slept, or its clock was set: the Linux is told.
        const int64_t is = (int64_t)(now() - awake());
        if (is - difference > 500000 || difference - is > 500000) {
            const uint64_t t = now();
            difference = is;
            send_frame(PNT_TIME, &t, sizeof t);
        }
        for (char c; p[0].revents && read(g_signals[0], &c, 1) == 1;) {
            const uint32_t s = (uint32_t)c;
            if (c == SIGWINCH) {
                const struct pnt_size z = terminal_size();
                send_frame(PNT_SIZE, &z, sizeof z);
            } else if (c == SIGCONT) {
                if (g_terminal[0]) make_raw();
            } else if (c) {
                send_frame(PNT_SIGNAL, &s, sizeof s);
            }
        }
        if (p[1].revents) {
            const ssize_t n = read(0, buffer, sizeof buffer);
            if (n > 0) g_on_way += (size_t)n, send_frame(PNT_INPUT, buffer, (size_t)n);
            else if (n == 0 || (errno != EAGAIN && errno != EINTR)) reading = false, send_frame(PNT_INPUT, NULL, 0);
        }
    }
}

static int run(int count, char** arguments, bool plain) {
    for (int i = 0; i < 3; i++) g_terminal[i] = isatty(i) == 1;
    g_host = start_program(count, arguments, plain ? PLAIN : WINDOWS, g_terminal, terminal_size());
    if (pipe(g_signals) != 0) fail("pipe: %s", strerror(errno));
    for (int i = 0; i < 2; i++) fcntl(g_signals[i], F_SETFL, O_NONBLOCK), fcntl(g_signals[i], F_SETFD, FD_CLOEXEC);
    struct sigaction sa = {.sa_handler = on_signal, .sa_flags = SA_RESTART};
    for (size_t i = 0; i < 6; i++) sigaction((const int[]){SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGWINCH, SIGCONT}[i], &sa, NULL);
    if (g_terminal[0] && tcgetattr(0, &g_saved) == 0) {
        atexit(restore_terminal);
        make_raw();
    }
    const int terminal = g_terminal[1] ? 1 : g_terminal[2] ? 2 : 0;
    pthread_t writer, sender;
    if (pthread_create(&writer, NULL, write_pieces, NULL) != 0 || pthread_create(&sender, NULL, send_all, NULL) != 0) fail("no thread");
    uint32_t word = 0;
    for (struct pnt_frame g; read_all(g_host, &g, sizeof g) && g.size <= PNT_FRAME_MAX;) {
        if (g.type == PNT_OUTPUT || g.type == PNT_ERRORS || g.type == PNT_TERMINAL) {
            struct piece* q = malloc(sizeof *q + g.size);
            if (!q || !read_all(g_host, q->data, g.size)) break;
            q->next = NULL, q->size = g.size, q->fd = g.type == PNT_OUTPUT ? 1 : g.type == PNT_ERRORS ? 2 : terminal;
            pthread_mutex_lock(&g_pieces);
            *g_last = q, g_last = &q->next;
            pthread_cond_signal(&g_changed);
            pthread_mutex_unlock(&g_pieces);
            continue;
        }
        if (g.size != sizeof word || !read_all(g_host, &word, sizeof word)) break;
        if (g.type == PNT_ACCEPTED) {
            g_on_way -= word;
            on_signal(0);
        }
        if (g.type != PNT_ENDED) continue;
        pthread_mutex_lock(&g_pieces);
        g_no_more = true;
        pthread_cond_signal(&g_changed);
        pthread_mutex_unlock(&g_pieces);
        pthread_join(writer, NULL);
        return (int)word;
    }
    restore_terminal();
    fail("the virtual machine has ended. Its log is in %s", g_machine.folder);
}

static void usage(void) {
    fputs("usage: pocketnt [--disk FILE] [options] PROGRAM [ARGS...]\n"
          "       pocketnt [--disk FILE] --stop    turns the virtual machine off, with all that runs in it\n"
          "  --disk FILE    the disk with Windows (default: that of the app this program is in, ~/Library/Application Support/\n"
          "                 PocketNT/windows.img; otherwise windows.img beside it)\n"
          "  --cwd PATH     current directory of Windows (default C:\\Users\\user)\n"
          "  --drive D=DIR  another drive\n"
          "  --log FILE -v  what the kernel does\n"
          "PROGRAM is a path of Windows (C:\\Windows\\System32\\cmd.exe), a name in Windows' PATH (cmd.exe), or a file of the\n"
          "Mac in /Users, /Volumes or /private. Z: is the root directory, with these three.\n"
          "Environment:\n"
          "  POCKETNT_DISK     the disk, when --disk is not given\n"
          "  POCKETNT_IDLE     so many seconds the machine waits for the next program (default 60; 0: for ever)\n"
          "  POCKETNT_CPUS     its processors (default: all)\n"
          "  POCKETNT_MEMORY   its memory in GB (default: a quarter of the Mac's, 2 to 8)\n"
          "The last three count when the machine starts.\n", stderr);
    exit(2);
}

int main(int argc, char** argv) {
    // What the Finder starts may have 256 files open, and the machine has nearly that many before a program runs (#1174).
    struct rlimit files;
    if (getrlimit(RLIMIT_NOFILE, &files) == 0 && files.rlim_cur < 65536) {
        const rlim_t most = files.rlim_max;
        files.rlim_cur = most < 65536 ? most : 65536;
        if (setrlimit(RLIMIT_NOFILE, &files) != 0 && most >= OPEN_MAX) files.rlim_cur = OPEN_MAX, setrlimit(RLIMIT_NOFILE, &files);
    }
    char self[PATH_MAX], home[PATH_MAX];
    uint32_t size = sizeof self;
    if (_NSGetExecutablePath(self, &size) != 0 || !realpath(self, home)) fail("where am I?");
    if (argc == 5 && !strcmp(argv[1], "--machine")) machine_run(home, argv[2], argv[3], atoi(argv[4]));
    *strrchr(home, '/') = 0;

    const char* disk = getenv("POCKETNT_DISK");
    char beside[PATH_MAX + 16];
    // In the app it has the app's Windows: nothing may be written into the app itself.
    const char *inside = strstr(home, ".app/Contents/Resources/pocketnt"), *user = getenv("HOME");
    if (inside && user && *user) snprintf(beside, sizeof beside, "%s/Library/Application Support/PocketNT/windows.img", user);
    else snprintf(beside, sizeof beside, "%s/windows.img", home);
    int i = 1;
    if (argc > 2 && !strcmp(argv[1], "--disk")) disk = argv[2], i = 3;
    if (i >= argc || !strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) usage();
    find_machine(home, disk && *disk ? disk : beside);
    if (!strcmp(argv[i], "--stop")) return stop_machine();
    const bool plain = !strcmp(argv[i], "--linux");  // a program of the Linux, for setup.sh
    if (plain && ++i >= argc) usage();
    return run(argc - i, argv + i, plain);
}
