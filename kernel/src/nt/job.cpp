// Job objects: processes grouped to be limited, counted and ended together. The kernel ends them
// when asked or when the last handle goes, tells a completion port who comes and goes, and keeps
// the other limits for whoever asks; memory and time are Android's to limit.
#include <linux/futex.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cstring>
#include <thread>

#include "../boot.hpp"
#include "../hostinfo.hpp"
#include "../ke.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../thread.hpp"
#include "alpc.hpp"

namespace pn {

namespace {

constexpr u32 JOB_MSG_ACTIVE_PROCESS_LIMIT = 3;
constexpr u32 kLimitActiveProcess = 0x8;

std::shared_ptr<Object> job_of(u64 h, NTSTATUS& s) {
    auto o = handles().get(h);
    s = !o ? st::INVALID_HANDLE : o->type != ObjType::Job ? st::OBJECT_TYPE_MISMATCH : st::SUCCESS;
    return nt_success(s) ? o : nullptr;
}

ke::Cell* cell_of(u64 process) {
    if (process == kCurrentProcess) return pn::process().cell;
    auto o = handles().get(process);
    return o && o->type == ObjType::Process ? o->cell : nullptr;
}

// Passes the job's messages on to its completion port, which is this process's.
void tell(ke::Job* job, std::shared_ptr<Object> port, u64 key, u32 seen) {
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, nullptr);
    for (;;) {
        u32 now = job->posted.load();
        for (; seen != now; ++seen) {
            auto m = job->ring[seen % ke::Job::kRing];
            iocp_post(port.get(), key, m.pid, st::SUCCESS, m.message);
        }
        {
            ke::Guard g;
            if (job->posted.load() == now && !job->cell && !job->active) {
                ke::unref(job);
                return;
            }
        }
        timespec ts{1, 0};
        syscall(SYS_futex, reinterpret_cast<u32*>(&job->posted), FUTEX_WAIT, now, &ts, nullptr, 0);
    }
}

}  // namespace

// NtAssignProcessToJobObject(Job, Process)
NTSYS(NtAssignProcessToJobObject) {
    NTSTATUS s;
    auto o = job_of(c.arg(0), s);
    if (!o) return s;
    ke::Guard g;
    ke::Cell* p = cell_of(c.arg(1));
    if (!p) return st::INVALID_HANDLE;
    if (p->exit_status != st::PENDING) return st::PROCESS_IS_TERMINATING;
    ke::Job* job = o->cell->job;
    if (ke::in_job(p, job)) return st::SUCCESS;
    if (job->flags() & kLimitActiveProcess && job->active >= job->active_limit()) {
        ke::post(job, JOB_MSG_ACTIVE_PROCESS_LIMIT, 0);
        ::kill(p->host_pid, SIGKILL);
        return 0xC0000044;  // STATUS_QUOTA_EXCEEDED
    }
    ke::join(p, job);
    return st::SUCCESS;
}

// NtIsProcessInJob(Process, Job): a null job asks for any.
NTSYS(NtIsProcessInJob) {
    std::shared_ptr<Object> o;
    if (c.arg(1)) {
        NTSTATUS s;
        if (!(o = job_of(c.arg(1), s))) return s;
    }
    ke::Guard g;
    ke::Cell* p = cell_of(c.arg(0));
    if (!p) return c.arg(0) == kCurrentProcess || handles().get(c.arg(0)) ? st::PROCESS_NOT_IN_JOB : st::INVALID_HANDLE;
    return (o ? ke::in_job(p, o->cell->job) : p->job != nullptr) ? 0x124 /*STATUS_PROCESS_IN_JOB*/ : st::PROCESS_NOT_IN_JOB;
}

// NtTerminateJobObject(Job, ExitStatus)
NTSYS(NtTerminateJobObject) {
    NTSTATUS s;
    auto o = job_of(c.arg(0), s);
    if (!o) return s;
    bool self;
    {
        ke::Guard g;
        self = ke::in_job(process().cell, o->cell->job);
        PN_INFO("[job] NtTerminateJobObject status=0x%x self=%d from%s", c.arg32(1), (int)self, cpu_callers(c.uc, 8).c_str());
        ke::end_members(o->cell->job, c.arg32(1), getpid());
    }
    if (self) exit_process(c.arg32(1));
    return st::SUCCESS;
}

// NtSetInformationJobObject(Job, Class, Information, Length)
NTSYS(NtSetInformationJobObject) {
    NTSTATUS s;
    auto o = job_of(c.arg(0), s);
    if (!o) return s;
    ke::Job* job = o->cell->job;
    u32 cls = c.arg32(1), len = c.arg32(3);
    u64 in = c.arg(2);
    ke::Guard g;
    switch (cls) {
        case 2: case 9:  // the basic and the extended limits, of which the first are a part
            if (cls == 2 ? len != 64u : (len != 144u && len != 152u)) return st::INFO_LENGTH_MISMATCH;
            std::memcpy(job->limits, gp<void>(in), len);
            return st::SUCCESS;
        case 4:
            if (len != 4) return st::INFO_LENGTH_MISMATCH;
            job->ui = *gp<u32>(in);
            return st::SUCCESS;
        case 7: {  // {CompletionKey, CompletionPort}
            if (len != 16) return st::INFO_LENGTH_MISMATCH;
            auto port = handles().get(*gp<u64>(in + 8));
            if (!port || port->type != ObjType::IoCompletion) return st::INVALID_HANDLE;
            if (job->port) return st::INVALID_PARAMETER;
            job->port = true;
            ++job->refs;
            // Those already in it are announced too.
            u32 seen = job->posted.load();
            for (ke::Cell* p : ke::processes())
                if (ke::in_job(p, job)) ke::post(job, ke::JOB_MSG_NEW_PROCESS, p->pid);
            std::thread(tell, job, port, *gp<u64>(in), seen).detach();
            return st::SUCCESS;
        }
        default:
            PN_TRACE("    job information class %u is not kept", cls);
            return st::SUCCESS;
    }
}

