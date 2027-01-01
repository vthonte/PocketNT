// ALPC: the message ports under local RPC.
//
// A server creates a named connection port. A client that connects to it gets a client port,
// and the server, accepting, a communication port. What clients send arrives in the queue of
// the connection port, whichever client it is from (the context attribute tells); what the
// server sends arrives in the client's.
//
// A message with an answer to come keeps its identity: it goes back and forth under one
// message id until a side sends it with ALPC_MSGFLG_RELEASE_MESSAGE. If the other side has a
// thread waiting for that very message it goes to the thread, otherwise to the queue.
//
// All of it is in the session's shared memory under ke's lock. Data views are too, at the
// same address in every process, so passing one means passing its address.
#include "accounts.hpp"
#include "alpc.hpp"

#include <set>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

#include "../boot.hpp"
#include "../image.hpp"
#include "../log.hpp"
#include "../vm.hpp"
#include "token.hpp"

namespace pn {

std::atomic<u64> g_dbg_tid{0};
void dbg_log_tid(const char* tag, Call& c, const char* extra) {
    static std::atomic<int> n{0};
    if (!c.th || c.th->tid != g_dbg_tid.load(std::memory_order_relaxed)) return;
    if (n.fetch_add(1, std::memory_order_relaxed) >= 40) return;
    std::string stk;
#ifndef __x86_64__
    u64 fp = c.x(29), lr = c.x(30);
    char fb[32];
    std::snprintf(fb, sizeof(fb), "%llx ", (unsigned long long)lr);
    stk += fb;
    for (int i = 0; i < 12 && fp >= 0x10000 && (fp & 7) == 0; ++i) {
        u64 next = *gp<u64>(fp), ret = *gp<u64>(fp + 8);
        if (!ret) break;
        std::snprintf(fb, sizeof(fb), "%llx ", (unsigned long long)ret);
        stk += fb;
        if (next <= fp || next - fp > 0x100000) break;
        fp = next;
    }
#endif
    PN_INFO("[dbg-%s] tid=%llu %s stk: %s", tag, (unsigned long long)c.th->tid, extra ? extra : "", stk.c_str());
}

using namespace win32k;
using ke::Cell;
using ke::Guard;

namespace ke {

struct AlpcMessage;

struct Port {
    enum Kind : u32 { Connection, Server, Client } kind = Connection;
    u32 refs = 1;
    Cell* cell = nullptr;        // null once the last handle is closed
    Port* connection = nullptr;  // of a server or client port
    Port* peer = nullptr;        // server <-> client
    bool disconnected = false;
    u64 context = 0;  // PortContext, the server's name for a client; both ends keep it
    u32 flags = 0;
    u32 server_session = 0;  // owner of the connection port, independent of impersonation
    u64 max_message = 0;
    sdeque<AlpcMessage*> queue;
    u32 arrivals = 0;  // that went into the queue
    u32 answers = 0;   // that a thread was waiting for
    u32 taken[2] = {};  // of a client port: how many were taken from a queue, [0] of those to here, [1] of those from here
    u64 pid = 0, tid = 0;  // who connected
    u64 token = 0;         // and as whom
    bool dynamic = false;  // no: as whom each message is sent
    i32 accepted = 0;      // of a client port: 1 yes, -1 refused
    struct Reserve {  // a message that can be sent even when there is no memory for one; once at a time
        u32 handle = 0;
        bool out = false;   // until its answer has been taken
        bool gone = false;  // deleted meanwhile
    };
    svector<Reserve> reserves;
    enum StandIn : u8 { None, Csrss, Terminal, Logon } stand_in = None;  // who the kernel is here
};

}  // namespace ke

namespace {

using ke::AlpcMessage;
using ke::Port;
using Clock = std::chrono::steady_clock;

namespace st2 {
constexpr NTSTATUS PORT_CONNECTION_REFUSED = 0xC0000041, PORT_DISCONNECTED = 0xC0000037, PORT_CLOSED = 0xC0000700,
                   LPC_REPLY_MISMATCH = 0xC000022F, MESSAGE_NOT_FOUND = 0xC0000109, CONNECTION_INVALID = 0xC000023A,
                   PORT_MESSAGE_TOO_LONG = 0xC000002F, REQUEST_CANCELED = 0xC0000703, MESSAGE_RETRIEVED = 0x4000002E,
                   MESSAGE_LOST = 0xC0000701, INVALID_MESSAGE = 0xC0000702, CONTEXT_MISMATCH = 0xC0000719,
                   RESERVE_UNKNOWN = 0xC00002F0, RESERVE_IN_USE = 0xC0000708;
}

// PORT_MESSAGE
namespace pm {
constexpr u32 DataLength = 0, TotalLength = 2, Type = 4, DataInfoOffset = 6, ClientId = 8, MessageId = 0x18,
              CallbackId = 0x20, Size = 0x28;
}

// A 32-bit program's message may begin with a PORT_MESSAGE of its own, whose identities have 32 bits: the marks ntdll.dll and
// rpcrt4.dll put on a call say which it is. Between ports all messages have the long one.
namespace pm32 {
constexpr u32 ClientId = 8, MessageId = 0x10, CallbackId = 0x14, Size = 0x18;
}
constexpr u32 ALPC_MSGFLG_WOW64_CALL = 0x80000000, LONG_MESSAGE = 0x40000000;
bool short_message(u32 flags) { return g_wow && (flags & ALPC_MSGFLG_WOW64_CALL) && !(flags & LONG_MESSAGE); }

// The same for calls that have no such marks. The message is one that came, so its lengths are right.
bool short_message_at(u64 msg) {
    return g_wow && *gp<u16>(msg + pm::TotalLength) - *gp<u16>(msg + pm::DataLength) < static_cast<int>(pm::Size);
}
u32& message_id(u64 msg, bool brief) { return *gp<u32>(msg + (brief ? pm32::MessageId : pm::MessageId)); }
u32 message_id(u64 msg) { return message_id(msg, short_message_at(msg)); }
std::pair<u64, u64> message_client(u64 msg) {
    if (short_message_at(msg)) return {*gp<u32>(msg + pm32::ClientId), *gp<u32>(msg + pm32::ClientId + 4)};
    return {*gp<u64>(msg + pm::ClientId), *gp<u64>(msg + pm::ClientId + 8)};
}

constexpr u16 LPC_REQUEST = 1, LPC_REPLY = 2, LPC_DATAGRAM = 3, LPC_PORT_CLOSED = 5, LPC_CONNECTION_REQUEST = 10,
              LPC_CONNECTION_REPLY = 11, LPC_CANCELED = 12, LPC_CONTINUATION_REQUIRED = 0x2000, LPC_NO_IMPERSONATE = 0x4000,
              LPC_KERNELMODE_MESSAGE = 0x8000;

constexpr u32 ALPC_MSGFLG_RELEASE_MESSAGE = 0x10000, ALPC_MSGFLG_SYNC_REQUEST = 0x20000,
              ALPC_MSGFLG_WAIT_ALERTABLE = 0x200000;
constexpr u32 RESERVE = 0x80000000;  // in a message's identity: what follows is not one, but one of the port's reserves
constexpr u32 PORT_INDIRECT_HANDLES = 0x2000000;  // in ALPC_PORT_ATTRIBUTES.Flags
constexpr u32 ALPC_SYNC_CONNECTION = 0x20000;

// ALPC_MESSAGE_ATTRIBUTES {Allocated, Valid}, then those allocated from the highest bit down.
constexpr u32 ATTR_SECURITY = 0x80000000, ATTR_VIEW = 0x40000000, ATTR_CONTEXT = 0x20000000, ATTR_HANDLE = 0x10000000,
              ATTR_TOKEN = 0x08000000, ATTR_DIRECT = 0x04000000, ATTR_WORK = 0x02000000;

}  // namespace

namespace ke {

struct AlpcMessage {
    u32 id = 0;
    u16 type = 0;
    u16 marks = 0;    // that its sender set, for who receives it
    u32 reserve = 0;  // of its client's port, which it is
    bool to_server = false;
    bool final = false;      // no answer will come
    bool waited[2] = {};     // a thread waits for its return: [0] the client's, [1] the server's
    bool arrived = false;    // for that thread
    bool failed = false;     // the other side went
    bool canceled = false;   // by NtAlpcCancelMessage
    bool over = false;       // and nobody has it any more, but its sender still has to wake
    svector<u8> data;        // PORT_MESSAGE and what follows
    Port* client = nullptr;  // the conversation's client port; holds a reference
    u64 context[2] = {};     // each side's own MessageContext
    u64 pid = 0, tid = 0;
    u64 token = 0;  // the client's
    u64 view = 0, view_size = 0;
    struct Attached {        // an object that goes along
        svector<u8> handle;  // encode_handle()
        i32 from = 0;        // the process it has to be fetched from, or 0
        u32 type = 0;
    };
    svector<Attached> attached;
};

}  // namespace ke

namespace {

struct View {
    u64 block = 0, size = 0;
    u32 refs = 0;
    Port* owner = nullptr;
};

struct AlpcState {
    u32 next_id = 0;
    u64 next_section = 0;
    smap<u32, AlpcMessage*> messages;
    smap<u64, View> views;  // by address
    Port* nsi = nullptr;    // where the NSI service listens; holds a reference
};

AlpcState& alpc() { return shared_state<AlpcState>(SLOT_ALPC); }

void unref(Port* p) {
    if (!p || --p->refs) return;
    unref(p->connection);
    if (p->peer) unref(p->peer);
    shm_delete(p);
}

Port* queue_port(AlpcMessage* m) { return m->to_server ? m->client->connection : m->client; }
bool queued(AlpcMessage* m) {  // nobody has taken it yet
    Port* q = queue_port(m);
    return q && std::find(q->queue.begin(), q->queue.end(), m) != q->queue.end();
}

void free_reserve(Port* p, u32 handle) {
    for (auto it = p->reserves.begin(); it != p->reserves.end(); ++it)
        if (it->handle == handle) {
            it->out = false;
            if (it->gone) p->reserves.erase(it);
            return;
        }
}

void destroy(AlpcMessage* m) {
    if (m->reserve) free_reserve(m->client, m->reserve);
    // Who waited for the answer may give up before the other side took the question.
    if (Port* q = queue_port(m))
        if (auto at = std::find(q->queue.begin(), q->queue.end(), m); at != q->queue.end()) q->queue.erase(at);
    if (auto it = alpc().messages.find(m->id); it != alpc().messages.end() && it->second == m) alpc().messages.erase(it);
    unref(m->client);
    shm_delete(m);
}

void wake(Port* p) {
    if (!p || !p->cell) return;
    ke::changed(p->cell);
    ke::mail(p->cell);
}
// The same when only a thread that waits for this very answer can care.
void wake_reader(Port* p) {
    if (p && p->cell) ke::mail(p->cell);
}

void stand_in_receive(AlpcMessage* m);

// Gives a message to the side it is for. The caller wakes this process's own waiters after.
void deliver(AlpcMessage* m) {
    if (!m->to_server && m->client->stand_in) return stand_in_receive(m);
    if (m->waited[m->to_server]) {
        m->arrived = true;
        Port* p = m->to_server ? m->client->peer : m->client;
        if (p) p->answers++;
        wake_reader(p);
        wake_reader(m->to_server ? m->client->connection : nullptr);
        return;
    }
    Port* p = queue_port(m);
    if (!p || !p->cell) {  // nobody is there
        PN_INFO("[alpc-drop] to_srv=%d id=%x type=%x len=%zu client=%llu", m->to_server, m->id, m->type, m->data.size(),
                (unsigned long long)(m->client ? m->client->pid : 0));
        if (m->waited[!m->to_server]) m->failed = true;
        else destroy(m);
        return;
    }
    p->queue.push_back(m);
    p->arrivals++;
    wake(p);
}

AlpcMessage* new_message(Port* client, bool to_server) {
    auto* m = shm_new<AlpcMessage>();
    AlpcState& a = alpc();
    do a.next_id = (a.next_id + 4) & 0x7FFFFFFF;
    while (!a.next_id || a.messages.count(a.next_id));
    m->id = a.next_id;
    m->client = client;
    m->token = client->token;
    client->refs++;
    m->to_server = to_server;
    a.messages[m->id] = m;
    return m;
}

// The kernel as the processes that Windows has around a session and we do not, towards the local
// session manager service.
//
// A session's csrss connects, asks for something to do, and answers with the next question.
// Messages have {number, command, answered or to be:8, status, ...} after the header; the command
// 0 is the question. What there is to do concerns terminal services, so that everything went well
// is all there is to say.
//
// The winlogon of the user's session makes two calls by local RPC, each on a connection of its own:
// the terminal is there, and the user, whose token the second connection has, has logged on.
void stand_in_send(Port* p, std::vector<u8> d) {
    AlpcMessage* m = new_message(p, true);
    m->type = LPC_REQUEST;
    m->pid = p->pid;
    m->tid = p->tid;
    u32 total = static_cast<u32>(d.size()), lengths = (total - pm::Size) | total << 16;
    std::memset(d.data(), 0, pm::Size);
    std::memcpy(d.data(), &lengths, 4);
    m->data.assign(d.begin(), d.end());
    deliver(m);
}

void set32(std::vector<u8>& d, u32 at, u32 v) { std::memcpy(d.data() + at, &v, 4); }
u32 get32(const AlpcMessage* m, u32 at) {
    u32 v = 0;
    if (m->data.size() >= at + 4) std::memcpy(&v, m->data.data() + at, 4);
    return v;
}

void stand_in_ask(Port* p, std::vector<u8> d) {
    d.resize(0x4070);
    set32(d, pm::Size + 4, 0);
    set32(d, pm::Size + 12, st::SUCCESS);
    stand_in_send(p, std::move(d));
}

constexpr u32 LRPC_REQUEST = 0, LRPC_BIND = 1, LRPC_RESPONSE = 3;

void stand_in_bind(Port* p) {
    static constexpr u8 terminal[16] = {0x15, 0x55, 0xF2, 0x11, 0x79, 0xC8, 0x0A, 0x40, 0x98, 0x9E, 0xB0, 0x74, 0xD5, 0xF0, 0x92, 0xFE};
    static constexpr u8 notify[16] = {0xB5, 0x6D, 0xAC, 0xC9, 0xB7, 0x82, 0x55, 0x4E, 0xAE, 0x8A, 0xE4, 0x64, 0xED, 0x7B, 0x42, 0x77};
    std::vector<u8> d(112);
    set32(d, pm::Size, LRPC_BIND);
    std::memcpy(d.data() + pm::Size + 12, p->stand_in == Port::Terminal ? terminal : notify, 16);
    set32(d, pm::Size + 28, 1);        // the interface's version
    set32(d, pm::Size + 32, 1);        // NDR
    set32(d, pm::Size + 36, 0x10000);  // the numbers of NDR and NDR64
    stand_in_send(p, std::move(d));
}

void stand_in_call(Port* p) {
    std::vector<u8> d(104);
    set32(d, pm::Size, LRPC_REQUEST);
    set32(d, pm::Size + 12, 1);  // the call's number
    set32(d, pm::Size + 20, p->stand_in == Port::Terminal ? 1 : 4);
    // Logged on: three numbers, and an array with its length and size
    if (p->stand_in == Port::Logon) {
        d.resize(104 + 20);
        set32(d, pm::Size + 8, 1);  // for an object, whose identifier is its name
        std::memcpy(d.data() + pm::Size + 0x30, "termsrv", 7);
    }
    stand_in_send(p, std::move(d));
}

void stand_in_connect(u64 pid, Port::StandIn as);

void stand_in_receive(AlpcMessage* m) {
    Port* p = m->client;
    if (m->type == LPC_CONNECTION_REPLY) {
        if (p->accepted <= 0) PN_INFO("[port] the session manager service refused process %llx", (unsigned long long)p->pid);
        else if (p->stand_in == Port::Csrss) stand_in_ask(p, {});
        else stand_in_bind(p);
    } else if (m->type == LPC_PORT_CLOSED || m->type == LPC_CANCELED) {
    } else if (p->stand_in == Port::Csrss) {
        PN_TRACE("    session %u is told %u", p->pid == 0x28 ? 0 : 1, get32(m, pm::Size + 4));
        stand_in_ask(p, {m->data.begin(), m->data.end()});
    } else if (get32(m, pm::Size) == LRPC_BIND) {
        if (get32(m, pm::Size + 4)) PN_INFO("[port] the session manager service does not have what winlogon calls");
        else stand_in_call(p);
    } else {
        u32 type = get32(m, pm::Size), result = get32(m, type == LRPC_RESPONSE ? 104 : pm::Size + 8);
        if (type != LRPC_RESPONSE || result)
            PN_INFO("[port] winlogon's %s: message %u, error %x", p->stand_in == Port::Terminal ? "terminal" : "logon", type, result);
        if (p->stand_in == Port::Terminal) std::thread(stand_in_connect, p->pid, Port::Logon).detach();
        else user_announced();
    }
    destroy(m);
}

void announce_close(Port* client, bool to_server) {
    AlpcMessage* m = new_message(client, to_server);
    m->type = LPC_PORT_CLOSED;
    m->final = true;
    m->data.assign(pm::Size, 0);
    auto* d = reinterpret_cast<u16*>(m->data.data());
    d[0] = 0;
    d[1] = pm::Size;
    m->pid = client->pid;
    m->tid = client->tid;
    deliver(m);
}

// Nobody will answer this message: its sender gets it back, marked so. By that rpcrt4 lets a call fail if no thread waits for the
// answer in the system call itself. That the connection has ended tells it nothing about its calls.
void give_back(AlpcMessage* m) {
    if (Port* q = queue_port(m)) std::erase(q->queue, m);
    m->to_server = !m->to_server;
    m->type = LPC_CANCELED;
    m->final = true;
    m->view = 0;
    m->attached.clear();
    deliver(m);
}

// A canceled message leaves the last one who has it. A thread that waits for its return looks at it first.
void leave(AlpcMessage* m) {
    if (m->waited[0] || m->waited[1]) m->over = true;
    else destroy(m);
}

// What is left of a canceled message: who it is from, and that it was canceled.
void mark_canceled(AlpcMessage* m) {
    m->canceled = true;
    m->final = true;
    m->type = LPC_CANCELED;
    m->marks = 0;
    m->data.assign(pm::Size, 0);
    m->data[pm::TotalLength] = pm::Size;
    m->view = 0;
    m->attached.clear();
}

// Tells the side that waits for a message's return that there will be none. The message itself stays where it is.
void tell_canceled(const AlpcMessage* m) {
    auto* n = shm_new<AlpcMessage>();
    n->id = m->id;
    n->client = m->client;
    n->client->refs++;
    n->to_server = !m->to_server;
    for (int i = 0; i < 2; ++i) n->context[i] = m->context[i];
    n->pid = m->pid;
    n->tid = m->tid;
    n->token = m->token;
    mark_canceled(n);
    deliver(n);
}

// Ends a connection: what waits for the other side fails.
void disconnect(Port* p) {
    if (p->kind == Port::Connection || p->disconnected) return;
    Port* client = p->kind == Port::Client ? p : p->peer;
    p->disconnected = true;
    if (p->peer) p->peer->disconnected = true;
    if (!client) return;
    std::vector<AlpcMessage*> of;
    for (auto& [id, m] : alpc().messages)
        if (m->client == client) of.push_back(m);
    for (AlpcMessage* m : of) {
        if (m->waited[0] || m->waited[1]) {
            if (!m->arrived) m->failed = true;
        } else if (m->type == LPC_REQUEST && m->to_server == (p->kind == Port::Server)) {
            give_back(m);
        } else if (Port* q = queue_port(m); !q || std::find(q->queue.begin(), q->queue.end(), m) == q->queue.end()) {
            destroy(m);  // waited for an answer that no one will give
        }
    }
    if (p->kind == Port::Client && p->accepted > 0) announce_close(client, true);
    if (p->kind == Port::Server) announce_close(client, false);
    wake(client);
    wake(client->peer);
    wake(client->connection);
}

void drop_views(Port* p) {
    auto& v = alpc().views;
    for (auto it = v.begin(); it != v.end();) {
        if (it->second.owner == p) {
            it->second.owner = nullptr;
            if (it->second.refs) it->second.refs--;
        }
        if (!it->second.refs) {
            shm_free(it->second.block);
            it = v.erase(it);
        } else {
            ++it;
        }
    }
}

std::shared_ptr<PortObject> port_of(u64 h, NTSTATUS& s) { return ref_as<PortObject>(h, ObjType::Port, s); }

// After a change under the lock: this process's own threads.
void wake_self() {
    alpc_announce();
    wake_shared();
}

std::shared_ptr<Object> make_port(Port* p) {
    Cell* c = ke::new_port_cell();
    c->port = p;
    p->cell = c;
    return ke::proxy(c);
}

// One attribute of a message. Those of a 32-bit program come as they are, with pointers and sizes of 32 bits: wow64.dll leaves
// them to the kernel. Fields are named by their 64-bit offsets.
struct Attribute {
    u64 at = 0;
    bool counted = false;  // {pointer or u32, pointer, u32...}; the others are {u32, pointer...}
    bool narrow = false;
    explicit operator bool() const { return at; }
    u64 place(u32 off) const { return at + (!narrow ? off : counted && off > 8 ? off - 8 : off / 2); }
    u32 word(u32 off) const { return *gp<u32>(place(off)); }
    u64 wide(u32 off) const { return narrow ? word(off) : *gp<u64>(place(off)); }
    void word(u32 off, u32 v) const { *gp<u32>(place(off)) = v; }
    void wide(u32 off, u64 v) const {
        if (narrow) word(off, static_cast<u32>(v));
        else *gp<u64>(place(off)) = v;
    }
};

// Not all calls in the process of a 32-bit program are its own: the translator asks for the code it kept. It is ARM64 code, and has its
// attributes on the thread's 64-bit stack, where a 32-bit program's never are.
bool narrow_attributes(u64 attrs) {
    if (!g_wow || !t_self || !t_self->teb) return g_wow;
    const u64 base = *gp<u64>(t_self->teb + 0x08), limit = *gp<u64>(t_self->teb + 0x10);
    return attrs < limit || attrs >= base;
}

Attribute attribute(u64 attrs, u32 which) {  // like AlpcGetMessageAttribute
    if (!attrs) return {};
    u32 have = *gp<u32>(attrs);
    if (!(have & which)) return {};
    struct Kind {
        u32 bit, size, size32;
    };
    constexpr Kind order[] = {{ATTR_SECURITY, 0x18, 0xC}, {ATTR_VIEW, 0x20, 0x10},  {ATTR_CONTEXT, 0x20, 0x14}, {ATTR_HANDLE, 0x18, 0x10},
                              {ATTR_TOKEN, 0x18, 0x18},   {ATTR_DIRECT, 8, 4},      {ATTR_WORK, 8, 8}};
    u64 at = attrs + 8;
    const bool narrow = narrow_attributes(attrs);
    for (auto [bit, size, size32] : order) {
        if (bit == which) return {at, (which & (ATTR_CONTEXT | ATTR_HANDLE)) != 0, narrow};
        if (have & bit) at += narrow ? size32 : size;
    }
    return {};
}

struct Attached {  // as AlpcMessage::Attached, outside shared memory
    std::string handle;
    i32 from = 0;
    u32 type = 0;
};

// Security contexts: as whom a client sends, taken when it makes one. Messages name them.
std::mutex g_contexts_mutex;
std::map<u64, u64> g_contexts;  // handle -> token_state()

u64 new_security_context() {
    static u64 next = 0x10;
    u64 token = token_state(effective_token().get());
    std::lock_guard lk(g_contexts_mutex);
    g_contexts[next] = token;
    return next++;
}

struct Outgoing {  // gathered before the lock is taken
    std::vector<u8> data;
    u64 view = 0, view_size = 0;
    u64 context = 0;
    bool has_context = false;
    u64 token = 0;
    bool has_token = false;
    std::vector<Attached> attached;
};

NTSTATUS attach(Outgoing& o, u32 flags, u64 h, u32 type, u32 access) {
    HandleEntry e;
    if (h == kCurrentProcess) e = {process_ref(), 0x1FFFFF, 0};
    else if (h == kCurrentThread) e = {find_thread(t_self->tid), 0x1FFFFF, 0};
    else if (!handles().entry(h, e)) return st::INVALID_HANDLE;
    if (!(flags & 0x10000)) e.access = access;
    SpecHandle d;
    d.access = e.access;
    std::vector<int> fds;
    if (!ke::encode_object(e.obj, d, fds)) return st::NOT_SUPPORTED;
    Attached a;
    a.type = type;
    if (!fds.empty()) {
        // Descriptors do not go into shared memory. A handle of our own keeps the object
        // until the receiver fetches it.
        for (int fd : fds) ::close(fd);
        d = {};
        d.value = handles().insert(e.obj, e.access);
        a.from = getpid();
    }
    a.handle = encode_handle(d);
    o.attached.push_back(std::move(a));
    return st::SUCCESS;
}

NTSTATUS gather(u64 msg, u64 attrs, Outgoing& o, bool brief) {
    u16 total = *gp<u16>(msg + pm::TotalLength), len = *gp<u16>(msg + pm::DataLength);
    if (brief) {
        if (total < pm32::Size) total = static_cast<u16>(pm32::Size + len);
        const u16 full = static_cast<u16>(total + pm::Size - pm32::Size);
        o.data.assign(full, 0);
        std::memcpy(o.data.data(), gp<void>(msg), 8);
        std::memcpy(o.data.data() + pm::TotalLength, &full, 2);
        std::memcpy(o.data.data() + pm::Size, gp<void>(msg + pm32::Size), total - pm32::Size);
    } else {
        if (total < pm::Size) total = static_cast<u16>(pm::Size + len);
        o.data.assign(gp<u8>(msg), gp<u8>(msg) + total);
    }
    if (!attrs) return st::SUCCESS;
    u32 valid = *gp<u32>(attrs + 4);
    if (valid & ATTR_SECURITY)
        if (Attribute a = attribute(attrs, ATTR_SECURITY)) {  // {Flags, QoS, ContextHandle}
            if (a.word(0) & 0x20000) a.wide(0x10, new_security_context());
            std::lock_guard lk(g_contexts_mutex);
            if (auto it = g_contexts.find(a.wide(0x10)); it != g_contexts.end()) {
                o.token = it->second;
                o.has_token = true;
            }
            PN_TRACE("    security context %llx flags %x token %llx", static_cast<unsigned long long>(a.wide(0x10)),
                     a.word(0), static_cast<unsigned long long>(o.token));
        }
    if (valid & ATTR_VIEW)
        if (Attribute a = attribute(attrs, ATTR_VIEW)) {
            o.view = a.wide(0x10);
            o.view_size = a.wide(0x18);
        }
    if (valid & ATTR_CONTEXT)
        if (Attribute a = attribute(attrs, ATTR_CONTEXT)) {
            o.context = a.wide(8);
            o.has_context = true;
        }
    if (valid & ATTR_HANDLE)
        if (Attribute a = attribute(attrs, ATTR_HANDLE)) {
            // {Flags, Handle, ObjectType, DesiredAccess}; flags: 0x10000 same access,
            // 0x20000 same attributes, 0x40000 indirect (an array), 0x80000 inherit
            u32 flags = a.word(0), type = a.word(0x10);
            u64 h = a.wide(8);
            if (!(flags & 0x40000)) return attach(o, flags, h, type, a.word(0x14));
            if (type > 64) return st::INVALID_PARAMETER;  // how many there are
            for (u32 i = 0; i < type; ++i) {              // {Flags, Handle, ObjectType, DesiredAccess}
                u32* one = gp<u32>(h + i * 0x10);
                NTSTATUS s = attach(o, one[0], static_cast<u64>(static_cast<i64>(static_cast<i32>(one[1]))), one[2], one[3]);
                if (!nt_success(s)) return s;
            }
        }
    return st::SUCCESS;
}

void put(AlpcMessage* m, const Outgoing& o, bool from_server) {
    m->data.assign(o.data.begin(), o.data.end());
    m->view = o.view;
    m->view_size = o.view_size;
    if (o.view)
        if (auto it = alpc().views.find(o.view); it != alpc().views.end()) it->second.refs++;
    if (o.has_context) m->context[from_server] = o.context;
    m->attached.clear();
    for (const Attached& a : o.attached) {
        auto& to = m->attached.emplace_back();
        to.handle.assign(a.handle.begin(), a.handle.end());
        to.from = a.from;
        to.type = a.type;
    }
    m->pid = process().pid;
    m->tid = t_self ? t_self->tid : 0;
    if (!from_server && o.has_token) m->token = o.token;
    else if (!from_server && m->client->dynamic) m->token = token_state(effective_token().get());
}

// The handles that came to ports with PORT_INDIRECT_HANDLES. The program asks for them by message, and
// then sends the message once more to say that it has them.
struct Received {
    u64 handle = 0;
    u32 type = 0, access = 0;
};
std::mutex g_received_mutex;
std::map<u32, std::vector<Received>> g_received;  // by message id

struct Incoming {  // taken out under the lock, written to the program after it
    std::vector<u8> data;
    u32 id = 0;
    u32 sequence = 0;
    u64 port_context = 0, context = 0, pid = 0, tid = 0, view = 0, view_size = 0, token = 0;
    std::vector<Attached> attached;
};

// Takes what a message brings. It stays known if an answer is due.
void take(AlpcMessage* m, Incoming& in) {
    in.data.assign(m->data.begin(), m->data.end());
    in.id = m->id;
    in.pid = m->pid;
    in.tid = m->tid;
    in.context = m->context[m->to_server];
    in.port_context = m->to_server ? m->client->context : 0;
    in.view = m->view;
    in.view_size = m->view_size;
    in.token = m->token;
    for (auto& a : m->attached) in.attached.push_back({std::string(a.handle.begin(), a.handle.end()), a.from, a.type});
    m->attached.clear();
    m->view = 0;
    u16 type = m->type | m->marks;
    if (!m->final) type |= LPC_CONTINUATION_REQUIRED;
    std::memcpy(in.data.data() + pm::Type, &type, 2);
    std::memcpy(in.data.data() + pm::ClientId, &in.pid, 8);
    std::memcpy(in.data.data() + pm::ClientId + 8, &in.tid, 8);
    std::memcpy(in.data.data() + pm::MessageId, &in.id, 4);
    std::memset(in.data.data() + pm::MessageId + 4, 0, 4);
    std::memset(in.data.data() + pm::CallbackId, 0, 8);
    m->arrived = false;
    if (m->canceled) leave(m);
    else if (m->final) destroy(m);
}

// Makes a handle here for an object that came with a message. Null if it could not be had.
Received receive(const Attached& from) {
    SpecHandle d;
    size_t at = 0;
    decode_handle(from.handle, at, d);
    std::shared_ptr<Object> o;
    u32 access = d.access;
    if (from.from == getpid()) {
        HandleEntry e;
        if (handles().entry(d.value, e)) o = e.obj, access = e.access;
        handles().close(d.value);
    } else if (from.from) {
        ke::Message q, r;
        q.op = RpcOp::TakeHandle;
        q.a[0] = d.value;
        q.a[1] = 1;  // and close it there
        if (ke::call(from.from, q, r) && !r.objects.empty()) {
            o = ke::decode_object(r.objects[0], r.fds);
            access = r.objects[0].access;
        }
        for (int fd : r.fds)
            if (fd >= 0) ::close(fd);
    } else {
        std::vector<int> none;
        o = ke::decode_object(d, none);
    }
    return {o ? handles().insert(o, access) : 0, from.type, access};
}

// What a message takes in the buffer of the one who asks.
u64 room_for(size_t size, bool brief) { return size - (brief ? pm::Size - pm32::Size : 0); }

void give(Port* p, Incoming& in, u64 msg, u64 attrs, bool brief) {
    if (brief) {
        const u64 size = room_for(in.data.size(), true);
        std::memcpy(gp<void>(msg), in.data.data(), 8);
        *gp<u16>(msg + pm::TotalLength) = static_cast<u16>(size);
        *gp<u32>(msg + pm32::ClientId) = static_cast<u32>(in.pid);
        *gp<u32>(msg + pm32::ClientId + 4) = static_cast<u32>(in.tid);
        *gp<u32>(msg + pm32::MessageId) = in.id;
        *gp<u32>(msg + pm32::CallbackId) = 0;
        std::memcpy(gp<void>(msg + pm32::Size), in.data.data() + pm::Size, in.data.size() - pm::Size);
    } else {
        std::memcpy(gp<void>(msg), in.data.data(), in.data.size());
    }
    if (!attrs) return;
    u32 valid = 0;
    if (Attribute a = attribute(attrs, ATTR_CONTEXT)) {
        a.wide(0, in.port_context);
        a.wide(8, in.context);
        a.word(0x10, in.sequence);
        a.word(0x14, in.id);
        a.word(0x18, 0);
        valid |= ATTR_CONTEXT;
    }
    if (Attribute a = attribute(attrs, ATTR_VIEW); a && in.view) {
        a.word(0, 0);
        a.wide(8, 0);
        a.wide(0x10, in.view);
        a.wide(0x18, in.view_size);
        valid |= ATTR_VIEW;
    }
    // ATTR_TOKEN is never valid. rpcrt4 asks for it with a buffer that has no room for it.
    if (Attribute a = attribute(attrs, ATTR_HANDLE); a && !in.attached.empty()) {
        std::vector<Received> got;
        for (const Attached& one : in.attached) got.push_back(receive(one));
        valid |= ATTR_HANDLE;
        if (p->flags & PORT_INDIRECT_HANDLES) {
            a.word(0, 0x40000);
            a.wide(8, 0);
            a.word(0x10, static_cast<u32>(got.size()));
            a.word(0x14, 0);
            std::lock_guard lk(g_received_mutex);
            if (g_received.size() >= 256) g_received.erase(g_received.begin());  // never asked for
            g_received[in.id] = std::move(got);
        } else {
            a.word(0, 0);
            a.wide(8, got[0].handle);
            a.word(0x10, got[0].type);
            a.word(0x14, got[0].access);
        }
    }
    *gp<u32>(attrs + 4) = valid;
}

// Waits until ready() (called under both locks) is true. PENDING while it is not.
template <typename F>
NTSTATUS wait_until(Call& c, u64 timeout_ptr, bool alertable, F ready) {
    Clock::time_point deadline;
    bool timed = deadline_of(timeout_ptr, deadline);
    std::unique_lock lk(wait_mutex());
    for (;;) {
        u32 seen = ke::mail_seen();
        {
            Guard g;
            if (ready()) return st::SUCCESS;
        }
        if (alertable && c.th && !c.th->apcs.empty()) {
            lk.unlock();
            if (deliver_apc(c.uc, st::USER_APC)) c.replaced = true;
            return st::USER_APC;
        }
        if (timed && Clock::now() >= deadline) return st::TIMEOUT;
        lk.unlock();
        ke::wait_mail(seen, timed ? &deadline : nullptr);
        lk.lock();
    }
}

void trace(const char* what, Port* p, u32 id, u16 type, size_t n) {
    PN_TRACE("    alpc %s %s id %x type %x %zu bytes", what,
             p && p->cell ? narrow(str((p->connection ? p->connection : p)->cell ? (p->connection ? p->connection : p)->cell->name : sstring())).c_str() : "",
             id, type, n);
}

// Sends a message or an answer. wait_id gets the identity of one that the caller waits for.
NTSTATUS send_message(Port* p, u32 flags, u64 send, u64 attrs, u32& wait_id) {
    int side = p->kind != Port::Client;
    Outgoing o;
    NTSTATUS s = gather(send, attrs, o, short_message(flags));
    if (!nt_success(s)) return s;
    std::lock_guard lk(wait_mutex());
    Guard g;
    if (p->disconnected) return st2::PORT_DISCONNECTED;
    u32 id = message_id(send, short_message(flags));
    AlpcMessage* m = nullptr;
    const bool reserved = id & RESERVE;
    if (id && !reserved) {
        auto it = alpc().messages.find(id);
        if (it == alpc().messages.end() || (p->kind == Port::Client && it->second->client != p)) {
            {
                std::lock_guard received(g_received_mutex);
                if (g_received.erase(id)) return st::SUCCESS;  // the receiver has its handles
            }
            PN_INFO("[alpc] an answer to message %x, which nobody waits for", id);
            return side ? st2::PORT_DISCONNECTED : st2::LPC_REPLY_MISMATCH;  // the client is gone
        }
        m = it->second;
        if (m->canceled) {
            if (m->to_server == side && !queued(m)) leave(m);
            wake_self();
            return st2::REQUEST_CANCELED;
        }
        m->type = flags & ALPC_MSGFLG_SYNC_REQUEST ? LPC_REQUEST : LPC_REPLY;
    } else {
        // A server that sends to its connection port writes to itself: it wakes one of its threads.
        Port* client = p->kind == Port::Server ? p->peer : p;
        if (!client) return st2::PORT_DISCONNECTED;
        if (reserved) {
            auto& all = client->reserves;
            auto it = std::find_if(all.begin(), all.end(), [&](const Port::Reserve& r) { return r.handle == id; });
            if (it == all.end()) return st2::RESERVE_UNKNOWN;
            if (it->out) return st2::RESERVE_IN_USE;
            it->out = true;
        }
        m = new_message(client, !side);
        if (reserved) m->reserve = id;
        m->type = flags & ALPC_MSGFLG_RELEASE_MESSAGE ? LPC_DATAGRAM : LPC_REQUEST;
    }
    put(m, o, side);
    u16 sent;
    std::memcpy(&sent, o.data.data() + pm::Type, 2);
    m->marks = sent & LPC_NO_IMPERSONATE;
    m->to_server = !side;
    m->final = flags & ALPC_MSGFLG_RELEASE_MESSAGE;
    m->waited[side] = flags & ALPC_MSGFLG_SYNC_REQUEST;
    m->arrived = false;
    trace("sends to", p, m->id, m->type, m->data.size());
    if (flags & ALPC_MSGFLG_SYNC_REQUEST) wait_id = m->id;
    {
        static int role = -1;
        static std::atomic<int> ss_n{0};
        if (role < 0) {
            const auto& ip = process().image_path;
            role = (ip.find(u"sihost") != std::u16string::npos) ? 1
                 : (ip.find(u"ShellAppRuntime") != std::u16string::npos) ? 2
                 : (ip.find(u"SystemSettings") != std::u16string::npos) ? 3 : 0;
        }
        Port* cp = p->connection ? p->connection : p;
        const std::string pname = cp && cp->cell ? narrow(str(cp->cell->name)) : "?";
        const bool is_coreui = pname.find("CoreUI") != std::string::npos;
        const bool is_cmr = pname.find("CoreMessagingRegistrar") != std::string::npos;
        const bool is_cmr_interesting = is_cmr && (id == 0 || m->id >= 0x6000) &&
            (m->data.size() != 148 && m->data.size() != 88 && m->data.size() != 96 && m->data.size() != 80);
        if ((role && ss_n < 400 && (is_coreui || is_cmr) && !is_cmr) ||
            (is_cmr && (is_cmr_interesting || (role && (m->data.size() >= 240 || (role == 3 && m->id >= 0x5000)) && ss_n < 400)))) {
            if (!is_cmr_interesting) ss_n++;
            u32 w0 = 0, w1 = 0, w2 = 0;
            if (is_cmr && m->data.size() >= pm::Size + 0x34) std::memcpy(&w0, m->data.data() + pm::Size + 0x28, 4);
            if (is_cmr && m->data.size() >= pm::Size + 0x38) std::memcpy(&w1, m->data.data() + pm::Size + 0x2c, 4);
            if (is_cmr && m->data.size() >= pm::Size + 0x3c) std::memcpy(&w2, m->data.data() + pm::Size + 0x30, 4);
            std::string tag;
            if (is_cmr && m->data.size() >= pm::Size + 0x38) {
                for (size_t off = pm::Size; off + 16 < m->data.size(); off += 2) {
                    if (m->data[off] == 'S' && m->data[off+1] == 0 && m->data[off+2] == 'y' && m->data[off+3] == 0 &&
                        m->data[off+4] == 's' && m->data[off+5] == 0) {
                        for (size_t k = off; k + 1 < m->data.size() && tag.size() < 80; k += 2) {
                            u16 ch = m->data[k] | (m->data[k+1] << 8);
                            if (ch < 32 || ch > 126) break;
                            tag.push_back((char)ch);
                        }
                        break;
                    }
                }
            }
            if (is_cmr && (tag.find("ApplicationActivation") != std::string::npos || tag.find("WindowManagement") != std::string::npos ||
                           (!role && m->id >= 0x8000) || (role == 3 && m->id >= 0x5000) || w1 == 0x1a0000 || w1 == 0x1d0000)) {
                std::string hx;
                for (size_t k = pm::Size + 0x28; k + 4 <= m->data.size() && k < pm::Size + 0x90; k += 4) {
                    u32 v = 0; std::memcpy(&v, m->data.data() + k, 4);
                    char buf[12]; std::snprintf(buf, sizeof(buf), "%x ", v); hx += buf;
                }
                PN_INFO("[cmr] r=%d %s k=%d id=%x o=%x f=%x t=%x cli=%llu len=%zu %s|%s",
                        role, (flags & ALPC_MSGFLG_SYNC_REQUEST) ? "S" : "A", (int)p->kind, m->id, id, flags, m->type,
                        (unsigned long long)(p->kind == Port::Server && p->peer ? p->peer->tid : p->tid),
                        m->data.size(), hx.c_str(), tag.c_str());
            } else if (!is_cmr) {
                std::string hx;
                if (m->data.size() >= pm::Size + 8) {
                    for (size_t k = pm::Size; k + 4 <= m->data.size() && k < pm::Size + 0x30; k += 4) {
                        u32 v = 0; std::memcpy(&v, m->data.data() + k, 4);
                        char buf[12]; std::snprintf(buf, sizeof(buf), "%x ", v); hx += buf;
                    }
                }
                PN_INFO("[cui] r=%d %s k=%d id=%x tid=%llu o=%x f=%x t=%x srv=%llu len=%zu vw=%llx att=%zu p=%s |%s",
                        role, (flags & ALPC_MSGFLG_SYNC_REQUEST) ? "S" : "A", (int)p->kind, m->id,
                        (unsigned long long)m->tid, id, flags, m->type,
                        (unsigned long long)(cp ? cp->pid : 0), m->data.size(),
                        (unsigned long long)o.view, o.attached.size(),
                        pname.substr(pname.size() > 14 ? pname.size() - 14 : 0).c_str(), hx.c_str());
            }
        }
        if (role == 3 && !is_cmr && !is_coreui && ss_n < 150 && m->id >= 0x1e00) {
            ss_n++;
            PN_INFO("[ss-alpc] %s id=%x o=%x srv=%llu len=%zu p=%s",
                    (flags & ALPC_MSGFLG_SYNC_REQUEST) ? "S" : "A", m->id, id,
                    (unsigned long long)(cp ? cp->pid : 0), m->data.size(), pname.c_str());
        }
    }
    // What the program sent now has its identity. One that names a reserve keeps that: rpcrt4 sends the same once more.
    if (!reserved) message_id(send, short_message(flags)) = m->id;
    // Its context too: rpcrt4 cancels an asynchronous call by it, and waits until it is there.
    if (Attribute a = attribute(attrs, ATTR_CONTEXT); a && (*gp<u32>(attrs + 4) & ATTR_CONTEXT)) {
        a.word(0x10, 0);
        a.word(0x14, m->id);
        a.word(0x18, 0);
    }
    deliver(m);
    wake_self();
    return st::SUCCESS;
}

// The security reference monitor. lsass connects to its command port to say who logs on and
// what to audit, and expects a connection from it in return.
// The Power service connects to the kernel's power manager in the same way, and only listens.
std::shared_ptr<Object> connect_monitor(bool power) {
    auto o = std::make_shared<PortObject>(nullptr);
    o->monitor = true;
    if (power) return o;
    std::lock_guard lk(wait_mutex());
    Guard g;
    Cell* cell = ke::find_name(u"\\SeLsaCommandPort");
    if (cell && cell->port) {
        Port* p = shm_new<Port>();
        p->kind = Port::Client;
        p->connection = cell->port;
        p->connection->refs++;
        p->pid = 4;
        p->tid = 8;
        p->token = system_token_state();
        p->cell = ke::new_port_cell();  // no process holds it, so it stays
        p->cell->port = p;
        AlpcMessage* m = new_message(p, true);
        m->type = LPC_CONNECTION_REQUEST;
        m->pid = p->pid;
        m->tid = p->tid;
        m->data.assign(pm::Size, 0);
        m->data[pm::TotalLength] = pm::Size;
        deliver(m);
        wake_self();
    }
    return o;
}

NTSTATUS monitor_send(Call& c) {
    u64 send = c.arg(2), recv = c.arg(4);
    // There is never a message from the kernel.
    if (!send) return wait_until(c, c.arg(7), false, [] { return false; });
    u16 total = *gp<u16>(send + pm::TotalLength), len = *gp<u16>(send + pm::DataLength);
    PN_TRACE("    monitor command %x, %u bytes", len >= 4 ? *gp<u32>(send + pm::Size) : 0, len);
    if (recv) {
        if (recv != send) std::memmove(gp<void>(recv), gp<void>(send), total);
        *gp<u16>(recv + pm::Type) = LPC_REPLY;
        if (len >= 4) *gp<u32>(recv + pm::Size) = st::SUCCESS;
    }
    return st::SUCCESS;
}

// The session manager, whose place the kernel takes. The local session manager service has it start
// csrss and winlogon for a session: SM_API_MSG {header, request, status, session, ..., at 0x138 the ids
// of the two processes}. The kernel stands in for these too.
void stand_in_connect(u64 pid, Port::StandIn as) {
    // The service takes nobody in before it is done with its own part, which it is not yet.
    Port* p = nullptr;
    for (int i = 0; i < 200; ++i, ::usleep(20000)) {
        std::lock_guard lk(wait_mutex());
        Guard g;
        if (p && p->accepted > 0) return;
        if (p && !p->accepted) continue;
        Cell* cell = ke::find_name(as == Port::Csrss ? u"\\SmSsWinStationApiPort" : u"\\RPC Control\\LSMApi");
        if (!cell || !cell->port || cell->port->kind != Port::Connection) continue;
        p = shm_new<Port>();
        p->kind = Port::Client;
        p->stand_in = as;
        p->connection = cell->port;
        p->connection->refs++;
        p->pid = pid;
        p->tid = pid + 4;
        p->token = as == Port::Logon ? user_token_state() : system_token_state(pid == ke::csrss_pid(0) ? 0 : 1);
        p->cell = ke::new_port_cell();  // no process holds it, so it stays
        p->cell->port = p;
        AlpcMessage* m = new_message(p, true);
        m->type = LPC_CONNECTION_REQUEST;
        m->pid = p->pid;
        m->tid = p->tid;
        u32 len = as == Port::Csrss ? 0x10 : 0;
        m->data.assign(pm::Size + len, 0);
        m->data[pm::DataLength] = static_cast<u8>(len);
        m->data[pm::TotalLength] = static_cast<u8>(pm::Size + len);
        if (len) m->data[pm::Size] = 1;
        deliver(m);
        wake_self();
    }
}

// The power dependency coordinator, a driver that keeps the system awake for who asks. Android decides that here: every
// request comes back as it was, which its clients take for a yes.
NTSTATUS pdc_send(Call& c) {
    u64 send = c.arg(2), recv = c.arg(4);
    if (!send) return wait_until(c, c.arg(7), false, [] { return false; });
    PN_TRACE("    power dependency coordinator, %u bytes", *gp<u16>(send + pm::DataLength));
    if (!recv) return st::SUCCESS;
    if (recv != send) std::memmove(gp<void>(recv), gp<void>(send), *gp<u16>(send + pm::TotalLength));
    *gp<u16>(recv + pm::Type) = LPC_REPLY;
    return st::SUCCESS;
}

NTSTATUS sessions_send(Call& c) {
    u64 send = c.arg(2), recv = c.arg(4);
    if (!send) return wait_until(c, c.arg(7), false, [] { return false; });
    u16 total = *gp<u16>(send + pm::TotalLength), len = *gp<u16>(send + pm::DataLength);
    u32 request = len >= 12 ? *gp<u32>(send + pm::Size) : 0;
    PN_TRACE("    session manager request %u, session %x", request, len >= 12 ? *gp<u32>(send + 0x30) : 0);
    if (!recv) return st::SUCCESS;
    if (recv != send) std::memmove(gp<void>(recv), gp<void>(send), total);
    *gp<u16>(recv + pm::Type) = LPC_REPLY;
    if (len < 12) return st::SUCCESS;
    *gp<u32>(recv + 0x2C) = st::SUCCESS;
    if (request == 5 && total >= 0x148) {
        if (*gp<u32>(recv + 0x30) == ~0u) *gp<u32>(recv + 0x30) = 1;  // the only one with a user
        bool user = *gp<u32>(recv + 0x30) != 0;
        *gp<u64>(recv + 0x138) = user ? 0x40 : 0x30;
        *gp<u64>(recv + 0x140) = ke::csrss_pid(user);
        std::thread(stand_in_connect, ke::csrss_pid(user), Port::Csrss).detach();
        if (user) std::thread(stand_in_connect, 0x40, Port::Terminal).detach();
    }
    return st::SUCCESS;
}

std::atomic<bool> g_reads_events{false};

// Whether a port is one of Windows' services', which then start and get the time they need.
bool wait_for_service(const std::u16string& name) {
    static const std::u16string rpc = u"\\RPC CONTROL\\";
    std::u16string upper = upcase(name);
    if (upper.compare(0, rpc.size(), rpc) != 0) return false;
    std::u16string port = upper.substr(rpc.size());
    bool com = port == u"EPMAPPER" || port == u"ACTKERNEL";
    if (!com && port != u"NTSVCS" && port != u"LSAPOLICYLOOKUP" && port != u"LSARPC_ENDPOINT" && port != u"LSASSPIRPC" &&
        port != u"SAMSS LPC" && port != u"PROTECTED_STORAGE" && port != u"UMPO" && port != u"LSMAPI" && port != u"EVENTLOG" && port != u"DNSRESOLVER")
        return false;
    // Who asks lsass about the user has to find the user logged on. Who has it protect data does, too: it crashes at that until it
    // knows its own accounts.
    bool accounts = port == u"LSAPOLICYLOOKUP" || port == u"LSARPC_ENDPOINT" || port == u"LSASSPIRPC" || port == u"SAMSS LPC" ||
                    port == u"PROTECTED_STORAGE";
    bool there;
    {
        std::lock_guard lk(wait_mutex());
        Guard g;
        there = ke::find_name(name) != nullptr;
    }
    if (there && !com && !accounts) return true;
    // The loader of the visual style starts no services, but has data protected if it finds lsass.
    if (there && accounts && win32k::theme_loader()) wait_for_logon();
    // Many programs write an event as they start. Nobody who only writes waits for a log nobody reads.
    if (port == u"EVENTLOG" && !g_reads_events) return false;
    if (!win32k::want_services()) return false;
    if (accounts) wait_for_logon();
    if (port == u"EVENTLOG") win32k::want_event_log();  // not one of those that start by themselves
    // The services are other processes, which wake nobody here when they create a name. Who was not there after 15 seconds has most likely
    // ended, and RPC asks four times: only the first one waits that long, or the desktop would come a minute later (#461).
    static std::mutex missed_mu;
    static std::set<std::u16string> missed;
    int turns = 1000;
    {
        std::lock_guard lk(missed_mu);
        if (missed.count(port)) turns = 30;
    }
    for (int i = 0, late = 0; i < turns; ++i) {
        {
            std::lock_guard lk(wait_mutex());
            Guard g;
            // services.exe signals this event when the automatic services run.
            Cell* cell = ke::find_name(com ? u"\\BaseNamedObjects\\SC_AutoStartComplete" : name);
            if (cell && !com) return true;
            if (cell && cell->state) {
                // The one that knows the sessions comes right after them. COM asks it for the user when it has to start a
                // program, and without an answer the call fails: Explorer, opened that early, ended. It is ready before it hears of the
                // user (stand_in_connect), and says until then that there is no token.
                Cell* sessions = ke::find_name(u"\\BaseNamedObjects\\TermSrvReadyEvent");
                const bool user = !process().session || user_is_announced();
                if ((sessions && sessions->state && user) || ++late > 330) return true;
            }
        }
        ::usleep(15000);
    }
    {
        std::lock_guard lk(missed_mu);
        missed.insert(port);
    }
    PN_INFO("[port] Windows' services did not come up for %s", narrow(name).c_str());
    return false;
}

NTSTATUS connect(Call& c, u64 out, const std::u16string& name, u64 port_attrs, u32 flags, u64 msg, u64 len_ptr,
                 u64 out_attrs, u64 in_attrs, u64 timeout) {
    // The Themes service does not run: uxtheme finds the visual style in the session without it. It takes
    // an error for a sign that there is no composition either, and then lays window frames out itself. A
    // connection that succeeds and gives no port leaves it on its own and lets it ask the window manager.
    if (name == u"\\ThemeApiPort") return st::SUCCESS;
    std::u16string upper = upcase(name);
    // Windows' own translator looks here for what it translated of a program before. The program does not wait for it: it is there for the
    // next one.
    if (upper == u"\\{BEC19D6F-D7B2-41A8-860C-8787BB964F2D}") win32k::want_translations();
    if (upper == u"\\SERMCOMMANDPORT" || upper == u"\\POWERPORT") {
        put_word(out, handles().insert(connect_monitor(upper == u"\\POWERPORT"), 0x1F0001));
        return st::SUCCESS;
    }
    if (upper == (process().session ? u"\\SESSIONS\\1\\WINDOWS\\DWMAPIPORT" : u"\\WINDOWS\\DWMAPIPORT")) {
        auto port = std::make_shared<PortObject>(nullptr);
        port->dwm = true;
        put_word(out, handles().insert(port, 0x1F0001));
        return st::SUCCESS;
    }
    if (upper == u"\\PDCPORT") {
        auto port = std::make_shared<PortObject>(nullptr);
        port->pdc = true;
        put_word(out, handles().insert(port, 0x1F0001));
        return st::SUCCESS;
    }
    if (upper == u"\\SMAPIPORT") {
        auto port = std::make_shared<PortObject>(nullptr);
        port->sessions = true;
        put_word(out, handles().insert(port, 0x1F0001));
        return st::SUCCESS;
    }
    Outgoing o;
    if (msg) {
        NTSTATUS s = gather(msg, out_attrs, o, short_message(flags));
        if (!nt_success(s)) return s;
    } else {
        o.data.assign(pm::Size, 0);
        o.data[pm::TotalLength] = pm::Size;
    }
    std::shared_ptr<Object> obj;
    Port* p;
    u32 id;
    wait_for_service(name);
    {
        std::lock_guard lk(wait_mutex());
        Guard g;
        Cell* cell = ke::find_name(name);
        if (!cell || cell->type != ObjType::Port || !cell->port || cell->port->kind != Port::Connection) {
            PN_INFO("[port] %s not found", narrow(name).c_str());
            return st::OBJECT_NAME_NOT_FOUND;
        }
        if (name.find(u"CoreUI") != std::u16string::npos || name.find(u"Window") != std::u16string::npos ||
            name.find(u"Nav") != std::u16string::npos ||
            ((process().image_path.find(u"sihost") != std::u16string::npos ||
              process().image_path.find(u"SystemSettings") != std::u16string::npos ||
              process().image_path.find(u"ShellAppRuntime") != std::u16string::npos) &&
             name.find(u"epmapper") == std::u16string::npos)) {
            PN_INFO("[alpc] connect %s from pid=%llu tid=%llu -> srv=%llu", narrow(name).c_str(),
                    (unsigned long long)process().pid, (unsigned long long)(c.th ? c.th->tid : 0),
                    (unsigned long long)cell->port->pid);
        }
        p = shm_new<Port>();
        p->kind = Port::Client;
        p->connection = cell->port;
        p->connection->refs++;
        p->pid = process().pid;
        p->tid = c.th->tid;
        p->token = token_state(effective_token().get());
        if (port_attrs) {
            p->flags = *gp<u32>(port_attrs);
            p->dynamic = *gp<u8>(port_attrs + 0xC);  // SecurityQos.ContextTrackingMode
            p->max_message = *gp<u64>(port_attrs + 0x10);
            PN_TRACE("    port flags %x, level %u, tracking %u, effective only %u", p->flags, *gp<u32>(port_attrs + 8),
                     *gp<u8>(port_attrs + 0xC), *gp<u8>(port_attrs + 0xD));
        }
        obj = make_port(p);
        AlpcMessage* m = new_message(p, true);
        put(m, o, false);
        m->type = LPC_CONNECTION_REQUEST;
        m->waited[0] = flags & ALPC_SYNC_CONNECTION;
        id = m->id;
        trace("connects to", p, id, m->type, m->data.size());
        deliver(m);
        wake_self();
    }
    if (!(flags & ALPC_SYNC_CONNECTION)) {
        put_word(out, handles().insert(obj, 0x1F0001));
        return st::SUCCESS;
    }
    Incoming in;
    bool ok = false;
    NTSTATUS s = wait_until(c, timeout, false, [&] {
        auto it = alpc().messages.find(id);
        AlpcMessage* m = it == alpc().messages.end() ? nullptr : it->second;
        if (m && !m->arrived && !m->failed) return false;
        ok = p->accepted > 0;
        if (m && m->arrived) {
            m->waited[0] = false;
            take(m, in);
        } else if (m) {
            destroy(m);
        }
        return true;
    });
    if (s != st::SUCCESS) {
        std::lock_guard lk(wait_mutex());
        Guard g;
        if (auto it = alpc().messages.find(id); it != alpc().messages.end()) it->second->waited[0] = false;
        return s;
    }
    if (!ok) return st2::PORT_CONNECTION_REFUSED;
    if (msg && in.data.size() >= pm::Size) {
        const bool brief = short_message(flags);
        const u64 size = room_for(in.data.size(), brief);
        if (!len_ptr || *gp<u64>(len_ptr) >= size) give(p, in, msg, in_attrs, brief);
        if (len_ptr) *gp<u64>(len_ptr) = size;
    }
    put_word(out, handles().insert(obj, 0x1F0001));
    return st::SUCCESS;
}

}  // namespace

void alpc_reads_events() { g_reads_events = true; }

void alpc_event_log() {
    alpc_reads_events();
    wait_for_service(u"\\RPC Control\\eventlog");
}

// On Windows it always runs. Here it starts with the first program that has its client's DLL, which finds it through RPC's endpoint mapper
// and would only hear that there is none.
void alpc_task_scheduler() {
    if (upcase(process().image_path).ends_with(u"\\SVCHOST.EXE")) return;  // it may be the one that is to start
    if (!win32k::want_services()) return;
    for (int i = 0; i < 1000 && !win32k::want_scheduler(); ++i) ::usleep(15000);
}

// The User Manager knows of nobody until winlogon tells it who has logged on, and who asks it for the user hears that there is no such
// logon session. It starts with the first program that has its client's DLL: then "pntshell.exe present" makes winlogon's call, and who
// comes to ask waits for that.
void alpc_user_manager(bool starts) {
    const std::u16string who = upcase(process().image_path);
    if (starts) {
        if (who.ends_with(u"\\SVCHOST.EXE")) win32k::user_manager_starts();
        return;
    }
    if (who.ends_with(u"\\PNTSHELL.EXE")) return;  // it may be the one that tells
    if (win32k::want_services())  // not a service, which may be the one that is to start
        for (int i = 0; i < 1000 && !win32k::want_user_manager(); ++i) ::usleep(15000);
    for (int i = 0; i < 500 && !win32k::user_manager_ready(); ++i) ::usleep(10000);
}

bool PortObject::signaled(Thread*) const {
    Guard g;
    return port && (!port->queue.empty() || port->disconnected);
}

std::shared_ptr<Object> alpc_port_object(Cell* c) { return std::make_shared<PortObject>(c->port); }

void alpc_port_gone(Port* p) {
    p->cell = nullptr;
    disconnect(p);
    if (p->kind == Port::Connection) {
        std::vector<AlpcMessage*> all(p->queue.begin(), p->queue.end());
        p->queue.clear();
        for (AlpcMessage* m : all) {
            if (m->waited[0]) {
                m->failed = true;
                wake(m->client);
            } else if (m->type == LPC_REQUEST) {
                give_back(m);
            } else {
                destroy(m);
            }
        }
    } else {
        std::vector<AlpcMessage*> all(p->queue.begin(), p->queue.end());
        p->queue.clear();
        for (AlpcMessage* m : all) destroy(m);
        // The link holds both ends.
        if (Port* q = p->peer) {
            p->peer = nullptr;
            q->peer = nullptr;
            unref(q);
            unref(p);
        }
    }
    drop_views(p);
    unref(p);
}

void alpc_announce() {
    Guard g;
    for (auto& o : ke::local_ports()) {
        auto* p = static_cast<PortObject*>(o.get());
        if (!p->port || !p->completion) continue;
        for (; p->announced != p->port->arrivals; ++p->announced) iocp_post(p->completion.get(), p->key, 0, 0, 0);
    }
}

void alpc_closed(const std::shared_ptr<Object>& o) {
    for (auto& [h, e] : handles().snapshot())
        if (e.obj == o) return;
    auto* p = static_cast<PortObject*>(o.get());
    std::shared_ptr<Object> completion;  // released outside the lock
    std::lock_guard lk(wait_mutex());
    Guard g;
    if (!p->completion) return;
    iocp_forget(p->completion.get(), p->key);
    completion = std::move(p->completion);
}

void alpc_deferred(u64 work) {
    if (!work || !(*gp<u32>(work + 0x14) & 1)) return;
    NTSTATUS s;
    auto po = port_of(*gp<u64>(work + 8), s);
    u32 id = 0;
    if (po && po->port) s = send_message(po->port, *gp<u32>(work + 0x10), *gp<u64>(work), 0, id);
    if (!nt_success(s)) PN_INFO("[alpc] a worker's last message was not sent: %08x", s);
}

// ---- services -----------------------------------------------------------------------------

// NtAlpcCreatePort(PortHandle, ObjectAttributes, PortAttributes)
NTSYS(NtAlpcCreatePort) {
    std::u16string path;
    NTSTATUS s = object_path(c.arg(1), path);
    if (!nt_success(s)) return s;
    std::lock_guard lk(wait_mutex());
    Guard g;
    if (!path.empty() && ke::find_name(path)) return st::OBJECT_NAME_COLLISION;
    Port* p = shm_new<Port>();
    p->pid = process().pid;
    p->server_session = process().session;
    p->token = token_state(process_token().get());
    if (u64 a = c.arg(2)) {
        p->flags = *gp<u32>(a);
        p->max_message = *gp<u64>(a + 0x10);
    }
    auto o = make_port(p);
    if (!path.empty()) ke::set_name(p->cell, path);
    PN_INFO("[port] created %s", narrow(path).c_str());
    put_word(c.arg(0), handles().insert(o, 0x1F0001));
    return st::SUCCESS;
}

// NtAlpcConnectPort(PortHandle, PortName, ObjectAttributes, PortAttributes, Flags, RequiredServerSid,
//                   ConnectionMessage, BufferLength, OutMessageAttributes, InMessageAttributes, Timeout)
NTSYS(NtAlpcConnectPort) {
    return connect(c, c.arg(0), read_ustr(c.arg(1)), c.arg(3), c.arg32(4), c.arg(6), c.arg(7), c.arg(8), c.arg(9),
                   c.arg(10));
}

// NtAlpcConnectPortEx(PortHandle, ConnectionPortObjectAttributes, ClientPortObjectAttributes, PortAttributes,
//                     Flags, ServerSecurityRequirements, ConnectionMessage, BufferLength, Out, In, Timeout)
NTSYS(NtAlpcConnectPortEx) {
    std::u16string path;
    NTSTATUS s = object_path(c.arg(1), path);
    if (!nt_success(s)) return s;
    return connect(c, c.arg(0), path, c.arg(3), c.arg32(4), c.arg(6), c.arg(7), c.arg(8), c.arg(9), c.arg(10));
}

// NtAlpcAcceptConnectPort(PortHandle, ConnectionPortHandle, Flags, ObjectAttributes, PortAttributes,
//                         PortContext, ConnectionRequest, ConnectionMessageAttributes, AcceptConnection)
NTSYS(NtAlpcAcceptConnectPort) {
    u64 msg = c.arg(6);
    bool accept = c.flag(8);
    Outgoing o;
    NTSTATUS s = gather(msg, c.arg(7), o, short_message(c.arg32(2)));
    if (!nt_success(s)) return s;
    u32 id = message_id(msg, short_message(c.arg32(2)));
    auto request = [&]() -> AlpcMessage* {
        auto it = alpc().messages.find(id);
        return it == alpc().messages.end() || (it->second->type & 0xFFF) != LPC_CONNECTION_REQUEST ? nullptr : it->second;
    };
    std::shared_ptr<Object> obj;
    {
        std::lock_guard lk(wait_mutex());
        Guard g;
        AlpcMessage* m = request();
        if (!m) return st2::LPC_REPLY_MISMATCH;
        if (accept) {
            Port* client = m->client;
            Port* p = shm_new<Port>();
            p->kind = Port::Server;
            p->connection = client->connection;
            p->connection->refs++;
            p->context = client->context = c.arg(5);
            p->peer = client;
            client->peer = p;
            client->refs++;
            p->refs++;
            if (u64 a = c.arg(4)) {
                p->flags = *gp<u32>(a);
                p->max_message = *gp<u64>(a + 0x10);
            }
            obj = make_port(p);
            if (!client->cell) p->disconnected = client->disconnected = true;
        }
    }
    // The handle has to be in place before the client hears of it: its first request may reach another
    // thread of the server while this one is still on its way out.
    if (accept) put_word(c.arg(0), handles().insert(obj, 0x1F0001));
    {
        std::lock_guard lk(wait_mutex());
        Guard g;
        AlpcMessage* m = request();
        if (!m) return accept ? st::SUCCESS : st2::LPC_REPLY_MISMATCH;  // the client has gone
        m->client->accepted = accept ? 1 : -1;
        put(m, o, true);
        m->type = LPC_CONNECTION_REPLY;
        m->to_server = false;
        m->final = true;
        deliver(m);
        wake_self();
    }
    return st::SUCCESS;
}

// What one of the kernel's own ports still has to say after NtAlpcDisconnectPort.
bool read_closing(Call& c, PortObject& po) {
    const u64 recv = c.arg(4);
    {
        std::lock_guard lk(wait_mutex());
        if (!recv || !po.closing) return false;
        po.closing = false;
    }
    Incoming in;
    in.pid = process().pid;
    in.tid = c.th->tid;
    in.data.assign(pm::Size, 0);
    in.data[pm::TotalLength] = pm::Size;
    in.data[pm::Type] = LPC_PORT_CLOSED;
    give(nullptr, in, recv, c.arg(6), short_message(c.arg32(1)));
    return true;
}

// NtAlpcSendWaitReceivePort(PortHandle, Flags, SendMessage, SendMessageAttributes, ReceiveMessage,
//                           BufferLength, ReceiveMessageAttributes, Timeout)
NTSYS(NtAlpcSendWaitReceivePort) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po) return s;
    if (!po->port) {
        if (!c.arg(2) && read_closing(c, *po)) return st::SUCCESS;
        return po->pdc ? pdc_send(c) : po->sessions ? sessions_send(c) : po->dwm ? dwm_send(c) : po->monitor ? monitor_send(c) : csr_send(c);
    }
    Port* p = po->port;
    u32 flags = c.arg32(1);
    u64 recv = c.arg(4), len_ptr = c.arg(5);
    u32 wait_id = 0;
    int side = p->kind != Port::Client;  // 1: we are the server
    if (c.arg(2)) {
        s = send_message(p, flags, c.arg(2), c.arg(3), wait_id);
        if (!nt_success(s)) return s;
    }
    if (!recv) return st::SUCCESS;

    u64 room = len_ptr ? *gp<u64>(len_ptr) : 0xFFFF;
    Incoming in;
    NTSTATUS result = st::SUCCESS;
    u8 req_snap[256] = {};
    u32 req_snap_len = 0;
    if (wait_id && c.arg(2)) {
        u16 total = *gp<u16>(c.arg(2) + pm::TotalLength);
        req_snap_len = std::min<u32>(total, sizeof(req_snap));
        std::memcpy(req_snap, gp<void>(c.arg(2)), req_snap_len);
    }
    auto wait_t0 = wait_id ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    if (c.th && c.th->tid == g_dbg_tid.load(std::memory_order_relaxed)) {
        Port* cp = p->connection ? p->connection : p;
        char ebuf[192];
        std::snprintf(ebuf, sizeof(ebuf), "wid=%u k=%d fl=%x to=%lld arr=%u ans=%u t0=%u t1=%u q=%zu p=%s",
                      wait_id, (int)p->kind, flags, (long long)(c.arg(7) ? *gp<i64>(c.arg(7)) : 0),
                      p->arrivals, p->answers, p->taken[0], p->taken[1], p->queue.size(),
                      cp && cp->cell ? narrow(str(cp->cell->name)).c_str() : "?");
        dbg_log_tid("alpc", c, ebuf);
    }
    s = wait_until(c, c.arg(7), flags & ALPC_MSGFLG_WAIT_ALERTABLE, [&] {
        AlpcMessage* m = nullptr;
        if (wait_id) {
            auto it = alpc().messages.find(wait_id);
            if (it != alpc().messages.end() && it->second->canceled) {
                it->second->waited[side] = false;
                if (it->second->over || it->second->failed) destroy(it->second);
                result = st2::MESSAGE_LOST;
                return true;
            }
            if (it == alpc().messages.end() || it->second->failed || (p->disconnected && !it->second->arrived)) {
                if (it != alpc().messages.end()) destroy(it->second);
                result = st2::PORT_DISCONNECTED;
                return true;
            }
            if (!it->second->arrived) return false;
            m = it->second;
        } else {
            if (p->queue.empty()) {
                if (p->disconnected) {
                    result = st2::PORT_DISCONNECTED;
                    return true;
                }
                // A port whose messages are announced at a completion port (or watched via WaitCompletionPacket,
                // as CoreMessaging.dll does) has them fetched, and nobody waits here, whatever the timeout: another
                // thread may have been faster.
                if (po->completion || po->watched) {
                    result = st::UNSUCCESSFUL;
                    return true;
                }
                return false;
            }
            m = p->queue.front();
        }
        const u64 size = room_for(m->data.size(), short_message(flags));
        if (len_ptr) *gp<u64>(len_ptr) = size;
        if (size > room) {
            result = st::BUFFER_TOO_SMALL;
            return true;
        }
        if (wait_id) {
            m->waited[side] = false;
        } else {
            p->queue.pop_front();
            // The threads of a program work on messages at the same time. By this number the one that learns that the other side is
            // gone knows how many others it has to wait for, before it frees what it has of the connection. A client counts the
            // answers that threads waited for, too, as NtAlpcQueryInformation does. A server does not count the request to
            // connect: with it, the wait never ends.
            if (m->type != LPC_CONNECTION_REQUEST) in.sequence = ++m->client->taken[m->to_server] + (m->to_server ? 0 : p->answers);
        }
        trace("receives from", p, m->id, m->type, m->data.size());
        take(m, in);
        return true;
    });
    if (wait_id) {
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - wait_t0).count();
        Port* cp = p->connection ? p->connection : p;
        const std::string pname = cp && cp->cell ? narrow(str(cp->cell->name)) : "?";
        static int is_sihost_r = -1;
        static std::atomic<int> sh_rep_n{0};
        if (is_sihost_r < 0) is_sihost_r = (process().image_path.find(u"sihost") != std::u16string::npos) ? 1 : 0;
        const bool dump_umpo = false;
        if (dump_umpo) sh_rep_n++;
        if (ms >= 2000 || dump_umpo) {
            PN_INFO("[%s] wait_id=%x port=%s srv=%llu ctid=%llu rtid=%llu waited=%lldms s=%x res=%x req_len=%u rep_len=%zu",
                    dump_umpo ? "alpc-umpo" : "alpc-slow", wait_id, pname.c_str(), (unsigned long long)(cp ? cp->pid : 0),
                    (unsigned long long)(c.th ? c.th->tid : 0), (unsigned long long)in.tid, (long long)ms, s, result,
                    req_snap_len, in.data.size());
            std::string hreq, hrep;
            char tmp[16];
            for (u32 i = 0; i + 4 <= std::min<u32>(req_snap_len, dump_umpo ? 128 : 256); i += 4) {
                u32 v; std::memcpy(&v, req_snap + i, 4);
                std::snprintf(tmp, sizeof(tmp), "%08x ", v); hreq += tmp;
            }
            for (size_t i = 0; i + 4 <= std::min<size_t>(in.data.size(), dump_umpo ? 128 : 160); i += 4) {
                u32 v; std::memcpy(&v, in.data.data() + i, 4);
                std::snprintf(tmp, sizeof(tmp), "%08x ", v); hrep += tmp;
            }
            if (!hreq.empty()) PN_INFO("[%s] req: %s", dump_umpo ? "alpc-umpo" : "alpc-slow", hreq.c_str());
            if (!hrep.empty()) PN_INFO("[%s] rep: %s", dump_umpo ? "alpc-umpo" : "alpc-slow", hrep.c_str());
#ifndef __x86_64__
            if (ms >= 2000) {
                std::string stk;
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
                PN_INFO("[alpc-slow] stk: %s", stk.c_str());
            }
#endif
        }
    }
    if (s != st::SUCCESS) {
        if (s != st::TIMEOUT && s != st::USER_APC) {
            Port* cp = p->connection ? p->connection : p;
            PN_INFO("[alpc-err] s=%x wait_id=%x k=%d port=%s", s, wait_id, (int)p->kind,
                    cp && cp->cell ? narrow(str(cp->cell->name)).c_str() : "?");
        }
        if (wait_id && s != st::USER_APC) {  // gave up: the answer will be dropped
            std::lock_guard lk(wait_mutex());
            Guard g;
            if (auto it = alpc().messages.find(wait_id); it != alpc().messages.end()) {
                it->second->waited[side] = false;
                if (it->second->over) destroy(it->second);
            }
        }
        return s;
    }
    if (result != st::SUCCESS) {
        Port* cp = p->connection ? p->connection : p;
        PN_INFO("[alpc-err] res=%x wait_id=%x k=%d port=%s", result, wait_id, (int)p->kind,
                cp && cp->cell ? narrow(str(cp->cell->name)).c_str() : "?");
        return result;
    }
    give(p, in, recv, c.arg(6), short_message(flags));
    {
        static int role_rx = -1;
        static std::atomic<int> rx_n{0};
        if (role_rx < 0) {
            const auto& ip = process().image_path;
            role_rx = (ip.find(u"sihost") != std::u16string::npos) ? 1
                    : (ip.find(u"ShellAppRuntime") != std::u16string::npos) ? 2
                    : (ip.find(u"SystemSettings") != std::u16string::npos) ? 3 : 0;
        }
        Port* cp = p->connection ? p->connection : p;
        const std::string pname = cp && cp->cell ? narrow(str(cp->cell->name)) : "?";
        const bool is_cmr_rx = pname.find("CoreMessagingRegistrar") != std::string::npos;
        if (role_rx && rx_n < 400 && (pname.find("CoreUI") != std::string::npos || is_cmr_rx)) {
            rx_n++;
            u32 av = c.arg(6) ? *gp<u32>(c.arg(6) + 4) : 0;
            u32 op = 0;
            if (is_cmr_rx && in.data.size() >= pm::Size + 0x2c)
                std::memcpy(&op, in.data.data() + pm::Size + 0x24, 4);
            std::string hx;
            const bool dump160 = (role_rx == 1 && is_cmr_rx && in.data.size() == 160);
            if (!is_cmr_rx || (in.data.size() == 96 && in.id >= 0x5000) || dump160) {
                const size_t lim = dump160 ? in.data.size() : (pm::Size + 0x38);
                for (size_t k = pm::Size; k + 4 <= in.data.size() && k < lim; k += 4) {
                    u32 v = 0; std::memcpy(&v, in.data.data() + k, 4);
                    char buf[12]; std::snprintf(buf, sizeof(buf), "%x ", v); hx += buf;
                }
            }
            if (dump160 && c.th) {
                g_dbg_tid.store(c.th->tid, std::memory_order_relaxed);
                u16 mt = 0; if (in.data.size() >= 6) std::memcpy(&mt, in.data.data() + 4, 2);
                char ebuf[160];
                std::snprintf(ebuf, sizeof(ebuf), "cmr160 t=%x arr=%u ans=%u seq=%u q=%zu",
                              mt, p->arrivals, p->answers, in.sequence, p->queue.size());
                dbg_log_tid("160-rx", c, ebuf);
            }
            PN_INFO("[cui-rx] r=%d k=%d id=%x tid=%llu from=%llu len=%zu av=%x op=%x vw=%llx att=%zu p=%s |%s",
                    role_rx, (int)p->kind, in.id, (unsigned long long)(c.th ? c.th->tid : 0),
                    (unsigned long long)in.pid, in.data.size(),
                    av, op, (unsigned long long)in.view, in.attached.size(),
                    is_cmr_rx ? "CMR" : pname.substr(pname.size() > 14 ? pname.size() - 14 : 0).c_str(), hx.c_str());
        }
    }
    return st::SUCCESS;
}

