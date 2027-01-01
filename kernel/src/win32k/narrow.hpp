// The structures that messages carry, as 32-bit window procedures know them.
#pragma once

#include "window.hpp"

namespace pn::win32k {

// Makes the 32-bit one of what lp points at while a 32-bit procedure runs, and takes back what it changed.
// The other way, from what a program sends, is wow64win.dll's work.
class Narrow {
public:
    Narrow(u32 msg, u64 wp, u64& lp) : wide_(lp) {
        if (!g_wow || !lp) return;
        // {offset, offset in the 32-bit one, bytes there}: pointers and handles lose their upper half.
        struct Field {
            u8 from, to, size;
        };
        static constexpr Field kCreate[] = {{0, 0, 4}, {8, 4, 4}, {0x10, 8, 4}, {0x18, 0xC, 4}, {0x20, 0x10, 0x14}, {0x38, 0x24, 4}, {0x40, 0x28, 4}, {0x48, 0x2C, 4}};
        static constexpr Field kPos[] = {{0, 0, 4}, {8, 4, 4}, {0x10, 8, 0x14}};
        static constexpr Field kCalc[] = {{0, 0, 0x30}};
        static constexpr Field kDraw[] = {{0, 0, 0x14}, {0x18, 0x14, 4}, {0x20, 0x18, 4}, {0x28, 0x1C, 0x10}, {0x38, 0x2C, 4}};
        static constexpr Field kMeasure[] = {{0, 0, 0x14}, {0x18, 0x14, 4}};
        static constexpr Field kDelete[] = {{0, 0, 0xC}, {0x10, 0xC, 4}, {0x18, 0x10, 4}};
        static constexpr Field kCompare[] = {{0, 0, 8}, {8, 8, 4}, {0x10, 0xC, 4}, {0x18, 0x10, 4}, {0x20, 0x14, 4}, {0x28, 0x18, 4}, {0x30, 0x1C, 4}};
        static constexpr Field kCopy[] = {{0, 0, 4}, {8, 4, 4}, {0x10, 8, 4}};
        static constexpr Field kChild[] = {{0, 0, 4}, {8, 4, 4}, {0x10, 8, 4}, {0x18, 0xC, 0x14}, {0x30, 0x20, 4}};
        static constexpr Field kBar[] = {{0, 0, 4}, {8, 4, 4}, {0x10, 8, 4}};
        static constexpr Field kBarItem[] = {{0, 0, 0x14}, {0x18, 0x14, 4}, {0x20, 0x18, 4}, {0x28, 0x1C, 0x10}, {0x38, 0x2C, 4},
                                             {0x40, 0x30, 4}, {0x48, 0x34, 4}, {0x50, 0x38, 4}, {0x58, 0x3C, 0x38}};
        auto use = [&](const Field* f, size_t n, u32 size, bool back) {
            narrow_ = heap_alloc(size);
            for (size_t i = 0; i < n; ++i) std::memcpy(gp<void>(narrow_ + f[i].to), gp<void>(lp + f[i].from), f[i].size);
            fields_ = f, count_ = back ? n : 0;
            lp = narrow_;
        };
        switch (msg) {
        case 0x01: case 0x81: use(kCreate, std::size(kCreate), 0x30, false); break;  // WM_CREATE, WM_NCCREATE
        case 0x46: case 0x47: use(kPos, std::size(kPos), 0x1C, msg == 0x46); break;  // WM_WINDOWPOSCHANGING, -CHANGED
        case 0x83: if (wp) calc(lp); break;  // WM_NCCALCSIZE; otherwise it is a RECT
        case 0x2B: use(kDraw, std::size(kDraw), 0x30, false); break;
        case 0x2C: use(kMeasure, std::size(kMeasure), 0x18, true); break;
        case 0x2D: use(kDelete, std::size(kDelete), 0x14, false); break;
        case 0x39: use(kCompare, std::size(kCompare), 0x20, false); break;
        case 0x91: use(kBar, std::size(kBar), 0xC, false); break;  // the two of menu_bar_by_program
        case 0x92: use(kBarItem, std::size(kBarItem), 0x74, false); break;
        case 0x220: use(kChild, std::size(kChild), 0x24, false); break;  // WM_MDICREATE
        case 0x4A: use(kCopy, std::size(kCopy), 0xC, false); break;
        }
    }
    ~Narrow() {
        if (!narrow_) return;
        if (rects_) std::memcpy(gp<void>(wide_), gp<void>(narrow_), rects_);
        for (size_t i = 0; i < count_; ++i) {
            const auto* f = static_cast<const u8*>(fields_) + 3 * i;
            u64 v = 0;
            std::memcpy(f[2] == 4 ? static_cast<void*>(&v) : gp<void>(wide_ + f[0]), gp<void>(narrow_ + f[1]), f[2]);
            if (f[2] == 4) *gp<u64>(wide_ + f[0]) = v;
        }
        heap_free(narrow_);
    }

private:
    void calc(u64& lp) {  // NCCALCSIZE_PARAMS {RECT[3], WINDOWPOS*}
        narrow_ = heap_alloc(0x50);
        std::memcpy(gp<void>(narrow_), gp<void>(lp), 0x30);
        *gp<u32>(narrow_ + 0x30) = static_cast<u32>(narrow_ + 0x34);
        if (const u64 p = *gp<u64>(lp + 0x30)) {
            *gp<u32>(narrow_ + 0x34) = *gp<u32>(p), *gp<u32>(narrow_ + 0x38) = *gp<u32>(p + 8);
            std::memcpy(gp<void>(narrow_ + 0x3C), gp<void>(p + 0x10), 0x14);
        }
        rects_ = 0x30;
        lp = narrow_;
    }
    u64 wide_, narrow_ = 0;
    const void* fields_ = nullptr;
    size_t count_ = 0, rects_ = 0;
};

}  // namespace pn::win32k
