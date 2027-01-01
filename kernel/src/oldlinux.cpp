#include "oldlinux.hpp"

#ifdef __ANDROID__
#include <android/api-level.h>
#endif
#include <dirent.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <vector>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

namespace pn {

bool pretend_old_linux() {
    static const bool old = std::getenv("POCKETNT_OLD_LINUX") != nullptr;
    return old;
}

void* map_at(u64 at, u64 size, int prot, int flags, int fd, u64 offset) {
    if (!pretend_old_linux()) flags |= MAP_FIXED_NOREPLACE;
    void* p = mmap(reinterpret_cast<void*>(at), size, prot, flags, fd, static_cast<off_t>(offset));
    // HarmonyOS' kernel, which is not Linux, can say that it has no such call. Without the flag the place is a wish, which it may fulfill.
    if (p == MAP_FAILED && (errno == ENOSYS || errno == EOPNOTSUPP) && flags & MAP_FIXED_NOREPLACE)
        p = mmap(reinterpret_cast<void*>(at), size, prot, flags & ~MAP_FIXED_NOREPLACE, fd, static_cast<off_t>(offset));
    if (p == MAP_FAILED || reinterpret_cast<u64>(p) == at) return p;
    munmap(p, size);
    errno = EEXIST;
    return MAP_FAILED;
}

void close_from(int lowest, int keep, int keep_end) {
    std::vector<int> all;
    DIR* d = opendir("/proc/self/fd");
    if (d) {
        while (const dirent* e = readdir(d))
            if (e->d_name[0] != '.') all.push_back(std::atoi(e->d_name));
        closedir(d);
    } else {
        for (int fd = 0; fd < 1024; ++fd) all.push_back(fd);
    }
    for (int fd : all)
        if (fd >= lowest && (fd < keep || fd >= keep_end)) ::close(fd);
}

long copy_range(int from, long long* in, int to, long long* out, u64 size) {
    // if unknown (old Linux versions)
    if (
        pretend_old_linux()
#ifdef __ANDROID__
        || android_get_device_api_level() < 34
#endif
    ) {
        errno = ENOSYS;
        return -1;
    }
    return syscall(SYS_copy_file_range, from, in, to, out, size, 0u);
}

}  // namespace pn
