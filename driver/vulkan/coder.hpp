// Carries Vulkan's structures between two processes. A coder goes through the members of a structure in their order, and there are
// three: Put writes them down, Get makes them anew elsewhere, and Back puts what a call has written into the structures of the
// caller. gen/walk.hpp has a walk() for each structure whose bytes alone do not say it all.
//
// Numbers are written as they are, each at a multiple of 8 bytes, and a size or a handle always takes 8: a 32-bit program's side has
// the same form.
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <type_traits>

#include "gen/types.hpp"

template <class C>
bool walk_any(C& c, VkStructureType type, void* p);
inline size_t size_of(VkStructureType type);

template <class C, class T>
concept Walked = requires(C& c, T& v) { walk(c, v); };

constexpr uint64_t kNone = ~0ull;       // instead of a length: a null pointer
constexpr uint32_t kChainEnd = ~0u;     // instead of a structure's type
constexpr VkImageLayout kWindowLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

// Bytes that grow.
class Bytes {
public:
    Bytes() = default;
    Bytes(const Bytes&) = delete;
    Bytes& operator=(const Bytes&) = delete;
    ~Bytes() { free(data_); }
    uint8_t* add(size_t n) {  // at a multiple of 8
        const size_t at = size_, end = at + ((n + 7) & ~size_t(7));
        if (end > room_) {
            size_t room = room_ ? room_ * 2 : 512;
            while (room < end) room *= 2;
            auto* p = static_cast<uint8_t*>(realloc(data_, room));
            if (!p) abort();
            data_ = p, room_ = room;
        }
        size_ = end;
        if (n & 7) memset(data_ + end - 8, 0, 8);
        return data_ + at;
    }
    uint8_t* data() { return data_; }
    size_t size() const { return size_; }
    void clear() { size_ = 0; }
    void cut(size_t to) { size_ = to; }

private:
    uint8_t* data_ = nullptr;
    size_t size_ = 0, room_ = 0;
};

// Writes. On the Windows side a handle to what calls are dispatched by is a pointer to an object of ours, which has the host's.
template <bool guest>
struct Put {
    static constexpr bool puts = true;
    Bytes& to;
    bool secondary = false;                             // see VkCommandBufferBeginInfo
    bool set_viewports = false, set_scissors = false;   // see VkPipelineViewportStateCreateInfo
    explicit Put(Bytes& b) : to(b) {}

    void number(uint64_t v) { memcpy(to.add(8), &v, 8); }
    template <class T>
    void raw(T& v) { memcpy(to.add(sizeof(T)), &v, sizeof(T)); }
    void size(size_t& v) { number(v); }
    void layout(VkImageLayout& v) { number(uint64_t(guest && v == kWindowLayout ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : v)); }
    template <class T>
    void handle(T& v) {
        if constexpr (guest) number(v ? reinterpret_cast<const uint64_t*>(v)[1] : 0);
        else number(uint64_t(uintptr_t(v)));
    }
    void bytes(const void* p, uint64_t n) {
        number(p ? n : kNone);
        if (p && n) memcpy(to.add(size_t(n)), p, size_t(n));
    }
    void text(const char* p) { bytes(p, p ? strlen(p) + 1 : 0); }
    void texts(const char* const* p, uint64_t n) {
        number(p ? n : kNone);
        for (uint64_t i = 0; p && i < n; ++i) text(p[i]);
    }
    template <class T>
    void each(const T* p, uint64_t n) {
        if constexpr (std::is_pointer_v<T>) {
            for (uint64_t i = 0; i < n; ++i) handle(p[i]);
        } else if constexpr (std::is_same_v<T, VkImageLayout>) {
            for (uint64_t i = 0; i < n; ++i) layout(const_cast<T&>(p[i]));
        } else if constexpr (Walked<Put, T>) {
            for (uint64_t i = 0; i < n; ++i) walk(*this, const_cast<T&>(p[i]));
        } else if (n) {
            memcpy(to.add(size_t(n) * sizeof(T)), p, size_t(n) * sizeof(T));
        }
    }
    template <class T>
    void list(const T* p, uint64_t n) {
        number(p ? n : kNone);
        if (p) each(p, n);
    }
    template <class F, class T>
    void list_if(F when, const T* p, uint64_t n) { list(p && when() ? p : nullptr, n); }
    template <class T>
    void count(const T* p) { number(p ? uint64_t(*p) : kNone); }
    // A place for what the call writes. A structure goes along, for it says which others hang on it.
    template <class T>
    void room(const T* p, uint64_t n) {
        number(p ? n : kNone);
        if constexpr (Walked<Put, T>)
            if (p) each(p, n);
    }
    void room(const void* p, uint64_t n) { number(p ? n : kNone); }
    void chain(const void* p) {
        for (auto* s = static_cast<const VkBaseInStructure*>(p); s; s = s->pNext) {
            if (!size_of(s->sType)) continue;
            number(uint32_t(s->sType));
            walk_any(*this, s->sType, const_cast<VkBaseInStructure*>(s));  // and those after it
            return;
        }
        number(kChainEnd);
    }
};