// NtQueryInformationJobObject(Job, Class, Information, Length, ReturnLength): without a job, the caller's.
NTSYS(NtQueryInformationJobObject) {
    std::shared_ptr<Object> o;
    if (c.arg(0)) {
        NTSTATUS s;
        if (!(o = job_of(c.arg(0), s))) return s;
    }
    ke::Guard g;
    ke::Job* job = o ? o->cell->job : process().cell->job;
    if (!job) return st::ACCESS_DENIED;
    u32 cls = c.arg32(1), len = c.arg32(3);
    u64 out = c.arg(2);
    std::vector<u8> b;
    auto put32 = [&](size_t at, u32 v) { std::memcpy(&b[at], &v, 4); };
    auto put64 = [&](size_t at, u64 v) { std::memcpy(&b[at], &v, 8); };
    switch (cls) {
        case 1: case 8: {  // JobObjectBasicAccountingInformation, JobObjectBasicAndIoAccountingInformation
            b.resize(cls == 1 ? 48 : 96);
            HostUsage all = job->used;
            for (ke::Cell* p : ke::processes())
                if (ke::in_job(p, job) && p->host_pid) ke::add_usage(all, p->ended ? p->used : host_usage(p->host_pid, HP_STAT | HP_IO));
            put64(0x00, all.user);
            put64(0x08, all.kernel);
            put64(0x10, all.user);
            put64(0x18, all.kernel);
            put32(0x24, job->total);
            put32(0x28, job->active);
            put32(0x2C, job->terminated);
            if (cls == 8) {
                put64(0x30, all.read_ops);
                put64(0x38, all.write_ops);
                put64(0x48, all.read_bytes);
                put64(0x50, all.write_bytes);
            }
            break;
        }
        case 2: b.assign(job->limits, job->limits + 64); break;
        case 9: b.assign(job->limits, job->limits + (len >= 152 ? 152 : 144)); break;
        case 3: {
            std::vector<u64> pids;
            for (ke::Cell* p : ke::processes())
                if (ke::in_job(p, job)) pids.push_back(p->pid);
            u32 need = static_cast<u32>(8 + std::max<size_t>(1, pids.size()) * 8);
            if (len < 16) {
                if (c.arg(4)) *gp<u32>(c.arg(4)) = need;
                return st::INFO_LENGTH_MISMATCH;
            }
            size_t fit = std::min<size_t>(pids.size(), (len - 8) / 8);
            *gp<u32>(out) = static_cast<u32>(pids.size());
            *gp<u32>(out + 4) = static_cast<u32>(fit);
            std::memcpy(gp<void>(out + 8), pids.data(), fit * 8);
            if (c.arg(4)) *gp<u32>(c.arg(4)) = static_cast<u32>(8 + fit * 8);
            return fit < pids.size() ? st::BUFFER_OVERFLOW : st::SUCCESS;
        }
        case 4:
            b.resize(4);
            put32(0, job->ui);
            break;
        case 10: b.resize(4); break;   // JobObjectEndOfJobTimeInformation
        case 11:  // JobObjectGroupInformation: one processor group (0)
            b.resize(2);
            break;
        case 12: b.resize(56); break;  // JobObjectNotificationLimitInformation
        case 13: b.resize(88); break;  // JobObjectLimitViolationInformation
        case 14: {  // JobObjectGroupInformationEx: GROUP_AFFINITY {Mask, Group, Reserved[3]}
            const u32 n = g_config.cpus;
            const u64 mask = n >= 64 ? ~0ull : (1ull << n) - 1;
            b.resize(16);
            put64(0, mask);
            break;
        }
        case 15: b.resize(8); break;   // the processor's rate: not limited
        case 16: b.resize(4); break;   // JobObjectCompletionFilter
        case 19: b.resize(len >= 448 ? 448 : 432); break;  // JobObjectExtendedAccountingInformation
        case 20: b.resize(64); break;  // JobObjectWakeInformation: channel handle + 7 counters
        case 28: b.resize(16); break;  // JobObjectMemoryUsageInformation: JobMemory, PeakJobMemoryUsed
        case 29: b.resize(8); break;   // JobObjectSharedCommit: SharedCommit
        case 30: b.resize(36); break;  // JobObjectContainerId (JOBOBJECT_CONTAINER_IDENTIFIER_V2)
        case 42: b.resize(72); break;  // JobObjectIoAttribution (JOBOBJECT_IO_ATTRIBUTION_INFORMATION)
        case 46: b.resize(8); break;   // JobObjectEnergyTrackingState
        default:
            PN_INFO("[job] information class %u (len=%u) not supported", cls, len);
            return st::INVALID_INFO_CLASS;
    }
    if (len < b.size()) return st::INFO_LENGTH_MISMATCH;
    std::memcpy(gp<void>(out), b.data(), b.size());
    if (c.arg(4)) *gp<u32>(c.arg(4)) = static_cast<u32>(b.size());
    return st::SUCCESS;
}

}  // namespace pn
