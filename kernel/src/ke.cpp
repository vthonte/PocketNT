#include "crash.hpp"
#include "ke.hpp"
#include "boot.hpp"

#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <csignal>
#include <cstring>
#include <thread>
#include <unordered_map>

#include "console.hpp"
#include "file.hpp"
#include "log.hpp"
#include "nt/condrv.hpp"
#include "nt/alpc.hpp"
#include "nt/token.hpp"
#include "registry.hpp"
#include "syscall.hpp"
#include "thread.hpp"
#include "vm.hpp"
#include "nt/afd.hpp"

namespace pn::ke {

using namespace win32k;

namespace {

struct Slot {
    std::atomic<u32> seq;    // changed when something this process may wait for did
    std::atomic<u32> mail;   // the same for messages of ports, whose readers look for themselves
    std::atomic<u32> readers;
    i32 host_pid;
    Cell* process;
};

struct State {
    ShmLock lock;
    Slot slots[kMaxProcesses];
    Cell* cells = nullptr;
    smap<sstring, Cell*> names;
    smap<sstring, u32> directories;
    std::atomic<u64> boot{0};
};

State& state() { return shared_state<State>(SLOT_KE); }

int g_slot = -1;
bool g_detached = false;  // this process has given its slot back: it may not touch the cells any longer
// This process's proxies. Guarded by the lock.
std::unordered_map<Cell*, std::weak_ptr<Object>>& proxies() {
    static auto* m = new std::unordered_map<Cell*, std::weak_ptr<Object>>;
    return *m;
}

long futex(std::atomic<u32>* w, int op, u32 val) {
    return syscall(SYS_futex, reinterpret_cast<u32*>(w), op, val, nullptr, nullptr, 0);
}

Cell* new_cell(ObjType t) {
    State& s = state();
    Cell* c = shm_new<Cell>();
    c->type = t;
    c->next = s.cells;
    if (s.cells) s.cells->prev = c;
    s.cells = c;
    return c;
}

// The process has ended: its jobs hear of it.
void leave_jobs(Cell* process) {
    Job* first = process->job;
    process->job = nullptr;
    for (Job* j = first; j; j = j->parent) {
        add_usage(j->used, process->used);
        if (j->active) --j->active;
        post(j, JOB_MSG_EXIT_PROCESS, process->pid);
        if (!j->active) post(j, JOB_MSG_ACTIVE_PROCESS_ZERO, 0);
    }
    if (first) unref(first);
}

void drop(Cell* c, u64 bits) {
    c->holders &= ~bits;
    if (c->holders || c->in_flight.load()) return;
    State& s = state();
    if (c->type == ObjType::Job) {
        Job* j = c->job;
        j->cell = nullptr;
        if (j->flags() & 0x2000 /*KILL_ON_JOB_CLOSE*/) end_members(j, 0, 0);
        post(j, 0, 0);  // whoever tells its port looks
        unref(j);
    }
    if (!c->name.empty()) s.names.erase(sstr(upcase(str(c->name))));
    if (c->prev) c->prev->next = c->next;
    else s.cells = c->next;
    if (c->next) c->next->prev = c->prev;
    if (c->port) alpc_port_gone(c->port);
    if (c->block) shm_free(c->block);
    c->magic = 0;
    shm_delete(c);
}

socklen_t address_of(i32 host_pid, sockaddr_un& a) {
    a = {};
    a.sun_family = AF_UNIX;
    int n = std::snprintf(a.sun_path + 1, sizeof a.sun_path - 1, "pnt-%llx-%d", (unsigned long long)session_id(), host_pid);
    return static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + static_cast<size_t>(n));
}

void block_signals() {
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, nullptr);
}

}  // namespace

bool in_job(const Cell* process, const Job* job) {
    for (const Job* j = process->job; j; j = j->parent)
        if (j == job) return true;
    return false;
}

void unref(Job* job) {
    while (job && --job->refs == 0) {
        Job* parent = job->parent;
        shm_delete(job);
        job = parent;
    }
}

void post(Job* job, u32 message, u64 pid) {
    if (message && !job->port) return;
    u32 n = job->posted.load();
    if (message) {
        job->ring[n % Job::kRing] = {message, pid};
        job->posted.store(n + 1);
    }
    futex(&job->posted, FUTEX_WAKE, 0x7FFFFFFF);
}

