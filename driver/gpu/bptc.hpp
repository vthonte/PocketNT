// Blocks to texels, or to blocks of another kind, for GPUs without them. After the Khronos Data Format Specification: BC1 to BC3 are
// "S3TC compressed texture image formats", BC4 and BC5 "RGTC", BC6H and BC7 "BPTC".
#pragma once
#include <cstdint>

namespace bptc {
void decode_bc7(const uint8_t block[16], uint8_t out[16][4]);
void decode_bc6h(const uint8_t block[16], bool is_signed, uint16_t out[16][4]);  // half floats
void decode_bc123(const uint8_t* block, int which, uint8_t out[16][4]);
void decode_bc4(const uint8_t block[8], bool is_signed, uint8_t* out, int step);  // a texel every step bytes: BC5 is two of them

void transcode_bc1(const uint8_t block[8], uint8_t out[16]);  // to a block of ASTC 4x4
}
