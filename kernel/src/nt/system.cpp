// System information, time, locale, the object directory and miscellaneous services.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "../timezone.hpp"
#include "../boot.hpp"
#include "../fs.hpp"
#include "../hardware.hpp"
#include "../hostinfo.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../registry.hpp"
#include "../smbios.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "../win32k/host.hpp"
#include "token.hpp"
#include "triggers.hpp"

namespace pn {

template <typename T>
static NTSTATUS put_fixed(u64 buf, u32 len, u32* ret, const T& v) {
    if (ret) *ret = sizeof(T);
    if (len < sizeof(T)) return st::INFO_LENGTH_MISMATCH;
    std::memcpy(gp<void>(buf), &v, sizeof(T));
    return st::SUCCESS;
}

struct SystemBasicInformation {
    u32 Reserved, TimerResolution, PageSize, NumberOfPhysicalPages, LowestPhysicalPageNumber,
        HighestPhysicalPageNumber, AllocationGranularity, pad;
    u64 MinimumUserModeAddress, MaximumUserModeAddress, ActiveProcessorsAffinityMask;
    u8 NumberOfProcessors;
    u8 pad2[7];
};
static_assert(sizeof(SystemBasicInformation) == 0x40);

static SystemBasicInformation basic_info() {
    SystemBasicInformation b{};
    b.TimerResolution = 156250;
    b.PageSize = 4096;
    u64 pages = host_memory().total / 4096;
    b.NumberOfPhysicalPages = static_cast<u32>(pages);
    b.LowestPhysicalPageNumber = 1;
    b.HighestPhysicalPageNumber = static_cast<u32>(pages);
    b.AllocationGranularity = 0x10000;
    b.MinimumUserModeAddress = 0x10000;
    b.MaximumUserModeAddress = AddressSpace::get().highest_user_address();
    b.ActiveProcessorsAffinityMask = (1ull << g_config.cpus) - 1;
    b.NumberOfProcessors = static_cast<u8>(g_config.cpus);
    return b;
}

// SystemProcessInformation (5), SystemExtendedProcessInformation (0x39) with more of each thread, and
// SystemBasicProcessInformation (0xFC) with little more than names: the session's processes, after the
// idle process and System.
enum class ProcessList { Full, Extended, Basic };
static NTSTATUS process_list(u64 buf, u32 len, u32* ret, ProcessList kind) {
    struct Entry {
        std::u16string name;
        u64 pid, parent;
        HostProcess host;
        u32 session = 0;
    };
    std::vector<Entry> all;
    Entry idle{u"", 0, 0, {}};
    u32 cpus = 0;
    for (const CpuTimes& t : cpu_times()) {
        idle.host.kernel = idle.host.cpu += t.idle;
        idle.host.threads.push_back({cpus++ * 8ull, 0, t.idle, 0, true});
    }
    all.push_back(std::move(idle));
    for (const ke::StandIn& s : ke::stand_ins) {
        Entry e{s.name, s.pid, s.parent, {}};
        e.session = s.session;
        e.host.created = ke::boot_time();
        e.host.threads.push_back({s.pid + 4, 0, 0, e.host.created, false});
        all.push_back(std::move(e));
    }
    const size_t first = all.size();
    std::vector<int> host;
    {
        ke::Guard g;
        for (ke::Cell* c : ke::processes()) {
            std::u16string path(c->nt_path.begin(), c->nt_path.end());
            all.push_back({path.substr(path.rfind(u'\\') + 1), c->pid, c->parent, {}, token_session(c->token)});
            host.push_back(c->host_pid);
        }
    }
    for (size_t i = 0; i < host.size(); ++i) host_process(host[i], all[i + first].host, true);
    std::erase_if(all, [](const Entry& e) { return e.pid && e.host.threads.empty(); });

    if (kind == ProcessList::Basic) {  // {next, id, parent, a number no other process had, name}
        u32 need = 0;
        for (const Entry& e : all) need += static_cast<u32>((0x30 + (e.name.size() + 1) * 2 + 7) & ~7ull);
        if (ret) *ret = need;
        if (len < need) return st::INFO_LENGTH_MISMATCH;
        std::memset(gp<void>(buf), 0, need);
        u64 p = buf;
        for (const Entry& e : all) {
            const u32 size = static_cast<u32>((0x30 + (e.name.size() + 1) * 2 + 7) & ~7ull);
            *gp<u32>(p) = &e == &all.back() ? 0 : size;
            *gp<u64>(p + 8) = e.pid;
            *gp<u64>(p + 0x10) = e.parent;
            *gp<u64>(p + 0x18) = e.host.created + e.pid;
            if (!e.name.empty()) {
                std::memcpy(gp<void>(p + 0x30), e.name.c_str(), (e.name.size() + 1) * 2);
                auto* us = gp<UnicodeString>(p + 0x20);
                us->Length = static_cast<u16>(e.name.size() * 2);
                us->MaximumLength = static_cast<u16>(us->Length + 2);
                us->Buffer = p + 0x30;
            }
            p += size;
        }
        return st::SUCCESS;
    }
    const u32 per_thread = kind == ProcessList::Extended ? 0x88 : 0x50;
    // What follows the threads in the full list (SYSTEM_PROCESS_INFORMATION_EXTENSION). Task Manager gives up on the whole list
    // when a process is of a kind that it does not know, so the name cannot be in its place.
    const u32 extension = kind == ProcessList::Full ? 0x170 : 0;
    auto size_of = [&](const Entry& e) {
        return static_cast<u32>((0x100 + e.host.threads.size() * per_thread + extension + (e.name.size() + 1) * 2 + 7) & ~7ull);
    };
    u32 need = 0;
    for (const Entry& e : all) need += size_of(e);
    // What wow64.dll makes of it for a 32-bit program is larger where a process has few threads, and it hands on this number.
    if (ret) *ret = need + (g_wow ? static_cast<u32>(all.size()) * 0x90 : 0);
    if (len < need) return st::INFO_LENGTH_MISMATCH;
    std::memset(gp<void>(buf), 0, need);
    u64 p = buf;
    for (size_t i = 0; i < all.size(); ++i) {
        const Entry& e = all[i];
        const HostProcess& h = e.host;
        u32 size = size_of(e);
        *gp<u32>(p) = i + 1 < all.size() ? size : 0;
        *gp<u32>(p + 4) = *gp<u32>(p + 0x14) = static_cast<u32>(h.threads.size());
        *gp<u64>(p + 8) = h.private_size;                    // WorkingSetPrivateSize
        *gp<u64>(p + 0x18) = h.cpu * 200;                    // CycleTime, at 2 GHz
        *gp<u64>(p + 0x20) = h.created;
        *gp<u64>(p + 0x28) = h.user;
        *gp<u64>(p + 0x30) = h.kernel;
        if (!e.name.empty()) {
            u64 text = p + 0x100 + h.threads.size() * per_thread + extension;
            std::memcpy(gp<void>(text), e.name.c_str(), (e.name.size() + 1) * 2);
            auto* us = gp<UnicodeString>(p + 0x38);
            us->Length = static_cast<u16>(e.name.size() * 2);
            us->MaximumLength = static_cast<u16>(us->Length + 2);
            us->Buffer = text;
        }
        *gp<u32>(p + 0x48) = e.pid ? 8 : 0;  // BasePriority
        *gp<u64>(p + 0x50) = e.pid;
        *gp<u64>(p + 0x58) = e.parent;
        *gp<u32>(p + 0x60) = h.handles;
        *gp<u32>(p + 0x64) = e.session;  // SessionId
        *gp<u64>(p + 0x70) = *gp<u64>(p + 0x78) = h.virtual_size;
        *gp<u32>(p + 0x80) = h.faults;
        *gp<u64>(p + 0x88) = *gp<u64>(p + 0x90) = h.working_set;
        *gp<u64>(p + 0xB8) = *gp<u64>(p + 0xC0) = *gp<u64>(p + 0xC8) = h.private_size;
        *gp<u64>(p + 0xD0) = h.read_ops;
        *gp<u64>(p + 0xD8) = h.write_ops;
        *gp<u64>(p + 0xE8) = h.read_bytes;
        *gp<u64>(p + 0xF0) = h.write_bytes;
        u64 t = p + 0x100;
        for (const HostThread& th : h.threads) {
            *gp<u64>(t) = th.kernel;
            *gp<u64>(t + 8) = th.user;
            *gp<u64>(t + 0x10) = th.created;
            *gp<u64>(t + 0x28) = e.pid;
            *gp<u64>(t + 0x30) = th.tid;
            *gp<u32>(t + 0x38) = *gp<u32>(t + 0x3C) = e.pid ? 8 : 0;
            *gp<u32>(t + 0x44) = th.running ? 2 : 5;  // running, waiting
            *gp<u32>(t + 0x48) = th.running ? 0 : 6;  // for a user request
            t += per_thread;
        }
        if (extension) {
            *gp<u64>(t) = h.read_bytes;  // of disks
            *gp<u64>(t + 8) = h.write_bytes;
            *gp<u64>(t + 0x10) = h.read_ops;
            *gp<u64>(t + 0x18) = h.write_ops;
            *gp<u32>(t + 0x30) = e.pid == 4 ? 1 << 1 : 0;  // from bit 1 what kind of process it is: 1 for System
            *gp<u64>(t + 0x168) = h.created + e.pid;       // a number no other process had
        }
        p += size;
    }
    return st::SUCCESS;
}

// SystemHandleCountInformation (0xFD), what GetPerformanceInfo asks: how many processes, threads and handles there are.
static NTSTATUS handle_count(u64 buf, u32 len, u32* ret) {
    struct {
        u32 processes = 0, threads = 0, handles = 0;
    } all;
    all.processes = 1 + static_cast<u32>(std::size(ke::stand_ins));  // the idle process and those with one thread each
    all.threads = static_cast<u32>(cpu_times().size() + std::size(ke::stand_ins));
    std::vector<int> host;
    {
        ke::Guard g;
        for (ke::Cell* c : ke::processes()) host.push_back(c->host_pid);
    }
    for (int pid : host) {
        const size_t threads = host_thread_ids(pid).size();
        if (!threads) continue;  // has ended
        ++all.processes;
        all.threads += static_cast<u32>(threads);
        all.handles += host_usage(pid, HP_FDS).handles;
    }
    return put_fixed(buf, len, ret, all);
}

static u64 cpu_mask(u32 n) { return n >= 64 ? ~0ull : (1ull << n) - 1; }

// The processors' caches. Programs ask for the length of a line, and Java does not start without it.
struct Cache {
    u64 cpus;
    u8 level, ways;
    u16 line;
    u32 size, type;  // PROCESSOR_CACHE_TYPE: 0 for all, 1 code, 2 data
};

static std::vector<Cache> caches(u32 n) {
    std::vector<Cache> all;
    const u64 mask = cpu_mask(n);
    for (const HostCpuCache& c : host_cpu().caches)
        if ((c.mask & mask) && c.size)
            all.push_back({c.mask & mask, c.level, c.ways, c.line, c.size, c.type});
    return all;
}

// CACHE_DESCRIPTOR, with which CACHE_RELATIONSHIP begins too: {Level, Associativity, LineSize:16, Size, Type}
static void put_cache(u64 at, const Cache& cache) {
    u16 line = cache.line;
    if (!line) {
#ifdef __x86_64__
        line = 64;
#else
        u64 ctr;
        __asm__("mrs %0, ctr_el0" : "=r"(ctr));
        line = static_cast<u16>(4u << (cache.type == 1 ? ctr & 15 : ctr >> 16 & 15));
#endif
    }
    *gp<u8>(at) = cache.level;
    *gp<u8>(at + 1) = cache.ways;
    *gp<u16>(at + 2) = line;
    *gp<u32>(at + 4) = cache.size;
    *gp<u32>(at + 8) = cache.type;
}

static NTSTATUS system_info(u32 cls, u64 buf, u32 len, u32* ret) {
    switch (cls) {
        case 0x00:    // SystemBasicInformation
        case 0x3E:    // SystemEmulationBasicInformation
        {
            SystemBasicInformation b = basic_info();
            if (cls == 0x3E && g_wow) b.MaximumUserModeAddress = highest_x86_address(process().image);
            return put_fixed(buf, len, ret, b);
        }
        case 0x01:    // SystemProcessorInformation
        case 0x3F: {  // SystemEmulationProcessorInformation
            struct {
                u16 Architecture, Level, Revision, MaximumProcessors;
                u32 FeatureBits;
            } p{kProcessorArchitecture, 0x0D, 0x0001, static_cast<u16>(g_config.cpus), 0};
            // x64 programs are to believe that the processor is one of theirs. Some installers take any other for 32-bit.
            if (cls == 0x3F && g_ec) p.Architecture = 9;
            if (cls == 0x3F && g_wow) p.Architecture = 0;
            return put_fixed(buf, len, ret, p);
        }
        case 0x02: {  // SystemPerformanceInformation: zeros with plausible memory counts
            constexpr u32 n = 0x158;
            if (ret) *ret = n;
            if (len < n) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, n);
            const auto memory = host_memory();
            for (const CpuTimes& t : cpu_times()) *gp<u64>(buf) += t.idle;
            *gp<u32>(buf + 0x2C) = static_cast<u32>(memory.available / 4096);  // AvailablePages
            *gp<u32>(buf + 0x30) = static_cast<u32>(memory.committed / 4096);  // CommittedPages
            *gp<u32>(buf + 0x34) = static_cast<u32>(memory.limit / 4096);      // CommitLimit
            return st::SUCCESS;
        }
        case 0x03: {  // SystemTimeOfDayInformation
            struct {
                u64 BootTime, CurrentTime, TimeZoneBias;
                u32 TimeZoneId, Reserved;
                u64 BootTimeBias, SleepTimeBias;
            } t{};
            t.CurrentTime = system_time_100ns();
            t.BootTime = ke::boot_time();
            t.TimeZoneBias = static_cast<u64>(timezone_bias(t.TimeZoneId));
            return put_fixed(buf, len, ret, t);
        }
        case 0x05: return process_list(buf, len, ret, ProcessList::Full);
        case 0x39: return process_list(buf, len, ret, ProcessList::Extended);
        case 0xFC: return process_list(buf, len, ret, ProcessList::Basic);
        case 0x08: {  // SystemProcessorPerformanceInformation
            auto cpus = cpu_times();
            u32 n = static_cast<u32>(cpus.size()) * 0x30;
            if (ret) *ret = std::min(n, len / 0x30 * 0x30);
            if (len < 0x30) return st::INFO_LENGTH_MISMATCH;
            for (u32 i = 0; i < cpus.size() && (i + 1) * 0x30 <= len; ++i) {
                u64 v[6] = {cpus[i].idle, cpus[i].kernel + cpus[i].idle, cpus[i].user, 0, 0, 0};
                std::memcpy(gp<void>(buf + i * 0x30), v, sizeof v);
            }
            return st::SUCCESS;
        }
        case 0x58: {  // SystemProcessIdInformation {process id, where its program's name goes}
            if (len < 0x18) return st::INFO_LENGTH_MISMATCH;
            if (ret) *ret = 0x18;
            const u64 pid = *gp<u64>(buf);
            std::u16string path;
            {
                ke::Guard g;
                for (ke::Cell* p : ke::processes())
                    if (p->pid == pid) path.assign(p->nt_path.begin(), p->nt_path.end());
            }
            if (path.empty()) return st::INVALID_CID;
            path = device_path(path);
            auto* us = gp<UnicodeString>(buf + 8);
            const u16 bytes = static_cast<u16>(path.size() * 2);
            if (us->MaximumLength < bytes + 2 || !us->Buffer) {
                us->MaximumLength = static_cast<u16>(bytes + 2);
                return st::INFO_LENGTH_MISMATCH;
            }
            std::memcpy(gp<void>(us->Buffer), path.c_str(), bytes + 2);
            us->Length = bytes;
            return st::SUCCESS;
        }
        case 0x53: {  // SystemProcessorIdleCycleTimeInformation
            auto cpus = cpu_times();
            u32 n = static_cast<u32>(cpus.size()) * 8;
            if (ret) *ret = n;
            if (len < n) return st::BUFFER_TOO_SMALL;
            for (u32 i = 0; i < cpus.size(); ++i) gp<u64>(buf)[i] = cpus[i].idle * 200;
            return st::SUCCESS;
        }
        case 0x67: {  // SystemCodeIntegrityInformation {Length, CodeIntegrityOptions}
            u32 v[2] = {8, 0};
            return put_fixed(buf, len, ret, v);
        }
        case 0x4C: {  // SystemFirmwareTableInformation: raw SMBIOS ('RSMB') for GetSystemFirmwareTable
            constexpr u32 kRsmb = 0x52534D42, kAcpi = 0x41435049, kFirm = 0x4649524D;
            if (len < 0x10) {
                if (ret) *ret = 0x10;
                return st::INFO_LENGTH_MISMATCH;
            }
            const u64 p = buf;
            const u32 sig = *gp<u32>(p), action = *gp<u32>(p + 4);
            if (sig == kRsmb) {
                if (action == 0) {  // enumerate: one table, id 0
                    const u32 need = 0x10 + 4;
                    *gp<u32>(p + 0xC) = 4;  // the caller reads this even when the buffer is too small
                    if (ret) *ret = need;
                    if (len < need) return st::BUFFER_TOO_SMALL;
                    *gp<u32>(p + 0x10) = 0;
                    return st::SUCCESS;
                }
                if (action == 1) {  // get raw SMBIOS table
                    const std::vector<u8> table = smbios_table();
                    const u32 table_len = static_cast<u32>(table.size());
                    const u32 need = 0x10 + table_len;
                    *gp<u32>(p + 0xC) = table_len;  // kernelbase returns this on BUFFER_TOO_SMALL too
                    if (ret) *ret = need;
                    if (len < need) return st::BUFFER_TOO_SMALL;
                    std::memcpy(gp<void>(p + 0x10), table.data(), table.size());
                    return st::SUCCESS;
                }
            } else if (sig == kAcpi) {
                if (action == 0) {  // no ACPI tables are made up
                    *gp<u32>(p + 0xC) = 0;
                    if (ret) *ret = 0x10;
                    if (len < 0x10) return st::BUFFER_TOO_SMALL;
                    return st::SUCCESS;
                }
                return st::OBJECT_NAME_NOT_FOUND;
            } else if (sig == kFirm) {
                return st::OBJECT_NAME_NOT_FOUND;
            }
            return st::NOT_SUPPORTED;
        }
        case 0x69: {  // SystemProcessorBrandString
            std::string brand = host_cpu().name;
            if (brand.size() > 63) brand.resize(63);
            const u32 bytes = static_cast<u32>(brand.size() + 1);
            if (ret) *ret = bytes;
            if (len < bytes) return st::INFO_LENGTH_MISMATCH;
            std::memcpy(gp<void>(buf), brand.c_str(), bytes);
            return st::SUCCESS;
        }
        case 0x15: {  // SystemFileCacheInformation (64 bytes on 64-bit Windows)
            const auto memory = host_memory();
            struct {
                u64 CurrentSize, PeakSize;
                u32 PageFaultCount, pad;
                u64 MinimumWorkingSet, MaximumWorkingSet;
                u64 CurrentSizeIncludingTransitionInPages, PeakSizeIncludingTransitionInPages;
                u32 TransitionRePurposeCount, Flags;
            } fc{0, 0, 0, 0, 0x100000, memory.total / 2, 0, 0, 0, 0};
            static_assert(sizeof fc == 0x40);
            return put_fixed(buf, len, ret, fc);
        }
        case 0x1c:    // SystemTimeAdjustmentInformation {adjustment, increment, disabled}: 15.625 ms, none
            if (len < 12) return st::INFO_LENGTH_MISMATCH;
            gp<u32>(buf)[0] = gp<u32>(buf)[1] = 156250;
            gp<u32>(buf)[2] = 1;
            if (ret) *ret = 12;
            return st::SUCCESS;
        case 0x24: {  // SystemExceptionInformation
            u32 v[4] = {};
            return put_fixed(buf, len, ret, v);
        }
        case 0x25: {  // SystemRegistryQuotaInformation: installers ask whether the registry can grow
            struct {
                u32 allowed, used;  // bytes
                u64 pool;
            } v{0xFFF00000, 128u << 20, 0};
            return put_fixed(buf, len, ret, v);
        }
        case 0x2C:  // SystemCurrentTimeZoneInformation
        case 0x66: {  // SystemDynamicTimeZoneInformation
            u32 n = cls == 0x2C ? 0xAC : 0x1B0;
            if (ret) *ret = n;
            if (len < n) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, n);
            const TimeZone& z = timezone();
            auto text = [&](u32 at, const std::u16string& t) { std::memcpy(gp<void>(buf + at), t.data(), 2 * t.size()); };
            *gp<i32>(buf) = z.bias;
            text(4, z.standard);
            std::memcpy(gp<void>(buf + 0x44), z.standard_date, 16);
            *gp<i32>(buf + 0x54) = z.standard_bias;
            text(0x58, z.daylight);
            std::memcpy(gp<void>(buf + 0x98), z.daylight_date, 16);
            *gp<i32>(buf + 0xA8) = z.daylight_bias;
            if (cls == 0x66) text(0xAC, z.key);
            return st::SUCCESS;
        }
        case 0x37:    // SystemNumaProcessorMap
        case 0x3C: {  // SystemNumaAvailableMemory
            const u32 n = len < 8 ? 0x408 : std::min<u32>(len, 0x408);  // GetNumaHighestNodeNumber has room only for the number
            if (ret) *ret = n;
            if (len < n) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, n);
            *gp<u32>(buf) = 0;  // HighestNodeNumber: one node
            if (n < 16) return st::SUCCESS;
            if (cls == 0x37) {
                *gp<u64>(buf + 8) = (1ull << g_config.cpus) - 1;  // GROUP_AFFINITY {Mask, Group 0}
            } else {
                *gp<u64>(buf + 8) = available_memory();
            }
            return st::SUCCESS;
        }
        case 0x3A:   // SystemRecommendedSharedDataAlignment
            return put_fixed<u32>(buf, len, ret, 64);
        case 0x23:   // SystemKernelDebuggerInformation {Enabled, NotPresent}
            return put_fixed<u16>(buf, len, ret, 0x0100);
        case 0x95: {  // SystemKernelDebuggerInformationEx {DebuggerAllowed, DebuggerEnabled, DebuggerPresent}
            const u8 kdbg[3] = {0, 0, 0};
            return put_fixed(buf, len, ret, kdbg);
        }
        case 0x73: {  // SystemErrorPortTimeouts {StartTimeout, CommTimeout}
            const u32 timeouts[2] = {0, 0};
            return put_fixed(buf, len, ret, timeouts);
        }
        case 0x5A: {  // SystemBootEnvironmentInformation {BootIdentifier, FirmwareType, BootFlags}
            struct {
                u8 id[16];
                u32 firmware, pad;
                u64 flags;
            } b{{0x50, 0x4E, 0x54}, 2, 0, 0};  // UEFI
            return put_fixed(buf, len, ret, b);
        }
        case 0x4F: {  // SystemSuperfetchInformation (SuperfetchMemoryListQuery = 16 -> PF_MEMORY_LIST_INFO)
            // SUPERFETCH_INFORMATION {Version@0, Magic@4, InfoClass@8, Data@0x10, Length@0x18}
            if (len < 0x1C) return st::INFO_LENGTH_MISMATCH;
            if (*gp<u32>(buf + 8) != 16) return st::NOT_SUPPORTED;
            const u64 target = *gp<u64>(buf + 0x10);
            const u32 target_len = *gp<u32>(buf + 0x18);
            struct {
                u32 Version, Size, NodeCount, Pad;
                u64 Node, StandbyLow, StandbyMedium, StandbyHigh, Free, Modified;
            } pf{};
            static_assert(sizeof pf == 0x40);
            if (ret) *ret = sizeof pf;
            if (!target || target_len < sizeof pf) return st::BUFFER_TOO_SMALL;
            const auto memory = host_memory();
            const u64 free_pages = memory.free / 4096;
            const u64 avail_pages = memory.available / 4096;
            const u64 standby_pages = avail_pages > free_pages ? avail_pages - free_pages : 0;
            const u64 modified_pages = memory.dirty / 4096;
            pf = {1, sizeof pf, 1, 0, 0, 0, standby_pages, 0, free_pages, modified_pages};
            std::memcpy(gp<void>(target), &pf, sizeof pf);
            return st::SUCCESS;
        }
        case 0x50: {  // SystemMemoryListInformation: free, standby (cached), and modified page counts
            const auto memory = host_memory();
            const u64 free_pages = memory.free / 4096;
            const u64 avail_pages = memory.available / 4096;
            const u64 standby_pages = avail_pages > free_pages ? avail_pages - free_pages : 0;
            const u64 modified_pages = memory.dirty / 4096;
            struct {
                u64 ZeroPageCount;
                u64 FreePageCount;
                u64 ModifiedPageCount;
                u64 ModifiedNoWritePageCount;
                u64 BadPageCount;
                u64 PageCountByPriority[8];
                u64 RepurposedPagesByPriority[8];
                u64 ModifiedPageCountPageFile;
            } ml{};
            static_assert(sizeof ml == 0xB0);
            ml.FreePageCount = free_pages;
            ml.ModifiedPageCount = modified_pages;
            ml.PageCountByPriority[5] = standby_pages;
            return put_fixed(buf, len, ret, ml);
        }
        case 0xB6: {  // SystemMemoryUsageInformation
            const auto memory = host_memory();
            struct {
                u64 TotalPhysical, Available, ResidentAvailable, Committed, SharedCommitted, CommitLimit, PeakCommitment;
            } m{memory.total, memory.available, memory.available, memory.committed, 0, memory.limit, memory.committed};
            return put_fixed(buf, len, ret, m);
        }
        case 0xBD:   // SystemCodeIntegrityPoliciesFullInformation: there are none, so the answer has no bytes
            if (ret) *ret = 0;
            return st::SUCCESS;
        case 0xA4:   // SystemCodeIntegrityPolicyInformation: none
            if (len < 0x20) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, 0x20);
            if (ret) *ret = 0x20;
            return st::SUCCESS;
        case 0x86:  // SystemPolicyInformation: no ClipSp/software policy value configured
            if (len < 0x20) return st::INFO_LENGTH_MISMATCH;
            return st::OBJECT_NAME_NOT_FOUND;
        case 0xFD:
            return handle_count(buf, len, ret);
        case 0x46:   // SystemObjectSecurityMode
            return put_fixed<u32>(buf, len, ret, 0);
        case 0x49: {  // SystemLogicalProcessorInformation {mask, relation, ...}: the phone's cores, one package, one NUMA node, caches
            const u32 n = g_config.cpus;
            const auto& cores = host_cpu().cores;
            const u32 core_count = cores.empty() ? n : static_cast<u32>(cores.size());
            const auto cs = caches(n);
            const u32 count = core_count + 2 + static_cast<u32>(cs.size()), need = count * 0x20;
            if (ret) *ret = need;
            if (len < need) return st::INFO_LENGTH_MISMATCH;
            std::memset(gp<void>(buf), 0, need);
            for (u32 i = 0; i < count; ++i) {
                const u64 at = buf + i * 0x20;
                if (i < core_count) {
                    const HostCpuCore& core = cores.empty() ? HostCpuCore{1ull << i, 0, i} : cores[i];
                    *gp<u64>(at) = core.mask;
                    *gp<u8>(at + 0x10) = __builtin_popcountll(core.mask) > 1 ? 1 : 0;  // LTP_PC_SMT
                } else {
                    *gp<u64>(at) = i < core_count + 2 ? cpu_mask(n) : cs[i - core_count - 2].cpus;
                    *gp<u32>(at + 8) = i == core_count ? 3 : i == core_count + 1 ? 1 : 2;  // package, NUMA node, cache
                    if (i >= core_count + 2) put_cache(at + 0x10, cs[i - core_count - 2]);
                }
            }
            return st::SUCCESS;
        }
        case 0x32:   // SystemRangeStartInformation
            return put_fixed<u64>(buf, len, ret, 0xFFFF080000000000ull);
        case 0x6A:   // SystemManufacturingInformation-ish probes
        case 0x7E:
        case 0x8C:
        case 0x8F:   // SystemSecureBootPolicyInformation (called by wldp.dll)
        case 0xA6:   // SystemFlags2 and friends
        case 0xC5:   // SystemHypervisorSharedPageInformation (no hypervisor)
            return st::INVALID_INFO_CLASS;
    }
    PN_INFO("[system] NtQuerySystemInformation class 0x%x not supported", cls);
    return st::INVALID_INFO_CLASS;
}