void join(Cell* process, Job* job) {
    if (process->job && !job->parent && process->job != job) {  // a job inside the one it was in
        job->parent = process->job;
        ++job->parent->refs;
    }
    Job* before = process->job;
    process->job = job;
    ++job->refs;
    for (Job* j = job; j; j = j->parent) {
        bool was = false;
        for (Job* b = before; b; b = b->parent) was |= b == j;
        if (was) break;
        ++j->total;
        ++j->active;
        post(j, JOB_MSG_NEW_PROCESS, process->pid);
    }
    if (before) unref(before);
}

void add_usage(HostUsage& to, const HostUsage& u) {
    to.user += u.user;
    to.kernel += u.kernel;
    to.read_ops += u.read_ops;
    to.write_ops += u.write_ops;
    to.read_bytes += u.read_bytes;
    to.write_bytes += u.write_bytes;
}

void keep_usage(Cell* p) {
    HostProcess h;
    if (p->ended || !host_process(p->host_pid, h, false, HP_STAT | HP_STATUS | HP_IO)) return;
    host_thread(p->host_pid, p->main_tid, p->main_used);
    p->used = h;
    p->ended = std::max(shown_time_100ns(), h.created);
}

void end_members(Job* job, u32 status, i32 but) {
    for (Cell* p : processes()) {
        if (!in_job(p, job) || p->host_pid == but) continue;
        if (p->exit_status == st::PENDING) p->exit_status = status;
        ++job->terminated;
        keep_usage(p);
        win32k::kill_process(p->host_pid);
    }
}

void lock() { state().lock.lock(); }
void unlock() { state().lock.unlock(); }
u64 my_slot_bit() { return g_slot < 0 ? 0 : 1ull << g_slot; }

void wake_holders(u64 slots) {
    slots &= ~my_slot_bit();
    State& s = state();
    while (slots) {
        int i = __builtin_ctzll(slots);
        slots &= slots - 1;
        s.slots[i].seq.fetch_add(1);
        futex(&s.slots[i].seq, FUTEX_WAKE, 0x7FFFFFFF);
    }
}

void changed(Cell* c) { wake_holders(c->holders); }

static void ring(Slot& s) {
    s.mail.fetch_add(1);
    if (s.readers.load()) futex(&s.mail, FUTEX_WAKE, 0x7FFFFFFF);
}

void mail(Cell* c) {
    for (u64 slots = c->holders; slots; slots &= slots - 1) ring(state().slots[__builtin_ctzll(slots)]);
}

void mail_self() {
    if (g_slot >= 0) ring(state().slots[g_slot]);
}

u32 mail_seen() { return state().slots[g_slot].mail.load(); }