// Reads and makes anew. What it makes lasts until the next clear(); whole arrays of numbers stay where they came in.
struct Get {
    static constexpr bool puts = false;
    const uint8_t* at = nullptr;
    const uint8_t* end = nullptr;
    bool failed = false;
    bool secondary = false, set_viewports = false, set_scissors = false;

    Get() = default;
    Get(const Get&) = delete;
    ~Get() {
        clear();
        free(block_);
    }
    void start(const uint8_t* p, size_t n) { at = p, end = p + n, failed = false; }

    const uint8_t* take(uint64_t n) {
        if (failed || n > uint64_t(end - at)) {
            failed = true;
            return nullptr;
        }
        const uint8_t* p = at;
        const uint64_t whole = (n + 7) & ~7ull;
        at = whole > uint64_t(end - at) ? end : at + whole;
        return p;
    }
    uint64_t number() {
        uint64_t v = 0;
        if (const uint8_t* p = take(8)) memcpy(&v, p, 8);
        return v;
    }
    template <class T>
    void raw(T& v) {
        if (const uint8_t* p = take(sizeof(T))) memcpy(&v, p, sizeof(T));
    }
    void size(size_t& v) { v = size_t(number()); }
    void layout(VkImageLayout& v) { v = VkImageLayout(number()); }
    template <class T>
    void handle(T& v) { v = T(uintptr_t(number())); }