NTSYS(NtQuerySystemInformation) { return system_info(c.arg32(0), c.arg(1), c.arg32(2), out_ptr<u32>(c.arg(3))); }

NTSYS(NtQuerySystemInformationEx) {
    u32 cls = c.arg32(0);
    u64 buf = c.arg(3);
    u32 len = c.arg32(4);
    u32* ret = out_ptr<u32>(c.arg(5));
    if (cls == 0xB5 || cls == 0xE6) {  // SystemSupportedProcessorArchitectures(2), for the process whose handle comes in
        // {Machine:16, KernelMode:1, UserMode:1, Native:1, Process:1, WoW64Container:1}, up to an empty entry. x64 programs are no
        // WoW64 processes, but there have to be some: Roblox takes a system that does not know them for a 32-bit one. And UI
        // Automation goes another way to a program for another processor.
        bool wow = g_wow, x64 = g_ec;
        if (const u64 h = c.arg(1) ? *gp<u64>(c.arg(1)) : 0; h && h != kCurrentProcess)
            if (auto o = handles().get(h); o && o->type == ObjType::Process && o.get() != &process())
                wow = runs_x86(static_cast<Process*>(o.get())->image), x64 = runs_x64(static_cast<Process*>(o.get())->image);
        u32 all[4] = {(wow || x64 ? 0x70000u : 0xF0000u) | kMachine}, n = 1;
        if constexpr (!kX64) all[n++] = x64 ? 0xA8664 : 0x28664;
        if (kX64 || x86_allowed()) all[n++] = wow ? 0x1A014C : 0x12014C;
        ++n;  // the empty entry
        if (ret) *ret = n * 4;
        if (len < n * 4) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(buf), 0, std::min<u32>(len, 0x14));
        std::memcpy(gp<void>(buf), all, n * 4);
        return st::SUCCESS;
    }
    if (cls == 0xAF) {  // SystemCpuSetInformation: SYSTEM_CPU_SET_INFORMATION, one for each processor; their numbers begin at 256.
        const u32 n = g_config.cpus, need = 32 * n;
        if (ret) *ret = need;
        if (len < need) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(buf), 0, need);
        for (u32 i = 0; i < n; ++i) {
            const u64 at = buf + 32 * i;
            *gp<u32>(at) = 32;
            *gp<u32>(at + 8) = 0x100 + i;
            *gp<u8>(at + 14) = static_cast<u8>(i);  // LogicalProcessorIndex
            *gp<u8>(at + 15) = static_cast<u8>(cpu_core_index(i));  // CoreIndex, shared by SMT siblings
            *gp<u8>(at + 16) = static_cast<u8>(cpu_last_level_cache_index(i));
            *gp<u8>(at + 17) = 0;  // NumaNodeIndex
            *gp<u8>(at + 18) = cpu_efficiency_class(i);
        }
        return st::SUCCESS;
    }
    if (cls == 0x6B) {  // SystemLogicalProcessorAndGroupInformation
        // SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX entries: a core per CPU, one package, one NUMA
        // node, one group and the caches. Relations: 0 core, 1 NUMA node, 2 cache, 3 package, 4 group, 6 NUMA node (Ex),
        // 0xFFFF all of them. Others (dies, modules) have no entries.
        u32 rel = *gp<u32>(c.arg(1));
        PN_TRACE("    logical processor relation %u, buffer %u", rel, len);
        u32 n = g_config.cpus;
        u64 all_cpus = cpu_mask(n);
        const auto& core_list = host_cpu().cores;
        const u32 core_count = core_list.empty() ? n : static_cast<u32>(core_list.size());
        constexpr u32 kCore = 0x30, kNode = 0x30, kGroup = 0x50, kCache = 0x38;
        bool all = rel == 0xFFFF;
        bool cores = all || rel == 0, package = all || rel == 3, node = all || rel == 1 || rel == 6,
             group = all || rel == 4;
        const auto cs = all || rel == 2 ? caches(n) : std::vector<Cache>();
        u32 need = (cores ? kCore * core_count : 0) + (package ? kCore : 0) + (node ? kNode : 0) + (group ? kGroup : 0) +
                   kCache * static_cast<u32>(cs.size());
        if (ret) *ret = need;
        if (len < need) return st::INFO_LENGTH_MISMATCH;
        std::memset(gp<void>(buf), 0, need);
        u64 at = buf;
        // PROCESSOR_RELATIONSHIP {Flags, EfficiencyClass, Reserved[20], GroupCount, GroupMask[]}
        auto processor = [&](u32 relation, u64 mask) {
            *gp<u32>(at) = relation;
            *gp<u32>(at + 4) = kCore;
            *gp<u16>(at + 0x1E) = 1;
            *gp<u64>(at + 0x20) = mask;
            at += kCore;
        };
        if (cores) {
            for (u32 i = 0; i < core_count; ++i) {
                const HostCpuCore& core = core_list.empty() ? HostCpuCore{1ull << i, 0, i} : core_list[i];
                *gp<u8>(at + 8) = __builtin_popcountll(core.mask) > 1 ? 1 : 0;  // Flags: LTP_PC_SMT
                *gp<u8>(at + 9) = core.efficiency;  // PROCESSOR_RELATIONSHIP.EfficiencyClass
                processor(0, core.mask);
            }
        }
        if (package) processor(3, all_cpus);
        if (node) {
            // NUMA_NODE_RELATIONSHIP {NodeNumber, Reserved[18], GroupCount, GroupMask[]}
            // wow64.dll's conversion of class 0x6b only handles RelationNumaNode (1); an entry
            // reported as RelationNumaNodeEx (6) is dropped, leaving a 32-bit process's
            // threadpool ProximityInfo empty.
            *gp<u32>(at) = 1;
            *gp<u32>(at + 4) = kNode;
            *gp<u32>(at + 8) = 0;
            *gp<u16>(at + 0x1E) = 1;
            *gp<u64>(at + 0x20) = all_cpus;
            at += kNode;
        }
        if (group) {
            // GROUP_RELATIONSHIP {MaximumGroupCount, ActiveGroupCount, Reserved[20], GroupInfo[]}
            *gp<u32>(at) = 4;
            *gp<u32>(at + 4) = kGroup;
            *gp<u16>(at + 8) = 1;
            *gp<u16>(at + 10) = 1;
            gp<u8>(at + 0x20)[0] = static_cast<u8>(n);  // GroupInfo[0].MaximumProcessorCount
            gp<u8>(at + 0x20)[1] = static_cast<u8>(n);  // ActiveProcessorCount
            *gp<u64>(at + 0x48) = all_cpus;             // ActiveProcessorMask
            at += kGroup;
        }
        for (const Cache& cache : cs) {  // CACHE_RELATIONSHIP {CACHE_DESCRIPTOR, Reserved[18], GroupCount, GroupMask[]}
            *gp<u32>(at) = 2;
            *gp<u32>(at + 4) = kCache;
            put_cache(at + 8, cache);
            *gp<u16>(at + 0x26) = 1;
            *gp<u64>(at + 0x28) = cache.cpus;
            at += kCache;
        }
        return st::SUCCESS;
    }
    return system_info(cls, buf, len, ret);
}

