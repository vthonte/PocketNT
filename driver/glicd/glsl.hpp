// From GLSL to HLSL, one stage at a time. What the stages of a program share (where uniforms lie, which picture is in
// which place, what goes from one stage to the next) is known only when they are linked, so a stage is kept as its parts.
//
// A matrix is kept with GLSL's columns as HLSL's rows: m[i] is then the same in both, constructors have the same
// order, and only products turn around.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace glsl {

enum class Stage { Vertex, Geometry, Fragment, Compute };
enum class Base { Void, Float, Int, Uint, Bool, Sampler, Image, Counter, Struct };

struct Type {
    Base base = Base::Void;
    int cols = 1, rows = 1;    // a vector has one column
    int of = -1;               // the struct
    std::string sampler;       // "sampler2DShadow", "uimage2D"
    bool one = false;          // an image of one value of 32 bits: only those can be read and written together everywhere
    std::vector<int> dims;     // of an array, the outermost first; 0: not said

    bool number() const { return base != Base::Void && base != Base::Sampler && base != Base::Image && base != Base::Counter && base != Base::Struct && dims.empty(); }
    bool matrix() const { return cols > 1 && dims.empty(); }
    bool scalar() const { return number() && cols == 1 && rows == 1; }
    bool vector() const { return number() && cols == 1 && rows > 1; }
    int size() const { return cols * rows; }
    bool operator==(const Type&) const = default;
};

struct Member { std::string name; Type type; bool row_major = false; int offset = 0; };
struct Struct { std::string name; std::vector<Member> members; int size = 0; };

struct Variable {
    std::string name;          // as in GLSL
    Type type;
    int location = -1;         // said in the shader
    int index = 0;             // of a fragment's color: 1 is the second one for blending
    bool flat = false, centroid = false, noperspective = false;
    std::string before, after; // what goes into a geometry shader: its name around the corner's number
    std::vector<double> value; // a uniform's first value
    int said = -1, binding = -1;  // the location and unit that the shader gives a uniform, a sampler or an image
};
struct Block { std::string name, instance; std::vector<Member> members; int size = 0, binding = -1, said = -1;
    bool storage = false, tight = false, counters = false;  // a storage block; std430; made of atomic counters
    bool written = false;      // by one of the program's shaders
};

struct Shader {
    Stage stage = Stage::Vertex;
    int version = 110;
    std::string error;                    // empty: all well
    std::vector<Struct> structs;
    std::vector<Variable> in, out, uniforms, samplers, images;
    std::vector<Block> blocks;
    std::string body;                     // globals and functions
    std::string from, to;                 // a geometry shader's primitives: "triangles", "line_strip"
    int corners = 0, most = 0;            // of what goes in; vertices that come out
    std::map<std::string, bool> uses;     // names of GLSL's own that occur: "gl_FragCoord"
    std::map<std::string, bool> writes;   // storage blocks and images
    std::map<std::string, std::string> helpers;  // functions that the text needs, by their names
    std::map<std::string, bool> loads;    // structures that come from or go to storage blocks, with the kind of their layout after them
    int group[3] = {1, 1, 1}, times = 1;  // a compute shader's group; how often a geometry shader runs
    bool early = false;                   // depth is looked at before the fragment shader
};

bool preprocess(const std::string& text, const std::vector<std::pair<std::string, std::string>>& macros, std::string* to, std::string* log);
// The text comes without directives (the preprocessor has seen it).
Shader translate(Stage stage, int version, const std::string& text);

struct Place { std::string name; Type type; int offset = 0, size = 0; std::vector<double> value; };   // a uniform in the buffer
// One that can be asked for by name: "lights[1].dir", with its array's elements.
struct Leaf { std::string name; Type type; bool array = false; int count = 1, offset = 0, stride = 0; bool row_major = false; int block = -1, said = -1; };
// A value that glTransformFeedbackVaryings keeps: `semantic` and the number of each register.
struct Captured { std::string name, semantic; Type type; int registers = 1, components = 1; };
struct Linked {
    std::string error;
    std::string vertex, geometry, fragment;  // HLSL, entry "main"; no geometry: empty
    std::string compute;
    std::string points, lines;            // geometry shaders that make points and lines wider
    bool sized = false;                   // the vertex shader says how large its points are
    bool second = false;                  // two colors for blending
    int corners = 0;                      // that the geometry shader takes
    std::vector<Captured> captured;
    std::vector<Variable> outputs;        // of the fragment shader, with their place
    std::vector<Variable> attributes;     // with their location; the semantic is ATTR<location>
    std::vector<Place> uniforms;
    std::vector<Leaf> leaves;             // of the uniforms, then of the blocks (block: their place in `blocks`)
    int uniform_bytes = 0;
    std::vector<Variable> samplers;       // location: the first register
    std::vector<Block> blocks;            // binding: the register, from 1
    // Storage blocks and images. What no shader writes is looked at like a texture; location or binding: the register of either kind.
    std::vector<Block> buffers;
    std::vector<Variable> images;         // flat: written
    int first_written = 0;                // the first register of those that are written, after the pictures drawn on
    int written = 0;
    int group[3] = {1, 1, 1};
    bool compares_early = false;
};
struct Wishes {                           // what the program has asked for before linking
    std::map<std::string, int> attributes, outputs;  // names to places; a second color has 256 more
    std::vector<std::string> captured;
};
Linked link_compute(const Shader& compute);
Linked link(const Shader& vertex, const Shader* geometry, const Shader& fragment, const Wishes& wishes, bool no_gradients = false);

constexpr int kBuffersAt = 16, kImagesAt = 64, kIndirectAt = 127;  // registers for what is only read

int std140(const std::vector<Struct>& structs, const Type& t, int* align);  // bytes

}  // namespace glsl