    template <class T>
    T* make(uint64_t n) {
        if (n > (1ull << 32) / sizeof(T)) {
            failed = true;
            return nullptr;
        }
        return static_cast<T*>(room_for(size_t(n) * sizeof(T)));
    }
    template <class V>
    void bytes(V*& p, uint64_t) {
        const uint64_t n = number();
        p = n == kNone ? nullptr : reinterpret_cast<V*>(const_cast<uint8_t*>(take(n)));
    }
    void text(const char*& p) { bytes(p, 0); }
    void texts(const char* const*& p, uint64_t) {
        const uint64_t n = number();
        p = nullptr;
        if (failed || n == kNone) return;
        const char** all = make<const char*>(n);
        for (uint64_t i = 0; all && !failed && i < n; ++i) text(all[i]);
        p = all;
    }
    template <class T>
    void each(T* p, uint64_t n) {
        for (uint64_t i = 0; p && !failed && i < n; ++i) {
            if constexpr (std::is_pointer_v<T>) handle(p[i]);
            else if constexpr (std::is_same_v<T, VkImageLayout>) layout(p[i]);
            else walk(*this, p[i]);
        }
    }
    template <class T>
    void list(const T*& p, uint64_t) {
        const uint64_t n = number();
        p = nullptr;
        if (failed || n == kNone) return;
        if constexpr (std::is_pointer_v<T> || std::is_same_v<T, VkImageLayout> || Walked<Get, T>) {
            T* all = make<T>(n);
            each(all, n);
            p = all;
        } else {
            static const uint64_t nothing = 0;
            p = n ? reinterpret_cast<const T*>(n > (1ull << 32) ? take(kNone) : take(n * sizeof(T))) : reinterpret_cast<const T*>(&nothing);
        }
    }
    template <class T>
    void list(T*& p, uint64_t n) { list(const_cast<const T*&>(p), n); }
    template <class F, class T>
    void list_if(F, const T*& p, uint64_t n) { list(p, n); }
    template <class T>
    void count(T*& p) {
        const uint64_t v = number();
        p = nullptr;
        if (failed || v == kNone) return;
        if ((p = make<T>(1))) *p = T(v);
    }
    template <class T>
    void room(T*& p, uint64_t) {
        const uint64_t n = number();
        p = nullptr;
        if (failed || n == kNone) return;
        if constexpr (std::is_void_v<T>) {
            p = make<uint8_t>(n);
        } else {
            p = make<T>(n);
            if constexpr (Walked<Get, T>) each(p, n);
        }
    }
    template <class P>
    void chain(P*& p) {
        const uint32_t type = uint32_t(number());
        p = nullptr;
        if (failed || type == kChainEnd) return;
        const size_t n = size_of(VkStructureType(type));
        if (!n) {
            failed = true;
            return;
        }
        void* s = room_for(n);
        walk_any(*this, VkStructureType(type), s);
        p = s;
    }

    void clear() {
        while (more_) {
            More* next = more_->next;
            free(more_);
            more_ = next;
        }
        used_ = 0;
    }

private:
    struct More {
        More* next;
        uint64_t pad;
    };
    static constexpr size_t kBlock = 256 << 10;
    uint8_t* block_ = nullptr;
    size_t used_ = 0;
    More* more_ = nullptr;

    void* room_for(size_t n) {
        n = (n + 15) & ~size_t(15);
        if (!block_ && !(block_ = static_cast<uint8_t*>(malloc(kBlock)))) abort();
        uint8_t* p;
        if (n <= kBlock - used_) {
            p = block_ + used_;
            used_ += n;
        } else {
            auto* m = static_cast<More*>(malloc(sizeof(More) + n));
            if (!m) {
                failed = true;
                return nullptr;
            }
            m->next = more_;
            more_ = m;
            p = reinterpret_cast<uint8_t*>(m + 1);
        }
        memset(p, 0, n);
        return p;
    }
};

// Reads what a call has written into the structures that the caller gave for it.
struct Back {
    static constexpr bool puts = false;
    const uint8_t* at = nullptr;
    const uint8_t* end = nullptr;
    bool failed = false;
    bool secondary = false, set_viewports = false, set_scissors = false;