NTSYS(NtSetSystemInformation) { return st::SUCCESS; }

// ---- time ---------------------------------------------------------------------------------

NTSYS(NtQuerySystemTime) {
    *gp<u64>(c.arg(0)) = system_time_100ns();
    return st::SUCCESS;
}

NTSYS(NtQueryPerformanceCounter) {
    *gp<u64>(c.arg(0)) = performance_counter();
    if (c.arg(1)) *gp<u64>(c.arg(1)) = performance_frequency();
    return st::SUCCESS;
}

NTSYS(NtSerializeBoot) { return st::SUCCESS; }  // tells the kernel that the system has started

NTSYS(NtQueryTimerResolution) {
    *gp<u32>(c.arg(0)) = 156250;
    *gp<u32>(c.arg(1)) = 5000;
    *gp<u32>(c.arg(2)) = 156250;
    return st::SUCCESS;
}

NTSYS(NtSetTimerResolution) {
    if (c.arg(2)) *gp<u32>(c.arg(2)) = c.arg32(0);
    return st::SUCCESS;
}

// ---- locale -------------------------------------------------------------------------------

NTSYS(NtQueryDefaultLocale) {
    *gp<u32>(c.arg(1)) = g_config.lcid;
    return st::SUCCESS;
}
NTSYS(NtSetDefaultLocale) { return st::SUCCESS; }
NTSYS(NtQueryDefaultUILanguage) {
    *gp<u16>(c.arg(0)) = static_cast<u16>(g_config.lcid);
    return st::SUCCESS;
}
NTSYS(NtQueryInstallUILanguage) {
    *gp<u16>(c.arg(0)) = static_cast<u16>(g_config.lcid);
    return st::SUCCESS;
}
NTSYS(NtSetDefaultUILanguage) { return st::SUCCESS; }