NTSYS(NtAlpcDisconnectPort) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po) return s;
    std::lock_guard lk(wait_mutex());
    if (!po->port) {
        // The only message that ever arrives at one of the kernel's own. umpdc waits for it, when a program no longer wants to
        // know that the system sleeps.
        if (po->announced) return st::SUCCESS;
        po->announced = 1;
        po->closing = true;
        if (po->completion) iocp_post(po->completion.get(), po->key, 0, 0, 0);
        wake_self();
        return st::SUCCESS;
    }
    Guard g;
    disconnect(po->port);
    wake_self();
    return st::SUCCESS;
}

// NtAlpcCancelMessage(PortHandle, Flags, ALPC_CONTEXT_ATTR {PortContext, MessageContext, Sequence, MessageId, CallbackId})
//
// The message does not go: who has not looked yet finds it in the queue, empty and marked LPC_CANCELED. For one that has come here the
// answer is STATUS_PENDING. Who works on it hears of it when it answers. The side that waits for its return hears at once, but
// not if it is the one that cancels: that is for CANCEL_TELL.
NTSYS(NtAlpcCancelMessage) {
    constexpr u32 CANCEL_TRY = 1, CANCEL_TELL = 2, CANCEL_WOW64_CALL = 4, CANCEL_CHECK_CONTEXT = 8;
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po || !po->port) return s;
    const u32 flags = c.arg32(1);
    if (flags & ~0xFu) return st::INVALID_PARAMETER;
    const Attribute of{c.arg(2), true, (flags & CANCEL_WOW64_CALL) != 0};
    const u32 id = of.word(0x14);
    std::lock_guard lk(wait_mutex());
    Guard g;
    if (!id) return st2::MESSAGE_NOT_FOUND;
    auto it = alpc().messages.find(id);
    if (it == alpc().messages.end() || of.word(0x18)) return st2::INVALID_MESSAGE;  // the other side is done with it
    AlpcMessage* m = it->second;
    Port* p = po->port;
    const int side = p->kind != Port::Client, sender = !m->to_server;
    if (p != m->client && p != m->client->peer && p != m->client->connection) return st::ACCESS_DENIED;
    if (m->canceled) return st2::REQUEST_CANCELED;
    if ((flags & CANCEL_CHECK_CONTEXT) && of.wide(8) != m->context[side]) return st2::CONTEXT_MISMATCH;
    const bool here = side == m->to_server, waits = queued(m);
    if (m->arrived) return st::PENDING;  // a thread has it already, and only has to wake
    if ((flags & CANCEL_TRY) && here == waits) return here ? st::PENDING : st2::MESSAGE_RETRIEVED;
    trace("cancels at", p, m->id, m->type, m->data.size());
    const bool due = !m->final;
    mark_canceled(m);
    if (m->waited[sender]) {
        wake_reader(sender ? m->client->peer : m->client);
        wake_reader(sender ? m->client->connection : nullptr);
    } else if (due && (sender != side || (flags & CANCEL_TELL))) {
        tell_canceled(m);
    }
    wake_self();
    return here ? st::PENDING : waits ? st::SUCCESS : st2::MESSAGE_RETRIEVED;
}