    void start(const uint8_t* p, size_t n) { at = p, end = p + n, failed = false; }
    const uint8_t* take(uint64_t n) {
        if (failed || n > uint64_t(end - at)) {
            failed = true;
            return nullptr;
        }
        const uint8_t* p = at;
        const uint64_t whole = (n + 7) & ~7ull;
        at = whole > uint64_t(end - at) ? end : at + whole;
        return p;
    }
    uint64_t number() {
        uint64_t v = 0;
        if (const uint8_t* p = take(8)) memcpy(&v, p, 8);
        return v;
    }
    template <class T>
    void raw(T& v) {
        if (const uint8_t* p = take(sizeof(T))) memcpy(&v, p, sizeof(T));
    }
    void size(size_t& v) { v = size_t(number()); }
    void layout(VkImageLayout& v) { v = VkImageLayout(number()); }
    template <class T>
    void handle(T&) { number(); }
    void bytes(const void* p, uint64_t room) {
        const uint64_t n = number();
        if (n == kNone) return;
        const uint8_t* from = take(n);
        if (from && p) memcpy(const_cast<void*>(p), from, size_t(n < room ? n : room));
    }
    void text(const char*) { bytes(nullptr, 0); }
    void texts(const char* const*, uint64_t) {
        const uint64_t n = number();
        for (uint64_t i = 0; n != kNone && !failed && i < n; ++i) text(nullptr);
    }
    template <class T>
    void list(const T* p, uint64_t room) {
        const uint64_t n = number();
        if (failed || n == kNone || !n) return;
        if constexpr (Walked<Back, T>) {
            if (!p || n > room) failed = true;
            for (uint64_t i = 0; !failed && i < n; ++i) walk(*this, const_cast<T&>(p[i]));
        } else if constexpr (std::is_pointer_v<T> || std::is_same_v<T, VkImageLayout>) {
            for (uint64_t i = 0; i < n; ++i) {
                const uint64_t v = number();
                if constexpr (std::is_same_v<T, VkImageLayout>)
                    if (p && i < room) const_cast<T&>(p[i]) = T(v);
            }
        } else {
            const uint8_t* from = take(n * sizeof(T));
            if (from && p) memcpy(const_cast<T*>(p), from, size_t(n < room ? n : room) * sizeof(T));
        }
    }
    template <class F, class T>
    void list_if(F, const T* p, uint64_t room) { list(p, room); }
    template <class T>
    void count(T* p) {
        const uint64_t v = number();
        if (p && v != kNone && !failed) *p = T(v);
    }
    void chain(const void* p) {
        const uint32_t type = uint32_t(number());
        if (failed || type == kChainEnd) return;
        for (auto* s = static_cast<const VkBaseInStructure*>(p); s; s = s->pNext) {
            if (!size_of(s->sType)) continue;
            if (uint32_t(s->sType) != type) break;
            walk_any(*this, s->sType, const_cast<VkBaseInStructure*>(s));
            return;
        }
        failed = true;
    }
};

#include "gen/walk.hpp"

// Those whose pointers may only be looked at when other members say so: elsewhere they can be anything.

template <class T>
const T* chained(const void* p, VkStructureType type) {
    for (auto* s = static_cast<const VkBaseInStructure*>(p); s; s = s->pNext)
        if (s->sType == type) return reinterpret_cast<const T*>(s);
    return nullptr;
}

template <class C>
void walk(C& c, VkWriteDescriptorSet& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dstSet);
    c.raw(v.dstBinding);
    c.raw(v.dstArrayElement);
    c.raw(v.descriptorCount);
    c.raw(v.descriptorType);
    const VkDescriptorType t = v.descriptorType;
    c.list_if([&] { return t <= VK_DESCRIPTOR_TYPE_STORAGE_IMAGE || t == VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT; }, v.pImageInfo, v.descriptorCount);
    c.list_if([&] { return t >= VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && t <= VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC; }, v.pBufferInfo,
              v.descriptorCount);
    c.list_if([&] { return t == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || t == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER; },
              v.pTexelBufferView, v.descriptorCount);
}

template <class C>
void walk(C& c, VkDescriptorSetLayoutBinding& v) {
    c.raw(v.binding);
    c.raw(v.descriptorType);
    c.raw(v.descriptorCount);
    c.raw(v.stageFlags);
    c.list_if([&] { return v.descriptorType <= VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; }, v.pImmutableSamplers, v.descriptorCount);
}

template <class C>
void walk(C& c, VkFramebufferCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.renderPass);
    c.raw(v.attachmentCount);
    c.list_if([&] { return !(v.flags & VK_FRAMEBUFFER_CREATE_IMAGELESS_BIT); }, v.pAttachments, v.attachmentCount);
    c.raw(v.width);
    c.raw(v.height);
    c.raw(v.layers);
}