static u64 map_system32_file(const std::string& name, u64* size_out) {
    ResolvedPath rp;
    if (!nt_success(resolve_nt_path(u"\\??\\C:\\Windows\\System32\\" + widen(name), rp)) || !rp.exists) return 0;
    int fd = ::open(rp.host.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat sb;
    if (fstat(fd, &sb) != 0 || sb.st_size <= 0) {
        ::close(fd);
        return 0;
    }
    u64 base = 0;
    NTSTATUS s = AddressSpace::get().map_view(base, sb.st_size, MEM_MAPPED, PAGE_READONLY, fd, 0, false, nullptr);
    ::close(fd);
    if (!nt_success(s)) return 0;
    if (size_out) *size_out = sb.st_size;
    return base;
}

NTSYS(NtInitializeNlsFiles) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    u64 size = 0;
    u64 base = map_system32_file("locale.nls", &size);
    if (!base) return st::OBJECT_NAME_NOT_FOUND;
    *gp<u64>(c.arg(0)) = base;
    if (c.arg(1)) *gp<u32>(c.arg(1)) = g_config.lcid;
    if (c.arg(2)) *gp<u64>(c.arg(2)) = 0;
    return st::SUCCESS;
}

NTSYS(NtGetNlsSectionPtr) {
    u32 type = c.arg32(0), id = c.arg32(1);
    std::string name;
    if (type == 11) {
        name = "C_" + std::to_string(id) + ".NLS";
    } else if (type == 9) {
        name = "SortDefault.nls";
    } else if (type == 12) {
        name = "normnfc.nls";
        if (id == 2) name = "normnfd.nls";
        if (id == 5) name = "normnfkc.nls";
        if (id == 6) name = "normnfkd.nls";
        if (id == 13) name = "normidna.nls";
    } else if (type == 14) {
        name = "l_intl.nls";
    } else {
        PN_INFO("[nls] section type %u id %u not supported", type, id);
        return st::OBJECT_NAME_NOT_FOUND;
    }
    u64 size = 0;
    u64 base = map_system32_file(name, &size);
    if (!base) {
        PN_INFO("[nls] %s not found", name.c_str());
        return st::OBJECT_NAME_NOT_FOUND;
    }
    if (!c.arg(3)) return st::INVALID_PARAMETER;
    *gp<u64>(c.arg(3)) = base;
    if (c.arg(4)) *gp<u64>(c.arg(4)) = size;
    return st::SUCCESS;
}

