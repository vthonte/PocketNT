// Direct3D 10 and 11 shader bytecode (shader models 4 and 5) to SPIR-V.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dxbc {

using u8 = uint8_t;
using u32 = uint32_t;

enum class Stage : u8 { Pixel = 0, Vertex = 1, Geometry = 2, Hull = 3, Domain = 4, Compute = 5 };
enum class Kind : u8 { Constants, Sampler, Texture, TypedBuffer, RawBuffer, Image, ImageBuffer, RwBuffer, Counter };
// As the bytecode numbers them (D3D10_SB_RESOURCE_DIMENSION).
enum Dim : u8 { Unknown, Buffer, Tex1D, Tex2D, Tex2DMS, Tex3D, Cube, Tex1DArray, Tex2DArray, Tex2DMSArray, CubeArray };

// A typed buffer as a GPU can take it. `prefix` texels come before the first, for Vulkan's alignment. A GPU may see no more
// than 65536 texels in one view, where Direct3D has no such limit: a larger buffer comes as an array of `parts` views.
struct Texels {
    u32 prefix = 0, parts = 1;
    bool operator==(const Texels&) const = default;
};
constexpr u32 kMostParts = 32;

// Where a slot is in its stage's descriptor set.
constexpr u32 kConstants = 0, kSamplers = 16, kResources = 32, kUavs = 160, kCounters = 224;

struct Slot {
    Kind kind;
    Dim dim;
    u8 slot;     // the Direct3D slot
    u32 binding;  // the Vulkan binding
    u32 count = 1;  // of descriptors
};

struct StreamOut {
    u8 stream, reg, first, count, slot;  // reg 0xFF: a gap
    u32 offset;
};

// What a translation depends on besides the bytecode.
struct Key {
    u8 in[32] = {};             // vertex shader: the type of each input register: 0 float, 1 unsigned, 2 signed
    u8 out[8] = {};             // pixel shader: the same for each render target
    bool link_all = false;      // the next stage is not the rasterizer: it reads system values as plain registers
    bool dual_source = false;   // pixel shader: o1 is the second source of target 0's blending
    bool second_first = false;  // pixel shader: o1 goes where o0 does, for GPUs without dual source blending
    bool linked_id = false;     // pixel shader: the primitive's number comes in its register, from a merged shader
    u8 patch = 0;               // hull shader: control points that come in
    u8 clip[32] = {};           // pixel shader: the clip distances in each register, for GPUs that do not clip with them
    u32 pass = 0;               // hull shader: the registers that come in, for one that only passes its control points on
    std::map<u32, Texels> texels;  // by SRV slot, where it is not the usual
    std::vector<StreamOut> so;
    u32 so_stride[4] = {};
    u32 so_id = 0;              // which declaration that is
    bool operator==(const Key& o) const {
        if (texels != o.texels) return false;
        if (link_all != o.link_all || dual_source != o.dual_source || second_first != o.second_first || linked_id != o.linked_id || patch != o.patch || pass != o.pass || so_id != o.so_id) return false;
        for (int i = 0; i < 32; ++i) if (in[i] != o.in[i] || clip[i] != o.clip[i]) return false;
        for (int i = 0; i < 8; ++i) if (out[i] != o.out[i]) return false;
        return true;
    }
};

struct Info {
    Stage stage = Stage::Pixel;
    std::vector<Slot> slots;
    u32 inputs = 0, outputs = 0;  // registers, one bit each
    u8 clip[32] = {};             // the components of each output register that are clip distances
    u32 gs_input = 0;             // vertices of an input primitive
    u32 control_points = 0;       // hull shader: output control points
    bool writes_depth = false, has_discard = false;
    bool layers = false;          // it says into which layer or viewport
    u32 group[3] = {};
};

// The bytecode starts with the version token. On failure returns false and says why.
bool translate(const u32* code, u32 words, const Key& key, u32 set, std::vector<u32>& out, Info& info, std::string& error);

// A vertex shader and a geometry shader in one, for GPUs without the latter; or either of them with what comes out written down, for stream
// output without transform feedback. The shader fetches its vertices itself.
struct Attribute {
    enum Type : u8 { Float, Unorm, Snorm, Uint, Sint } type = Float;
    enum Shape : u8 { Even, Tens, Floats11 } shape = Even;  // Tens: 10, 10, 10 and 2 bits; Floats11: 11, 11 and 10
    u8 count = 4, bits = 32;
    bool swapped = false, per_instance = false;             // swapped: blue comes first
    u8 reg = 0, binding = 0;
    u32 offset = 0, step = 1;
};
struct Merge {
    std::vector<Attribute> attributes;
    u32 topology = 0, index_bits = 0;  // as Direct3D numbers them; 0, 16 or 32
    bool records = false;              // a compute shader that writes down what `so` asks for
    std::vector<StreamOut> so;
};
struct Merged {
    u32 vertices_in = 0, corners = 0;   // of a primitive that comes in and goes out
    u32 copies = 1;                     // instances of the geometry shader
    u32 vertices = 0;                   // to draw for each primitive that comes in
    u32 record = 0, words = 0;          // words of a record, and of each vertex in it: a count, then for each vertex its flags and values
};
struct Part {
    const u32* code;
    u32 words;
    const Key* key;
    u32 set;
    Info* info;
};
// Set 3 has: 0, words of ours: the first index, what to add to a vertex's number, the first instance, primitives in an instance, records and
// the first of them, the byte where the indices begin and end, then for each vertex buffer its stride, the byte where it begins, and its end.
// 1, the indices; 2, the records; from 3 on the vertex buffers.
bool merge(const Part& vertex, const Part* geometry, const Merge& k, std::vector<u32>& out, Merged& is, std::string& error);

// SPIR-V 1.4 instead of 1.5, for Vulkan 1.1 with VK_KHR_spirv_1_4, or 1.3 for one without.
void write_older(bool has_1_4);
// Past the end of a typed buffer some GPUs read an alpha of one: shaders look for themselves then.
void check_buffers();
void any_image();         // images can be read whatever their format
// How many texels fit in one view of a typed buffer: 2 to the power of this.
void texels_in_view(u32 log2);
// For a GPU where a pixel cannot be dropped and go on for its neighbours' sake: it ends there.
void kill_pixels();
// For a GPU without clip distances: they go to the pixel shader, which drops what is outside. Without cull distances nothing is culled.
void clip_in_pixels(bool clip, bool cull);
// For a GPU that gets inputs wrong which a pixel shader only passes on (server.cpp): they are calculated with.
void work_on_inputs();
// The GPU has no geometry shaders: they are merged.
void no_geometry();
// The GPU has one viewport: what a shader says about another is left out.
void one_viewport();

// Finds the bytecode in a DXBC container, for tests.
const u32* find_code(const void* container, size_t size, u32& words);

}  // namespace dxbc