template <class C>
void walk(C& c, VkBufferCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.size);
    c.raw(v.usage);
    c.raw(v.sharingMode);
    c.raw(v.queueFamilyIndexCount);
    c.list_if([&] { return v.sharingMode == VK_SHARING_MODE_CONCURRENT; }, v.pQueueFamilyIndices, v.queueFamilyIndexCount);
}

template <class C>
void walk(C& c, VkImageCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.imageType);
    c.raw(v.format);
    c.raw(v.extent);
    c.raw(v.mipLevels);
    c.raw(v.arrayLayers);
    c.raw(v.samples);
    c.raw(v.tiling);
    c.raw(v.usage);
    c.raw(v.sharingMode);
    c.raw(v.queueFamilyIndexCount);
    c.list_if([&] { return v.sharingMode == VK_SHARING_MODE_CONCURRENT; }, v.pQueueFamilyIndices, v.queueFamilyIndexCount);
    c.layout(v.initialLayout);
}

template <class C>
void walk(C& c, VkCommandBufferBeginInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.list_if([&] { return c.secondary; }, v.pInheritanceInfo, 1);
}

template <class C>
void walk(C& c, VkPipelineViewportStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.viewportCount);
    c.list_if([&] { return !c.set_viewports; }, v.pViewports, v.viewportCount);
    c.raw(v.scissorCount);
    c.list_if([&] { return !c.set_scissors; }, v.pScissors, v.scissorCount);
}

template <class C>
void walk(C& c, VkGraphicsPipelineCreateInfo& v) {
    bool vertices = true, assembly = true, shapes = true, pixels = true, tessellated = true;
    if constexpr (C::puts) {
        auto dynamic = [&](VkDynamicState s) {
            const auto* d = v.pDynamicState;
            for (uint32_t i = 0; d && i < d->dynamicStateCount; ++i)
                if (d->pDynamicStates[i] == s) return true;
            return false;
        };
        // A part of a pipeline has only what belongs to it.
        uint32_t parts = ~0u;
        if (auto* l = chained<VkGraphicsPipelineLibraryCreateInfoEXT>(v.pNext, VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT))
            parts = l->flags;
        shapes = parts & VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT;
        assembly = parts & VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT;
        vertices = assembly && !dynamic(VK_DYNAMIC_STATE_VERTEX_INPUT_EXT);
        const bool none = shapes && v.pRasterizationState && v.pRasterizationState->rasterizerDiscardEnable &&
                          !dynamic(VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE);
        pixels = !none;
        tessellated = false;
        for (uint32_t i = 0; v.pStages && i < v.stageCount; ++i)
            if (v.pStages[i].stage & (VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT)) tessellated = true;
        c.set_viewports = dynamic(VK_DYNAMIC_STATE_VIEWPORT) || dynamic(VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT);
        c.set_scissors = dynamic(VK_DYNAMIC_STATE_SCISSOR) || dynamic(VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT);
    }
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.stageCount);
    c.list(v.pStages, v.stageCount);
    c.list_if([&] { return vertices; }, v.pVertexInputState, 1);
    c.list_if([&] { return assembly; }, v.pInputAssemblyState, 1);
    c.list_if([&] { return shapes && tessellated; }, v.pTessellationState, 1);
    c.list_if([&] { return shapes && pixels; }, v.pViewportState, 1);
    c.list_if([&] { return shapes; }, v.pRasterizationState, 1);
    c.list_if([&] { return pixels; }, v.pMultisampleState, 1);
    c.list_if([&] { return pixels; }, v.pDepthStencilState, 1);
    c.list_if([&] { return pixels; }, v.pColorBlendState, 1);
    c.list(v.pDynamicState, 1);
    c.raw(v.layout);
    c.raw(v.renderPass);
    c.raw(v.subpass);
    c.raw(v.basePipelineHandle);
    c.raw(v.basePipelineIndex);
}