NTSYS(NtGetMUIRegistryInfo) { return st::OBJECT_NAME_NOT_FOUND; }

// ---- the object directory -------------------------------------------------------------------

static std::shared_ptr<Object> directory(const std::u16string& path) {
    auto o = Namespace::get().lookup(path);
    if (o) return o;
    auto d = std::make_shared<Generic>(ObjType::Directory);
    d->name = path;
    std::shared_ptr<Object> existing;
    Namespace::get().insert(path, d, existing);
    return Namespace::get().lookup(path);
}

void ensure_namespace() {
    static bool done = false;
    if (done) return;
    done = true;
    for (const char16_t* d : {u"\\", u"\\BaseNamedObjects", u"\\Sessions", u"\\Sessions\\0", u"\\Sessions\\1",
                              u"\\Sessions\\1\\BaseNamedObjects", u"\\Sessions\\1\\Windows", u"\\Device",
                              u"\\GLOBAL??", u"\\??", u"\\RPC Control", u"\\Windows", u"\\KernelObjects", u"\\Callback",
                              u"\\Sessions\\BNOLINKS", u"\\Sessions\\0\\AppContainerNamedObjects", u"\\Sessions\\1\\AppContainerNamedObjects", u"\\KnownDlls", u"\\KnownDlls32",
                              u"\\Security", u"\\Driver", u"\\FileSystem", u"\\DriverStore", u"\\DriverStore\\Nodes"})
        directory(d);
    std::shared_ptr<Object> ex;
    // The service manager inspects \Driver and \FileSystem when starting services that depend on
    // kernel drivers whose work PocketNT performs in-kernel.
    for (const char16_t* drv : {u"NSI", u"AFD", u"TDX", u"Tcpip", u"NDIS", u"NetBT", u"NetBIOS", u"BFE",
                                u"Mup", u"rdbss", u"mrxsmb", u"mrxsmb20", u"bowser", u"nsiproxy", u"Npfs",
                                u"KSecDD", u"CNG", u"HTTP", u"mpsdrv"}) {
        Namespace::get().insert(std::u16string(u"\\Driver\\") + drv, std::make_shared<Generic>(ObjType::Driver), ex);
    }
    for (const char16_t* fs : {u"Mup", u"rdbss", u"mrxsmb", u"mrxsmb20", u"Npfs"}) {
        Namespace::get().insert(std::u16string(u"\\FileSystem\\") + fs, std::make_shared<Generic>(ObjType::Driver), ex);
    }
    // Session zero's default directory is also the global directory.
    const std::u16string global = u"\\BaseNamedObjects", user = u"\\Sessions\\1\\BaseNamedObjects";
    auto link = [&](const std::u16string& from, const std::u16string& to) {
        Namespace::get().insert(from, std::make_shared<SymbolicLink>(to), ex);
    };
    link(u"\\Sessions\\0\\BaseNamedObjects", global);
    link(u"\\Sessions\\BNOLINKS\\0", global);
    link(u"\\Sessions\\BNOLINKS\\1", user);
    for (const auto& dir : {global, user}) {
        link(dir + u"\\Global", global);
        link(dir + u"\\Local", dir);
        link(dir + u"\\Session", u"\\Sessions\\BNOLINKS");
    }
    // Drive letters and volume names are links to volumes. The files on them are found without these.
    for (auto& v : volumes())
        for (const std::u16string& name : {v.drive(), v.name()})
            for (const char16_t* d : {u"\\??\\", u"\\GLOBAL??\\"})
                Namespace::get().insert(d + name, std::make_shared<SymbolicLink>(v.device()), ex);
    // The loader reads the directory of known DLLs from here; their sections are optional.
    // The memory manager's conditions: memory is never low and never plentiful to the limit.
    static std::vector<std::shared_ptr<Object>> conditions;
    for (const char16_t* n : {u"LowMemoryCondition", u"HighMemoryCondition", u"LowPagedPoolCondition", u"HighPagedPoolCondition",
                              u"LowNonPagedPoolCondition", u"HighNonPagedPoolCondition", u"LowCommitCondition",
                              u"HighCommitCondition", u"MaximumCommitCondition", u"MemoryErrors"}) {
        auto e = std::make_shared<Event>(true, n[0] == u'H' && n[4] != u'C');
        conditions.push_back(e);
        Namespace::get().insert(std::u16string(u"\\KernelObjects\\") + n, e, ex);
    }
    // lsass tells the security reference monitor through it that it is there.
    ke::permanent_event(u"\\SECURITY\\LSA_AUTHENTICATION_INITIALIZED");
    // The local session manager's, for who wants to ask it something.
    ResolvedPath lsm;
    if (nt_success(resolve_nt_path(u"\\SystemRoot\\System32\\lsm.dll", lsm)) && lsm.exists) ke::permanent_event(u"\\BaseNamedObjects\\TermSrvReadyEvent");
    Namespace::get().insert(u"\\KnownDlls\\KnownDllPath", std::make_shared<SymbolicLink>(u"C:\\Windows\\System32"), ex);
    Namespace::get().insert(u"\\KnownDlls32\\KnownDllPath", std::make_shared<SymbolicLink>(u"C:\\Windows\\SysWOW64"), ex);
}

