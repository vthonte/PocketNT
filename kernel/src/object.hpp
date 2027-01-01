// Kernel objects and the process handle table.
#pragma once
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "nt.hpp"

namespace pn {

enum class ObjType : u8 {
    File, Directory, SymbolicLink, Event, Mutant, Semaphore, Timer, Section, Key, Process, Thread,
    Token, IoCompletion, KeyedEvent, WorkerFactory, Job, Port, WaitCompletionPacket, Graphics, Driver, Other
};
const char* type_name(ObjType t);

struct Thread;
namespace ke { struct Cell; }

struct Object : std::enable_shared_from_this<Object> {
    explicit Object(ObjType t) : type(t) {}
    virtual ~Object();
    ObjType type;
    ke::Cell* cell = nullptr;  // where its state is, once other processes use it too (ke.hpp)
    std::u16string name;  // full NT path for named objects
    u32 grantable = ~0u;   // what its security descriptor lets a handle to it have, where that is looked at
    bool watched = false;  // a wait packet has or had it as its target (nt/iocp.cpp)
    u32 waits = 0;         // how many waits of this process are for it, of those that wake_object looks through
    const char* kind = nullptr;  // tells objects of the type Other apart: a constant of who made it

    // Waiting. Callers hold wait_mutex().
    virtual bool waitable() const { return false; }
    virtual bool signaled(Thread*) const { return false; }
    virtual void consume(Thread*) {}  // a wait on this object was satisfied
    virtual bool shared() const { return cell != nullptr; }  // another process may signal it
};

// One lock guards every wait. A thread that blocks says what for, so that a signal wakes only the
// threads it is for: with a pool of workers, waking all of them each time costs more than the work.
std::mutex& wait_mutex();
struct Waiter {
    const std::vector<std::shared_ptr<Object>>* objects = nullptr;  // one of these may be signaled; the same ones as long as it is listed
    Object* port = nullptr;                                         // a packet may arrive here
    Thread* alert = nullptr;                                        // the thread may be alerted by its id
    ~Waiter() { leave(); }
    void leave();  // wait_mutex() held, if it ever waited
    // Until something wakes it, or the deadline. wait_mutex() held. The caller looks for itself whether that was it.
    void wait(std::unique_lock<std::mutex>& lk, const std::chrono::steady_clock::time_point* deadline = nullptr);

    // With `takes`, what is signaled goes to this wait at once, before the thread runs: who signals an object and then waits for it
    // does not get it back. The wait has ended then, with `result`.
    bool takes = false, all = false;
    Thread* thread = nullptr;
    bool taken = false;
    NTSTATUS result = 0;

