#pragma once
// The registry: Windows hive files (regf) read in place, with every change kept in
// memory and appended to a journal next to the hives, replayed at start.
//
//   \REGISTRY\MACHINE\SYSTEM     config\SYSTEM     (CurrentControlSet is a volatile link)
//   \REGISTRY\MACHINE\SOFTWARE   config\SOFTWARE
//   \REGISTRY\MACHINE\HARDWARE   built at start, volatile
//   \REGISTRY\USER\.DEFAULT      config\DEFAULT
//   \REGISTRY\USER\<user SID>    Users\user\NTUSER.DAT
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "nt.hpp"

namespace pn {

class Hive;

struct RegValue {
    std::u16string name;
    u32 type = 0;
    std::vector<u8> data;
};

struct RegNode {
    std::u16string name;
    RegNode* parent = nullptr;
    // Backing hive cell, if any; children and values are read from it on first use.
    Hive* hive = nullptr;
    u32 nk = 0;
    bool loaded = false;
    // The keys below, sorted by folded name: each is a cell of the hive as long as nobody has looked into it, or 1 + 2 * its
    // place in `made`. Some keys have tens of thousands below them, of which a process opens a few.
    std::vector<u32> kids;
    std::vector<std::shared_ptr<RegNode>> made;
    std::vector<RegValue> values;
    std::u16string cls;
    u64 last_write = 0;
    bool is_volatile = false;
    bool deleted = false;
    std::vector<std::pair<u64, u64>> later;  // from, to: records of the journal that reg_load applies
    std::u16string link;  // symbolic link target (a full registry path), if this key is a link
    std::string security;  // the descriptor that a program gave it (nt/security.cpp)
};

namespace reg {
constexpr u32 REG_NONE = 0, REG_SZ = 1, REG_EXPAND_SZ = 2, REG_BINARY = 3, REG_DWORD = 4, REG_LINK = 6,
              REG_MULTI_SZ = 7, REG_QWORD = 11;
constexpr u32 OPTION_VOLATILE = 1, OPTION_CREATE_LINK = 2, OPTION_OPEN_LINK = 8;
constexpr NTSTATUS KEY_DELETED = 0xC000017C;
}  // namespace reg

// All registry state is guarded by this lock.
std::recursive_mutex& registry_mutex();
// Holds the mutex, with what other processes have changed applied.
class RegistryLock {
public:
    RegistryLock();
private:
    std::unique_lock<std::recursive_mutex> lk_;
};

void registry_init(const std::string& root, const std::u16string& user_sid);
// The build number of the installed Windows, 0 if its registry has none.
u32 installed_build();
std::u16string computer_name();  // the one of this session

// Loads a node's children and values from its hive, once.
void reg_load(RegNode& n);
std::u16string reg_path(const RegNode& n);  // \REGISTRY\...
// Whether lsass.exe has made its policy and accounts, which it does the first time it runs. Locked.
bool security_database_exists();
RegNode* reg_child(RegNode& n, const std::u16string& name);
// The keys below a loaded node by their places in its `kids`, and all of them.
std::shared_ptr<RegNode> reg_kid(RegNode& n, size_t i);
std::vector<std::shared_ptr<RegNode>> reg_kids(RegNode& n);
size_t reg_kid_name_size(const RegNode& n, size_t i);  // in characters
// What the hive says of a key that nobody has looked into, without keeping it: its name, class and time. False if somebody has.
bool reg_peek_kid(const RegNode& n, size_t i, RegNode& out);

// Resolves a full path. Links are followed except for the final component when open_link.
NTSTATUS reg_open(const std::u16string& path, bool open_link, std::shared_ptr<RegNode>& out);
// Creates the final component if missing. created tells which happened.
NTSTATUS reg_create(const std::u16string& path, u32 options, const std::u16string& cls,
                    std::shared_ptr<RegNode>& out, bool& created);
NTSTATUS reg_delete(RegNode& n);
// The root of the hive that a program keeps in this file, which is made if there is none.
NTSTATUS reg_app_hive(const std::string& file, std::shared_ptr<RegNode>& out);
// Saves a key subtree into an open file as a PocketNT-marked app hive.
NTSTATUS reg_save_key(RegNode& src, int fd);
// Whether a key is the root of the person's own registry, which is there from the start.
bool reg_is_users(const RegNode& n);
// Whether a key is the root of a program's own hive (\REGISTRY\A\<id>).
bool reg_is_app_hive(const RegNode& n);
NTSTATUS reg_rename(RegNode& n, const std::u16string& name);
NTSTATUS reg_set_security(RegNode& n, const std::string& descriptor);

const RegValue* reg_value(RegNode& n, const std::u16string& name);
NTSTATUS reg_set_value(RegNode& n, const std::u16string& name, u32 type, const u8* data, size_t size);
NTSTATUS reg_delete_value(RegNode& n, const std::u16string& name);

// Other devices than before (nt/devices.cpp): their keys change, where they were read already.
void reg_devices_changed(const std::vector<struct ListedDevice>& before);

// A key that somebody wants to hear about (nt/keywatch.cpp).
struct RegWatch {
    std::u16string path;
    u32 filter = 0;  // REG_NOTIFY_CHANGE_*
    bool tree = false, changed = false;
};
u64 reg_journal_end();
// Marks those whose keys have changed in what the journal has from `from` on. Returns how far that is. Takes no lock.
u64 reg_find_changes(u64 from, const std::vector<RegWatch*>& watches);
void reg_wait_change(u64 end);  // until the journal ends somewhere else

// Key objects (nt/registry.cpp) by path, to pass one to another process.
struct Object;
std::u16string key_path(Object* key);
std::shared_ptr<RegNode> key_node(Object* key);
std::shared_ptr<Object> open_key_path(const std::u16string& path);

}  // namespace pn