NTSYS(NtOpenDirectoryObject) {
    ensure_namespace();
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    auto o = Namespace::get().lookup(path);
    if (!o && ke::has_directory(path)) o = directory(path);
    if (!o) {
        PN_INFO("[object] directory %s not found", narrow(path).c_str());
        return st::OBJECT_NAME_NOT_FOUND;
    }
    if (o->type == ObjType::SymbolicLink) o = Namespace::get().lookup(static_cast<SymbolicLink*>(o.get())->target);
    if (!o || o->type != ObjType::Directory) return st::OBJECT_TYPE_MISMATCH;
    put_word(c.arg(0), handles().insert(o, c.arg32(1)));
    return st::SUCCESS;
}

NTSYS(NtCreateDirectoryObject) {
    ensure_namespace();
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    if (path.empty()) {
        put_word(c.arg(0), handles().insert(std::make_shared<Generic>(ObjType::Directory), c.arg32(1)));
        return st::SUCCESS;
    }
    bool there = Namespace::get().lookup(path) != nullptr || ke::has_directory(path);
    if (there && !(gp<ObjectAttributes>(c.arg(2))->Attributes & OBJ_OPENIF)) return st::OBJECT_NAME_COLLISION;
    ke::add_directory(path);
    put_word(c.arg(0), handles().insert(directory(path), c.arg32(1)));
    if (there) return st::OBJECT_NAME_EXISTS;
    return st::SUCCESS;
}

NTSYS(NtCreateDirectoryObjectEx) { return sys_NtCreateDirectoryObject(c); }

// Private namespaces are directories that a boundary (a name, and accounts one must belong to) stands
// for instead of a path. Everyone here belongs to every boundary: the whole description is the name.
static std::u16string private_namespace(u64 boundary) {
    if (!boundary) return {};
    auto* b = gp<u32>(boundary);  // version, items, total size, flags
    u32 size = b[2];
    if (b[0] != 1 || size < 16 || size > 0x10000) return {};
    u64 hash = 0xCBF29CE484222325ull;
    for (u32 i = 0; i < size; ++i) hash = (hash ^ gp<u8>(boundary)[i]) * 0x100000001B3ull;
    char name[32];
    std::snprintf(name, sizeof name, "%016llx", (unsigned long long)hash);
    return u"\\PrivateNamespace\\" + widen(name);
}

// NtCreatePrivateNamespace(handle*, access, attributes, boundary)
NTSYS(NtCreatePrivateNamespace) {
    ensure_namespace();
    std::u16string path = private_namespace(c.arg(3));
    if (path.empty()) return st::INVALID_PARAMETER;
    if (ke::has_directory(path)) return st::OBJECT_NAME_COLLISION;
    ke::add_directory(path);
    put_word(c.arg(0), handles().insert(directory(path), c.arg32(1)));
    return st::SUCCESS;
}

NTSYS(NtOpenPrivateNamespace) {
    ensure_namespace();
    std::u16string path = private_namespace(c.arg(3));
    if (path.empty()) return st::INVALID_PARAMETER;
    if (!ke::has_directory(path)) return st::OBJECT_NAME_NOT_FOUND;
    put_word(c.arg(0), handles().insert(directory(path), c.arg32(1)));
    return st::SUCCESS;
}

NTSYS(NtDeletePrivateNamespace) {
    NTSTATUS s;
    auto d = ref_as<Generic>(c.arg(0), ObjType::Directory, s);
    if (!d) return s;
    ke::remove_directory(d->name);
    return st::SUCCESS;
}

NTSYS(NtOpenSymbolicLinkObject) {
    ensure_namespace();
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    auto o = Namespace::get().lookup(path);
    if (!o) return st::OBJECT_NAME_NOT_FOUND;
    if (o->type != ObjType::SymbolicLink) return st::OBJECT_TYPE_MISMATCH;
    put_word(c.arg(0), handles().insert(o, c.arg32(1)));
    return st::SUCCESS;
}

NTSYS(NtQuerySymbolicLinkObject) {
    NTSTATUS s;
    auto l = ref_as<SymbolicLink>(c.arg(0), ObjType::SymbolicLink, s);
    if (!l) return s;
    auto* us = gp<UnicodeString>(c.arg(1));
    u32 need = static_cast<u32>(l->target.size() * 2);
    if (c.arg(2)) *gp<u32>(c.arg(2)) = need + 2;
    if (us->MaximumLength < need) return st::BUFFER_TOO_SMALL;
    std::memcpy(gp<void>(us->Buffer), l->target.data(), need);
    us->Length = static_cast<u16>(need);
    if (us->MaximumLength >= need + 2) *gp<char16_t>(us->Buffer + need) = 0;
    return st::SUCCESS;
}

NTSYS(NtCreateSymbolicLinkObject) {
    std::u16string path;
    NTSTATUS s = object_path(c.arg(2), path);
    if (!nt_success(s)) return s;
    auto l = std::make_shared<SymbolicLink>(read_ustr(c.arg(3)));
    std::shared_ptr<Object> ex;
    if (!path.empty() && !Namespace::get().insert(path, l, ex)) return st::OBJECT_NAME_COLLISION;
    put_word(c.arg(0), handles().insert(l, c.arg32(1)));
    return st::SUCCESS;
}

// NtQueryDirectoryObject(DirectoryHandle, Buffer, Length, ReturnSingleEntry, RestartScan, Context, ReturnLength)
// The buffer gets OBJECT_DIRECTORY_INFORMATION {Name, TypeName} entries, an empty one, then the strings.
NTSYS(NtQueryDirectoryObject) {
    NTSTATUS s;
    auto dir = ref_as<Generic>(c.arg(0), ObjType::Directory, s);
    if (!dir) return s;
    u64 buf = c.arg(1);
    u32 len = c.arg32(2);
    u32* context = gp<u32>(c.arg(5));
    u32* ret = out_ptr<u32>(c.arg(6));
    std::map<std::u16string, ObjType> all;
    for (auto& [n, o] : Namespace::get().list(dir->name)) all[n] = o->type;
    for (auto& [n, t] : ke::names_in(dir->name)) all[n] = t;
    std::vector<std::pair<std::u16string, std::u16string>> pick;
    u32 at = c.flag(4) ? 0 : *context, need = sizeof(UnicodeString) * 2;
    if (at >= all.size()) {
        // The buffer still gets its closing empty entry, by which callers find the end.
        if (len >= need) std::memset(gp<void>(buf), 0, need);
        return st::NO_MORE_ENTRIES;
    }
    bool more = false;
    for (auto it = std::next(all.begin(), at); it != all.end(); ++it) {
        std::u16string type = widen(type_name(it->second));
        u32 n = static_cast<u32>(sizeof(UnicodeString) * 2 + it->first.size() * 2 + type.size() * 2 + 4);
        if (need + n > len) {
            more = true;
            need += pick.empty() ? n : 0;
            break;
        }
        need += n;
        pick.emplace_back(it->first, type);
        if (c.flag(3)) break;
    }
    if (ret) *ret = need;
    if (pick.empty()) return st::BUFFER_TOO_SMALL;
    u64 entry = buf, text = buf + (pick.size() + 1) * sizeof(UnicodeString) * 2;
    auto put = [&](const std::u16string& v) {
        auto* us = gp<UnicodeString>(entry);
        us->Length = static_cast<u16>(v.size() * 2);
        us->MaximumLength = static_cast<u16>(us->Length + 2);
        us->Buffer = text;
        std::memcpy(gp<void>(text), v.c_str(), v.size() * 2 + 2);
        text += v.size() * 2 + 2;
        entry += sizeof(UnicodeString);
    };
    for (auto& [n, t] : pick) put(n), put(t);
    std::memset(gp<void>(entry), 0, sizeof(UnicodeString) * 2);
    *context = at + static_cast<u32>(pick.size());
    return more ? st::MORE_ENTRIES : st::SUCCESS;
}

// ---- tracing, telemetry, licensing -------------------------------------------------------

namespace {

struct TraceSession {
    u64 handle = 0;
    u32 buffer_size = 64;
    u32 min_buffers = 2;
    u32 max_buffers = 32;
};

std::mutex g_trace_mu;
std::unordered_map<std::u16string, TraceSession> g_trace_by_name;
std::unordered_map<u64, std::u16string> g_trace_name_by_id;
u64 g_next_trace_id = 0x10;

u64 trace_id_for_eventlog(const std::u16string& name) {
    return 0x10 + (std::hash<std::u16string>{}(name) & 0x1F);
}

void write_trace_metrics(u32* w, const TraceSession& s) {
    if (!w[12]) w[12] = s.buffer_size;          // BufferSize, KB
    if (!w[13]) w[13] = s.min_buffers;          // MinimumBuffers
    if (!w[14]) w[14] = s.max_buffers;          // MaximumBuffers
    w[22] = w[23] = w[13];                      // NumberOfBuffers, FreeBuffers
}

}  // namespace