// NtAlpcSetInformation(PortHandle, Class, Information, Length)
NTSYS(NtAlpcSetInformation) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po) return s;
    u32 cls = c.arg32(1);
    u64 info = c.arg(2);
    switch (cls) {
        case 1: return st::SUCCESS;  // AlpcPortInformation: the attributes again
        case 2: {                    // AlpcAssociateCompletionPortInformation {CompletionKey, CompletionPort}
            auto port = handles().get(*gp<u64>(info + 8));
            if (!port || port->type != ObjType::IoCompletion) return st::INVALID_HANDLE;
            std::lock_guard lk(wait_mutex());
            Guard g;
            po->completion = port;
            po->key = *gp<u64>(info);
            PN_TRACE("    arrivals go to %llx with key %llx", (unsigned long long)*gp<u64>(info + 8), (unsigned long long)po->key);
            // What already waits in the queue counts too.
            if (po->port) po->announced = po->port->arrivals - static_cast<u32>(po->port->queue.size());
            wake_self();
            return st::SUCCESS;
        }
        case 8: case 9: case 10: return st::SUCCESS;  // completion list concurrency, callback object, rundown
    }
    PN_INFO("[alpc] NtAlpcSetInformation class %u not supported", cls);
    return st::NOT_SUPPORTED;
}