    std::condition_variable cv;
    Waiter *next = nullptr, *prev = nullptr;
    bool listed = false, woken = false;
};
// Whether a wait for these can end now. If so, it has what it waited for. wait_mutex() held.
bool take_signaled(const std::vector<std::shared_ptr<Object>>& objects, bool all, Thread* thread, NTSTATUS& result);
// All of these with wait_mutex() held, after the change.
void wake_waiters();          // everyone: when it is not known whom a change is for
void wake_shared();           // who waits for something that other processes change too
void wake_object(Object& o);  // who waits for this object, the longest first
void wake_port(Object& port); // one thread that takes packets there, and who waits for the port itself
void wake_alerted(Thread& t);
// Waits that have no Waiter: only wake_waiters() ends them.
std::condition_variable& wait_cv();
// The thread that watches timers, wait packets and worker factories.
std::condition_variable& async_cv();
bool async_shared();  // whether a wait packet waits for an object of other processes as well (nt/iocp.cpp)
// For waits on objects and on something else at once: while one exists, every change of a
// signal state also bumps the counter and wakes the futex on it.
void signal_changed(Object& o);  // the same, for other processes as well if they have the object
struct ObjectWakeup {
    explicit ObjectWakeup(std::atomic<u32>* seq, const std::vector<std::shared_ptr<Object>>* objects = nullptr,
                          Thread* alert = nullptr);
    ~ObjectWakeup();
    ObjectWakeup(const ObjectWakeup&) = delete;
    std::atomic<u32>* seq;
    const std::vector<std::shared_ptr<Object>>* objects;
    Thread* alert;
};

// Events, semaphores and mutants. Their state is here or in the cell; both under wait_mutex().
struct Event : Object {
    explicit Event(bool manual, bool state) : Object(ObjType::Event), manual(manual), local(state) {}
    bool manual;
    bool local;
    bool get() const;
    void set(bool on);  // and wakes waiters when on
    bool waitable() const override { return true; }
    bool signaled(Thread*) const override { return get(); }
    void consume(Thread*) override;
};

struct Semaphore : Object {
    Semaphore(int32_t count, int32_t max) : Object(ObjType::Semaphore), count(count), max(max) {}
    int32_t count, max;
    int32_t& value() const;
    bool add(int32_t n, int32_t* before);  // false over the limit
    bool waitable() const override { return true; }
    bool signaled(Thread*) const override { return value() > 0; }
    void consume(Thread*) override { --value(); }
};

struct Mutant : Object {
    Mutant() : Object(ObjType::Mutant) {}
    u64 owner = 0;  // thread id
    u32 recursion = 0;
    bool abandoned = false;
    u64 owner_now() const;
    u32 depth() const;
    bool drop(u64 tid, i32* before);  // false if the thread does not have it
    bool waitable() const override { return true; }
    bool signaled(Thread* t) const override;
    void consume(Thread* t) override;
};

struct Generic : Object {  // objects we only need to name and hand out
    explicit Generic(ObjType t) : Object(t) {}
};

struct HandleEntry {
    std::shared_ptr<Object> obj;
    u32 access = 0;
    u32 attributes = 0;
};

class HandleTable {
public:
    u64 insert(std::shared_ptr<Object> obj, u32 access, u32 attributes = 0);
    // Puts an object at a given handle value (inherited handles keep their values). False if taken.
    bool insert_at(u64 handle, std::shared_ptr<Object> obj, u32 access, u32 attributes);
    bool set_attributes(u64 handle, u32 attributes);
    size_t count();
    std::vector<std::pair<u64, HandleEntry>> snapshot();
    std::shared_ptr<Object> get(u64 handle);
    bool entry(u64 handle, HandleEntry& out);
    NTSTATUS close(u64 handle);
    bool holds(const Object* obj);

private:
    std::mutex mu_;
    std::vector<HandleEntry> entries_;  // index = handle / 4 - 1
    std::vector<u32> free_;
};

HandleTable& handles();
// Closes a handle a program has, with what that means for files (nt/sync.cpp). `moved`: another program has the object now.
NTSTATUS close_handle(u64 handle, bool moved = false);

// Looks up a handle and checks its type. Pseudo handles are resolved by the caller.
template <typename T>
std::shared_ptr<T> ref_as(u64 handle, ObjType type, NTSTATUS& status) {
    auto o = handles().get(handle);
    if (!o) {
        status = st::INVALID_HANDLE;
        return nullptr;
    }
    if (o->type != type) {
        status = st::OBJECT_TYPE_MISMATCH;
        return nullptr;
    }
    status = st::SUCCESS;
    return std::static_pointer_cast<T>(o);
}

// The object namespace: named events, sections, directories, symbolic links.
class Namespace {
public:
    static Namespace& get();
    std::shared_ptr<Object> lookup(const std::u16string& path);
    // Returns false when the name exists; out receives the existing object.
    bool insert(const std::u16string& path, std::shared_ptr<Object> obj, std::shared_ptr<Object>& existing);
    void remove(const std::u16string& path, Object* obj);
    std::vector<std::pair<std::u16string, std::shared_ptr<Object>>> list(const std::u16string& dir);

private:
    std::mutex mu_;
    std::unordered_map<std::u16string, std::weak_ptr<Object>> names_;  // key: upper-cased path
    std::unordered_map<std::u16string, std::shared_ptr<Object>> permanent_;
};

struct SymbolicLink : Object {
    explicit SymbolicLink(std::u16string target) : Object(ObjType::SymbolicLink), target(std::move(target)) {}
    std::u16string target;
};

}  // namespace pn