static std::atomic<u64> g_triggers{0};  // the provider whose events start services, in the process that has it
// NtTraceControl(Code, In, InLength, Out, OutLength, ReturnLength). No events flow through trace
// sessions, but services and tools such as Resource Monitor start, query, update, flush, and stop
// named sessions (including "NT Kernel Logger" and "EVENTLOG-*") and expect their handles and
// metadata to persist for the lifetime of the session.
NTSYS(NtTraceControl) {
    const u32 code = c.arg32(0) & 0x7FFFFFFF;  // the highest bit: for a 32-bit program
    switch (code) {
        case 0x0F: {  // register a provider: its handle, and that it is not enabled, but for one
            u64 out = c.arg(3);
            if (!out || c.arg32(4) < 0xA0) return st::BUFFER_TOO_SMALL;
            const bool triggers = provider_of_triggers(out);
            *gp<u64>(out + 0x18) = handles().insert(std::make_shared<Event>(true, false), 0x1F0003);
            if (triggers) g_triggers = *gp<u64>(out + 0x18);
            if (c.arg(5)) *gp<u32>(c.arg(5)) = 0xA0;
            return st::SUCCESS;
        }
        // Trace sessions: WMI_LOGGER_INFORMATION, with the session handle at Wnode.HistoricalContext (+0x08).
        case 1: case 2: case 3: case 4: case 5: {  // start, stop, query, update, flush
            const u64 in = c.arg(1), out = c.arg(3);
            const u32 in_len = c.arg32(2), out_len = c.arg32(4);
            if (!in || !out || in_len < 0xB0 || out_len < 0xB0) return st::BUFFER_TOO_SMALL;
            if (out != in) std::memmove(gp<void>(out), gp<void>(in), std::min(in_len, out_len));
            const std::u16string name = upcase(read_ustr(in + 0x90));
            const u64 req_handle = *gp<u64>(in + 8);
            PN_INFO("[trace] session '%s', code %u, handle %llx", narrow(name).c_str(), code,
                    static_cast<unsigned long long>(req_handle));
            u32* w = gp<u32>(out);
            TraceSession info{};
            {
                std::lock_guard lk(g_trace_mu);
                auto find_session = [&]() -> std::unordered_map<std::u16string, TraceSession>::iterator {
                    if (!name.empty()) {
                        auto it = g_trace_by_name.find(name);
                        if (it != g_trace_by_name.end()) return it;
                    }
                    if (req_handle) {
                        auto nit = g_trace_name_by_id.find(req_handle);
                        if (nit != g_trace_name_by_id.end()) return g_trace_by_name.find(nit->second);
                    }
                    return g_trace_by_name.end();
                };
                if (code == 1) {  // start
                    auto it = find_session();
                    if (it == g_trace_by_name.end()) {
                        TraceSession s{};
                        s.handle = req_handle ? req_handle : g_next_trace_id++;
                        if (g_next_trace_id <= s.handle && req_handle) g_next_trace_id = s.handle + 1;
                        if (w[12]) s.buffer_size = w[12];
                        if (w[13]) s.min_buffers = w[13];
                        if (w[14]) s.max_buffers = w[14];
                        std::u16string key = name;
                        if (key.empty()) {
                            key = u"__ANON_";
                            for (char ch : std::to_string(s.handle)) key.push_back(static_cast<char16_t>(ch));
                        }
                        g_trace_name_by_id[s.handle] = key;
                        it = g_trace_by_name.emplace(key, s).first;
                    }
                    info = it->second;
                } else {
                    auto it = find_session();
                    const bool is_eventlog = name.rfind(u"EVENTLOG-", 0) == 0;
                    if (it == g_trace_by_name.end() && !is_eventlog && !req_handle) {
                        return 0xC0000296;  // STATUS_WMI_INSTANCE_NOT_FOUND
                    }
                    if (it != g_trace_by_name.end()) {
                        if (code == 4) {  // update
                            if (w[12]) it->second.buffer_size = w[12];
                            if (w[13]) it->second.min_buffers = w[13];
                            if (w[14]) it->second.max_buffers = w[14];
                        }
                        info = it->second;
                        if (code == 2) {  // stop
                            g_trace_name_by_id.erase(it->second.handle);
                            g_trace_by_name.erase(it);
                        }
                    } else {
                        info.handle = req_handle ? req_handle : trace_id_for_eventlog(name);
                    }
                }
            }
            *gp<u64>(out + 8) = info.handle;
            write_trace_metrics(w, info);
            if (c.arg(5)) *gp<u32>(c.arg(5)) = out_len;
            return st::SUCCESS;
        }
        case 0xC: {  // a new activity id
            if (!c.arg(3) || c.arg32(4) < 16) return st::BUFFER_TOO_SMALL;
            static std::atomic<u32> n{0};
            u32* id = gp<u32>(c.arg(3));
            id[0] = ++n, id[1] = static_cast<u32>(process().pid), id[2] = 0, id[3] = 0x504E54;
            if (c.arg(5)) *gp<u32>(c.arg(5)) = 16;
            return st::SUCCESS;
        }
        case 0x18:  // lsass: the security log's provider
        // The event to signal when a trace wants something from this process. .NET takes it as a fault if
        // that fails.
        case 0x1B:
        case 0x1E:  // provider traits
            return st::SUCCESS;
    }
    PN_INFO("[trace] control code %x not supported", c.arg32(0));
    return st::NOT_SUPPORTED;
}
// NtTraceEvent(Provider, Flags, Size, Fields). Nobody reads events, but for those that start services.
NTSYS(NtTraceEvent) {
    if (c.arg(0) && c.arg(0) == g_triggers) trigger_services(c.arg(3), c.arg32(2));
    return st::SUCCESS;
}
// NtQueryLicenseValue(Name, Type, Data, DataSize, ResultSize): what this edition of Windows has, from
// the table its image keeps in ProductOptions\ProductPolicy: a header of 20 bytes, then for each value
// its size, those of name and data, the type, flags, name and data.
NTSYS(NtQueryLicenseValue) {
    std::u16string want = upcase(read_ustr(c.arg(0)));
    PN_TRACE("    license value %s", narrow(want).c_str());
    RegistryLock lk;
    std::shared_ptr<RegNode> key;
    if (!nt_success(reg_open(u"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Control\\ProductOptions", false, key))) return st::OBJECT_NAME_NOT_FOUND;
    const RegValue* policy = reg_value(*key, u"ProductPolicy");
    if (!policy) return st::OBJECT_NAME_NOT_FOUND;
    const std::vector<u8>& d = policy->data;
    struct Entry {
        u16 size, name, type, data;
        u32 flags, reserved;
    };
    for (size_t at = 20; at + sizeof(Entry) <= d.size();) {
        Entry e;
        memcpy(&e, &d[at], sizeof e);
        if (e.size < sizeof e + e.name + e.data || at + e.size > d.size()) break;
        std::u16string name(e.name / 2, 0);
        memcpy(name.data(), &d[at + sizeof e], name.size() * 2);
        if (upcase(name) == want) {
            if (c.arg(1)) *gp<u32>(c.arg(1)) = e.type;
            if (c.arg(4)) *gp<u32>(c.arg(4)) = e.data;
            if (c.arg32(3) < e.data) return st::BUFFER_TOO_SMALL;
            if (c.arg(2)) memcpy(gp<u8>(c.arg(2)), &d[at + sizeof e + e.name], e.data);
            return st::SUCCESS;
        }
        at += e.size;
    }
    return st::OBJECT_NAME_NOT_FOUND;
}
NTSYS(NtQueryDebugFilterState) { return 0; }  // FALSE
NTSYS(NtManageHotPatch) { return st::NOT_SUPPORTED; }
NTSYS(NtQuerySystemEnvironmentValueEx) { return 0xC0000100; }  // STATUS_VARIABLE_NOT_FOUND

NTSYS(NtAllocateUuids) {
    static std::atomic<u64> seq{0};
    u64 t = system_time_100ns();
    *gp<u64>(c.arg(0)) = t;
    *gp<u32>(c.arg(1)) = 1;
    *gp<u32>(c.arg(2)) = static_cast<u32>(seq++);
    if (c.arg(3)) std::memcpy(gp<void>(c.arg(3)), "POCKET", 6);
    return st::SUCCESS;
}

NTSYS(NtDisplayString) {
    std::string s = narrow(read_ustr(c.arg(0)));
    logf("[display] %s", s.c_str());
    return st::SUCCESS;
}

static const char* hard_error_name(u32 code) {
    switch (code) {
    case 0xC0000135u: return "STATUS_DLL_NOT_FOUND";
    case 0xC0000142u: return "STATUS_DLL_INIT_FAILED";
    case 0xC0000139u: return "STATUS_ENTRYPOINT_NOT_FOUND";
    case 0xC0000138u: return "STATUS_ORDINAL_NOT_FOUND";
    case 0xC000007Bu: return "STATUS_INVALID_IMAGE_FORMAT";
    case 0xC000012Fu: return "STATUS_INVALID_IMAGE_NOT_MZ";
    case 0xC0000005u: return "STATUS_ACCESS_VIOLATION";
    case 0xC0000144u:
    case 0xD0000144u: return "STATUS_UNHANDLED_EXCEPTION";
    case 0x40000015u: return "STATUS_FATAL_APP_EXIT";
    default: return nullptr;
    }
}