// NtAlpcQueryInformation(PortHandle, Class, Information, Length, ReturnLength)
NTSYS(NtAlpcQueryInformation) {
    u32 cls = c.arg32(1), len = c.arg32(3);
    u64 info = c.arg(2);
    u32* ret = out_ptr<u32>(c.arg(4));
    NTSTATUS s = st::SUCCESS;
    std::shared_ptr<PortObject> po;
    if (c.arg(0)) {
        po = port_of(c.arg(0), s);
        if (!po) return s;
    }
    switch (cls) {
        case 0: {  // AlpcBasicInformation {Flags, SequenceNo, PortContext}
            if (len < 0x10 || !po) return st::INFO_LENGTH_MISMATCH;
            const Port* p = po->port;
            *gp<u32>(info) = p ? p->flags : 0;
            // How many messages came, the answers to synchronous requests too. rpcrt4 and umpdc free what they have for a
            // port once they have seen as many.
            u32 seq_out = p ? p->arrivals + p->answers : po->announced;
            *gp<u32>(info + 4) = seq_out;
            *gp<u64>(info + 8) = p ? p->context : 0;
            if (ret) *ret = 0x10;
            if (c.th && c.th->tid == g_dbg_tid.load(std::memory_order_relaxed)) {
                char ebuf[128];
                std::snprintf(ebuf, sizeof(ebuf), "seq=%u arr=%u ans=%u fl=%x",
                              seq_out, p ? p->arrivals : 0, p ? p->answers : 0, p ? p->flags : 0);
                dbg_log_tid("qinfo0", c, ebuf);
            }
            return st::SUCCESS;
        }
        case 3: {  // AlpcConnectedSIDInformation (q: in SID): verify the connected peer matches the expected SID
            if (!po || !info || len < 8) return st::INVALID_PARAMETER;
            u64 token = system_token_state();
            if (po->port) {
                Guard g;
                if (po->port->kind == Port::Client && po->port->connection) token = po->port->connection->token;
                else if (po->port->peer) token = po->port->peer->token;
                else token = po->port->token;
            }
            u8 sid[32];
            const Account acct = make_token(token)->account;
            const u32 n = write_account_sid(reinterpret_cast<u64>(sid), acct);
            if (!AddressSpace::get().readable(info, len)) return st::ACCESS_VIOLATION;
            const Port* named = po->port ? (po->port->connection ? po->port->connection : po->port) : nullptr;
            const std::string pname = named && named->cell ? narrow(str(named->cell->name)) : "";
            const u32 sub0 = len >= 12 ? *gp<u32>(info + 8) : 0;
            const u32 sub_last = len >= 12 ? *gp<u32>(info + len - 4) : 0;
            if (len == n && std::memcmp(gp<void>(info), sid, n) == 0) {
                PN_INFO("[alpc] qinfo(3) port=%s kind=%d len=%u sub=%u..%u peer_acct=%d -> OK",
                        pname.c_str(), po->port ? static_cast<int>(po->port->kind) : -1, len, sub0, sub_last,
                        static_cast<int>(acct));
                return st::SUCCESS;
            }
            // LocalService (S-1-5-19) and NetworkService (S-1-5-20) services run under Account::System in PocketNT.
            if (acct == Account::System && len == 12 && std::memcmp(gp<void>(info), sid, 8) == 0 &&
                (*gp<u32>(info + 8) == 19 || *gp<u32>(info + 8) == 20)) {
                PN_INFO("[alpc] qinfo(3) port=%s kind=%d len=%u sub=%u peer_acct=%d -> OK(svc)",
                        pname.c_str(), po->port ? static_cast<int>(po->port->kind) : -1, len, sub0,
                        static_cast<int>(acct));
                return st::SUCCESS;
            }
            PN_INFO("[alpc] qinfo(3) port=%s kind=%d len=%u sub=%u..%u peer_acct=%d -> MISMATCH",
                    pname.c_str(), po->port ? static_cast<int>(po->port->kind) : -1, len, sub0, sub_last,
                    static_cast<int>(acct));
            return 0xC00002A0;  // STATUS_SERVER_SID_MISMATCH
        }
        case 12: {  // AlpcServerSessionInformation {SessionId, ProcessId}
            if (len < 8 || !po) return st::INFO_LENGTH_MISMATCH;
            if (po->port) {
                Guard g;
                Port* conn = po->port->connection ? po->port->connection : po->port;
                *gp<u32>(info) = conn->server_session;
                *gp<u32>(info + 4) = static_cast<u32>(conn->pid);
            } else {
                // The kernel answers for System, smss and the per-session CSR server.
                if (po->dwm) return st::NOT_SUPPORTED;
                *gp<u32>(info) = po->monitor || po->sessions ? 0 : process().session;
                *gp<u32>(info + 4) = po->monitor ? 4 : po->sessions ? 0x20 : ke::csrss_pid(process().session);
            }
            if (ret) *ret = 8;
            return st::SUCCESS;
        }
    }
    PN_INFO("[alpc] NtAlpcQueryInformation class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

// NtAlpcQueryInformationMessage(PortHandle, PortMessage, Class, Information, Length, ReturnLength)
NTSYS(NtAlpcQueryInformationMessage) {
    u32 cls = c.arg32(2), len = c.arg32(4);
    u64 info = c.arg(3);
    u32* ret = out_ptr<u32>(c.arg(5));
    u64 token = 0;
    {
        Guard g;
        auto it = alpc().messages.find(message_id(c.arg(1)));
        if (it != alpc().messages.end()) token = it->second->token;
    }
    switch (cls) {
        case 0: {  // AlpcMessageSidInformation: the sender's
            u8 sid[32];
            u32 n = write_account_sid(reinterpret_cast<u64>(sid), make_token(token)->account);
            if (ret) *ret = n;
            if (len < n) return st::BUFFER_TOO_SMALL;
            std::memcpy(gp<void>(info), sid, n);
            return st::SUCCESS;
        }
        case 1:  // AlpcMessageTokenModifiedIdInformation
            if (ret) *ret = 8;
            if (len < 8) return st::BUFFER_TOO_SMALL;
            *gp<u64>(info) = 0x1000 + token;
            return st::SUCCESS;
        case 3: {  // AlpcMessageHandleInformation {Index, Flags, Handle, ObjectType, GrantedAccess}
            if (ret) *ret = 0x14;
            if (len < 0x14) return st::INFO_LENGTH_MISMATCH;
            std::lock_guard lk(g_received_mutex);
            auto it = g_received.find(message_id(c.arg(1)));
            if (it == g_received.end() || gp<u32>(info)[0] >= it->second.size()) return st::INVALID_PARAMETER;
            const Received& one = it->second[gp<u32>(info)[0]];
            gp<u32>(info)[1] = 0;
            gp<u32>(info)[2] = static_cast<u32>(one.handle);
            gp<u32>(info)[3] = one.type;
            gp<u32>(info)[4] = one.access;
            return st::SUCCESS;
        }
    }
    PN_INFO("[alpc] NtAlpcQueryInformationMessage class %u not supported", cls);
    return st::INVALID_INFO_CLASS;
}

// ---- who sent it --------------------------------------------------------------------------

static NTSTATUS impersonate(Call& c) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po || !po->port) return s;
    u64 token = 0;
    {
        Guard g;
        auto it = c.arg(1) ? alpc().messages.find(message_id(c.arg(1))) : alpc().messages.end();
        if (it != alpc().messages.end()) token = it->second->token;
        else if (po->port->peer) token = po->port->peer->token;
        else return st::INVALID_PARAMETER;
    }
    auto t = make_token(token);
    t->impersonation = true;
    t->level = 2;
    impersonate_as(*c.th, t);
    return st::SUCCESS;
}

