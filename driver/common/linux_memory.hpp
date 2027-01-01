#pragma once

#include <fcntl.h>
#include <linux/ioctl.h>
#include <stdint.h>
#include <sys/ioctl.h>

#include <algorithm>

// Linux' own memory, for drivers that import memory but export none (Mali). What is not cached needs no flushing,
// although Vulkan may have only a cached type for it. Since Linux 5.10 there is a file for each kind of memory, before
// it was all /dev/ion (this interface of it is that of Linux 4.12). Says whether what it got is cached.
inline int linux_memory(uint64_t size, bool& cached) {
    size = (size + 0xFFF) & ~uint64_t(0xFFF);
    struct {
        uint64_t size;
        uint32_t fd, fd_flags;
        uint64_t heap_flags;
    } h{size, 0, O_RDWR | O_CLOEXEC, 0};
    static const int heaps[2] = {open("/dev/dma_heap/system-uncached", O_RDONLY | O_CLOEXEC), open("/dev/dma_heap/system", O_RDONLY | O_CLOEXEC)};
    if (!cached && heaps[0] >= 0 && ioctl(heaps[0], _IOWR('H', 0, decltype(h)), &h) == 0) return int(h.fd);
    if (heaps[1] >= 0 && ioctl(heaps[1], _IOWR('H', 0, decltype(h)), &h) == 0) return cached = true, int(h.fd);

    static const int ion = open("/dev/ion", O_RDONLY | O_CLOEXEC);
    if (ion < 0) return -1;
    struct Heap {
        char name[32];
        uint32_t type, id, reserved[3];
    };
    struct Heaps {
        uint32_t count, reserved0;
        uint64_t at;
        uint32_t reserved1, reserved2;
    };
    struct Request {
        uint64_t size;
        uint32_t heaps, flags, fd, unused;
    };
    static const uint32_t system_heaps = [] {
        Heap h[32]{};
        Heaps q{32, 0, reinterpret_cast<uint64_t>(h), 0, 0};
        uint32_t r = 0;
        if (ioctl(ion, _IOWR('I', 8, Heaps), &q) == 0)
            for (uint32_t i = 0; i < std::min(q.count, 32u); ++i)
                if (h[i].type == 0 && h[i].id < 32) r |= 1u << h[i].id;
        return r;
    }();
    Request r{size, system_heaps, cached ? 1u : 0u, 0, 0};
    if (!system_heaps || ioctl(ion, _IOWR('I', 0, Request), &r) != 0) return -1;
    return int(r.fd);
}