void wait_mail(u32 seen, const std::chrono::steady_clock::time_point* deadline) {
    Slot& s = state().slots[g_slot];
    timespec left{}, *timeout = nullptr;
    if (deadline) {
        i64 ns = std::max<i64>(0, std::chrono::nanoseconds(*deadline - std::chrono::steady_clock::now()).count());
        left = {static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
        timeout = &left;
    }
    s.readers.fetch_add(1);
    syscall(SYS_futex, reinterpret_cast<u32*>(&s.mail), FUTEX_WAIT, seen, timeout, nullptr, 0);
    s.readers.fetch_sub(1);
}

// ---- proxies ------------------------------------------------------------------------------

static void adopt(Cell* c, const std::shared_ptr<Object>& o) {
    o->cell = c;
    c->holders |= my_slot_bit();
    proxies()[c] = o;
    if (!c->name.empty()) o->name = str(c->name);
}

bool share(const std::shared_ptr<Object>& o) {
    if (o->cell) return true;
    Guard g;
    if (g_detached) return false;
    Cell* c = nullptr;
    switch (o->type) {
        case ObjType::Event: {
            auto* e = static_cast<Event*>(o.get());
            c = new_cell(o->type);
            c->manual = e->manual;
            c->state = e->local;
            break;
        }
        case ObjType::Semaphore: {
            auto* m = static_cast<Semaphore*>(o.get());
            c = new_cell(o->type);
            c->count = m->count;
            c->max = m->max;
            break;
        }
        case ObjType::Mutant: {
            auto* m = static_cast<Mutant*>(o.get());
            c = new_cell(o->type);
            c->owner = m->owner;
            c->recursion = m->recursion;
            break;
        }
        case ObjType::Job: {
            c = new_cell(o->type);
            c->job = shm_new<Job>();
            c->job->cell = c;
            break;
        }
        default: return false;
    }
    adopt(c, o);
    return true;
}

std::shared_ptr<Object> share_section(const Section& s) {
    Guard g;
    Cell* c = new_cell(ObjType::Section);
    c->size = s.size;
    c->prot = s.prot;
    c->attrs = s.attrs;
    c->image = s.image;
    c->nt_path = sstr(s.nt_path);
    c->host_path.assign(s.host_path.data(), s.host_path.size());
    if (s.host_path.empty()) {
        constexpr u64 kAlign = 0x10000;  // views start at allocation granularity
        c->block = shm_alloc(align_up(s.size, kPage) + kAlign);
        c->mem = align_up(c->block, kAlign);
    }
    return proxy(c);
}

std::shared_ptr<Object> proxy(Cell* c) {
    Guard g;
    if (auto it = proxies().find(c); it != proxies().end())
        if (auto o = it->second.lock()) return o;
    std::shared_ptr<Object> o;
    switch (c->type) {
        case ObjType::Event: o = std::make_shared<Event>(c->manual, c->state); break;
        case ObjType::Semaphore: o = std::make_shared<Semaphore>(c->count, c->max); break;
        case ObjType::Mutant: o = std::make_shared<Mutant>(); break;
        case ObjType::Section: {
            auto s = std::make_shared<Section>();
            s->size = c->size;
            s->prot = c->prot;
            s->attrs = c->attrs;
            s->image = c->image;
            s->nt_path = str(c->nt_path);
            s->host_path.assign(c->host_path.data(), c->host_path.size());
            if (c->mem) {
                s->fd = fcntl(kSessionFd, F_DUPFD_CLOEXEC, 200);
                s->fd_base = c->mem - g_session_base;
            } else {
                int file = ::open(s->host_path.c_str(), O_RDWR | O_CLOEXEC);
                s->use_file(file >= 0 ? file : ::open(s->host_path.c_str(), O_RDONLY | O_CLOEXEC));
                if (s->image) read_image_info(s->fd, s->img);
            }
            o = s;
            break;
        }
        case ObjType::Process: {
            auto p = std::make_shared<Process>();
            p->remote = true;
            p->host_pid = c->host_pid;
            p->pid = c->pid;
            p->session = token_session(c->token);
            p->peb = c->peb;
            p->params = c->params;
            p->main_tid = c->main_tid;
            p->image_path = str(c->nt_path);
            p->image_dev = c->image_dev;
            p->image_ino = c->image_ino;
            p->command_line = str(c->command_line);
            p->image = c->info;
            o = p;
            break;
        }
        case ObjType::Port: o = alpc_port_object(c); break;
        case ObjType::Job: o = std::make_shared<Generic>(ObjType::Job); break;
        default: fatal("ke: no proxy for a %s", type_name(c->type));
    }
    adopt(c, o);
    return o;
}

Cell* new_port_cell() { return new_cell(ObjType::Port); }

void permanent_event(const std::u16string& path) {
    Guard g;
    if (find_name(path)) return;
    Cell* c = new_cell(ObjType::Event);
    c->manual = true;
    c->in_flight = 1;  // like a message that is never received
    set_name(c, path);
}

std::vector<std::shared_ptr<Object>> local_ports() {
    std::vector<std::shared_ptr<Object>> v;
    for (auto& [c, w] : proxies())
        if (c->type == ObjType::Port)
            if (auto o = w.lock()) v.push_back(o);
    return v;
}

void release(Cell* c) {
    Guard g;
    auto it = proxies().find(c);
    // Another thread may have made a new proxy while the last one was going; that one releases it. If it has done so
    // already, the cell is gone, or belongs to others by now.
    if (g_detached || it == proxies().end() || !it->second.expired()) return;
    proxies().erase(it);
    drop(c, my_slot_bit());
}

void thread_ended(u64 tid) {
    Guard g;
    u64 wake = 0;
    for (Cell* c = state().cells; c; c = c->next)
        if (c->type == ObjType::Mutant && c->owner == tid) {
            c->owner = 0;
            c->recursion = 0;
            c->abandoned = true;
            wake |= c->holders;
        }
    if (wake) wake_holders(wake);
}

// ---- names --------------------------------------------------------------------------------

Cell* find_name(const std::u16string& path) {
    auto& n = state().names;
    auto it = n.find(sstr(upcase(path)));
    return it == n.end() ? nullptr : it->second;
}

void set_name(Cell* c, const std::u16string& path) {
    c->name = sstr(path);
    state().names[sstr(upcase(path))] = c;
    if (auto it = proxies().find(c); it != proxies().end())
        if (auto o = it->second.lock()) o->name = path;
}

void remove_directory(const std::u16string& path) {
    Guard g;
    state().directories.erase(sstr(upcase(path)));
}

void add_directory(const std::u16string& path) {
    Guard g;
    state().directories[sstr(upcase(path))] = 1;
}

bool has_directory(const std::u16string& path) {
    Guard g;
    return state().directories.count(sstr(upcase(path))) != 0;
}

std::vector<std::pair<std::u16string, ObjType>> names_in(const std::u16string& directory) {
    Guard g;
    std::u16string prefix = upcase(directory);
    if (prefix.empty() || prefix.back() != u'\\') prefix += u'\\';
    std::vector<std::pair<std::u16string, ObjType>> out;
    for (auto& [k, c] : state().names) {
        std::u16string key = str(k);
        if (key.size() > prefix.size() && key.compare(0, prefix.size(), prefix) == 0 &&
            key.find(u'\\', prefix.size()) == std::u16string::npos)
            out.emplace_back(str(c->name).substr(prefix.size()), c->type);
    }
    return out;
}

// ---- processes ----------------------------------------------------------------------------

u64 boot_time() {
    std::atomic<u64>& boot = state().boot;
    u64 none = 0;
    if (!boot) boot.compare_exchange_strong(none, system_time_100ns() - interrupt_time_100ns());
    return boot;
}

void attach(u64 parent_pid) {
    Guard g;
    State& s = state();
    for (int i = 0; i < kMaxProcesses && g_slot < 0; ++i)
        if (!s.slots[i].host_pid) g_slot = i;
    if (g_slot < 0) fatal("too many processes in the session");
    Slot& me = s.slots[g_slot];
    me.host_pid = getpid();
    Cell* c = new_cell(ObjType::Process);
    c->pid = static_cast<u64>(getpid()) * 8;
    c->host_pid = getpid();
    c->parent = parent_pid;
    c->token = token_state(process_token().get());
    me.process = c;
    adopt(c, process_ref());
}

void detach(u32 status) {
    Guard g;
    if (g_slot < 0) return;
    State& s = state();
    Slot& me = s.slots[g_slot];
    u64 bit = my_slot_bit(), pid = static_cast<u64>(getpid()) * 8, wake = 0;
    me.process->exit_status = status;
    keep_usage(me.process);
    leave_jobs(me.process);
    // Threads that are still running may use a cell once more; the memory is not theirs any longer,
    // so nothing of this process may touch the state after this.
    for (Cell *c = s.cells, *next; c; c = next) {
        next = c->next;
        if (!(c->holders & bit)) continue;
        if (c->type == ObjType::Mutant && c->owner && process_of_thread(c->owner) == pid) {
            c->owner = 0;
            c->recursion = 0;
            c->abandoned = true;
        }
        wake |= c->holders;
        drop(c, bit);
    }
    me.process = nullptr;
    me.host_pid = 0;
    g_slot = -1;
    g_detached = true;
    wake_holders(wake & ~bit);
}

static std::atomic<bool> g_ending{false};  // the session, and all in it

void kill_all() {
    g_ending = true;
    if (!session_has(SLOT_KE)) return;
    for (auto& s : state().slots)
        if (i32 pid = s.host_pid; pid > 0) kill(pid, SIGKILL);
}

std::vector<u32> user_programs() {
    std::vector<u32> out;
    if (!session_has(SLOT_KE)) return out;
    Guard g;
    for (auto& s : state().slots)
        if (s.host_pid > 0 && s.process && (s.process->token & 0xF) == 0 && process_alive(static_cast<u32>(s.host_pid) * 8))
            out.push_back(static_cast<u32>(s.host_pid) * 8);
    return out;
}

std::vector<std::pair<int, std::u16string>> running() {
    std::vector<std::pair<int, std::u16string>> out;
    if (!session_has(SLOT_KE)) return out;
    Guard g;
    for (auto& s : state().slots)
        if (s.host_pid > 0 && s.process) out.emplace_back(s.host_pid, str(s.process->nt_path));
    return out;
}

void reap_dead() {
    if (!session_has(SLOT_KE)) return;
    for (int i = 0; i < kMaxProcesses; ++i) {
        i32 pid = state().slots[i].host_pid;
        if (!pid || process_alive(static_cast<u32>(pid) * 8)) continue;
        Guard g;
        Slot& s = state().slots[i];
        if (s.host_pid != pid) continue;
        u64 bit = 1ull << i, wake = 0;
        if (s.process && s.process->exit_status == st::PENDING) {
            s.process->exit_status = 0xC0000005;
            if (!g_ending) crash_vanished(*s.process);
        }
        if (s.process) {
            if (!s.process->ended) s.process->ended = shown_time_100ns();
            leave_jobs(s.process);
        }
        for (Cell *c = state().cells, *next; c; c = next) {
            next = c->next;
            if (!(c->holders & bit)) continue;
            if (c->type == ObjType::Mutant && c->owner && kill(static_cast<pid_t>(c->owner / 8), 0) != 0) {
                c->owner = 0;
                c->recursion = 0;
                c->abandoned = true;
            }
            wake |= c->holders;
            drop(c, bit);
        }
        s.process = nullptr;
        s.host_pid = 0;
        wake_holders(wake & ~bit);
    }
}

std::vector<Cell*> processes() {
    std::vector<Cell*> out;
    for (Slot& s : state().slots)
        if (s.host_pid && s.process) out.push_back(s.process);
    return out;
}

std::shared_ptr<Process> open_process(u64 pid, bool ended) {
    for (const StandIn& s : stand_ins) {
        if (s.pid != pid) continue;
        auto p = std::make_shared<Process>();
        p->remote = p->stand_in = true;
        p->pid = pid;
        p->session = s.session;
        p->image_path = pid == 4 ? u"" : std::u16string(u"\\??\\C:\\Windows\\System32\\") + s.name;
        p->command_line = s.name;
        return p;
    }
    Guard g;
    for (Cell* c : processes())
        if (c->pid == pid) return std::static_pointer_cast<Process>(proxy(c));
    // A process that ended keeps its id while somebody has a handle to it.
    for (Cell* c = ended ? state().cells : nullptr; c; c = c->next)
        if (c->type == ObjType::Process && c->pid == pid && c->holders) return std::static_pointer_cast<Process>(proxy(c));
    return nullptr;
}

void adopt_process(u64 pid, const std::shared_ptr<Process>& p) {
    Guard g;
    for (Cell* c : processes())
        if (c->pid == pid) adopt(c, p);
}

u64 process_of_thread(u64 tid) {
    char path[48], buf[1024];
    std::snprintf(path, sizeof path, "/proc/%llu/status", (unsigned long long)(tid / 8));
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = ::read(fd, buf, sizeof buf - 1);
    ::close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    const char* t = std::strstr(buf, "Tgid:");
    return t ? std::strtoull(t + 5, nullptr, 10) * 8 : 0;
}

// ---- objects on the way -------------------------------------------------------------------

// A process that ends gives its cells back while it still answers others: from then on it has none to send.
u64 send_cell(const Object& o) {
    Guard g;
    if (g_detached || !o.cell) return 0;
    o.cell->in_flight++;
    return reinterpret_cast<u64>(o.cell);
}

std::shared_ptr<Object> receive_cell(u64 at) {
    Guard g;
    Cell* c = reinterpret_cast<Cell*>(at);
    if (g_detached || !win32k::in_session(at) || c->magic != kCellMagic || !c->in_flight.load()) {
        logf("[object] what another process sent is not there any more");
        return nullptr;
    }
    auto o = proxy(c);
    c->in_flight--;
    return o;
}

bool encode_object(const std::shared_ptr<Object>& o, SpecHandle& h, std::vector<int>& fds) {
    auto send_fd = [&](int fd) {
        int d = fd < 0 ? -1 : fcntl(fd, F_DUPFD_CLOEXEC, 3);
        if (d < 0) return false;
        h.fd = static_cast<int>(fds.size());
        fds.push_back(d);
        return true;
    };
    switch (o->type) {
        case ObjType::File: {
            auto* f = static_cast<File*>(o.get());
            h.options = f->options;
            h.dev = static_cast<u8>(f->dev);
            if (f->dev == Device::Console) {
                h.kind = 1;
                h.con = f->con;
                return true;
            }
            h.kind = 0;
            h.con = f->con;
            h.directory = f->directory;
            h.nt_path = f->nt_path;
            if (f->dev == Device::Pipe) {
                int channel;
                h.host_path = pipe_encode(*f, channel);
                const bool ok = send_fd(channel >= 0 ? channel : f->fd);
                if (channel >= 0) ::close(channel);
                return ok;
            }
            h.host_path = f->dev == Device::Afd ? afd_encode(*f) : f->dev == Device::ConDrv ? condrv_encode(*f) : f->host_path;
            return send_fd(f->fd);
        }
        case ObjType::Token: {
            h.kind = 4;
            h.size = token_state(o.get());
            return true;
        }
        case ObjType::Key:
            h.kind = 5;
            h.nt_path = key_path(o.get());
            return true;
        case ObjType::Directory:
            h.kind = 7;
            h.nt_path = o->name;
            return true;
        case ObjType::Thread: {
            auto* t = static_cast<Thread*>(o.get());
            auto p = t->remote ? t->remote : process_ref();
            h.kind = 6;
            h.cell = send_cell(*p);
            h.size = t->tid;
            return h.cell != 0;
        }
        case ObjType::Section:
            if (!o->cell) {
                auto* s = static_cast<Section*>(o.get());
                h.kind = 3;
                h.size = s->size;
                h.prot = s->prot;
                h.sec = s->attrs;
                h.grantable = s->grantable;
                h.directory = s->image;
                h.nt_path = s->nt_path;
                h.host_path = s->host_path;
                return send_fd(s->fd);
            }
            break;
        default: break;
    }
    if (!o->cell) {
        std::lock_guard lk(wait_mutex());
        if (!share(o)) return false;
    }
    h.kind = 2;
    h.cell = send_cell(*o);
    return h.cell != 0;
}

std::shared_ptr<Object> decode_object(const SpecHandle& h, std::vector<int>& fds) {
    auto take_fd = [&]() {
        if (h.fd < 0 || h.fd >= static_cast<int>(fds.size())) return -1;
        int fd = fds[static_cast<size_t>(h.fd)];
        fds[static_cast<size_t>(h.fd)] = -1;
        return fd;
    };
    switch (h.kind) {
        case 0: {
            int fd = take_fd();
            if (fd < 0) return nullptr;
            auto f = make_fd_file(fd, true, static_cast<Device>(h.dev));
            f->host_path = h.host_path;
            f->nt_path = h.nt_path;
            f->directory = h.directory;
            f->access = h.access;
            f->options = h.options;
            if (f->dev == Device::Afd) afd_decode(*f, h.host_path), f->host_path.clear();
            if (f->dev == Device::ConDrv) f->con = h.con, condrv_decode(*f, h.host_path), f->host_path.clear();
            if (f->dev == Device::Pipe) pipe_decode(*f, h.host_path), f->host_path.clear();
            return f;
        }
        case 1: {
            auto f = console_file(static_cast<ConKind>(h.con));
            f->access = h.access;
            f->options = h.options;
            return f;
        }
        case 2: return receive_cell(h.cell);
        case 3: {
            auto s = std::make_shared<Section>();
            s->fd = take_fd();
            s->size = h.size;
            s->prot = h.prot;
            s->attrs = h.sec;
            s->grantable = h.grantable;
            s->image = h.directory;
            s->nt_path = h.nt_path;
            s->host_path = h.host_path;
            if (s->image) read_image_info(s->fd, s->img);
            return s;
        }
        case 4: return make_token(h.size);
        case 5: return open_key_path(h.nt_path);
        case 6: {
            auto o = receive_cell(h.cell);
            if (!o || o->type != ObjType::Process) return nullptr;
            auto p = std::static_pointer_cast<Process>(o);
            if (!p->remote) return find_thread(h.size);
            return remote_thread(p, h.size);
        }
        case 7: {
            auto d = std::make_shared<Generic>(ObjType::Directory);
            d->name = h.nt_path;
            return d;
        }
    }
    return nullptr;
}

// ---- calls between processes ----------------------------------------------------------------

namespace {

std::string pack(const Message& m) {
    std::string s(4, '\0');
    auto raw = [&](const void* p, size_t n) { s.append(static_cast<const char*>(p), n); };
    raw(&m.op, 4);
    raw(&m.status, 4);
    raw(m.a, sizeof m.a);
    u32 n = static_cast<u32>(m.objects.size());
    raw(&n, 4);
    for (auto& h : m.objects) s += encode_handle(h);
    u32 len = static_cast<u32>(s.size() - 4);
    std::memcpy(s.data(), &len, 4);
    return s;
}

bool unpack(const std::string& s, Message& m) {
    constexpr size_t kFixed = 8 + sizeof m.a + 4;
    if (s.size() < kFixed) return false;
    std::memcpy(&m.op, s.data(), 4);
    std::memcpy(&m.status, s.data() + 4, 4);
    std::memcpy(m.a, s.data() + 8, sizeof m.a);
    u32 n;
    std::memcpy(&n, s.data() + 8 + sizeof m.a, 4);
    size_t at = kFixed;
    for (u32 i = 0; i < n; ++i) {
        SpecHandle h;
        if (!decode_handle(s, at, h)) return false;
        m.objects.push_back(std::move(h));
    }
    return true;
}

bool send_message(int sock, const Message& m) {
    std::string s = pack(m);
    return send_fds(sock, s.data(), s.size(), m.fds);
}

bool receive_message(int sock, Message& m) {
    std::string s;
    char buf[4096];
    u32 want = 4;
    while (s.size() < want) {
        ssize_t n = recv_fds(sock, buf, sizeof buf, m.fds);
        if (n <= 0) return false;
        s.append(buf, static_cast<size_t>(n));
        if (want == 4 && s.size() >= 4) {
            std::memcpy(&want, s.data(), 4);
            if (want > (16u << 20)) return false;
            want += 4;
        }
    }
    return unpack(s.substr(4), m);
}

void answer(Message& q, Message& a) {
    auto& as = AddressSpace::get();
    switch (q.op) {
        case RpcOp::Allocate: {  // (base, size, type, prot, zero_bits)
            a.a[0] = q.a[0];
            a.a[1] = q.a[1];
            VmPlacement where;
            where.zero_bits = q.a[4];
            a.status = as.allocate(a.a[0], a.a[1], static_cast<u32>(q.a[2]), static_cast<u32>(q.a[3]), where);
            break;
        }
        case RpcOp::Free:  // (base, size, type)
            a.a[0] = q.a[0];
            a.a[1] = q.a[1];
            a.status = as.free(a.a[0], a.a[1], static_cast<u32>(q.a[2]));
            break;
        case RpcOp::Protect: {  // (base, size, prot)
            a.a[0] = q.a[0];
            a.a[1] = q.a[1];
            u32 old = 0;
            a.status = as.protect(a.a[0], a.a[1], static_cast<u32>(q.a[2]), old);
            a.a[2] = old;
            break;
        }
        case RpcOp::Query: {  // (address): MEMORY_BASIC_INFORMATION in a
            MemInfo mi;
            static_assert(sizeof(MemInfo) <= sizeof(a.a));
            a.status = as.query(q.a[0], mi) ? st::SUCCESS : st::INVALID_PARAMETER;
            std::memcpy(a.a, &mi, sizeof(mi));
            break;
        }
        case RpcOp::MapView: {
            auto o = q.objects.empty() ? nullptr : decode_object(q.objects[0], q.fds);
            if (!o || o->type != ObjType::Section) {
                a.status = st::INVALID_HANDLE;
                break;
            }
            for (int i : {0, 1, 2}) a.a[i] = q.a[i];
            a.status = map_section(std::static_pointer_cast<Section>(o), a.a[0], q.a[5], a.a[1], a.a[2], static_cast<u32>(q.a[3]), static_cast<u32>(q.a[4]));
            break;
        }
        case RpcOp::UnmapView:
            a.status = as.unmap_view(q.a[0], q.a[1]);
            break;
        case RpcOp::CloseHandle:
            a.status = close_handle(q.a[0]);
            break;
        case RpcOp::TakeHandle: {  // (handle, DUPLICATE_* options)
            HandleEntry e;
            std::shared_ptr<Object> o;
            if (q.a[0] == kCurrentProcess) {
                o = process_ref();
                e.access = 0x1FFFFF;
            } else if (handles().entry(q.a[0], e)) {
                o = e.obj;
            }
            if (!o) {
                a.status = st::INVALID_HANDLE;
                break;
            }
            SpecHandle h;
            h.access = e.access;
            h.attributes = e.attributes;
            if (!encode_object(o, h, a.fds)) {
                PN_INFO("[object] a %s cannot go to another process", type_name(o->type));
                a.status = st::NOT_SUPPORTED;
                break;
            }
            a.objects.push_back(std::move(h));
            if (q.a[1] & 1) close_handle(q.a[0], true);
            break;
        }
        case RpcOp::GiveHandle: {
            auto o = q.objects.empty() ? nullptr : decode_object(q.objects[0], q.fds);
            if (!o) {
                a.status = st::INVALID_HANDLE;
                break;
            }
            a.a[0] = handles().insert(o, q.objects[0].access, q.objects[0].attributes);
            break;
        }
        case RpcOp::ConsoleReference: {
            auto f = condrv_reference();
            SpecHandle h;
            if (!f || !encode_object(f, h, a.fds)) a.status = st::INVALID_HANDLE;
            else a.objects.push_back(std::move(h));
            break;
        }
        case RpcOp::ConsoleControl: {
            // The new thread takes over this one's signal mask, and Windows threads need theirs open.
            sigset_t none, mine;
            sigemptyset(&none);
            pthread_sigmask(SIG_SETMASK, &none, &mine);
            a.status = run_control_handlers(static_cast<u32>(q.a[0]));
            pthread_sigmask(SIG_SETMASK, &mine, nullptr);
            break;
        }
        default: a.status = st::NOT_IMPLEMENTED; break;
    }
}

void close_all(std::vector<int>& fds) {
    for (int fd : fds)
        if (fd >= 0) ::close(fd);
    fds.clear();
}

void listen_loop(int listener) {
    block_signals();
    for (;;) {
        int fd = ::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EINTR || errno == ECONNABORTED) continue;
            return;
        }
        ucred who{};
        socklen_t n = sizeof who;
        Message q, a;
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &n) == 0 && who.uid == getuid() && receive_message(fd, q)) {
            answer(q, a);
            send_message(fd, a);
        }
        close_all(q.fds);
        close_all(a.fds);
        ::close(fd);
    }
}