NTSYS(NtAlpcImpersonateClientOfPort) { return impersonate(c); }
NTSYS(NtAlpcImpersonateClientContainerOfPort) { return st::SUCCESS; }

// NtAlpcOpenSenderProcess(ProcessHandle, PortHandle, PortMessage, Flags, DesiredAccess, ObjectAttributes)
NTSYS(NtAlpcOpenSenderProcess) {
    const u64 pid = message_client(c.arg(2)).first;
    std::shared_ptr<Object> p = pid == process().pid ? process_ref() : ke::open_process(pid);
    if (!p) return st::INVALID_CID;
    put_word(c.arg(0), handles().insert(p, c.arg32(4)));
    return st::SUCCESS;
}

// NtAlpcOpenSenderThread(ThreadHandle, PortHandle, PortMessage, Flags, DesiredAccess, ObjectAttributes)
NTSYS(NtAlpcOpenSenderThread) {
    const auto [pid, tid] = message_client(c.arg(2));
    auto t = open_thread(pid, tid);
    if (!t) return st::INVALID_CID;
    put_word(c.arg(0), handles().insert(t, c.arg32(4)));
    return st::SUCCESS;
}

// NtAlpcCreateSecurityContext(PortHandle, Flags, ALPC_SECURITY_ATTR {Flags, QoS, ContextHandle})
NTSYS(NtAlpcCreateSecurityContext) {
    Attribute{c.arg(2), false, programs_own(c.arg(2))}.wide(0x10, new_security_context());
    return st::SUCCESS;
}
NTSYS(NtAlpcDeleteSecurityContext) {  // (PortHandle, Flags, ContextHandle)
    std::lock_guard lk(g_contexts_mutex);
    g_contexts.erase(c.arg(2));
    return st::SUCCESS;
}
NTSYS(NtAlpcRevokeSecurityContext) { return st::SUCCESS; }