// A string of a hard error, for one line of the log and of the display's protocol. Empty if it cannot be read.
static std::string error_text(u64 p) {
    AddressSpace& as = AddressSpace::get();
    if (!p || !as.readable(p, sizeof(UnicodeString))) return {};
    const auto* us = gp<UnicodeString>(p);
    if (!us->Length || !as.readable(us->Buffer, us->Length)) return {};
    std::u16string s = read_ustr(p).substr(0, 260);
    for (char16_t& ch : s)
        if (ch < 0x20) ch = u'?';
    return narrow(s);
}

// A program ends before its first window when a DLL it needs is not there. Windows has a message box for this, which we do
// not have: the app says it. Windows' own programs try things nobody asked for, so those are only in the log.
static void missing_dll(const std::string& dll) {
    const std::u16string& path = process().image_path;
    if (dll.empty() || upcase(path).rfind(u"\\??\\C:\\WINDOWS\\", 0) == 0) return;
    win32k::tell_display("missing " + dll + "\t" + narrow(path.substr(path.rfind(u'\\') + 1)));
}

NTSYS(NtRaiseHardError) {
    // (ErrorStatus, NumberOfParameters, UnicodeStringParameterMask, Parameters, ResponseOption, Response)
    const u32 status = c.arg32(0), n = std::min<u32>(c.arg32(1), 4), strings = c.arg32(2);
    const u64 at = c.arg(3);
    std::string params, first;
    for (u32 i = 0; i < n && at && AddressSpace::get().readable(at + i * 8, 8); ++i) {
        const u64 v = gp<u64>(at)[i];
        std::string text = strings >> i & 1 ? error_text(v) : std::string();
        text.erase(0, text.find_last_of("\\/") + 1);  // the names of folders can be the user's
        if (i == 0) first = text;
        char b[24];
        std::snprintf(b, sizeof(b), " %llx", (unsigned long long)v);
        params += text.empty() ? b : " \"" + text + "\"";
    }
    const char* name = hard_error_name(status);
    // A program can ask for the same missing DLL hundreds of times: the first tells all of it, and three more that it goes on.
    static std::mutex lock;
    static std::map<std::string, u32> seen;
    u32 times = 0;
    if (std::lock_guard hold(lock); seen.size() < 200) times = seen[std::to_string(status) + first]++;
    if (times < 4) logf("[hard error] status 0x%x%s%s%s%s%s", status, name ? " (" : "", name ? name : "", name ? ")" : "",
         params.empty() ? "" : (std::string(", parameters") + params).c_str(), times == 3 ? ", more of these are not logged" : "");
    // SEM_FAILCRITICALERRORS of the process, or of the thread in TEB.HardErrorMode: the program deals with it, and nobody is told.
    // The bit in the status, HARDERROR_OVERRIDE_ERRORMODE, is for what is told all the same.
    if ((!(process().error_mode & 1) || *gp<u32>(c.th->teb + 0x16B0) & 0x10) && !(status & 0x10000000)) {
        if (c.arg(5)) *gp<u32>(c.arg(5)) = 0;  // ResponseReturnToCaller
        return st::SUCCESS;
    }
    if (g_verbose >= 1 && !times) {
        dump_state(c.uc, 0);
        // What was called before is still below the stack pointer: signed return addresses show where the error came from.
        std::string old;
        u64 sp = uc_sp(c.uc);
        for (u64 at = sp - 0x1800; at < sp; at += 8) {
            u64 v = *gp<u64>(at), plain = v & 0x7FFFFFFFFFull;
            if (v >> 39 == 0 || v >> 55 == 0x1FF || plain < 0x10000 || (plain & 3)) continue;
            char b[24];
            std::snprintf(b, sizeof b, " %llx", (unsigned long long)plain);
            old += b;
        }
        logf("  returned from:%s", old.c_str());
        log_recent_syscalls(400);
    }
    if (status == st::DLL_NOT_FOUND) missing_dll(first);
    if (c.arg(5)) *gp<u32>(c.arg(5)) = 1;  // ResponseNotHandled
    return st::SUCCESS;
}

// The process's WNF notification event: we deliver no notifications, so remembering nothing is enough.

// The UI language is the boot language and never changes.
NTSYS(NtIsUILanguageComitted) { return st::SUCCESS; }

// The switches by which Windows' libraries keep an older behaviour for older programs ("quirks"). In this table all of them are off, for
// everybody, so that a program hears "off" instead of an error. A switch is asked for by part and number; the parts share their records:
// at 0 u16 version, u16 parts, u32 size of the table; then for each part u16 records, and at +8 a u64 with their place in the table.
// A record has 0x22c bytes, and is off with no edition of Windows in it (+0x10c).
static u64 quirks_of_process() {
    constexpr u32 kParts = 256, kRecords = 1024, kRecord = 0x22C, kFirst = 8 + kParts * 16;
    static std::mutex lock;
    static u64 table = 0;
    std::lock_guard hold(lock);
    if (table) return table;
    u64 base = 0, size = kFirst + kRecords * kRecord;
    VmPlacement low;
    if (g_wow) low.zero_bits = 0x7FFFFFFF;
    if (!nt_success(AddressSpace::get().allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE, low))) return 0;
    *gp<u16>(base) = 1, *gp<u16>(base + 2) = kParts, *gp<u32>(base + 4) = kFirst + kRecords * kRecord;
    for (u32 i = 0; i < kParts; i++) *gp<u16>(base + 8 + i * 16) = kRecords, *gp<u64>(base + 16 + i * 16) = kFirst;
    return table = base;
}

// NtApphelpCacheControl(service, data): the kernel's list of programs with settings for compatibility, which is empty. A question about a
// package (service 0, kind 1) wants the records in a buffer (+0x178, its size at +0x180), and for a package without any the size is 0.
// Service 8 wants the address of the table above in that buffer.
NTSYS(NtApphelpCacheControl) {
    const u32 service = c.arg32(0);
    const u64 data = c.arg(1);
    if (data && service == 0 && *gp<u32>(data) == 1) {
        *gp<u32>(data + 0x180) = 0;
        return st::SUCCESS;
    }
    if (data && service == 8 && *gp<u64>(data + 0x178) && *gp<u32>(data + 0x180) >= 4) {
        const u64 table = quirks_of_process();
        if (!table) return st::NO_MEMORY;
        const u32 size = std::min<u32>(*gp<u32>(data + 0x180), 8);
        std::memcpy(gp<void>(*gp<u64>(data + 0x178)), &table, size);
        return st::SUCCESS;
    }
    return 0xC0000225;  // STATUS_NOT_FOUND
}

// NtShutdownSystem(action): halt 0, reboot 1, power off 2. Whoever calls has asked the programs before.
NTSYS(NtShutdownSystem) {
    PN_INFO("[system] shutting down (%u)", c.arg32(0));
    win32k::end_session(c.arg32(0) == 1);
    return st::SUCCESS;
}

// ---- what only services ask for ---------------------------------------------------------------

NTSYS(NtInitializeRegistry) { return st::SUCCESS; }
NTSYS(NtSetUuidSeed) { return st::SUCCESS; }
NTSYS(NtLoadDriver) {
    std::u16string name = read_ustr(c.arg(0));
    std::u16string up = upcase(name);
    const size_t slash = up.rfind(u'\\');
    const std::u16string drv = slash == std::u16string::npos ? up : up.substr(slash + 1);
    static const std::unordered_set<std::u16string> built_in = {
        u"NSI", u"AFD", u"TDX", u"TCPIP", u"NDIS", u"NETBT", u"NETBIOS",
        u"MUP", u"RDBSS", u"MRXSMB", u"MRXSMB20", u"BOWSER", u"NSIPROXY", u"NPFS",
        u"KSECDD", u"CNG", u"HTTP", u"MPSDRV"};
    if (built_in.count(drv)) return st::SUCCESS;
    PN_INFO("[system] no driver %s", narrow(name).c_str());
    return st::OBJECT_NAME_NOT_FOUND;
}
NTSYS(NtUnloadDriver) { return st::OBJECT_NAME_NOT_FOUND; }
NTSYS(NtSetSystemEnvironmentValue) { return st::NOT_SUPPORTED; }
NTSYS(NtSetSystemEnvironmentValueEx) { return st::NOT_SUPPORTED; }

// Transactions. What is done in one takes effect at once, and cannot be taken back.
NTSYS(NtCreateTransaction) {
    put_word(c.arg(0), handles().insert(std::make_shared<Event>(true, false), c.arg32(1)));
    return st::SUCCESS;
}
NTSYS(NtCreateRegistryTransaction) {
    put_word(c.arg(0), handles().insert(std::make_shared<Event>(true, false), c.arg32(1)));
    return st::SUCCESS;
}
NTSYS(NtCommitRegistryTransaction) { return st::SUCCESS; }
NTSYS(NtRollbackRegistryTransaction) { return st::NOT_SUPPORTED; }
NTSYS(NtCommitTransaction) { return st::SUCCESS; }
NTSYS(NtRollbackTransaction) { return st::NOT_SUPPORTED; }

}  // namespace pn