void bridge_loop(std::atomic<u32>* seq) {
    block_signals();
    for (;;) {
        u32 seen = seq->load();
        {
            std::lock_guard lk(wait_mutex());
            alpc_announce();
            wake_shared();
        }
        while (seq->load() == seen) futex(seq, FUTEX_WAIT, seen);
    }
}

}  // namespace

bool call(i32 host_pid, Message& in, Message& out) {
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    sockaddr_un a;
    socklen_t n = address_of(host_pid, a);
    timeval tv{15, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    bool ok = ::connect(fd, reinterpret_cast<sockaddr*>(&a), n) == 0 && send_message(fd, in) && receive_message(fd, out);
    ::close(fd);
    close_all(in.fds);
    return ok;
}

void start() {
    {
        Guard g;
        Cell* c = state().slots[g_slot].process;
        Process& p = process();
        c->peb = p.peb;
        c->params = p.params;
        c->main_tid = p.main_tid;
        c->nt_path = sstr(p.image_path);
        c->image_dev = p.image_dev;
        c->image_ino = p.image_ino;
        c->command_line = sstr(p.command_line);
        c->info = p.image;
        c->protection = p.protection;
    }
    crash_ready();
    int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un a;
    socklen_t n = address_of(getpid(), a);
    if (s < 0 || ::bind(s, reinterpret_cast<sockaddr*>(&a), n) != 0 || ::listen(s, 16) != 0)
        fatal("ke: cannot listen for other processes: %s", strerror(errno));
    std::thread(listen_loop, s).detach();
    std::thread(bridge_loop, &state().slots[g_slot].seq).detach();
}

}  // namespace pn::ke
