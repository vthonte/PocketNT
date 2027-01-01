// DXGI formats and what Vulkan calls them.
#pragma once
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

namespace gpu {

inline bool g_decode_bptc = false;  // the GPU has no BC6H and BC7: their images are of plain texels
inline bool g_decode_bc = false;    // the same for BC1, BC2 and BC3 (Mali)
inline bool g_astc_bc1 = false;     // but those of BC1 are of ASTC 4x4, which it has
inline bool g_decode_rgtc = false;  // and for BC4 and BC5 (Mali, Xclipse)
inline bool g_no_a8 = false;        // the GPU has no texels of alpha alone: they are of red alone (Vulkan before maintenance5)
inline bool g_no_4444 = false;      // the GPU has no A4R4G4B4: its texels are of B4G4R4A4, the same bits for other colours (Vulkan before 1.3)
inline bool g_no_d24 = false;       // the GPU has no 24 bits of depth with a stencil: they are 32 (Xclipse)
inline bool g_no_rgb32 = false;     // the GPU has no images of three 32-bit numbers: theirs have a fourth (Adreno). Buffers have three

struct Format {
    VkFormat color = VK_FORMAT_UNDEFINED;  // as a colour or vertex format
    VkFormat depth = VK_FORMAT_UNDEFINED;  // for an image that can be a depth buffer
    uint8_t bytes = 0;                     // of a texel or block
    uint8_t type = 0;                      // to shaders: 0 float, 1 unsigned, 2 signed
    uint8_t block = 1;
    uint8_t view = 0;                      // 1: alpha reads as one; 2: the depth, 3: the stencil of a depth buffer, 4: red is the alpha,
                                           // 5: red, green, blue and alpha are in green, red, alpha and blue
    uint8_t decode = 0;                    // 1 to 7: from BC1 to BC7, unpacked on their way; 8: of three 32-bit numbers, a fourth is added
    bool astc = false;                     // made into blocks of ASTC 4x4 instead, of 16 bytes
    bool blocks() const { return block > 1 && (!decode || astc); }  // as the GPU has it
};

inline Format format_of(uint32_t dxgi) {
#define F(id, name, bytes, type, ...) case id: return {VK_FORMAT_##name, VK_FORMAT_UNDEFINED, bytes, type, ##__VA_ARGS__};
#define D(id, name, deep, bytes, type, view) case id: return {VK_FORMAT_##name, VK_FORMAT_##deep, bytes, type, 1, view};
    switch (dxgi) {
    F(1, R32G32B32A32_SFLOAT, 16, 0) F(2, R32G32B32A32_SFLOAT, 16, 0) F(3, R32G32B32A32_UINT, 16, 1) F(4, R32G32B32A32_SINT, 16, 2)
    F(5, R32G32B32_SFLOAT, 12, 0) F(6, R32G32B32_SFLOAT, 12, 0) F(7, R32G32B32_UINT, 12, 1) F(8, R32G32B32_SINT, 12, 2)
    F(9, R16G16B16A16_UNORM, 8, 0) F(10, R16G16B16A16_SFLOAT, 8, 0) F(11, R16G16B16A16_UNORM, 8, 0) F(12, R16G16B16A16_UINT, 8, 1)
    F(13, R16G16B16A16_SNORM, 8, 0) F(14, R16G16B16A16_SINT, 8, 2)
    F(15, R32G32_SFLOAT, 8, 0) F(16, R32G32_SFLOAT, 8, 0) F(17, R32G32_UINT, 8, 1) F(18, R32G32_SINT, 8, 2)
    D(19, UNDEFINED, D32_SFLOAT_S8_UINT, 8, 0, 2) D(20, UNDEFINED, D32_SFLOAT_S8_UINT, 8, 0, 2)
    D(21, UNDEFINED, D32_SFLOAT_S8_UINT, 8, 0, 2) D(22, UNDEFINED, D32_SFLOAT_S8_UINT, 8, 1, 3)
    F(23, A2B10G10R10_UNORM_PACK32, 4, 0) F(24, A2B10G10R10_UNORM_PACK32, 4, 0) F(25, A2B10G10R10_UINT_PACK32, 4, 1)
    F(26, B10G11R11_UFLOAT_PACK32, 4, 0)
    F(27, R8G8B8A8_UNORM, 4, 0) F(28, R8G8B8A8_UNORM, 4, 0) F(29, R8G8B8A8_SRGB, 4, 0) F(30, R8G8B8A8_UINT, 4, 1)
    F(31, R8G8B8A8_SNORM, 4, 0) F(32, R8G8B8A8_SINT, 4, 2)
    F(33, R16G16_UNORM, 4, 0) F(34, R16G16_SFLOAT, 4, 0) F(35, R16G16_UNORM, 4, 0) F(36, R16G16_UINT, 4, 1) F(37, R16G16_SNORM, 4, 0)
    F(38, R16G16_SINT, 4, 2)
    D(39, R32_SFLOAT, D32_SFLOAT, 4, 0, 0) D(40, R32_SFLOAT, D32_SFLOAT, 4, 0, 0) D(41, R32_SFLOAT, D32_SFLOAT, 4, 0, 0)
    F(42, R32_UINT, 4, 1) F(43, R32_SINT, 4, 2)
    case 44: case 45: case 46: case 47:
        return {VK_FORMAT_UNDEFINED, g_no_d24 ? VK_FORMAT_D32_SFLOAT_S8_UINT : VK_FORMAT_D24_UNORM_S8_UINT, 4, uint8_t(dxgi == 47), 1, uint8_t(dxgi == 47 ? 3 : 2)};
    F(48, R8G8_UNORM, 2, 0) F(49, R8G8_UNORM, 2, 0) F(50, R8G8_UINT, 2, 1) F(51, R8G8_SNORM, 2, 0) F(52, R8G8_SINT, 2, 2)
    D(53, R16_UNORM, D16_UNORM, 2, 0, 0) F(54, R16_SFLOAT, 2, 0) D(55, R16_UNORM, D16_UNORM, 2, 0, 0) D(56, R16_UNORM, D16_UNORM, 2, 0, 0)
    F(57, R16_UINT, 2, 1) F(58, R16_SNORM, 2, 0) F(59, R16_SINT, 2, 2)
    F(60, R8_UNORM, 1, 0) F(61, R8_UNORM, 1, 0) F(62, R8_UINT, 1, 1) F(63, R8_SNORM, 1, 0) F(64, R8_SINT, 1, 2)
    case 65: return g_no_a8 ? Format{VK_FORMAT_R8_UNORM, VK_FORMAT_UNDEFINED, 1, 0, 1, 4} : Format{VK_FORMAT_A8_UNORM_KHR, VK_FORMAT_UNDEFINED, 1};
    F(67, E5B9G9R9_UFLOAT_PACK32, 4, 0)
#define P(id, name, bytes, plain, which) \
    case id: return (which > 3 ? g_decode_rgtc : g_decode_bc) ? Format{VK_FORMAT_##plain, VK_FORMAT_UNDEFINED, bytes, 0, 4, 0, which} : Format{VK_FORMAT_##name, VK_FORMAT_UNDEFINED, bytes, 0, 4};
    P(70, BC1_RGBA_UNORM_BLOCK, 8, R8G8B8A8_UNORM, 1) P(71, BC1_RGBA_UNORM_BLOCK, 8, R8G8B8A8_UNORM, 1) P(72, BC1_RGBA_SRGB_BLOCK, 8, R8G8B8A8_SRGB, 1)
    P(73, BC2_UNORM_BLOCK, 16, R8G8B8A8_UNORM, 2) P(74, BC2_UNORM_BLOCK, 16, R8G8B8A8_UNORM, 2) P(75, BC2_SRGB_BLOCK, 16, R8G8B8A8_SRGB, 2)
    P(76, BC3_UNORM_BLOCK, 16, R8G8B8A8_UNORM, 3) P(77, BC3_UNORM_BLOCK, 16, R8G8B8A8_UNORM, 3) P(78, BC3_SRGB_BLOCK, 16, R8G8B8A8_SRGB, 3)
    P(79, BC4_UNORM_BLOCK, 8, R8_UNORM, 4) P(80, BC4_UNORM_BLOCK, 8, R8_UNORM, 4) P(81, BC4_SNORM_BLOCK, 8, R8_SNORM, 4)
    P(82, BC5_UNORM_BLOCK, 16, R8G8_UNORM, 5) P(83, BC5_UNORM_BLOCK, 16, R8G8_UNORM, 5) P(84, BC5_SNORM_BLOCK, 16, R8G8_SNORM, 5)
#undef P
    F(85, R5G6B5_UNORM_PACK16, 2, 0) F(86, A1R5G5B5_UNORM_PACK16, 2, 0)
    F(87, B8G8R8A8_UNORM, 4, 0) F(88, B8G8R8A8_UNORM, 4, 0, 1, 1)
    F(90, B8G8R8A8_UNORM, 4, 0) F(91, B8G8R8A8_SRGB, 4, 0) F(92, B8G8R8A8_UNORM, 4, 0, 1, 1) F(93, B8G8R8A8_SRGB, 4, 0, 1, 1)
#define P(id, name, plain, which) \
    case id: return g_decode_bptc ? Format{VK_FORMAT_##plain, VK_FORMAT_UNDEFINED, 16, 0, 4, 0, which} : Format{VK_FORMAT_##name, VK_FORMAT_UNDEFINED, 16, 0, 4};
    P(94, BC6H_UFLOAT_BLOCK, R16G16B16A16_SFLOAT, 6) P(95, BC6H_UFLOAT_BLOCK, R16G16B16A16_SFLOAT, 6) P(96, BC6H_SFLOAT_BLOCK, R16G16B16A16_SFLOAT, 6)
    P(97, BC7_UNORM_BLOCK, R8G8B8A8_UNORM, 7) P(98, BC7_UNORM_BLOCK, R8G8B8A8_UNORM, 7) P(99, BC7_SRGB_BLOCK, R8G8B8A8_SRGB, 7)
#undef P
    case 115: return g_no_4444 ? Format{VK_FORMAT_B4G4R4A4_UNORM_PACK16, VK_FORMAT_UNDEFINED, 2, 0, 1, 5} : Format{VK_FORMAT_A4R4G4B4_UNORM_PACK16, VK_FORMAT_UNDEFINED, 2};
    }
#undef F
#undef D
    return {};
}

// The same for an image, where three 32-bit numbers may be four. The program sees nothing of the fourth. And BC1 may be ASTC.
inline Format image_format(uint32_t dxgi, bool astc = false) {
    Format f = format_of(dxgi);
    if (astc && g_astc_bc1 && f.decode == 1) f.color = dxgi == 72 ? VK_FORMAT_ASTC_4x4_SRGB_BLOCK : VK_FORMAT_ASTC_4x4_UNORM_BLOCK, f.astc = true;
    if (g_no_rgb32 && f.bytes == 12) f.color = format_of(dxgi - 4).color, f.view = 1, f.decode = 8;
    return f;
}

// What views of an image may have for a format: those with the same typeless one, which is the first of them in DXGI's order.
inline std::vector<VkFormat> formats_of_views(uint32_t dxgi) {
    constexpr uint32_t kFirst[] = {1, 5, 9, 15, 19, 23, 26, 27, 33, 39, 44, 48, 53, 60, 65};
    std::vector<VkFormat> all{format_of(dxgi).color};
    const uint32_t* end = std::upper_bound(std::begin(kFirst), std::end(kFirst), dxgi);
    if (end == std::end(kFirst)) return all;
    for (uint32_t k = end[-1]; k < *end; ++k)
        if (const VkFormat f = format_of(k).color; f && std::find(all.begin(), all.end(), f) == all.end()) all.push_back(f);
    return all;
}

}  // namespace gpu