// ---- data views and reserves --------------------------------------------------------------

// NtAlpcCreatePortSection(PortHandle, Flags, SectionHandle, SectionSize, AlpcSectionHandle, ActualSectionSize)
NTSYS(NtAlpcCreatePortSection) {
    if (c.arg(2)) {
        PN_INFO("[alpc] a port section over a section handle is not supported");
        return st::NOT_SUPPORTED;
    }
    Guard g;
    put_word(c.arg(4), ++alpc().next_section);
    put_word(c.arg(5), align_up(c.arg(3), kAllocationGranularity));
    return st::SUCCESS;
}
NTSYS(NtAlpcDeletePortSection) { return st::SUCCESS; }

// NtAlpcCreateSectionView(PortHandle, Flags, ALPC_DATA_VIEW_ATTR {Flags, SectionHandle, ViewBase, ViewSize})
NTSYS(NtAlpcCreateSectionView) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po || !po->port) return s;
    const Attribute a{c.arg(2), false, programs_own(c.arg(2))};
    u64 size = align_up(a.wide(0x18), kPage);
    if (!size || size > (64u << 20)) return st::INVALID_PARAMETER;
    u64 block = shm_alloc(size + kPage);
    u64 base = align_up(block, kPage);
    Guard g;
    alpc().views[base] = View{block, size, 1, po->port};
    a.wide(0x10, base);
    a.wide(0x18, size);
    return st::SUCCESS;
}

