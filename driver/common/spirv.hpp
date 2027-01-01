// A shader in other words, for a driver whose compiler gives up on it.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <initializer_list>
#include <map>
#include <mutex>
#include <vector>

namespace spirv {

using Code = std::vector<uint32_t>;

// Numbers without a sign are compared as ones with a sign, after their highest bit is turned over: the result is the same. PowerVR's
// compiler (Pixel 10 Pro) fails with VK_ERROR_UNKNOWN when a loop's end is moved by a loop within it that can be left early, such as
//   for (uint e = hi; e > s; e--) while (s < e) { if (full(s)) break; s++; }
// and takes it in this form. Empty: there is nothing to change.
inline Code other_comparisons(const uint32_t* p, size_t n) {
    enum : uint32_t { Name = 5, MemberName = 6, String = 7, Line = 8, TypeInt = 21, Constant = 43, Function = 54, Decorate = 71, GroupMemberDecorate = 75,
                      UGreaterThan = 172, SGreaterThan = 173, ULessThanEqual = 178, SLessThanEqual = 179, BitwiseXor = 198 };
    if (n < 5 || p[0] != 0x07230203) return {};
    uint32_t next = p[3];
    std::map<uint32_t, uint32_t> highest;  // the constant 0x80000000 of each type of 32-bit numbers
    std::map<uint32_t, uint32_t> types;    // of the numbers of these types
    Code constants, out(p, p + 5);
    bool any = false, begun = false;
    auto put = [](Code& c, uint32_t op, std::initializer_list<uint32_t> words) {
        c.push_back(uint32_t(words.size() + 1) << 16 | op);
        c.insert(c.end(), words);
    };
    for (size_t i = 5; i < n;) {
        const uint32_t *at = p + i, words = *at >> 16, op = *at & 0xFFFF;
        if (!words || i + words > n) return {};
        i += words;
        if (op == TypeInt && words == 4 && at[2] == 32) {
            put(constants, Constant, {at[1], next, 0x80000000});
            highest[at[1]] = next++;
        } else if (words >= 3 && !(op >= Name && op <= Line) && !(op >= Decorate && op <= GroupMemberDecorate) && highest.count(at[1])) {
            types[at[2]] = at[1];
        }
        if (op == Function && !begun) {
            begun = true;
            out.insert(out.end(), constants.begin(), constants.end());
        }
        // 172, 174, 176 and 178 compare without a sign, and the number after each with one.
        if (op >= UGreaterThan && op <= ULessThanEqual && op % 2 == 0 && words == 5) {
            const auto a = types.find(at[3]), b = types.find(at[4]);
            if (a != types.end() && b != types.end()) {
                put(out, BitwiseXor, {a->second, next, at[3], highest[a->second]});
                put(out, BitwiseXor, {b->second, next + 1, at[4], highest[b->second]});
                put(out, op + 1, {at[1], at[2], next, next + 1});
                next += 2;
                any = true;
                continue;
            }
        }
        out.insert(out.end(), at, at + words);
    }
    if (!any) return {};
    out[3] = next;
    return out;
}

constexpr uint32_t kPowerVR = 0x1010;  // its number as a maker

// The code of the modules there are, to have it when a pipeline fails. Include Vulkan's types before this file.
struct Modules {
    std::mutex lock;
    std::map<VkShaderModule, Code> all;
    void add(VkShaderModule m, const uint32_t* code, size_t words) {
        std::lock_guard g(lock);
        all[m].assign(code, code + words);
    }
    void drop(VkShaderModule m) {
        std::lock_guard g(lock);
        all.erase(m);
    }
    // Makes the pipeline once more, with the stages in other words. `make_module(code)` and `drop_module(m)` are Vulkan's, without its other
    // parameters; `make(stages)` is the pipeline, and what it returns is what this one does.
    template <class MakeModule, class DropModule, class Make>
    VkResult again(VkResult failed, const VkPipelineShaderStageCreateInfo* stages, uint32_t count, MakeModule make_module, DropModule drop_module, Make make) {
        std::vector<VkPipelineShaderStageCreateInfo> other(stages, stages + count);
        std::vector<VkShaderModule> made;
        for (auto& s : other) {
            Code code;
            {
                std::lock_guard g(lock);
                if (auto it = all.find(s.module); it != all.end()) code = other_comparisons(it->second.data(), it->second.size());
            }
            if (code.empty()) continue;
            if (VkShaderModule m = make_module(code)) {
                s.module = m;
                made.push_back(m);
            }
        }
        const VkResult r = made.empty() ? failed : make(other.data());
        for (VkShaderModule m : made) drop_module(m);
        if (r < 0) keep(stages, count);
        return r;
    }
    // For finding out why: POCKETNT_FAILED_SPIRV=/a/directory keeps the shaders that failed in both forms.
    void keep(const VkPipelineShaderStageCreateInfo* stages, uint32_t count) {
        const char* to = getenv("POCKETNT_FAILED_SPIRV");
        std::lock_guard g(lock);
        static int number = 0;
        for (uint32_t i = 0; to && i < count; ++i) {
            const auto it = all.find(stages[i].module);
            if (it == all.end()) continue;
            char name[512];
            snprintf(name, sizeof name, "%s/failed%d.%x.spv", to, number, unsigned(stages[i].stage));
            if (FILE* f = fopen(name, "wb")) fwrite(it->second.data(), 4, it->second.size(), f), fclose(f);
        }
        ++number;
    }
};

}  // namespace spirv