// NtAlpcDeleteSectionView(PortHandle, Flags, ViewBase)
NTSYS(NtAlpcDeleteSectionView) {
    Guard g;
    auto& v = alpc().views;
    auto it = v.find(c.arg(2));
    if (it == v.end()) return st::INVALID_PARAMETER;
    if (it->second.refs) it->second.refs--;
    if (!it->second.refs) {
        shm_free(it->second.block);
        v.erase(it);
    }
    return st::SUCCESS;
}

// The conversation's port has the reserves of both its ends.
Port* reserving_port(Port* p) { return p && p->kind == Port::Server ? p->peer : p; }

// NtAlpcCreateResourceReserve(PortHandle, Flags, MessageSize, ResourceId)
//
// rpcrt4 tells the server by such a message that a call it waits for was canceled. Without it the calls that come after are never made.
NTSYS(NtAlpcCreateResourceReserve) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po) return s;
    const u64 size = c.arg(2);
    if (c.arg32(1) || size < pm::Size) return st::INVALID_PARAMETER;
    if (size > 0xFFFF) return st::BUFFER_OVERFLOW;
    std::lock_guard lk(wait_mutex());
    Guard g;
    Port* p = reserving_port(po->port);
    if (!p && po->port) return st2::PORT_DISCONNECTED;
    u32 handle = RESERVE | 0x10;
    if (p) {  // not one of the kernel's own, which take every message
        for (const auto& r : p->reserves) handle = std::max(handle, r.handle + 1);
        p->reserves.emplace_back().handle = handle;
    }
    if (c.arg(3)) put_word(c.arg(3), handle);
    return st::SUCCESS;
}

// NtAlpcDeleteResourceReserve(PortHandle, Flags, ResourceId)
NTSYS(NtAlpcDeleteResourceReserve) {
    NTSTATUS s;
    auto po = port_of(c.arg(0), s);
    if (!po) return s;
    const u32 handle = c.arg32(2);
    if (!handle) return st::INVALID_PARAMETER;
    std::lock_guard lk(wait_mutex());
    Guard g;
    if (Port* p = reserving_port(po->port))
        for (auto it = p->reserves.begin(); it != p->reserves.end(); ++it)
            if (it->handle == handle) {
                if (it->gone) return st::DELETE_PENDING;
                if (it->out) it->gone = true;
                else p->reserves.erase(it);
                return st::SUCCESS;
            }
    return st::INVALID_HANDLE;
}

// ---- the kernel as an RPC client -------------------------------------------------------------
// The network store's driver tells the NSI service what changed by calling it, over local RPC. The
// messages are those that rpcrt4 exchanges: a bind, then a request with NDR data, each answered.

void alpc_nsi_service() {
    Port* found = nullptr;
    for (u64 h = 4; h < 0x1000 && !found; h += 4) {
        HandleEntry e;
        if (!handles().entry(h, e) || e.obj->type != ObjType::Port) continue;
        Port* p = static_cast<PortObject*>(e.obj.get())->port;
        if (p && p->kind == Port::Connection && p->cell) found = p;
    }
    if (!found) return;
    std::lock_guard lk(wait_mutex());
    Guard g;
    found->refs++;
    unref(alpc().nsi);
    alpc().nsi = found;
}

namespace {

// Sends one message of the kernel's and waits for what comes back to it.
bool kernel_exchange(Port* p, u16 type, const std::vector<u8>& body, std::vector<u8>& answer) {
    Outgoing o;
    o.data.assign(pm::Size, 0);
    auto* head = reinterpret_cast<u16*>(o.data.data());
    head[0] = static_cast<u16>(body.size());
    head[1] = static_cast<u16>(pm::Size + body.size());
    o.data.insert(o.data.end(), body.begin(), body.end());
    u32 id;
    {
        std::lock_guard lk(wait_mutex());
        Guard g;
        if (p->disconnected) return false;
        AlpcMessage* m = new_message(p, true);
        id = m->id;
        put(m, o, false);
        m->type = type | LPC_KERNELMODE_MESSAGE;
        m->waited[0] = true;
        trace("sends (kernel) to", p, id, m->type, m->data.size());
        deliver(m);
        wake_self();
    }
    for (auto end = Clock::now() + std::chrono::seconds(5);; ::usleep(500)) {
        std::lock_guard lk(wait_mutex());
        Guard g;
        auto it = alpc().messages.find(id);
        if (it == alpc().messages.end()) return p->accepted > 0;
        AlpcMessage* m = it->second;
        if (m->arrived) {
            m->waited[0] = false;
            Incoming in;
            take(m, in);
            answer.assign(in.data.begin() + std::min<long>(pm::Size, static_cast<long>(in.data.size())), in.data.end());
            return p->accepted > 0;
        }
        if (m->failed || m->canceled || Clock::now() > end) {
            m->waited[0] = false;
            if (m->failed || m->over) destroy(m);
            return false;
        }
    }
}

}  // namespace

bool alpc_nsi_notify(const std::vector<u8>& ndr) {
    std::shared_ptr<Object> keep;
    Port* p;
    {
        std::lock_guard lk(wait_mutex());
        Guard g;
        Port* to = alpc().nsi;
        if (!to || !to->cell) return false;
        p = shm_new<Port>();
        p->kind = Port::Client;
        p->connection = to;
        to->refs++;
        p->pid = process().pid;
        p->token = token_state(process_token().get());
        p->flags = 0x2090000;
        p->max_message = 0x1000;
        keep = make_port(p);
    }
    std::vector<u8> answer;
    if (!kernel_exchange(p, LPC_CONNECTION_REQUEST, {}, answer)) return false;
    // {1: bind, .., interface 7ea70bcf-48af-4f6a-8968-6a440754d5fa 1.0, the transfer syntaxes offered}
    static const u8 kInterface[16] = {0xCF, 0x0B, 0xA7, 0x7E, 0xAF, 0x48, 0x6A, 0x4F, 0x89, 0x68, 0x6A, 0x44, 0x07, 0x54, 0xD5, 0xFA};
    std::vector<u8> bind(0x48, 0);
    bind[0] = 1;
    std::memcpy(&bind[0x0C], kInterface, 16);
    bind[0x1C] = 1;
    bind[0x20] = 3;
    bind[0x26] = 1;
    bind[0x2F] = 2;
    auto status_of = [&] { return answer.size() >= 12 ? *reinterpret_cast<u32*>(&answer[8]) : ~0u; };
    if (!kernel_exchange(p, LPC_REQUEST, bind, answer) || status_of()) {
        PN_INFO("[nsi] the service does not take a bind: %x", status_of());
        for (size_t i = 0; i + 4 <= answer.size(); i += 4) PN_TRACE("  +%02zx %08x", i, *reinterpret_cast<u32*>(&answer[i]));
        return false;
    }
    // {0: request, flags, binding, call id, .., procedure number, ..}, then the arguments
    std::vector<u8> call(0x40, 0);
    call[0x08] = 2;
    call[0x0C] = 1;
    call[0x14] = 8;
    call[0x20] = 1;
    call[0x28] = 1;
    call.insert(call.end(), ndr.begin(), ndr.end());
    bool ok = kernel_exchange(p, LPC_REQUEST, call, answer);
    PN_TRACE("    nsi service told: %d, answer type %u", ok, answer.empty() ? 0 : answer[0]);
    return ok && !answer.empty() && answer[0] == 3;
}

}  // namespace pn
