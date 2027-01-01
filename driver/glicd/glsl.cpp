#include "glsl.hpp"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <functional>
#include <set>
#include <optional>
#include <utility>

namespace glsl {
namespace {

using Byte = unsigned char;
using std::string;
using std::to_string;
using std::vector;

struct Token { enum Kind { End, Name, Int, Float, Sign } kind = End; string s; int line = 1; };

struct Oops { string what; };

string upto(const string& s, size_t n) { return s.substr(0, n); }

Type number(Base b, int rows = 1, int cols = 1) { Type t; t.base = b; t.rows = rows; t.cols = cols; return t; }

const char* word(Base b) {
    switch (b) {
    case Base::Float: return "float";
    case Base::Int: return "int";
    case Base::Uint: return "uint";
    case Base::Bool: return "bool";
    default: return "void";
    }
}

struct Expression {
    string s;
    Type t;
    std::optional<long long> known;  // a constant whole number
    bool block = false;              // the name of a block, whose members have names of their own
    vector<string> parts;            // of an array constructor
    string whole, at;                // an element, by an index only known at run time, of this vector or matrix, or array in a structure
    bool inside = false;             // an array in a structure
    int of = 0;                      // `whole` is such an array, of so many
    // In a storage block: its name, the place in bytes (what is known, and what is not), and how it lies there.
    string buffer, further, parts_of;
    int offset = 0;
    bool tight = false, row_major = false;
    string place() const { return further.empty() ? to_string(offset) + "u" : "(" + further + (offset ? " + " + to_string(offset) + "u)" : ")"); }
};

bool built_in_type(const string& n, Type* t) {
    static const std::map<string, Type> all = [] {
        std::map<string, Type> m;
        m["void"] = Type{};
        m["float"] = m["double"] = number(Base::Float);
        m["int"] = number(Base::Int), m["uint"] = number(Base::Uint), m["bool"] = number(Base::Bool);
        for (int i = 2; i <= 4; ++i) {
            const string d = to_string(i);
            m["vec" + d] = m["dvec" + d] = number(Base::Float, i);
            m["ivec" + d] = number(Base::Int, i), m["uvec" + d] = number(Base::Uint, i), m["bvec" + d] = number(Base::Bool, i);
            m["mat" + d] = number(Base::Float, i, i);
            for (int j = 2; j <= 4; ++j) m["mat" + d + "x" + to_string(j)] = number(Base::Float, j, i);
        }
        for (const char* p : {"", "i", "u"})
            for (const char* k : {"1D", "2D", "3D", "Cube", "2DRect", "1DArray", "2DArray", "Buffer", "2DMS", "2DMSArray", "CubeArray"}) {
                Type t;
                t.base = Base::Sampler, t.sampler = string(p) + "sampler" + k;
                m[t.sampler] = t;
            }
        for (const char* k : {"1DShadow", "2DShadow", "CubeShadow", "2DRectShadow", "1DArrayShadow", "2DArrayShadow"}) {
            Type t;
            t.base = Base::Sampler, t.sampler = string("sampler") + k;
            m[t.sampler] = t;
        }
        for (const char* p : {"", "i", "u"})
            for (const char* k : {"1D", "2D", "3D", "Cube", "2DRect", "1DArray", "2DArray", "Buffer", "CubeArray"}) {
                Type t;
                t.base = Base::Image, t.sampler = string(p) + "image" + k;
                m[t.sampler] = t;
            }
        m["samplerCubeArrayShadow"] = Type{Base::Sampler, 1, 1, -1, "samplerCubeArrayShadow"};
        m["atomic_uint"] = Type{Base::Counter};
        return m;
    }();
    auto i = all.find(n);
    if (i == all.end()) return false;
    *t = i->second;
    return true;
}

bool shadow(const Type& t) { return t.sampler.size() > 6 && t.sampler.compare(t.sampler.size() - 6, 6, "Shadow") == 0; }
string kind_of(const Type& t) {  // "2DArray"
    string k = t.sampler.substr(t.sampler.find("sampler") + 7);
    return shadow(t) ? upto(k, k.size() - 6) : k;
}
Base texel(const Type& t) { return t.sampler[0] == 'i' ? Base::Int : t.sampler[0] == 'u' ? Base::Uint : Base::Float; }
string texture_type(const Type& t) {
    string k = kind_of(t);
    const char* e = texel(t) == Base::Int ? "<int4>" : texel(t) == Base::Uint ? "<uint4>" : "<float4>";
    if (k == "Buffer") return string("Buffer") + e;
    if (k == "2DRect") k = "2D";
    return "Texture" + k + e;
}
int coordinates(const string& kind) { return kind == "1D" || kind == "Buffer" ? 1 : kind == "2D" || kind == "1DArray" || kind == "2DRect" || kind == "2DMS" ? 2 : 3; }

// An image: "2DArray", its numbers, and its type for HLSL when shaders write to it or only read it.
string kind_of_image(const Type& t) {
    const string k = t.sampler.substr(t.sampler.find("image") + 5);
    return k == "Cube" || k == "CubeArray" ? "2DArray" : k == "2DRect" ? "2D" : k;
}
Base image_base(const Type& t) { return t.sampler.compare(0, 2, "ii") == 0 ? Base::Int : t.sampler[0] == 'u' ? Base::Uint : Base::Float; }
string image_type(const Type& t, bool written) {
    const string k = kind_of_image(t);
    return string(written ? "RW" : "") + (k == "Buffer" ? "Buffer" : "Texture" + k) + "<" + word(image_base(t)) + (written && t.one ? ">" : "4>");
}

// Storage blocks have std430 besides std140: there an array's elements and a structure are not rounded to 16 bytes.
int laid(const vector<Struct>& structs, const Type& t, bool tight, bool row_major, int* align);
int column(const Type& t, bool tight, bool row_major) {  // from one column of a matrix (or row) to the next
    const int n = row_major ? t.cols : t.rows;
    return tight && n == 2 ? 8 : 16;
}
int stride_of(const vector<Struct>& structs, Type t, bool tight, bool row_major) {  // of an array's elements
    int align;
    if (!t.dims.empty()) t.dims.erase(t.dims.begin());
    const int size = laid(structs, t, tight, row_major, &align);
    if (!tight) align = std::max(align, 16);
    return (size + align - 1) / align * align;
}
int member_at(const vector<Struct>& structs, const vector<Member>& all, size_t which, bool tight, bool row_major, int* most = nullptr) {  // which == size: the end
    int at = 0, widest = tight ? 4 : 16;
    for (size_t i = 0; i < all.size(); ++i) {
        int align;
        const int size = laid(structs, all[i].type, tight, all[i].row_major || row_major, &align);
        at = (at + align - 1) / align * align, widest = std::max(widest, align);
        if (i == which) return at;
        at += size;
    }
    if (most) *most = widest;
    return (at + widest - 1) / widest * widest;
}
int laid(const vector<Struct>& structs, const Type& t, bool tight, bool row_major, int* align) {
    if (!t.dims.empty()) {
        Type one = t;
        one.dims.clear();
        laid(structs, one, tight, row_major, align);
        if (!tight) *align = std::max(*align, 16);
        return stride_of(structs, t, tight, row_major) * t.dims[0];
    }
    if (t.base == Base::Struct) return member_at(structs, structs[t.of].members, structs[t.of].members.size(), tight, row_major, align);
    if (t.cols > 1) return *align = column(t, tight, row_major), *align * (row_major ? t.rows : t.cols);
    *align = t.rows == 1 ? 4 : t.rows == 2 ? 8 : 16;
    return t.rows * 4;
}

string brackets(const Type& t) {
    string s;
    for (int d : t.dims) s += "[" + to_string(d) + "]";
    return s;
}
string plain(const vector<Struct>& structs, const Type& t) {  // without an array's sizes
    if (t.base == Base::Struct) return structs[t.of].name + "_";
    string s = word(t.base);
    if (t.cols > 1) return s + to_string(t.cols) + "x" + to_string(t.rows);
    return t.rows > 1 ? s + to_string(t.rows) : s;
}

// Members with fill between them, so that HLSL has them where std140 wants them.
string fields(const vector<Struct>& structs, const vector<Member>& members, int size) {
    string s;
    int at = 0, n = 0;  // where HLSL is
    auto fill = [&](int to) { for (; at < to; at += 4) s += "    float fill" + to_string(n++) + ";\n"; };
    for (const Member& m : members) {
        fill(m.offset);
        s += string("    ") + (m.row_major ? "column_major " : "") + plain(structs, m.type) + " " + m.name + "_" + brackets(m.type) + ";\n";
        Type one = m.type;
        int count = 1, align;
        for (int d : one.dims) count *= d;
        one.dims.clear();
        const int bytes = std140(structs, one, &align);
        // An array's or matrix's last register is not full for HLSL.
        const int last = one.cols > 1 ? (one.cols - 1) * 16 + one.rows * 4 : bytes;
        at = m.offset + (count > 1 || !m.type.dims.empty() ? (count - 1) * ((bytes + 15) / 16 * 16) : 0) + last;
    }
    fill(size);
    return s;
}

class Parser {
public:
    Parser(Stage stage, int version, const string& text) {
        out_.stage = stage, out_.version = version;
        split(text);
        // How many corners there are has to be known before the arrays that have one place for each.
        static const std::map<string, int> corners = {{"points", 1}, {"lines", 2}, {"lines_adjacency", 4}, {"triangles", 3}, {"triangles_adjacency", 6}};
        for (size_t i = 0; stage == Stage::Geometry && i < t_.size(); ++i) {
            if (t_[i].s != "layout") continue;
            int n = 0;
            for (; i < t_.size() && t_[i].s != ")"; ++i) if (auto c = corners.find(t_[i].s); c != corners.end()) n = c->second;
            if (n && i + 1 < t_.size() && t_[i + 1].s == "in") out_.corners = n;
        }
    }
    Shader run() {
        push();
        own_names();
        try {
            while (tok().kind != Token::End) global();
        } catch (Oops& e) {
            out_.error = "ERROR: 0:" + to_string(tok().line) + ": " + e.what + "\n";
        }
        out_.body = std::move(text_);
        return std::move(out_);
    }

private:
    struct Symbol { Type type; string name; std::optional<long long> known; bool block = false; int of = -1, member = 0; bool shared = false; };
    struct Function { Type result; vector<Type> args; vector<bool> writes; bool acts = false; /* changes something besides its result */ };

    Shader out_;
    vector<Token> t_;
    size_t at_ = 0;
    string text_;
    vector<std::map<string, Symbol>> scopes_;
    std::map<string, vector<Function>> functions_;
    std::map<string, int> structs_;
    Type returns_;
    int temporaries_ = 0;

    // ---- words -----------------------------------------------------------------------------

    void split(const string& s) {
        int line = 1;
        for (size_t i = 0; i < s.size();) {
            const char c = s[i];
            if (c == '\n') { ++line, ++i; continue; }
            if (isspace(Byte(c))) { ++i; continue; }
            if (c == '#') {  // #line and #pragma are left
                size_t e = s.find('\n', i);
                if (e == string::npos) e = s.size();
                const string l = s.substr(i, e - i);
                const size_t d = l.find_first_of("0123456789");
                if (l.compare(0, 5, "#line") == 0 && d != string::npos) line = atoi(l.c_str() + d) - 1;
                i = e;
                continue;
            }
            Token t;
            t.line = line;
            if (isalpha(Byte(c)) || c == '_') {
                size_t e = i;
                while (e < s.size() && (isalnum(Byte(s[e])) || s[e] == '_')) ++e;
                t.kind = Token::Name, t.s = s.substr(i, e - i), i = e;
            } else if (isdigit(Byte(c)) || (c == '.' && i + 1 < s.size() && isdigit(Byte(s[i + 1])))) {
                size_t e = i;
                const bool hex = c == '0' && i + 1 < s.size() && (s[i + 1] | 32) == 'x';
                bool real = false;
                if (hex) for (e += 2; e < s.size() && isxdigit(Byte(s[e]));) ++e;
                else {
                    while (e < s.size() && isdigit(Byte(s[e]))) ++e;
                    if (e < s.size() && s[e] == '.') for (real = true, ++e; e < s.size() && isdigit(Byte(s[e]));) ++e;
                    if (e < s.size() && (s[e] | 32) == 'e') {
                        real = true, ++e;
                        if (e < s.size() && (s[e] == '+' || s[e] == '-')) ++e;
                        while (e < s.size() && isdigit(Byte(s[e]))) ++e;
                    }
                }
                t.s = s.substr(i, e - i);
                if (!hex && e < s.size() && (s[e] | 32) == 'l') ++e;
                if (!hex && e < s.size() && (s[e] | 32) == 'f') real = true, ++e;
                else if (e < s.size() && (s[e] | 32) == 'u') t.s += "u", ++e;
                t.kind = real ? Token::Float : Token::Int, i = e;
            } else {
                static const char* const longer[] = {"<<=", ">>=", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "^^", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="};
                t.kind = Token::Sign, t.s = string(1, c);
                for (const char* l : longer)
                    if (s.compare(i, strlen(l), l) == 0) { t.s = l; break; }
                i += t.s.size();
            }
            t_.push_back(t);
        }
        Token end;
        end.line = line;
        t_.push_back(end);
    }
    const Token& tok(size_t ahead = 0) const { return t_[std::min(at_ + ahead, t_.size() - 1)]; }
    bool is(const char* s, size_t ahead = 0) const { return tok(ahead).kind != Token::End && tok(ahead).s == s; }
    bool take(const char* s) { return is(s) ? ++at_, true : false; }
    void want(const char* s) { if (!take(s)) throw Oops{"'" + tok().s + "' : syntax error, '" + s + "' expected"}; }
    string name() {
        if (tok().kind != Token::Name) throw Oops{"'" + tok().s + "' : syntax error, a name expected"};
        return t_[at_++].s;
    }

    // ---- names -----------------------------------------------------------------------------

    void push() { scopes_.emplace_back(); }
    void pop() { scopes_.pop_back(); }
    void define(const string& n, const Type& t, const string& as, std::optional<long long> known = {}, bool block = false) { scopes_.back()[n] = {t, as, known, block}; }
    const Symbol* look(const string& n) const {
        for (auto s = scopes_.rbegin(); s != scopes_.rend(); ++s)
            if (auto i = s->find(n); i != s->end()) return &i->second;
        return nullptr;
    }
    string hlsl(const Type& t) const { return plain(out_.structs, t); }
    string declare(const Type& t, const string& n) const { return hlsl(t) + " " + n + brackets(t); }
    string zero(const Type& t) const { return "(" + hlsl(t) + brackets(t) + ")0"; }

    void own_names() {
        auto own = [&](const char* n, Type t) { scopes_.back()[n] = {t, n, {}, false}; };
        const Type f = number(Base::Float), i = number(Base::Int), v4 = number(Base::Float, 4), v3 = number(Base::Float, 3), m4 = number(Base::Float, 4, 4), m3 = number(Base::Float, 3, 3);
        Type coords = v4;
        coords.dims = {8};
        if (out_.stage == Stage::Vertex) {
            own("gl_Position", v4), own("gl_PointSize", f), own("gl_VertexID", i), own("gl_InstanceID", i), own("gl_ClipVertex", v4);
            for (const char* n : {"gl_BaseVertexARB", "gl_BaseInstanceARB", "gl_DrawIDARB", "gl_BaseVertex", "gl_BaseInstance", "gl_DrawID"}) own(n, i);
            Type clip = f;
            clip.dims = {8};
            own("gl_ClipDistance", clip);
            for (const char* n : {"gl_Vertex", "gl_Color", "gl_SecondaryColor", "gl_MultiTexCoord0", "gl_MultiTexCoord1", "gl_MultiTexCoord2", "gl_MultiTexCoord3", "gl_MultiTexCoord4",
                                  "gl_MultiTexCoord5", "gl_MultiTexCoord6", "gl_MultiTexCoord7"})
                own(n, v4);
            own("gl_Normal", v3), own("gl_FogCoord", f);
            for (const char* n : {"gl_FrontColor", "gl_BackColor", "gl_FrontSecondaryColor", "gl_BackSecondaryColor"}) own(n, v4);
        } else if (out_.stage == Stage::Geometry) {
            Type clip = f;
            clip.dims = {8};
            own("gl_Position", v4), own("gl_PointSize", f), own("gl_ClipDistance", clip), own("gl_PrimitiveIDIn", i), own("gl_PrimitiveID", i), own("gl_Layer", i);
            Struct vertex;
            vertex.name = "gl_PerVertex", vertex.members = {{"gl_Position", v4}, {"gl_PointSize", f}, {"gl_ClipDistance", clip}};
            vertex.size = lay_out(vertex.members);
            out_.structs.push_back(vertex);
            Type all;
            all.base = Base::Struct, all.of = 0, all.dims = {out_.corners};
            own("gl_in", all);
            own("gl_InvocationID", i), own("gl_ViewportIndex", i);
        } else if (out_.stage == Stage::Compute) {
            const Type u = number(Base::Uint), u3 = number(Base::Uint, 3);
            for (const char* n : {"gl_NumWorkGroups", "gl_WorkGroupSize", "gl_WorkGroupID", "gl_LocalInvocationID", "gl_GlobalInvocationID"}) own(n, u3);
            own("gl_LocalInvocationIndex", u);
            return constants();
        } else {
            Type clip = f;
            clip.dims = {8};
            own("gl_ClipDistance", clip), own("gl_PrimitiveID", i), own("gl_Layer", i), own("gl_ViewportIndex", i), own("gl_SampleID", i);
            Type mask = i;
            mask.dims = {1};
            own("gl_SampleMask", mask), own("gl_SampleMaskIn", mask), own("gl_SamplePosition", number(Base::Float, 2));
            own("gl_FragCoord", v4), own("gl_FrontFacing", number(Base::Bool)), own("gl_PointCoord", number(Base::Float, 2)), own("gl_FragDepth", f);
            own("gl_FragColor", v4), own("gl_Color", v4), own("gl_SecondaryColor", v4);
            own("gl_FragData", coords);
        }
        own("gl_TexCoord", coords), own("gl_FogFragCoord", f);
        for (const char* n : {"gl_ModelViewMatrix", "gl_ProjectionMatrix", "gl_ModelViewProjectionMatrix", "gl_ModelViewMatrixInverse", "gl_ProjectionMatrixInverse",
                              "gl_ModelViewProjectionMatrixInverse", "gl_ModelViewMatrixTranspose", "gl_ProjectionMatrixTranspose", "gl_ModelViewProjectionMatrixTranspose",
                              "gl_ModelViewMatrixInverseTranspose"})
            own(n, m4);
        own("gl_NormalMatrix", m3);
        Type matrices = m4;
        matrices.dims = {8};
        own("gl_TextureMatrix", matrices);
        constants();
    }
    void constants() {
        const Type i = number(Base::Int);
        auto constant = [&](const char* n, long long v) { scopes_.back()[n] = {i, to_string(v), v, false}; };
        constant("gl_MaxTextureUnits", 8), constant("gl_MaxTextureCoords", 8), constant("gl_MaxVertexAttribs", 16), constant("gl_MaxDrawBuffers", 8);
        constant("gl_MaxTextureImageUnits", 16), constant("gl_MaxVertexTextureImageUnits", 16), constant("gl_MaxCombinedTextureImageUnits", 32);
        constant("gl_MaxClipDistances", 8), constant("gl_MaxLights", 8), constant("gl_MaxClipPlanes", 8);
        constant("gl_MaxVertexUniformComponents", 4096), constant("gl_MaxFragmentUniformComponents", 4096), constant("gl_MaxVaryingFloats", 64), constant("gl_MaxVaryingComponents", 64);
        constant("gl_MaxImageUnits", 8), constant("gl_MaxComputeTextureImageUnits", 16), constant("gl_MaxViewports", 16);
    }

    // ---- types -----------------------------------------------------------------------------

    struct Qualifiers {
        bool constant = false, in = false, out = false, inout = false, uniform = false, flat = false, centroid = false, noperspective = false, row_major = false;
        bool buffer = false, shared = false, tight = false, early = false, one = false, grouped = false;
        int location = -1, binding = -1, index = 0, most = 0, offset = -1, times = 0, group[3] = {1, 1, 1};
        string primitive;
    };
    Qualifiers qualifiers() {
        Qualifiers q;
        for (;; ++at_) {
            const string& s = tok().s;
            if (s == "const") q.constant = true;
            else if (s == "in") q.in = true;
            else if (s == "out") q.out = true;
            else if (s == "inout") q.inout = true;
            else if (s == "attribute") q.in = true;
            else if (s == "varying") (out_.stage == Stage::Vertex ? q.out : q.in) = true;
            else if (s == "uniform") q.uniform = true;
            else if (s == "flat") q.flat = true;
            else if (s == "centroid") q.centroid = true;
            else if (s == "noperspective") q.noperspective = true;
            else if (tok(1).kind == Token::Name && (s == "buffer" || s == "shared")) (s == "buffer" ? q.buffer : q.shared) = true;  // (names of variables in older shaders)
            else if (tok(1).kind == Token::Name && (s == "coherent" || s == "volatile" || s == "restrict" || s == "readonly" || s == "writeonly" || s == "sample" || s == "layout")) {
                if (s == "layout") return q;
            }
            else if (s == "layout" && is("(", 1)) {
                for (at_ += 2; !is(")");) {
                    if (take("shared")) { if (!take(",")) break; continue; }
                    const string what = name();
                    long long v = -1;
                    if (take("=")) v = constant();
                    if (what == "location") q.location = int(v);
                    else if (what == "binding") q.binding = int(v);
                    else if (what == "index") q.index = int(v);
                    else if (what == "max_vertices") q.most = int(v);
                    else if (what == "points" || what.compare(0, 4, "line") == 0 || what.compare(0, 8, "triangle") == 0) q.primitive = what;
                    else if (what == "row_major") q.row_major = true;
                    else if (what == "column_major") q.row_major = false;
                    else if (what == "std430") q.tight = true;
                    else if (what == "offset") q.offset = int(v);
                    else if (what == "invocations") q.times = int(v);
                    else if (what == "early_fragment_tests") q.early = true;
                    else if (what == "r32f" || what == "r32i" || what == "r32ui") q.one = true;
                    else if (what.compare(0, 11, "local_size_") == 0 && what.size() == 12 && what[11] >= 'x' && what[11] <= 'z') q.group[what[11] - 'x'] = int(v), q.grouped = true;
                    if (!take(",")) break;
                }
                if (!is(")")) want(")");
            } else if (s != "smooth" && s != "invariant" && s != "precise" && s != "highp" && s != "mediump" && s != "lowp") return q;
        }
    }
    bool type_ahead(size_t ahead = 0) const {
        Type t;
        return tok(ahead).kind == Token::Name && (built_in_type(tok(ahead).s, &t) || (structs_.count(tok(ahead).s) && !is_variable(tok(ahead).s)) || is("struct", ahead));
    }
    bool is_variable(const string& n) const { return look(n) != nullptr; }
    void sizes(Type* t) {  // [3][2]
        vector<int> d;
        while (take("[")) {
            d.push_back(is("]") ? 0 : int(constant()));
            want("]");
        }
        t->dims.insert(t->dims.begin(), d.begin(), d.end());  // what is after the name is outside of what is after the type
    }
    Type type() {
        Type t;
        if (is("struct")) t = structure();
        else {
            const string n = name();
            if (!built_in_type(n, &t)) {
                auto i = structs_.find(n);
                if (i == structs_.end()) throw Oops{"'" + n + "' : undeclared type"};
                t.base = Base::Struct, t.of = i->second;
            }
        }
        sizes(&t);
        return t;
    }
    vector<Member> members(bool row_major) {
        vector<Member> all;
        want("{");
        while (!take("}")) {
            const Qualifiers q = qualifiers();
            const Type t = type();
            do {
                Member m;
                m.name = name(), m.type = t, m.row_major = q.row_major || row_major;
                sizes(&m.type);
                all.push_back(m);
            } while (take(","));
            want(";");
        }
        return all;
    }
    int lay_out(vector<Member>& all) const {
        int at = 0, most = 16;
        for (Member& m : all) {
            int align;
            const int size = std140(out_.structs, m.type, &align);
            m.offset = at = (at + align - 1) / align * align;
            at += size;
        }
        return (at + most - 1) / most * most;
    }
    Type structure() {
        want("struct");
        Struct s;
        s.name = tok().kind == Token::Name ? name() : "unnamed" + to_string(out_.structs.size());
        s.members = members(false);
        bool plain_data = true;
        for (auto& m : s.members) plain_data &= m.type.base != Base::Sampler && m.type.base != Base::Image;
        if (!plain_data) throw Oops{"'" + s.name + "' : samplers in structures are not supported"};
        s.size = lay_out(s.members);
        Type t;
        t.base = Base::Struct, t.of = int(out_.structs.size());
        structs_[s.name] = t.of;
        out_.structs.push_back(s);
        return t;
    }

    // ---- expressions -----------------------------------------------------------------------

    long long constant() {
        const Expression e = conditional();
        if (!e.known) throw Oops{"a constant whole number expected"};
        return *e.known;
    }
    // Direct3D takes structures with the same members for the same when it chooses a function, and four numbers for a small matrix.
    string called(const string& f, const vector<Type>& args) const {
        string n = f + "_";
        for (const Type& t : args) if (t.base == Base::Struct) n += "_" + out_.structs[t.of].name;
        else if (t.matrix()) n += "_" + to_string(t.cols) + "x" + to_string(t.rows);
        return n;
    }
    static Expression made(string s, Type t) { Expression e; e.s = std::move(s), e.t = std::move(t); return e; }

    // ---- storage blocks --------------------------------------------------------------------

    string mangled(const Type& t, bool tight) {  // how a value is loaded and stored: "float3", "Light_t"
        if (t.base != Base::Struct) return hlsl(t);
        const string n = out_.structs[t.of].name + (tight ? "_t" : "_w");
        out_.loads[n] = true;
        return n;
    }
    static string columns(const Expression& e) { return e.t.cols > 1 ? ", " + to_string(column(e.t, e.tight, e.row_major)) + "u" : ""; }
    // Its value, for whoever only reads. Arrays wait until all of them is wanted.
    Expression seen(Expression e) {
        if (!e.t.dims.empty()) e.s = "";
        else e.s = "load_" + mangled(e.t, e.tight) + (e.t.cols > 1 && e.row_major ? "_r" : "") + "(" + e.buffer + ", " + e.place() + columns(e) + ")";
        return e;
    }
    Expression member_of(const Block& b, const Member& m) {
        Expression e;
        e.t = m.type, e.buffer = b.name + "_buffer", e.offset = m.offset, e.tight = b.tight, e.row_major = m.row_major;
        return seen(e);
    }
    void written(const Expression& e) { acts_ = true, out_.writes[e.buffer.substr(0, e.buffer.size() - 7)] = true; }
    Expression stored(const Expression& l, const string& v) {
        written(l);
        if (!l.t.dims.empty()) {  // element by element
            const string n = "made" + to_string(temporaries_++);
            before_ += declare(l.t, n) + " = " + v + ";\n";
            string s;
            Expression e = l;
            e.t.dims.erase(e.t.dims.begin());
            const int step = stride_of(out_.structs, l.t, l.tight, l.row_major);
            for (int i = 0; i < l.t.dims[0]; ++i, e.offset += step) s += (i ? ", " : "(") + stored(e, n + "[" + to_string(i) + "]").s;
            return made(s + ")", number(Base::Int));
        }
        if (!l.parts_of.empty()) {  // parts that do not lie together
            const string n = "made" + to_string(temporaries_++);
            before_ += declare(l.t, n) + " = " + v + ";\n";
            string s;
            Expression e = l;
            e.t.rows = 1, e.parts_of.clear();
            for (size_t i = 0; i < l.parts_of.size(); ++i)
                e.offset = l.offset + 4 * int(string("xyzw").find(l.parts_of[i])), s += (i ? ", " : "(") + stored(e, n + "." + "xyzw"[i]).s;
            return made(s + ", " + n + ")", l.t);
        }
        return made("store_" + mangled(l.t, l.tight) + (l.t.cols > 1 && l.row_major ? "_r" : "") + "(" + l.buffer + ", " + l.place() + columns(l) + ", " + v + ")", l.t);
    }
    // All of an array from a storage block.
    Expression whole(Expression e) {
        if (e.buffer.empty() || e.t.dims.empty()) return e;
        const string n = "made" + to_string(temporaries_++);
        string s = declare(e.t, n) + ";\n";
        std::function<void(const Expression&, const string&)> each = [&](const Expression& x, const string& to) {
            if (x.t.dims.empty()) return void(s += to + " = " + seen(x).s + ";\n");
            Expression y = x;
            y.t.dims.erase(y.t.dims.begin());
            const int step = stride_of(out_.structs, x.t, x.tight, x.row_major);
            for (int i = 0; i < x.t.dims[0]; ++i, y.offset += step) each(y, to + "[" + to_string(i) + "]");
        };
        each(e, n);
        before_ += s;
        return made(n, e.t);
    }

    // ---- what is only done on a condition ----
    // OpenGL works out one side of ?: and the right side of && and || only when it is wanted, Direct3D always. What changes something there
    // (a call with `inout`, an assignment) is told the condition, which has a name then.

    string when_;                       // the condition for what is read now; empty: none
    vector<std::pair<string, bool>> conditions_;  // those around it, and whether something asked for it
    bool acts_ = false;                 // the function that is read changes something besides its result
    string wanted() {
        for (auto& c : conditions_) c.second = true;
        return when_;
    }
    // Reads something with `f` that is only for when `c` is true (or false); then c says its name too, if that was asked for.
    template <typename Reader>
    Expression only_when(Expression* c, bool is, const string& name, Reader f) {
        const string before = when_, mine = is ? name : "!" + name;
        conditions_.push_back({name, false});
        when_ = before.empty() ? mine : "(" + before + " && " + mine + ")";
        Expression r = f();
        when_ = before;
        if (conditions_.back().second && out_.helpers.emplace(name, "static bool " + name + " = false;\n").second) c->s = "(" + name + " = " + c->s + ")";
        conditions_.pop_back();
        return r;
    }
    string condition_name() { return "when" + to_string(t_.size()) + "_" + to_string(temporaries_++); }
    // A value for a place that is only to have it on the condition.
    string if_wanted(const string& v, const string& old, const Type& t) { return when_.empty() || !t.dims.empty() || t.base == Base::Struct ? v : "(" + wanted() + " ? " + v + " : " + old + ")"; }
    void changes(const Expression& l) {  // something of this function's own, or not
        string n = l.whole.empty() ? l.s : l.whole;
        n.erase(0, n.find_first_not_of('('));
        n.erase(std::find_if(n.begin(), n.end(), [](char c) { return !isalnum(Byte(c)) && c != '_'; }), n.end());
        for (size_t i = 1; i < scopes_.size(); ++i)
            for (const auto& [name, x] : scopes_[i]) if (x.name == n) return;
        acts_ = true;
    }

    Expression expression() {
        Expression e = assignment();
        while (take(",")) {
            Expression r = assignment();
            e = made("(" + e.s + ", " + r.s + ")", r.t);
        }
        return e;
    }
    Expression assignment() {
        Expression l = conditional();
        static const char* const signs[] = {"=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "|=", "^="};
        for (const char* s : signs)
            if (take(s)) {
                Expression r = whole(assignment());
                if (!l.buffer.empty()) return stored(l, string(s) == "=" ? r.parts.empty() ? if_wanted(r.s, l.s, l.t) : hoist(r) : if_wanted(binary(upto(s, strlen(s) - 1), l, r).s, l.s, l.t));
                changes(l);
                // Direct3D does not write to an element whose number it does not know.
                if (l.of) {
                    const string t = hlsl(l.t), n = "put_" + t + to_string(l.of);
                    out_.helpers[n] = t + " " + n + "(inout " + t + " a[" + to_string(l.of) + "], int at, " + t + " v) {\n    [unroll] for (int i = 0; i < " + to_string(l.of) + "; ++i) if (i == at) a[i] = v;\n    return v;\n}\n";
                    return made(n + "(" + l.whole + ", " + l.at + ", " + if_wanted(string(s) == "=" ? r.s : binary(upto(s, strlen(s) - 1), l, r).s, l.s, l.t) + ")", l.t);
                }
                auto put = [&](const string& v) { return made(l.at.empty() ? "(" + l.s + " = " + v + ")" : "put(" + l.whole + ", " + l.at + ", " + v + ")", l.t); };
                return put(if_wanted(string(s) == "=" ? r.s : binary(upto(s, strlen(s) - 1), l, r).s, l.s, l.t));
            }
        return l;
    }
    Expression conditional() {
        Expression c = level(0);
        if (!take("?")) return c;
        const string name = condition_name();
        const Expression a = only_when(&c, true, name, [&] { return expression(); });
        want(":");
        const Expression b = only_when(&c, false, name, [&] { return assignment(); });
        if (a.t.base == Base::Struct && a.t.dims.empty()) {
            const string n = out_.structs[a.t.of].name, t = n + "_";
            out_.helpers["pick_" + n] = t + " pick_" + n + "(bool which, " + t + " a, " + t + " b) {\n    if (which) return a;\n    return b;\n}\n";
            return made("pick_" + n + "(" + c.s + ", " + a.s + ", " + b.s + ")", a.t);
        }
        Expression e = made("(" + c.s + " ? " + a.s + " : " + b.s + ")", a.t.base == Base::Float || b.t.base != Base::Float ? a.t : b.t);
        if (c.known) e.known = *c.known ? a.known : b.known;
        return e;
    }
    Expression level(int n) {
        static const vector<vector<string>> levels = {{"||"}, {"^^"}, {"&&"}, {"|"}, {"^"}, {"&"}, {"==", "!="}, {"<", ">", "<=", ">="}, {"<<", ">>"}, {"+", "-"}, {"*", "/", "%"}};
        if (n == int(levels.size())) return unary();
        Expression l = level(n + 1);
        for (;;) {
            const auto& all = levels[n];
            if (tok().kind != Token::Sign || std::find(all.begin(), all.end(), tok().s) == all.end()) return l;
            const string s = t_[at_++].s;
            if (s != "&&" && s != "||") { l = binary(s, l, level(n + 1)); continue; }
            const Expression r = only_when(&l, s == "&&", condition_name(), [&] { return level(n + 1); });
            l = binary(s, l, r);
        }
    }
    Expression binary(const string& s, const Expression& l, const Expression& r) {
        const Type &a = l.t, &b = r.t;
        const Type truth = number(Base::Bool);
        if (s == "==" || s == "!=") {
            if (a.base == Base::Struct || !a.dims.empty()) throw Oops{"'" + s + "' : not supported for structures and arrays"};
            const string c = "(" + l.s + " " + s + " " + r.s + ")";
            if (a.size() == 1) {
                Expression e = made(c, truth);
                if (l.known && r.known) e.known = (*l.known == *r.known) == (s == "==");
                return e;
            }
            return made((s == "==" ? "all" : "any") + c, truth);
        }
        if (s == "^^") return made("(" + l.s + " != " + r.s + ")", truth);
        if (s == "&&" || s == "||" || s == "<" || s == ">" || s == "<=" || s == ">=") {
            Expression e = made("(" + l.s + " " + s + " " + r.s + ")", truth);
            if (l.known && r.known) {
                const long long x = *l.known, y = *r.known;
                e.known = s == "&&" ? x && y : s == "||" ? x || y : s == "<" ? x < y : s == ">" ? x > y : s == "<=" ? x <= y : x >= y;
            }
            return e;
        }
        if (!a.number() || !b.number()) throw Oops{"'" + s + "' : wrong operand types"};
        const Base base = a.base == Base::Float || b.base == Base::Float ? Base::Float : a.base == Base::Uint || b.base == Base::Uint ? Base::Uint : Base::Int;
        if (s == "*" && (a.matrix() || b.matrix()) && a.size() > 1 && b.size() > 1) {
            const string p = "mul(" + r.s + ", " + l.s + ")";
            if (a.matrix() && b.matrix()) return made(p, number(Base::Float, a.rows, b.cols));
            if (a.matrix()) return made(p, number(Base::Float, a.rows));
            return made(p, number(Base::Float, b.cols));
        }
        Type t = a.size() >= b.size() ? a : b;
        t.base = base;
        Expression e = made("(" + l.s + " " + s + " " + r.s + ")", t);
        if (l.known && r.known && base != Base::Float) {
            const long long x = *l.known, y = *r.known;
            if (s == "+") e.known = x + y;
            else if (s == "-") e.known = x - y;
            else if (s == "*") e.known = x * y;
            else if (s == "/" && y) e.known = x / y;
            else if (s == "%" && y) e.known = x % y;
            else if (s == "<<") e.known = x << y;
            else if (s == ">>") e.known = x >> y;
            else if (s == "&") e.known = x & y;
            else if (s == "|") e.known = x | y;
            else if (s == "^") e.known = x ^ y;
        }
        return e;
    }
    Expression unary() {
        for (const char* s : {"++", "--"})
            if (take(s)) {
                const Expression e = unary();
                if (!e.buffer.empty()) return stored(e, if_wanted("(" + e.s + " " + s[0] + " 1)", e.s, e.t));
                changes(e);
                if (!when_.empty() && e.at.empty()) return made("(" + e.s + " = " + if_wanted("(" + e.s + " " + s[0] + " 1)", e.s, e.t) + ")", e.t);
                return made("(" + string(s) + e.s + ")", e.t);
            }
        for (const char* s : {"-", "+", "!", "~"})
            if (take(s)) {
                Expression e = unary();
                const auto k = e.known;
                e = made("(" + string(s) + e.s + ")", e.t);
                if (k) e.known = *s == '-' ? -*k : *s == '!' ? !*k : *s == '~' ? ~*k : *k;
                return e;
            }
        return postfix();
    }
    Expression postfix() {
        Expression e = primary();
        for (;;) {
            if (take("[")) {
                const Expression i = expression();
                want("]");
                Type t = e.t;
                if (!e.buffer.empty() && e.parts_of.empty() && !(e.row_major && e.t.dims.empty() && e.t.cols > 1)) {
                    const int step = !t.dims.empty() ? stride_of(out_.structs, t, e.tight, e.row_major) : t.cols > 1 ? column(t, e.tight, false) : 4;
                    if (!t.dims.empty()) t.dims.erase(t.dims.begin());
                    else if (t.cols > 1) t.cols = 1;
                    else t.rows = 1;
                    if (i.known) e.offset += int(*i.known) * step;
                    else e.further += (e.further.empty() ? "" : " + ") + ("uint(" + i.s + ") * " + to_string(step) + "u");
                    e.t = t, e = seen(e);
                    continue;
                }
                e.buffer.clear();
                if (!e.parts.empty()) e.s = hoist(e);
                if (!t.dims.empty()) t.dims.erase(t.dims.begin());
                else if (t.cols > 1) t.cols = 1;
                else if (t.rows > 1) t.rows = 1;
                else throw Oops{"'[' : this has no elements"};
                const int of = e.inside && t.dims.empty() ? e.t.dims[0] : 0;
                const string whole = !i.known && (e.t.dims.empty() || of) && e.at.empty() ? e.s : "";
                e = made(e.s + "[" + i.s + "]", t);
                if (!whole.empty()) e.whole = whole, e.at = i.s, e.of = of;
            } else if (take(".")) {
                const string m = name();
                if (m == "length" && is("(")) {
                    want("("), want(")");
                    if (!e.buffer.empty() && !e.t.dims.empty() && !e.t.dims[0]) {  // as many as the buffer has room for
                        e = made("int((bytes_of(" + e.buffer + ") - " + e.place() + ") / " + to_string(stride_of(out_.structs, e.t, e.tight, e.row_major)) + "u)", number(Base::Int));
                        continue;
                    }
                    const int n = e.t.dims.empty() ? e.t.cols > 1 ? e.t.cols : e.t.rows : e.t.dims[0];
                    e = made(to_string(n), number(Base::Int));
                    e.known = n;
                } else if (e.block) {
                    for (const Block& b : out_.blocks)
                        if (b.instance == e.s)
                            for (const Member& f : b.members)
                                if (f.name == m) { e = b.storage ? member_of(b, f) : made(b.instance + "_" + m + "_", f.type); goto found; }
                    throw Oops{"'" + m + "' : not in the block"};
                found:;
                } else if (e.t.base == Base::Struct && e.t.dims.empty()) {
                    const Struct& s = out_.structs[e.t.of];
                    auto i = std::find_if(s.members.begin(), s.members.end(), [&](auto& f) { return f.name == m; });
                    if (i == s.members.end()) throw Oops{"'" + m + "' : no such field in structure"};
                    if (!e.buffer.empty()) {
                        e.offset += member_at(out_.structs, s.members, size_t(i - s.members.begin()), e.tight, e.row_major);
                        e.t = i->type, e.row_major = e.row_major || i->row_major, e = seen(e);
                    } else e = made(e.s + "." + m + "_", i->type), e.inside = !i->type.dims.empty();
                } else if (e.t.number() && e.t.cols == 1 && m.size() <= 4) {
                    string to;
                    for (char c : m) {
                        size_t k = string("xyzw").find(c);
                        if (k == string::npos) k = string("rgba").find(c);
                        if (k == string::npos) k = string("stpq").find(c);
                        if (k == string::npos || int(k) >= e.t.rows) throw Oops{"'" + m + "' : illegal vector field selection"};
                        to += "xyzw"[k];
                    }
                    Expression p = made(e.s + "." + to, number(e.t.base, int(m.size())));
                    if (!e.buffer.empty() && e.parts_of.empty()) {
                        const size_t first = string("xyzw").find(to[0]);
                        p.buffer = e.buffer, p.offset = e.offset, p.further = e.further, p.tight = e.tight;
                        if (string("xyzw").compare(first, to.size(), to) == 0) p.offset += 4 * int(first), p = seen(p);
                        else p.parts_of = to;
                    }
                    e = p;
                } else throw Oops{"'" + m + "' : illegal field"};
            } else if (is("++") || is("--")) {
                if (!e.buffer.empty()) {  // the value before
                    const string sign = t_[at_++].s[0] == '+' ? "+" : "-", back = sign == "+" ? "-" : "+";
                    e = made("(" + stored(e, if_wanted("(" + e.s + " " + sign + " 1)", e.s, e.t)).s + " " + back + " 1)", e.t);
                    continue;
                }
                changes(e);
                if (!when_.empty() && e.at.empty()) {
                    const string sign = t_[at_++].s[0] == '+' ? "+" : "-", back = sign == "+" ? "-" : "+";
                    e = made("((" + e.s + " = " + if_wanted("(" + e.s + " " + sign + " 1)", e.s, e.t) + ") " + back + " 1)", e.t);
                    continue;
                }
                e = made("(" + e.s + t_[at_++].s + ")", e.t);
            } else return e;
        }
    }
    vector<Expression> arguments() {
        vector<Expression> a;
        want("(");
        if (is("void") && is(")", 1)) ++at_;
        while (!is(")")) {
            a.push_back(whole(assignment()));
            if (!take(",")) break;
        }
        want(")");
        return a;
    }
    // An array that was made in the middle of an expression gets a name before the statement.
    string before_, after_;
    string hoist(const Expression& e) {
        const string n = "made" + to_string(temporaries_++);
        before_ += declare(e.t, n) + " = " + e.s + ";\n";
        return n;
    }
    Expression primary() {
        const Token k = tok();
        if (take("(")) {
            Expression e = expression();
            want(")");
            e.s = "(" + e.s + ")";
            return e;
        }
        if (k.kind == Token::Int) {
            ++at_;
            Expression e = made(k.s, number(k.s.back() == 'u' ? Base::Uint : Base::Int));
            e.known = (long long)strtoull(k.s.c_str(), nullptr, 0);
            if (k.s.size() > 1 && k.s[0] == '0' && (k.s[1] | 32) != 'x') e.s = to_string(*e.known) + (k.s.back() == 'u' ? "u" : "");
            else if (e.t.base == Base::Int && *e.known > 0x7FFFFFFF) e.s = to_string(int(*e.known));
            return e;
        }
        if (k.kind == Token::Float) {
            ++at_;
            string s = k.s;
            if (s.find_first_of(".eE") == string::npos) s += ".0";
            return made(s, number(Base::Float));
        }
        if (k.kind != Token::Name) throw Oops{"'" + k.s + "' : syntax error"};
        if (k.s == "true" || k.s == "false") {
            ++at_;
            Expression e = made(k.s, number(Base::Bool));
            e.known = k.s == "true";
            return e;
        }
        if (type_ahead()) {
            const Type t = type();
            if (is("{")) return made(initial(t), t);
            return construct(t, arguments());
        }
        ++at_;
        if (is("(") && !(look(k.s) && !functions_.count(k.s))) return call(k.s, arguments());
        const Symbol* s = look(k.s);
        if (!s) throw Oops{"'" + k.s + "' : undeclared identifier"};
        if (k.s.compare(0, 3, "gl_") == 0) out_.uses[k.s] = true;
        if (s->of >= 0) return member_of(out_.blocks[s->of], out_.blocks[s->of].members[s->member]);
        if (k.s == "gl_WorkGroupSize" && (is(".") || is("["))) {
            const bool point = take(".");
            if (!point) ++at_;
            const long long at = point ? static_cast<long long>(string("xyzrgbstp").find(tok().s) % 3) : constant();
            if (!point || tok().s.size() == 1) {
                if (point) ++at_; else want("]");
                Expression e = made(to_string(out_.group[at % 3]) + "u", number(Base::Uint));
                return e.known = out_.group[at % 3], e;
            }
            --at_;
        }
        Expression e = made(s->name, s->type);
        e.known = s->known, e.block = s->block;
        return e;
    }

    string cast(const Expression& e, const Type& t) const { return "((" + hlsl(t) + ")(" + e.s + "))"; }

    Expression construct(Type t, vector<Expression> a) {
        if (!t.dims.empty()) {
            if (!t.dims[0]) t.dims[0] = int(a.size());
            string s = "{";
            Type one = t;
            one.dims.erase(one.dims.begin());
            Expression e;
            for (auto& x : a) {
                if (one.dims.empty() && !one.dims.size() && x.t.base != one.base && one.number()) x.s = cast(x, one);
                s += (s.size() > 1 ? ", " : "") + x.s, e.parts.push_back(x.s);
            }
            e.s = s + "}", e.t = t;
            return e;
        }
        if (t.base == Base::Struct) {
            string s;
            for (auto& x : a) s += (s.empty() ? "" : ", ") + x.s;
            return made("make_" + out_.structs[t.of].name + "(" + s + ")", t);
        }
        if (!t.number() || a.empty()) throw Oops{"a constructor that is not possible"};
        if (a.size() == 1) {
            const Expression& x = a[0];
            if (!x.t.number()) throw Oops{"a constructor that is not possible"};
            if (t.matrix()) {
                if (x.t.scalar()) {
                    string s;
                    for (int c = 0; c < t.cols; ++c)
                        for (int r = 0; r < t.rows; ++r) s += string(s.empty() ? "" : ", ") + (r == c ? "1" : "0");
                    return made("(" + hlsl(t) + "(" + s + ") * " + x.s + ")", t);
                }
                if (x.t.matrix()) return made("resize" + to_string(t.cols) + "x" + to_string(t.rows) + "(" + x.s + ")", t);
            } else {
                if (x.t == t) return x;
                if (x.t.scalar()) {
                    Expression e = made(cast(x, t), t);
                    if (t.scalar() && t.base != Base::Float && x.t.base != Base::Float) e.known = x.known;
                    return e;
                }
                if (x.t.vector() && x.t.rows >= t.rows) return made("((" + hlsl(t) + ")(" + x.s + ")." + upto("xyzw", t.rows) + ")", t);
                if (x.t.matrix() && t.scalar()) return made("((" + hlsl(t) + ")(" + x.s + ")[0][0])", t);
                if (x.t.matrix() && x.t.size() == 4 && t.rows == 4) return made("((" + x.s + ")._m00_m01_m10_m11)", t);
            }
        }
        string s;
        int have = 0;
        for (auto& x : a) {
            if (!x.t.number() || x.t.matrix()) throw Oops{"a constructor that is not possible"};
            const int left = t.size() - have;
            if (left <= 0) throw Oops{"'constructor' : too many arguments"};
            const int n = std::min(left, x.t.rows);
            Type part = number(t.base, n);
            const string v = n < x.t.rows ? "(" + x.s + ")." + upto("xyzw", n) : x.s;
            s += (s.empty() ? "" : ", ") + (x.t.base == t.base ? v : "(" + hlsl(part) + ")(" + v + ")");
            have += n;
        }
        if (have < t.size()) throw Oops{"'constructor' : not enough data provided for construction"};
        return made(hlsl(t) + "(" + s + ")", t);
    }

    // ---- functions -------------------------------------------------------------------------

    // A sampler has three parts: the picture, how it is looked at (s) and its number (w).
    static string with(const string& s, const char* part) { const size_t b = s.find('['); return b == string::npos ? s + part : s.substr(0, b) + part + s.substr(b); }
    static string parts(const string& s) { return s + ", " + with(s, "s") + ", " + with(s, "w"); }

    Expression sample(string f, vector<Expression>& a) {
        const Type s = a[0].t;
        const string k = kind_of(s), t = a[0].s;
        const bool cmp = shadow(s), fragment = out_.stage == Stage::Fragment;
        const Type result = cmp ? number(Base::Float) : number(texel(s), 4);
        const int n = coordinates(k);
        auto seen = [&](const string& s) { return made("SWIZZLE(" + with(t, "w") + ", " + s + ")", result); };  // as glTexParameter has turned it
        auto drop = [&](const string& w) { const size_t p = f.find(w); if (p == string::npos) return false; f.erase(p, w.size()); return true; };
        if (f == "textureSize") {
            const Type size = number(Base::Int, k == "1D" || k == "Buffer" ? 1 : k == "3D" || k == "2DArray" || k == "2DMSArray" || k == "CubeArray" ? 3 : 2);
            return made("size" + (k == "2DRect" ? string("2D") : k) + "(" + t + (a.size() > 1 ? ", " + a[1].s : "") + ")", size);
        }
        if (f == "textureQueryLevels") return made("levels_of(" + t + ")", number(Base::Int));
        if (f == "textureQueryLod" || f == "textureQueryLOD") return made("float2(" + t + ".CalculateLevelOfDetail(" + with(t, "s") + ", " + a[1].s + "), " + t + ".CalculateLevelOfDetailUnclamped(" + with(t, "s") + ", " + a[1].s + "))", number(Base::Float, 2));
        if (f == "textureGather" || f == "textureGatherOffset") {
            const string offset = f == "textureGatherOffset" ? ", " + a[cmp ? 3 : 2].s : "", p = "(" + a[1].s + ")" + (a[1].t.rows > n ? "." + upto("xyzw", n) : "") + (k == "2DRect" ? " / float2(size2D(" + t + "))" : "");
            if (cmp) return made(t + ".GatherCmpRed(" + with(t, "s") + ", " + p + ", " + a[2].s + offset + ")", number(Base::Float, 4));
            const size_t part = offset.empty() ? 2 : 3;
            const long long which = a.size() > part && a[part].known ? *a[part].known : 0;
            static const char* const names[] = {"Red", "Green", "Blue", "Alpha"};
            const string sampler = texel(s) == Base::Float ? with(t, "s") : "gl_plain";
            return made(t + ".Gather" + names[which & 3] + "(" + sampler + ", " + p + offset + ")", number(texel(s), 4));
        }
        if (f == "texelFetch" || f == "texelFetchOffset" || f == "texelFetchBuffer") {
            if (k == "Buffer") return made(t + ".Load(" + a[1].s + ")", result);
            if (k == "2DMS" || k == "2DMSArray") return made(t + ".Load(" + a[1].s + ", " + a[2].s + ")", result);
            const string lod = k == "2DRect" ? "0" : a[2].s;
            return seen(t + ".Load(int" + to_string(n + 1) + "(" + a[1].s + ", " + lod + ")" + (f == "texelFetchOffset" ? ", " + a.back().s : "") + ")");
        }
        for (const char* old : {"shadow1D", "shadow2D", "texture1D", "texture2DRect", "texture2D", "texture3D", "textureCube"})
            if (f.compare(0, strlen(old), old) == 0) { f = "texture" + f.substr(strlen(old)); break; }
        drop("ARB"), drop("EXT");
        const bool proj = drop("Proj"), lod = drop("Lod"), grad = drop("Grad"), offset = drop("Offset");
        if (f != "texture") throw Oops{"'" + f + "' : not supported"};
        string p = "(" + a[1].s + ")", ref;
        size_t next = 2;
        if (proj) {
            const string last = p + "." + "xyzw"[a[1].t.rows - 1];
            if (cmp) ref = p + ".z / " + last;
            p = "(" + p + "." + upto("xyz", n) + " / " + last + ")";
        } else if (cmp) {
            if (a[1].t.rows > n && !(k == "1D")) ref = p + "." + "xyzw"[n], p += "." + upto("xyzw", n);
            else if (k == "1D") ref = p + ".z", p += ".x";
            else ref = a[next++].s;
        } else if (a[1].t.rows > n) p += "." + upto("xyzw", n);
        if (k == "2DRect") p = "(" + p + " / float2(size2D(" + t + ")))";
        string more;
        const char* how = nullptr;
        if (lod) more = ", " + a[next++].s, how = "SampleLevel";
        else if (grad) more = ", " + a[next].s + ", " + a[next + 1].s, next += 2, how = "SampleGrad";
        const string moved = offset ? ", " + a[next++].s : "";
        const string state = with(t, "s");
        // Whole numbers have no filter: Direct3D only loads them. Beyond the edge is the edge.
        if (texel(s) != Base::Float && k != "Cube" && k != "CubeArray") return seen("nearest(" + t + ", " + p + ", " + (lod ? more.substr(2) : "0") + (offset ? moved : ", 0") + ")");
        if (cmp) return made(t + ".SampleCmpLevelZero(" + state + ", " + p + ", " + ref + moved + ")", result);
        if (!how && next < a.size() && fragment) more = ", " + a[next].s, how = "SampleBias";
        if (!how) how = fragment ? "SAMPLE" : "SampleLevel", more = fragment ? "" : ", 0";
        if (string(how) == "SAMPLE") return seen("SAMPLE" + string(offset ? "_AT" : "") + "(" + t + ", " + state + ", " + p + moved + ")");
        return seen(t + "." + how + "(" + state + ", " + p + more + moved + ")");
    }

    // What is given out by a function goes to a storage block after it.
    string lent(const Expression& e) {
        const string n = "made" + to_string(temporaries_++);
        before_ += declare(e.t, n) + " = " + e.s + ";\n";
        const string b = std::exchange(before_, "");
        const string s = stored(e, n).s;
        after_ += before_ + s + ";\n", before_ = b;
        return n;
    }
    static bool same(const Type& a, const Type& b) { return a == b || (a.base == Base::Image && b.base == Base::Image && a.sampler == b.sampler && a.dims == b.dims); }
    Expression image(const string& f, vector<Expression>& a) {
        const Type& t = a[0].t;
        const string k = kind_of_image(t);
        const string& n = a[0].s;
        const string name = n.substr(0, n.find('['));
        const Base b = image_base(t);
        const int places = k == "1D" || k == "Buffer" ? 1 : k == "2D" || k == "1DArray" ? 2 : 3;
        if (f == "imageSize") {
            const bool cube = t.sampler.size() > 4 && t.sampler.compare(t.sampler.size() - 4, 4, "Cube") == 0;
            return cube ? made("image_size(" + n + ").xy", number(Base::Int, 2)) : made("image_size(" + n + ")", number(Base::Int, places));
        }
        const string at = "(int" + (places > 1 ? to_string(places) : "") + ")(" + a[1].s + ")";
        if (f == "imageLoad") return made("load_image(" + n + ", " + at + ")", number(b, 4));
        acts_ = true, out_.writes[name.substr(0, name.size() - 1)] = true;
        if (f == "imageStore") return made("store_image(" + n + ", " + at + ", " + cast(a[2], number(b, 4)) + ")", Type{});
        static const std::map<string, string> atomic = {{"imageAtomicAdd", "add"}, {"imageAtomicMin", "min"}, {"imageAtomicMax", "max"}, {"imageAtomicAnd", "and"}, {"imageAtomicOr", "or"},
                                                        {"imageAtomicXor", "xor"}, {"imageAtomicExchange", "exchange"}, {"imageAtomicCompSwap", "swap"}};
        const auto w = atomic.find(f);
        if (w == atomic.end()) throw Oops{"'" + f + "' : not supported"};
        string s = "image_" + w->second + "(" + n + ", " + at;
        for (size_t i = 2; i < a.size(); ++i) s += ", " + cast(a[i], number(b));
        return made(s + ")", number(b));
    }
    Expression atomic(const string& f, vector<Expression>& a) {
        static const std::map<string, string> names = {{"atomicAdd", "Add"}, {"atomicMin", "Min"}, {"atomicMax", "Max"}, {"atomicAnd", "And"}, {"atomicOr", "Or"}, {"atomicXor", "Xor"},
                                                       {"atomicExchange", "Exchange"}, {"atomicCompSwap", "CompareExchange"}};
        const auto w = names.find(f);
        if (w == names.end() || a.size() < 2) throw Oops{"'" + f + "' : not supported"};
        const Type t = a[0].t;
        string values;
        for (size_t i = 1; i < a.size(); ++i) values += ", " + cast(a[i], t);
        if (!a[0].buffer.empty()) return written(a[0]), made("atomic_" + w->second + "_" + word(t.base) + "(" + a[0].buffer + ", " + a[0].place() + values + ")", t);
        const string n = "made" + to_string(temporaries_++);  // of the group
        before_ += declare(t, n) + ";\nInterlocked" + w->second + "(" + a[0].s + values + ", " + n + ");\n";
        return made(n, t);
    }

    Expression call(const string& f, vector<Expression> a) {
        if (auto i = functions_.find(f); i != functions_.end()) {
            const Function* best = nullptr;
            int least = 1 << 20;
            for (const Function& c : i->second) {
                if (c.args.size() != a.size()) continue;
                int off = 0;
                for (size_t k = 0; k < a.size(); ++k) {
                    const Type &x = a[k].t, &y = c.args[k];
                    if (same(x, y)) continue;
                    off += x.number() && y.number() && x.rows == y.rows && x.cols == y.cols ? 1 : 1 << 20;
                }
                if (off < least) best = &c, least = off;
            }
            if (!best) throw Oops{"'" + f + "' : no matching overloaded function found"};
            string s = out_.stage == Stage::Geometry ? "to_stream" : "";
            for (size_t k = 0; k < a.size(); ++k) {
                string v = a[k].t.base == Base::Sampler ? parts(a[k].s) : a[k].parts.empty() ? a[k].s : hoist(a[k]);
                if (!a[k].buffer.empty() && best->writes[k]) v = lent(a[k]);
                if ((a[k].t != best->args[k] || i->second.size() > 1) && !best->writes[k] && best->args[k].number())
                    v = a[k].t != best->args[k] ? cast(a[k], best->args[k]) : "((" + hlsl(best->args[k]) + ")" + v + ")";  // said aloud where Direct3D has to choose as well
                s += (s.empty() ? "" : ", ") + v;
            }
            const bool acts = best->acts || std::find(best->writes.begin(), best->writes.end(), true) != best->writes.end();
            acts_ |= best->acts;
            for (size_t k = 0; k < a.size(); ++k) if (best->writes[k] && a[k].buffer.empty()) changes(a[k]);
            if (acts && !when_.empty() && out_.stage != Stage::Geometry) return made("when_" + called(f, best->args) + "(" + wanted() + (s.empty() ? "" : ", ") + s + ")", best->result);
            return made(called(f, best->args) + "(" + s + ")", best->result);
        }
        if (!a.empty() && a[0].t.base == Base::Sampler) return sample(f, a);
        if (!a.empty() && a[0].t.base == Base::Image) return image(f, a);
        if (!a.empty() && a[0].t.base == Base::Counter) {
            const string at = a[0].buffer + ", " + a[0].place();
            const Type u = number(Base::Uint);
            if (f == "atomicCounter") return made("load_uint(" + at + ")", u);
            written(a[0]);
            if (f == "atomicCounterIncrement") return made("atomic_Add_uint(" + at + ", 1u)", u);
            if (f == "atomicCounterDecrement") return made("(atomic_Add_uint(" + at + ", ~0u) - 1u)", u);
            throw Oops{"'" + f + "' : not supported"};
        }
        if (f.compare(0, 6, "atomic") == 0) return atomic(f, a);
        if (a.empty()) {
            const bool group = out_.stage == Stage::Compute;
            if (f == "barrier") return made(group ? "GroupMemoryBarrierWithGroupSync()" : "0", Type{});
            if (f == "groupMemoryBarrier" || f == "memoryBarrierShared") return made(group ? "GroupMemoryBarrier()" : "0", Type{});
            if (f.compare(0, 13, "memoryBarrier") == 0) return made(group ? "AllMemoryBarrier()" : out_.stage == Stage::Fragment ? "DeviceMemoryBarrier()" : "0", Type{});
        }
        if (f == "ftransform") {
            out_.uses["gl_Vertex"] = out_.uses["gl_ModelViewProjectionMatrix"] = true;
            return made("mul(gl_Vertex, gl_ModelViewProjectionMatrix)", number(Base::Float, 4));
        }
        if (out_.stage == Stage::Geometry && f == "EmitVertex") return made("emit_vertex(to_stream)", Type{});
        if (out_.stage == Stage::Geometry && f == "EndPrimitive") return made("to_stream.RestartStrip()", Type{});
        if (a.empty()) throw Oops{"'" + f + "' : no matching overloaded function found"};
        // The type of what goes in: the widest, and a real number when one of them is.
        Type t = a[0].t;
        for (auto& x : a) {
            if (!x.t.number()) throw Oops{"'" + f + "' : wrong argument types"};
            if (x.t.size() > t.size()) t = Type(x.t);
        }
        for (auto& x : a)
            if (x.t.base == Base::Float) t.base = Base::Float;
        auto all = [&](bool same) {
            string s;
            for (auto& x : a) s += (s.empty() ? "" : ", ") + (same && x.t != t ? cast(x, t) : x.s);
            return "(" + s + ")";
        };
        auto real = [&] {  // functions that have real numbers only
            Type r = t;
            r.base = Base::Float;
            if (t.base != Base::Float) for (auto& x : a) { Type y = x.t; y.base = Base::Float; x.s = cast(x, y), x.t = y; }
            t = r;
        };
        static const std::map<string, string> renamed = {
            {"radians", "radians"}, {"degrees", "degrees"}, {"sin", "sin"}, {"cos", "cos"}, {"tan", "tan"}, {"asin", "asin"}, {"acos", "acos"}, {"sinh", "sinh"}, {"cosh", "cosh"},
            {"tanh", "tanh"}, {"asinh", "gl_asinh"}, {"acosh", "gl_acosh"}, {"atanh", "gl_atanh"}, {"pow", "pow"}, {"exp", "exp"}, {"log", "log"}, {"exp2", "exp2"}, {"log2", "log2"},
            {"sqrt", "sqrt"}, {"inversesqrt", "rsqrt"}, {"floor", "floor"}, {"trunc", "trunc"}, {"round", "round"}, {"roundEven", "round"}, {"ceil", "ceil"}, {"fract", "frac"},
            {"mod", "gl_mod"}, {"step", "step"}, {"smoothstep", "smoothstep"}, {"normalize", "normalize"}, {"faceforward", "faceforward"}, {"reflect", "reflect"},
            {"dFdx", "ddx"}, {"dFdy", "ddy"}, {"dFdxFine", "ddx_fine"}, {"dFdyFine", "ddy_fine"}, {"dFdxCoarse", "ddx_coarse"}, {"dFdyCoarse", "ddy_coarse"}, {"fwidth", "fwidth"}, {"fma", "mad"}};
        if (auto r = renamed.find(f); r != renamed.end()) {
            real();
            return made(r->second + all(true), t);
        }
        if (f == "atan") {
            real();
            return made((a.size() > 1 ? "atan2" : "atan") + all(true), t);
        }
        {
            static const std::map<string, std::pair<Base, int>> more = {  // helpers of our own with the same name and one result
                {"packHalf2x16", {Base::Uint, 1}}, {"packUnorm2x16", {Base::Uint, 1}}, {"packSnorm2x16", {Base::Uint, 1}}, {"packUnorm4x8", {Base::Uint, 1}}, {"packSnorm4x8", {Base::Uint, 1}},
                {"unpackHalf2x16", {Base::Float, 2}}, {"unpackUnorm2x16", {Base::Float, 2}}, {"unpackSnorm2x16", {Base::Float, 2}}, {"unpackUnorm4x8", {Base::Float, 4}}, {"unpackSnorm4x8", {Base::Float, 4}},
                {"uaddCarry", {Base::Uint, 0}}, {"usubBorrow", {Base::Uint, 0}}, {"umulExtended", {Base::Void, 1}}, {"imulExtended", {Base::Void, 1}}};
            if (auto m = more.find(f); m != more.end()) return made("gl_" + f + all(false), number(m->second.first, m->second.second ? m->second.second : t.rows));
        }
        if (f == "bitfieldExtract" || f == "bitfieldInsert") {
            const Type k = a[0].t;
            string s = "gl_" + f + "((" + hlsl(k) + ")(" + a[0].s + ")";  // a number alone could be of either kind
            for (size_t i = 1; i < a.size(); ++i) s += ", " + (i + 2 >= a.size() ? "(int)(" + a[i].s + ")" : cast(a[i], k));
            return made(s + ")", k);
        }
        if (f == "frexp") return made("gl_frexp" + all(false), a[0].t);
        if (f == "refract" || f == "modf" || f == "ldexp") return made(f + all(false), a[0].t);
        if (f == "abs" || f == "min" || f == "max" || f == "clamp") return made(f + all(true), t);
        if (f == "sign") return made("((" + hlsl(t) + ")sign(" + a[0].s + "))", t);
        if (f == "mix") {
            if (a.size() == 3 && a[2].t.base == Base::Bool) return made("(" + a[2].s + " ? " + a[1].s + " : " + a[0].s + ")", a[0].t);
            real();
            return made("lerp" + all(true), t);
        }
        if (f == "length" || f == "distance" || f == "dot") {
            real();
            return made(f + all(true), number(Base::Float));
        }
        if (f == "cross") return made("cross" + all(false), number(Base::Float, 3));
        if (f == "transpose") return made("transpose" + all(false), number(Base::Float, t.cols, t.rows));
        if (f == "determinant") return made("determinant" + all(false), number(Base::Float));
        if (f == "inverse") return made("gl_inverse" + all(false), t);
        if (f == "matrixCompMult") return made("(" + a[0].s + " * " + a[1].s + ")", t);
        if (f == "outerProduct") {
            const int r = a[0].t.rows, c = a[1].t.rows;
            return made("mul(((float" + to_string(c) + "x1)" + a[1].s + "), ((float1x" + to_string(r) + ")" + a[0].s + "))", number(Base::Float, r, c));
        }
        static const std::map<string, string> compare = {{"lessThan", "<"}, {"lessThanEqual", "<="}, {"greaterThan", ">"}, {"greaterThanEqual", ">="}, {"equal", "=="}, {"notEqual", "!="}};
        if (auto c = compare.find(f); c != compare.end() && a.size() == 2) return made("(" + a[0].s + " " + c->second + " " + a[1].s + ")", number(Base::Bool, t.rows));
        if (f == "any" || f == "all") return made(f + all(false), number(Base::Bool));
        if (f == "not") return made("(!" + a[0].s + ")", a[0].t);
        if (f == "isnan" || f == "isinf") return made(f + all(false), number(Base::Bool, t.rows));
        if (f == "floatBitsToInt") return made("asint" + all(false), number(Base::Int, t.rows));
        if (f == "floatBitsToUint") return made("asuint" + all(false), number(Base::Uint, t.rows));
        if (f == "intBitsToFloat" || f == "uintBitsToFloat") return made("asfloat" + all(false), number(Base::Float, t.rows));
        const string sure = a.empty() ? "" : "(" + hlsl(a[0].t) + ")(" + a[0].s + ")";
        if (f == "bitCount") return made("((int" + string(t.rows > 1 ? to_string(t.rows) : "") + ")countbits(" + sure + "))", number(Base::Int, t.rows));
        if (f == "bitfieldReverse") return made("reversebits(" + sure + ")", t);
        if (f == "findMSB") return made("firstbithigh(" + sure + ")", number(Base::Int, t.rows));
        if (f == "findLSB") return made("firstbitlow(" + sure + ")", number(Base::Int, t.rows));
        throw Oops{"'" + f + "' : no matching overloaded function found"};
    }

    // ---- statements ------------------------------------------------------------------------

    void put(const string& s) {
        text_ += before_ + s + after_;
        before_.clear(), after_.clear();
    }

    string initial(const Type& t) {  // after "="
        if (take("{")) {
            string s = "{";
            Type one = t;
            if (!one.dims.empty()) one.dims.erase(one.dims.begin());
            while (!is("}")) {
                s += (s.size() > 1 ? ", " : "") + initial(one);
                if (!take(",")) break;
            }
            want("}");
            return s + "}";
        }
        return assignment().s;
    }
    int hiding_ = 0;
    void declaration(const Qualifiers& q, const Type& base, bool global) {
        if (take(";")) return;  // a struct alone
        do {
            Type t = base;
            // "vec3 n = normalize(n)" means the n outside on the right: one that hides another gets a name of its own.
            const string n = name(), as = n + "_" + (!global && look(n) ? to_string(++hiding_) + "_" : "");
            sizes(&t);
            string value;
            std::optional<long long> known;
            if (take("=")) {
                if (is("{")) value = initial(t);
                else {
                    const Expression e = whole(assignment());
                    if (!t.dims.empty() && !t.dims[0]) t.dims[0] = e.t.dims.empty() ? 0 : e.t.dims[0];
                    value = e.s;
                    if (q.constant && t.scalar() && t.base != Base::Float) known = e.known;
                }
            }
            define(n, t, as, known);
            if (q.shared) {  // it has no first value
                scopes_.back()[n].shared = true;
                put("groupshared " + declare(t, as) + ";\n");
                continue;
            }
            const string pre = global ? q.constant ? "static const " : "static " : q.constant ? "const " : "";
            put(pre + declare(t, as) + " = " + (value.empty() ? zero(t) : value) + ";\n");
        } while (take(","));
        want(";");
    }
    void block(bool body) {
        put("{\n");
        push();
        int deeper = 0;
        while (!take("}")) {
            if (tok().kind == Token::End) throw Oops{"syntax error, unexpected end of file"};
            const bool choice = is("if");
            statement();
            // "if (a) continue; b" becomes "if (!a) b" where it can: otherwise Direct3D believes that not all of a group are there for
            // the barriers of the next round.
            if (!body || !choice || out_.stage != Stage::Compute) continue;
            for (const char* end : {"continue;\n}\n}\n", "continue;\n}\n"}) {
                const size_t n = strlen(end);
                if (text_.size() < n || text_.compare(text_.size() - n, n, end)) continue;
                text_.replace(text_.size() - n, n, end + 10), text_ += "else {\n", ++deeper;
                break;
            }
        }
        pop();
        for (; deeper; --deeper) put("}\n");
        put("}\n");
    }
    bool ended_ = false;  // the last statement goes elsewhere: what is after it is not reached
    bool declares() const { return is("const") || is("highp") || is("mediump") || is("lowp") || is("precise") || (type_ahead() && !is("(", 1) && !(is("[", 1) && array_made())); }
    bool array_made() const {  // vec2[3](...) as an expression
        size_t i = 1;
        while (is("[", i)) {
            while (!is("]", i) && tok(i).kind != Token::End) ++i;
            ++i;
        }
        return is("(", i);
    }
    void statement() {
        ended_ = false;
        one_statement(std::exchange(body_, false));
    }
    bool body_ = false;  // the next statement is what a loop repeats
    void one_statement(bool body) {
        if (take("{")) return block(body);
        if (take(";")) return;
        if (declares()) {
            const Qualifiers q = qualifiers();
            return declaration(q, type(), false);
        }
        if (take("if")) {
            want("(");
            const Expression c = expression();
            want(")");
            put("if (" + c.s + ") {\n");
            push(), statement(), pop();
            put("}\n");
            if (take("else")) {
                put("else {\n");
                push(), statement(), pop();
                put("}\n");
            }
            ended_ = false;
            return;
        }
        if (take("for")) {
            want("(");
            push();
            put("{\n");  // the variable is the loop's alone
            if (!take(";")) {
                if (declares()) {
                    const Qualifiers q = qualifiers();
                    declaration(q, type(), false);
                } else {
                    const Expression e = expression();
                    want(";");
                    put(e.s + ";\n");
                }
            }
            string c = is(";") ? "" : expression().s;
            string test = std::exchange(before_, "");
            if (!test.empty()) test += "if (!(" + c + ")) break;\n", c.clear();
            want(";");
            const string n = is(")") ? "" : expression().s;
            want(")");
            put("for (; " + c + "; " + n + ") {\n" + test);
            push(), body_ = true, statement(), pop();
            put("}\n}\n");
            ended_ = false;
            return pop();
        }
        if (take("while")) {
            want("(");
            const Expression c = expression();
            want(")");
            if (before_.empty()) put("while (" + c.s + ") {\n");
            else text_ += "while (true) {\n" + std::exchange(before_, "") + "if (!(" + c.s + ")) break;\n";
            push(), body_ = true, statement(), pop();
            ended_ = false;
            return put("}\n");
        }
        if (take("do")) {
            put("do {\n");
            push(), statement(), pop();
            want("while"), want("(");
            const Expression c = expression();
            want(")"), want(";");
            ended_ = false;
            return put("} while (" + c.s + ");\n");
        }
        if (take("switch")) {
            want("(");
            const Expression c = expression();
            want(")"), want("{");
            put("switch (" + c.s + ") {\n");
            push();
            // Direct3D does not go on from one case to the next, so what comes there is said again.
            struct Case { string labels, text; bool ends = false; };
            vector<Case> cases;
            const string before = std::exchange(text_, "");
            while (!take("}")) {
                const bool label = is("case") || is("default");
                if (label && (cases.empty() || !text_.empty())) {
                    if (!cases.empty()) cases.back().text = std::exchange(text_, ""), cases.back().ends = ended_;
                    cases.emplace_back();
                    ended_ = false;
                }
                if (take("case")) {
                    const Expression v = expression();
                    want(":");
                    cases.back().labels += "case " + v.s + ":\n";
                } else if (take("default")) want(":"), cases.back().labels += "default:\n";
                else if (cases.empty()) throw Oops{"a statement before the first case"};
                else statement();
            }
            if (!cases.empty()) cases.back().text = std::exchange(text_, ""), cases.back().ends = ended_;
            text_ = before;
            for (size_t k = 0; k < cases.size(); ++k) {
                string t = cases[k].labels + "{\n";
                size_t n = k;
                for (; n < cases.size(); ++n) {
                    t += "{\n" + cases[n].text + "}\n";
                    if (cases[n].ends) break;
                }
                text_ += t + (n == cases.size() ? "break;\n" : "") + "}\n" + (n == cases.size() ? "" : "break;\n");
            }
            pop();
            ended_ = false;
            return put("}\n");
        }
        for (const char* s : {"break", "continue", "discard"})
            if (take(s)) return want(";"), put(string(s) + ";\n"), void(ended_ = true);
        if (take("return")) {
            ended_ = true;
            if (take(";")) return put("return;\n");
            const Expression e = whole(expression());
            want(";");
            if (!after_.empty()) {  // what a function gave out is stored first
                const string n = "made" + to_string(temporaries_++);
                put(declare(e.t, n) + " = " + e.s + ";\n");
                return put("return " + n + ";\n");
            }
            return put("return " + (returns_.number() && e.t != returns_ ? cast(e, returns_) : e.s) + ";\n");
        }
        const Expression e = expression();
        want(";");
        put(e.s + ";\n");
    }

    void function(const Type& result, const string& n) {
        Function f;
        f.result = result;
        string s = out_.stage == Stage::Geometry ? "inout STREAM to_stream" : "", first;
        string on, given;  // the same with a condition: what it takes, and hands on
        push();
        want("(");
        if (is("void") && is(")", 1)) ++at_;
        while (!is(")")) {
            const Qualifiers q = qualifiers();
            Type t = type();
            string a = "unnamed" + to_string(f.args.size());
            if (tok().kind == Token::Name) a = name();
            sizes(&t);
            const string as = a + "_";
            f.args.push_back(t), f.writes.push_back(q.out || q.inout);
            if (!s.empty()) s += ", ";
            const size_t from = s.size();
            if (t.base == Base::Sampler) s += texture_type(t) + " " + as + brackets(t) + ", " + (shadow(t) ? "SamplerComparisonState " : "SamplerState ") + as + "s" + brackets(t) + ", int " + as + "w" + brackets(t);
            else if (t.base == Base::Image) s += image_type(t, true) + " " + as;
            else s += (q.inout ? "inout " : q.out ? "out " : "") + declare(t, as);
            on += ", " + (q.out && !q.inout ? "inout " + declare(t, as) : s.substr(from));
            given += (given.empty() ? "" : ", ") + as + (t.base == Base::Sampler ? ", " + as + "s, " + as + "w" : "");
            define(a, t, as);
            if (q.out && !q.inout) first += as + " = " + zero(t) + ";\n";  // OpenGL lets a function leave it unset or read it
            if (!take(",")) break;
        }
        want(")");
        auto& all = functions_[n];
        const bool has_body = !is(";");
        f.acts = !has_body;  // who knows
        auto known = std::find_if(all.begin(), all.end(), [&](auto& o) { return o.args == f.args; });
        const size_t which = known - all.begin();
        const bool announced = known != all.end();
        if (known == all.end()) all.push_back(f);
        const string head = hlsl(result) + " " + called(n, f.args) + "(" + s + ")", only = hlsl(result) + " when_" + called(n, f.args) + "(bool wanted" + on + ")";
        const bool nothing = result.base == Base::Void;
        if (take(";")) put(head + ";\n" + (out_.stage == Stage::Geometry ? "" : only + ";\n"));
        else {
            acts_ = false;
            returns_ = result;
            put(head + " {\n" + first);
            push();
            want("{");
            while (!take("}")) {
                if (tok().kind == Token::End) throw Oops{"syntax error, unexpected end of file"};
                statement();
            }
            pop();
            if (!nothing) put("return " + zero(result) + ";\n");
            put("}\n");
            functions_[n][which].acts = acts_;
            if (out_.stage != Stage::Geometry && n != "main" && (acts_ || announced || std::find(f.writes.begin(), f.writes.end(), true) != f.writes.end()))
                put(only + " {\nif (wanted) " + (nothing ? "" : "return ") + called(n, f.args) + "(" + given + ");\n" + (nothing ? "" : "return " + zero(result) + ";\n") + "}\n");
        }
        pop();
    }

    static void numbers(const string& s, vector<double>* to) {  // the literals of a uniform's first value
        for (size_t i = 0; i < s.size();) {
            if (s.compare(i, 4, "true") == 0) { to->push_back(1), i += 4; continue; }
            if (s.compare(i, 5, "false") == 0) { to->push_back(0), i += 5; continue; }
            if (isalpha(Byte(s[i])) || s[i] == '_') { while (i < s.size() && (isalnum(Byte(s[i])) || s[i] == '_')) ++i; continue; }
            if (isdigit(Byte(s[i])) || s[i] == '.') {
                char* e;
                const double v = strtod(s.c_str() + i, &e);
                size_t b = i;
                while (b && (s[b - 1] == ' ' || s[b - 1] == '(')) --b;
                to->push_back(b && s[b - 1] == '-' ? -v : v);
                i = std::max<size_t>(e - s.c_str(), i + 1);
                continue;
            }
            ++i;
        }
    }

    void global() {
        if (take(";")) return;
        if (take("precision")) {
            while (!take(";")) ++at_;
            return;
        }
        const size_t start = at_;
        const Qualifiers q = qualifiers();
        if (at_ != start && take(";")) {  // layout(...) in;
            if (!q.primitive.empty()) (q.in ? out_.from : out_.to) = q.primitive;
            if (q.most) out_.most = q.most;
            if (q.times) out_.times = q.times;
            if (q.early) out_.early = true;
            if (q.grouped) std::copy(q.group, q.group + 3, out_.group);
            return;
        }
        const bool corners = out_.stage == Stage::Geometry && q.in;
        auto again = [](const auto& all, const string& n) { return std::any_of(all.begin(), all.end(), [&](auto& x) { return x.name == n; }); };  // another text of this stage has it too
        if (at_ != start && tok().kind == Token::Name && look(tok().s) && (is(";", 1) || is(",", 1))) {  // invariant gl_Position;
            while (!take(";")) ++at_;
            return;
        }
        if (tok().kind == Token::Name && !is("struct") && is("{", 1) && (q.uniform || q.in || q.out || q.buffer)) {
            Block b;
            b.name = name(), b.binding = b.said = q.binding, b.storage = q.buffer, b.tight = q.tight;
            b.members = members(q.row_major);
            if (tok().kind == Token::Name) b.instance = name();
            if (b.name == "gl_PerVertex") {  // it is known
                Type t;
                sizes(&t);
                return want(";");
            }
            if (corners) {
                Type t;
                sizes(&t);
                want(";");
                if (t.dims.size() != 1 || b.instance.empty()) throw Oops{"'" + b.name + "' : what goes into a geometry shader is an array"};
                if (again(out_.in, b.name + "." + b.members[0].name)) return define(b.instance, Type{Base::Struct, 1, 1, structs_[b.name + "_in"], "", false, {out_.corners}}, b.instance + "_");
                Struct s;
                s.name = b.name + "_in", s.members = b.members, s.size = lay_out(s.members);
                t.base = Base::Struct, t.of = structs_[s.name] = int(out_.structs.size()), t.dims = {out_.corners};
                out_.structs.push_back(s);
                const string as = b.instance + "_";
                for (auto& m : b.members) {
                    Variable v;
                    v.name = b.name + "." + m.name, v.type = m.type, v.flat = q.flat, v.before = as, v.after = "." + m.name + "_";
                    out_.in.push_back(v);
                }
                put("static " + declare(t, as) + " = " + zero(t) + ";\n");
                return define(b.instance, t, as);
            }
            if (is("[")) throw Oops{"'" + b.name + "' : arrays of blocks are not supported"};
            want(";");
            if (q.buffer) {
                for (size_t i = 0; i < b.members.size(); ++i) b.members[i].offset = member_at(out_.structs, b.members, i, b.tight, false);
                b.size = member_at(out_.structs, b.members, b.members.size(), b.tight, false);
                const bool known = again(out_.blocks, b.name);
                if (!known) out_.blocks.push_back(b);
                int of = 0;
                while (out_.blocks[of].name != b.name) ++of;
                if (!b.instance.empty()) define(b.instance, Type{}, b.instance, {}, true);
                else for (size_t i = 0; i < b.members.size(); ++i) define(b.members[i].name, b.members[i].type, ""), scopes_.back()[b.members[i].name].of = of, scopes_.back()[b.members[i].name].member = int(i);
                return;
            }
            if (q.uniform) {
                b.size = lay_out(b.members);
                const bool known = again(out_.blocks, b.name);
                if (b.instance.empty()) for (auto& m : b.members) define(m.name, m.type, m.name + "_");
                else define(b.instance, Type{}, b.instance, {}, true);
                if (!known) out_.blocks.push_back(b);
                return;
            }
            // From stage to stage: one variable for each member.
            for (auto& m : b.members) {
                Variable v;
                v.name = b.name + "." + m.name, v.type = m.type, v.flat = q.flat;
                const string as = (b.instance.empty() ? "" : b.instance + "_") + m.name + "_";
                if (b.instance.empty()) define(m.name, m.type, as);
                if (again(q.in ? out_.in : out_.out, v.name)) continue;
                (q.in ? out_.in : out_.out).push_back(v);
                put("static " + declare(m.type, as) + " = " + zero(m.type) + ";\n");
                put("#define " + key(v.name) + " " + as + "\n");
            }
            if (!b.instance.empty()) {
                define(b.instance, Type{}, b.instance, {}, true);
                Block seen = b;
                seen.name.clear();  // only for its members' names
                out_.blocks.push_back(seen);
            }
            return;
        }
        const Type t = type();
        if (tok().kind == Token::Name && is("(", 1)) {
            const string n = name();
            return function(t, n);
        }
        if (!q.in && !q.out && !q.uniform) return declaration(q, t, true);
        if (t.base == Base::Counter) {
            do {
                const string n = name(), block = "gl_Counters" + to_string(std::max(q.binding, 0));
                Member m;
                m.name = n, m.type = t;
                sizes(&m.type);
                int of = 0;
                while (of < int(out_.blocks.size()) && out_.blocks[of].name != block) ++of;
                if (of == int(out_.blocks.size())) {
                    Block b;
                    b.name = block, b.said = std::max(q.binding, 0), b.storage = b.tight = b.counters = true;
                    out_.blocks.push_back(b);
                }
                Block& b = out_.blocks[of];
                m.offset = q.offset >= 0 && b.members.empty() ? q.offset : q.offset >= 0 ? q.offset : b.size;
                b.size = std::max(b.size, m.offset + 4 * (m.type.dims.empty() ? 1 : m.type.dims[0]));
                b.members.push_back(m);
                define(n, m.type, ""), scopes_.back()[n].of = of, scopes_.back()[n].member = int(b.members.size()) - 1;
            } while (take(","));
            return want(";");
        }
        do {
            Variable v;
            v.name = name(), v.type = t, v.location = q.location, v.said = q.location, v.binding = q.binding, v.flat = q.flat, v.centroid = q.centroid, v.noperspective = q.noperspective, v.index = q.index;
            sizes(&v.type);
            if (corners && !v.type.dims.empty()) v.type.dims[0] = out_.corners;
            const string as = v.name + "_";
            if (take("=")) numbers(is("{") ? initial(v.type) : assignment().s, &v.value);
            if (v.name.compare(0, 3, "gl_") == 0) continue;  // gl_ClipDistance with a size
            define(v.name, v.type, as);
            if (v.type.base == Base::Image) v.type.one = q.one, scopes_.back()[v.name].type = v.type;
            auto& all = q.uniform ? v.type.base == Base::Sampler ? out_.samplers : v.type.base == Base::Image ? out_.images : out_.uniforms : q.in ? out_.in : out_.out;
            if (again(all, v.name)) continue;
            if (q.uniform) all.push_back(v);
            else if (corners) {
                if (v.type.dims.empty()) throw Oops{"'" + v.name + "' : what goes into a geometry shader is an array"};
                put("static " + declare(v.type, as) + " = " + zero(v.type) + ";\n");
                v.type.dims.erase(v.type.dims.begin()), v.before = as;
                all.push_back(v);
            } else {
                all.push_back(v);
                put("static " + declare(v.type, as) + " = " + zero(v.type) + ";\n#define " + key(v.name) + " " + as + "\n");
            }
        } while (take(","));
        want(";");
    }

public:
    static string key(string n) {  // how the stage's end finds a variable
        for (char& c : n) if (c == '.') c = '_';
        return "AT_" + n;
    }
};

// resizeCxR(m): a matrix made of any other. What the other does not have is of the identity.
string resizes() {
    string s;
    for (int n = 0; n < 81; ++n) {
        const int c = n / 27 + 2, r = n / 9 % 3 + 2, had_c = n / 3 % 3 + 2, had_r = n % 3 + 2;
        const string to = "float" + to_string(c) + "x" + to_string(r);
        string parts;
        for (int i = 0; i < c; ++i)
            for (int k = 0; k < r; ++k)
                parts += string(parts.empty() ? "" : ", ") + (i < had_c && k < had_r ? "m._m" + to_string(i) + to_string(k) : i == k ? "1" : "0");
        s += to + " resize" + to_string(c) + "x" + to_string(r) + "(float" + to_string(had_c) + "x" + to_string(had_r) + " m) { return " + to + "(" + parts + "); }\n";
    }
    return s;
}

const char kHelpers[] = R"(#pragma pack_matrix(row_major)
#pragma warning(disable : 3078 3206 3556 3557 3571 4000 4008)
#ifdef NO_DERIVATIVES
#define ddx(v) ((v) * 0)
#define ddy ddx
#define ddx_fine ddx
#define ddy_fine ddx
#define ddx_coarse ddx
#define ddy_coarse ddx
#define fwidth ddx
#endif
#ifdef NO_GRADIENTS
#define SAMPLE(t, s, p) t.SampleLevel(s, p, 0)
#define SAMPLE_AT(t, s, p, o) t.SampleLevel(s, p, 0, o)
#else
#define SAMPLE(t, s, p) t.Sample(s, p)
#define SAMPLE_AT(t, s, p, o) t.Sample(s, p, o)
#endif
float gl_mod(float x, float y) { return x - y * floor(x / y); }
float2 gl_mod(float2 x, float2 y) { return x - y * floor(x / y); }
float3 gl_mod(float3 x, float3 y) { return x - y * floor(x / y); }
float4 gl_mod(float4 x, float4 y) { return x - y * floor(x / y); }
#define EACH(T) T gl_asinh(T x) { return log(x + sqrt(x * x + 1)); } T gl_acosh(T x) { return log(x + sqrt(x * x - 1)); } T gl_atanh(T x) { return 0.5 * log((1 + x) / (1 - x)); }
EACH(float) EACH(float2) EACH(float3) EACH(float4)
float2x2 gl_inverse(float2x2 m) { return float2x2(m._m11, -m._m01, -m._m10, m._m00) / determinant(m); }
float3x3 gl_inverse(float3x3 m) {
    float3 a = cross(m[1], m[2]), b = cross(m[2], m[0]), c = cross(m[0], m[1]);
    return transpose(float3x3(a, b, c)) / dot(m[0], a);
}
float4x4 gl_inverse(float4x4 m) {
    float s0 = m._m00 * m._m11 - m._m10 * m._m01, s1 = m._m00 * m._m12 - m._m10 * m._m02, s2 = m._m00 * m._m13 - m._m10 * m._m03;
    float s3 = m._m01 * m._m12 - m._m11 * m._m02, s4 = m._m01 * m._m13 - m._m11 * m._m03, s5 = m._m02 * m._m13 - m._m12 * m._m03;
    float c5 = m._m22 * m._m33 - m._m32 * m._m23, c4 = m._m21 * m._m33 - m._m31 * m._m23, c3 = m._m21 * m._m32 - m._m31 * m._m22;
    float c2 = m._m20 * m._m33 - m._m30 * m._m23, c1 = m._m20 * m._m32 - m._m30 * m._m22, c0 = m._m20 * m._m31 - m._m30 * m._m21;
    float4x4 r = {m._m11 * c5 - m._m12 * c4 + m._m13 * c3, -m._m01 * c5 + m._m02 * c4 - m._m03 * c3, m._m31 * s5 - m._m32 * s4 + m._m33 * s3, -m._m21 * s5 + m._m22 * s4 - m._m23 * s3,
                  -m._m10 * c5 + m._m12 * c2 - m._m13 * c1, m._m00 * c5 - m._m02 * c2 + m._m03 * c1, -m._m30 * s5 + m._m32 * s2 - m._m33 * s1, m._m20 * s5 - m._m22 * s2 + m._m23 * s1,
                  m._m10 * c4 - m._m11 * c2 + m._m13 * c0, -m._m00 * c4 + m._m01 * c2 - m._m03 * c0, m._m30 * s4 - m._m31 * s2 + m._m33 * s0, -m._m20 * s4 + m._m21 * s2 - m._m23 * s0,
                  -m._m10 * c3 + m._m11 * c1 - m._m12 * c0, m._m00 * c3 - m._m01 * c1 + m._m02 * c0, -m._m30 * s3 + m._m31 * s1 - m._m32 * s0, m._m20 * s3 - m._m21 * s1 + m._m22 * s0};
    return r / (s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0);
}
#define PUTS(T) \
T put(inout T##2 v, int i, T x) { v = int2(0, 1) == i ? x.xx : v; return x; } \
T put(inout T##3 v, int i, T x) { v = int3(0, 1, 2) == i ? x.xxx : v; return x; } \
T put(inout T##4 v, int i, T x) { v = int4(0, 1, 2, 3) == i ? x.xxxx : v; return x; }
PUTS(float) PUTS(int) PUTS(uint) PUTS(bool)
#define PUTM(R) \
float##R put(inout float2x##R m, int i, float##R x) { if (i == 0) m[0] = x; else m[1] = x; return x; } \
float##R put(inout float3x##R m, int i, float##R x) { if (i == 0) m[0] = x; else if (i == 1) m[1] = x; else m[2] = x; return x; } \
float##R put(inout float4x##R m, int i, float##R x) { if (i == 0) m[0] = x; else if (i == 1) m[1] = x; else if (i == 2) m[2] = x; else m[3] = x; return x; }
PUTM(2) PUTM(3) PUTM(4)
#define SIZES(T) \
int size1D(Texture1D<T> t, int l) { uint w, n; t.GetDimensions(l, w, n); return w; } \
int2 size2D(Texture2D<T> t, int l) { uint w, h, n; t.GetDimensions(l, w, h, n); return int2(w, h); } \
int2 size2D(Texture2D<T> t) { return size2D(t, 0); } \
int2 sizeCube(TextureCube<T> t, int l) { uint w, h, n; t.GetDimensions(l, w, h, n); return int2(w, h); } \
int3 size3D(Texture3D<T> t, int l) { uint w, h, d, n; t.GetDimensions(l, w, h, d, n); return int3(w, h, d); } \
int3 size2DArray(Texture2DArray<T> t, int l) { uint w, h, d, n; t.GetDimensions(l, w, h, d, n); return int3(w, h, d); } \
int2 size1DArray(Texture1DArray<T> t, int l) { uint w, d, n; t.GetDimensions(l, w, d, n); return int2(w, d); } \
int3 sizeCubeArray(TextureCubeArray<T> t, int l) { uint w, h, d, n; t.GetDimensions(l, w, h, d, n); return int3(w, h, d); } \
int2 size2DMS(Texture2DMS<T> t) { uint w, h, n; t.GetDimensions(w, h, n); return int2(w, h); } \
int3 size2DMSArray(Texture2DMSArray<T> t) { uint w, h, d, n; t.GetDimensions(w, h, d, n); return int3(w, h, d); } \
T nearest(Texture1D<T> t, float p, float l, int o) { int s = size1D(t, l); return t.Load(int2(clamp(int(floor(p * s)) + o, 0, s - 1), l)); } \
T nearest(Texture2D<T> t, float2 p, float l, int2 o) { int2 s = size2D(t, l); return t.Load(int3(clamp(int2(floor(p * s)) + o, 0, s - 1), l)); } \
T nearest(Texture3D<T> t, float3 p, float l, int3 o) { int3 s = size3D(t, l); return t.Load(int4(clamp(int3(floor(p * s)) + o, 0, s - 1), l)); } \
T nearest(Texture1DArray<T> t, float2 p, float l, int o) { int2 s = size1DArray(t, l); return t.Load(int3(clamp(int2(floor(p.x * s.x) + o, floor(p.y + 0.5)), 0, s - 1), l)); } \
T nearest(Texture2DArray<T> t, float3 p, float l, int2 o) { int3 s = size2DArray(t, l); return t.Load(int4(clamp(int3(floor(p.xy * s.xy) + o, floor(p.z + 0.5)), 0, s - 1), l)); } \
int sizeBuffer(Buffer<T> t) { uint w; t.GetDimensions(w); return w; }
SIZES(float4) SIZES(int4) SIZES(uint4)
cbuffer Driver : register(b13) {
    int first_vertex; float drawn_size; float2 window_size; float4 clip_on[2];
    int base_instance, draw_number, indirect_at; float turned_y; uint3 groups; uint groups_fill; float2 depth_from; float2 depth_fill;
    uint4 swizzles[16];
};
#ifdef SWIZZLED
#define PICKS(T, U) U pick_part(T v, uint s) { return s < 4 ? v[s] : (U)(s - 4); } T pick_parts(T v, uint4 s) { return T(pick_part(v, s.x), pick_part(v, s.y), pick_part(v, s.z), pick_part(v, s.w)); }
PICKS(float4, float) PICKS(int4, int) PICKS(uint4, uint)
#define SWIZZLE(n, v) pick_parts(v, swizzles[n])
#else
#define SWIZZLE(n, v) v
#endif
)";

// Of GLSL 4: bits, and numbers packed into others.
const char kLater[] = R"(
#define BITS(T, U) T gl_bitfieldExtract(T v, int at, int n) { return n == 0 ? (T)0 : (v << (32 - n - at)) >> (32 - n); } \
T gl_bitfieldInsert(T v, T w, int at, int n) { const uint m = n >= 32 ? ~0u : (1u << n) - 1; return n == 0 ? v : (T)(((U)v & ~(m << at)) | (((U)w & m) << at)); }
BITS(int, uint) BITS(int2, uint2) BITS(int3, uint3) BITS(int4, uint4) BITS(uint, uint) BITS(uint2, uint2) BITS(uint3, uint3) BITS(uint4, uint4)
uint gl_packHalf2x16(float2 v) { const uint2 h = f32tof16(v); return h.x | h.y << 16; }
float2 gl_unpackHalf2x16(uint v) { return f16tof32(uint2(v & 0xFFFF, v >> 16)); }
uint gl_packUnorm2x16(float2 v) { const uint2 h = uint2(round(saturate(v) * 65535)); return h.x | h.y << 16; }
float2 gl_unpackUnorm2x16(uint v) { return float2(v & 0xFFFF, v >> 16) / 65535; }
uint gl_packSnorm2x16(float2 v) { const int2 h = int2(round(clamp(v, -1, 1) * 32767)); return (h.x & 0xFFFF) | h.y << 16; }
float2 gl_unpackSnorm2x16(uint v) { return clamp(float2(int2(v << 16, v) >> 16) / 32767, -1, 1); }
uint gl_packUnorm4x8(float4 v) { const uint4 h = uint4(round(saturate(v) * 255)); return h.x | h.y << 8 | h.z << 16 | h.w << 24; }
float4 gl_unpackUnorm4x8(uint v) { return float4(uint4(v, v >> 8, v >> 16, v >> 24) & 255) / 255; }
uint gl_packSnorm4x8(float4 v) { const int4 h = int4(round(clamp(v, -1, 1) * 127)) & 255; return h.x | h.y << 8 | h.z << 16 | h.w << 24; }
float4 gl_unpackSnorm4x8(uint v) { return clamp(float4(int4(v << 24, v << 16, v << 8, v) >> 24) / 127, -1, 1); }
#define CARRY(T) T gl_uaddCarry(T a, T b, out T c) { const T s = a + b; c = (T)(s < a); return s; } T gl_usubBorrow(T a, T b, out T c) { c = (T)(a < b); return a - b; }
CARRY(uint) CARRY(uint2) CARRY(uint3) CARRY(uint4)
void gl_umulExtended(uint a, uint b, out uint high, out uint low) {
    const uint a0 = a & 0xFFFF, a1 = a >> 16, b0 = b & 0xFFFF, b1 = b >> 16, m = a1 * b0 + (a0 * b0 >> 16), n = a0 * b1 + (m & 0xFFFF);
    high = a1 * b1 + (m >> 16) + (n >> 16), low = a * b;
}
void gl_imulExtended(int a, int b, out int high, out int low) {
    uint h, l;
    gl_umulExtended(uint(a), uint(b), h, l);
    high = int(h) - (a < 0 ? b : 0) - (b < 0 ? a : 0), low = int(l);
}
#define PARTS(T, I) T gl_frexp(T v, out I e) { T x; const T m = frexp(v, x); e = I(x); return m; }
PARTS(float, int) PARTS(float2, int2) PARTS(float3, int3) PARTS(float4, int4)
#define LEVELS(T) int levels_of(Texture2D<T> t) { uint w, h, n; t.GetDimensions(0, w, h, n); return n; } int levels_of(Texture2DArray<T> t) { uint w, h, d, n; t.GetDimensions(0, w, h, d, n); return n; } \
int levels_of(Texture3D<T> t) { uint w, h, d, n; t.GetDimensions(0, w, h, d, n); return n; } int levels_of(TextureCube<T> t) { uint w, h, n; t.GetDimensions(0, w, h, n); return n; } \
int levels_of(TextureCubeArray<T> t) { uint w, h, d, n; t.GetDimensions(0, w, h, d, n); return n; } int levels_of(Texture1D<T> t) { uint w, n; t.GetDimensions(0, w, n); return n; }
LEVELS(float4) LEVELS(int4) LEVELS(uint4)
)";

// Loads and stores of plain values in storage blocks, for buffers that are only read and those that are written.
string storage_helpers() {
    static const string made = [] {
        string s;
        for (const char* b : {"ByteAddressBuffer", "RWByteAddressBuffer"}) {
            const string head = string("(") + b + " b, uint at";
            s += "uint bytes_of(" + string(b) + " b) { uint n; b.GetDimensions(n); return n; }\n";
            for (int n = 1; n <= 4; ++n) {
                const string k = n > 1 ? to_string(n) : "", load = "b.Load" + k + "(at)";
                s += "uint" + k + " load_uint" + k + head + ") { return " + load + "; }\nint" + k + " load_int" + k + head + ") { return asint(" + load + "); }\nfloat" + k + " load_float" + k + head +
                     ") { return asfloat(" + load + "); }\nbool" + k + " load_bool" + k + head + ") { return " + load + " != 0; }\n";
            }
            for (int c = 2; c <= 4; ++c)
                for (int r = 2; r <= 4; ++r) {
                    const string t = "float" + to_string(c) + "x" + to_string(r);
                    string v;
                    for (int i = 0; i < c; ++i) v += string(i ? ", " : "") + "load_float" + to_string(r) + "(b, at + " + to_string(i) + "u * by)";
                    s += t + " load_" + t + head + ", uint by) { return " + t + "(" + v + "); }\n";
                }
            for (int c = 2; c <= 4; ++c)
                for (int r = 2; r <= 4; ++r) {
                    const string t = "float" + to_string(c) + "x" + to_string(r);
                    s += t + " load_" + t + "_r" + head + ", uint by) { return transpose(load_float" + to_string(r) + "x" + to_string(c) + "(b, at, by)); }\n";
                }
        }
        const string head = "(RWByteAddressBuffer b, uint at";
        for (int n = 1; n <= 4; ++n) {
            const string k = n > 1 ? to_string(n) : "";
            for (const char* t : {"uint", "int", "float"}) s += t + k + " store_" + t + k + head + ", " + t + k + " v) { CHOSEN b.Store" + k + "(at, asuint(v)); return v; }\n";
            s += "bool" + k + " store_bool" + k + head + ", bool" + k + " v) { CHOSEN b.Store" + k + "(at, (uint" + k + ")v); return v; }\n";
        }
        for (int c = 2; c <= 4; ++c)
            for (int r = 2; r <= 4; ++r) {
                const string t = "float" + to_string(c) + "x" + to_string(r);
                s += t + " store_" + t + head + ", uint by, " + t + " v) { ";
                for (int i = 0; i < c; ++i) s += "store_float" + to_string(r) + "(b, at + " + to_string(i) + "u * by, v[" + to_string(i) + "]); ";
                s += "return v; }\n";
            }
        for (int c = 2; c <= 4; ++c)
            for (int r = 2; r <= 4; ++r) {
                const string t = "float" + to_string(c) + "x" + to_string(r);
                s += t + " store_" + t + "_r" + head + ", uint by, " + t + " v) { store_float" + to_string(r) + "x" + to_string(c) + "(b, at, by, transpose(v)); return v; }\n";
            }
        for (const char* t : {"uint", "int"}) {
            for (const char* f : {"Add", "Min", "Max", "And", "Or", "Xor", "Exchange"})
                s += string(t) + " atomic_" + f + "_" + t + head + ", " + t + " v) { " + t + " o; b.Interlocked" + f + "(at, v, o); return o; }\n";
            s += string(t) + " atomic_CompareExchange_" + t + head + ", " + t + " c, " + t + " v) { " + t + " o; b.InterlockedCompareExchange(at, c, v, o); return o; }\n";
        }
        return s;
    }();
    return made;
}
// The same for the structures that are asked for.
string structure_helpers(const Shader& s) {
    string all;
    std::set<string> have;
    std::function<void(int, bool)> add = [&](int of, bool tight) {
        const Struct& x = s.structs[of];
        const string tail = tight ? "_t" : "_w", n = x.name + tail, t = x.name + "_";
        if (!have.insert(n).second) return;
        for (const Member& m : x.members) if (m.type.base == Base::Struct) add(m.type.of, tight);
        string load, store;
        for (size_t i = 0; i < x.members.size(); ++i) {
            const Member& m = x.members[i];
            string at = "at + " + to_string(member_at(s.structs, x.members, i, tight, false)) + "u", index, open;
            Type one = m.type;
            for (int k = 0; !one.dims.empty(); ++k) {
                const string v = "i" + to_string(k);
                open += "for (uint " + v + " = 0; " + v + " < " + to_string(one.dims[0]) + "; ++" + v + ") ";
                at += " + " + v + " * " + to_string(stride_of(s.structs, one, tight, m.row_major)) + "u", index += "[" + v + "]";
                one.dims.erase(one.dims.begin());
            }
            const string by = one.cols > 1 ? ", " + to_string(column(one, tight, m.row_major)) + "u" : "";
            const string f = (one.base == Base::Struct ? s.structs[one.of].name + tail : plain(s.structs, one)) + (one.cols > 1 && m.row_major ? "_r" : "");
            load += "    " + open + "r." + m.name + "_" + index + " = load_" + f + "(b, " + at + by + ");\n";
            store += "    " + open + "store_" + f + "(b, " + at + by + ", v." + m.name + "_" + index + ");\n";
        }
        for (const char* b : {"ByteAddressBuffer", "RWByteAddressBuffer"}) all += t + " load_" + n + "(" + b + " b, uint at) {\n    " + t + " r = (" + t + ")0;\n" + load + "    return r;\n}\n";
        all += t + " store_" + n + "(RWByteAddressBuffer b, uint at, " + t + " v) {\n" + store + "    return v;\n}\n";
    };
    for (auto& [n, yes] : s.loads)
        for (size_t i = 0; i < s.structs.size(); ++i)
            if (n == s.structs[i].name + "_t" || n == s.structs[i].name + "_w") add(int(i), n.back() == 't');
    return all;
}
string image_helpers(const vector<Variable>& images) {
    string all;
    std::set<string> have;
    for (const Variable& v : images) {
        const string k = kind_of_image(v.type), b = word(image_base(v.type)), four = b + "4";
        const int n = k == "1D" || k == "Buffer" ? 1 : k == "2D" || k == "1DArray" ? 2 : 3;
        const string p = n > 1 ? "int" + to_string(n) : "int";
        for (const bool written : {false, true})
            for (const bool one : {false, true}) {
                Type t = v.type;
                t.one = one;
                const string type = image_type(t, written);
                if (!have.insert(type).second) continue;
                const string value = !written && k != "Buffer" ? "t.Load(int" + to_string(n + 1) + "(p, 0))" : "t[p]";
                if (!written || one) all += four + " load_image(" + type + " t, " + p + " p) { return " + (written && one ? four + "(" + value + ", 0, 0, 1)" : value) + "; }\n";
                else all += "#ifndef NO_WIDE_LOADS\n" + four + " load_image(" + type + " t, " + p + " p) { return " + value + "; }\n#endif\n";
                const string sizes = k == "Buffer" ? "uint w; t.GetDimensions(w); return w;" : k == "1D" ? written ? "uint w; t.GetDimensions(w); return w;" : "uint w, l; t.GetDimensions(0, w, l); return w;"
                    : n == 2 ? written ? "uint w, h; t.GetDimensions(w, h); return int2(w, h);" : "uint w, h, l; t.GetDimensions(0, w, h, l); return int2(w, h);"
                    : written ? "uint w, h, d; t.GetDimensions(w, h, d); return int3(w, h, d);" : "uint w, h, d, l; t.GetDimensions(0, w, h, d, l); return int3(w, h, d);";
                all += p + " image_size(" + type + " t) { " + sizes + " }\n";
                if (!written) continue;
                all += "void store_image(" + type + " t, " + p + " p, " + four + " v) { CHOSEN t[p] = v" + (one ? ".x" : "") + "; }\n";
                if (!one || b == "float") continue;
                static const char* const names[][2] = {{"add", "Add"}, {"min", "Min"}, {"max", "Max"}, {"and", "And"}, {"or", "Or"}, {"xor", "Xor"}, {"exchange", "Exchange"}};
                for (auto& f : names) all += b + " image_" + f[0] + "(" + type + " t, " + p + " p, " + b + " v) { " + b + " o; Interlocked" + f[1] + "(t[p], v, o); return o; }\n";
                all += b + " image_swap(" + type + " t, " + p + " p, " + b + " c, " + b + " v) { " + b + " o; InterlockedCompareExchange(t[p], c, v, o); return o; }\n";
            }
    }
    return all;
}

struct Old { const char* name; int rows, cols, dim; };
const Old kOldUniforms[] = {
    {"gl_ModelViewMatrix", 4, 4, 0}, {"gl_ProjectionMatrix", 4, 4, 0}, {"gl_ModelViewProjectionMatrix", 4, 4, 0}, {"gl_ModelViewMatrixInverse", 4, 4, 0},
    {"gl_ProjectionMatrixInverse", 4, 4, 0}, {"gl_ModelViewProjectionMatrixInverse", 4, 4, 0}, {"gl_ModelViewMatrixTranspose", 4, 4, 0}, {"gl_ProjectionMatrixTranspose", 4, 4, 0},
    {"gl_ModelViewProjectionMatrixTranspose", 4, 4, 0}, {"gl_ModelViewMatrixInverseTranspose", 4, 4, 0}, {"gl_NormalMatrix", 3, 3, 0}, {"gl_TextureMatrix", 4, 4, 8}};
// Attributes before OpenGL 3 have these places, which are also theirs in NVIDIA's old scheme, so that glVertex is attribute 0.
struct OldIn { const char* name; int rows, place; };
const OldIn kOldIn[] = {{"gl_Vertex", 4, 0}, {"gl_Normal", 3, 2}, {"gl_Color", 4, 3}, {"gl_SecondaryColor", 4, 4}, {"gl_FogCoord", 1, 5},
                        {"gl_MultiTexCoord0", 4, 8}, {"gl_MultiTexCoord1", 4, 9}, {"gl_MultiTexCoord2", 4, 10}, {"gl_MultiTexCoord3", 4, 11},
                        {"gl_MultiTexCoord4", 4, 12}, {"gl_MultiTexCoord5", 4, 13}, {"gl_MultiTexCoord6", 4, 14}, {"gl_MultiTexCoord7", 4, 15}};
struct OldBetween { const char *out, *in; int rows, dim; };
const OldBetween kOldBetween[] = {{"gl_FrontColor", "gl_Color", 4, 0}, {"gl_FrontSecondaryColor", "gl_SecondaryColor", 4, 0}, {"gl_TexCoord", "gl_TexCoord", 4, 8}, {"gl_FogFragCoord", "gl_FogFragCoord", 1, 0}};

string register_place(int offset) {
    static const char* const part[] = {"", ".y", ".z", ".w"};
    return "packoffset(c" + to_string(offset / 16) + part[offset % 16 / 4] + ")";
}

}  // namespace

int std140(const vector<Struct>& structs, const Type& t, int* align) {
    if (!t.dims.empty()) {
        Type one = t;
        one.dims.clear();
        int count = 1;
        for (int d : t.dims) count *= d;
        const int size = (std140(structs, one, align) + 15) / 16 * 16;
        *align = 16;
        return size * count;
    }
    if (t.base == Base::Struct) return *align = 16, structs[t.of].size;
    if (t.cols > 1) return *align = 16, t.cols * 16;
    *align = t.rows == 1 ? 4 : t.rows == 2 ? 8 : 16;
    return t.rows * 4;
}

Shader translate(Stage stage, int version, const string& text) { return Parser(stage, version, text).run(); }

static Linked link_all(const Shader& v, const Shader* g, const Shader& f, const Shader* compute, const Wishes& wishes, bool no_gradients) {
    Linked l;
    auto fail = [&](const string& s) { l.error = s + "\n"; return l; };
    if (!v.error.empty() || !f.error.empty() || (g && !g->error.empty()) || (compute && !compute->error.empty())) return fail("ERROR: a shader has not been compiled");
    const vector<const Shader*> stages = compute ? vector<const Shader*>{compute} : g ? vector<const Shader*>{&v, g, &f} : vector<const Shader*>{&v, &f};
    auto uses = [](const Shader& s, const char* n) { return s.uses.count(n) != 0; };

    std::function<void(const Shader&, const string&, Type, int, bool, int)> leaves = [&](const Shader& s, const string& name, Type t, int offset, bool row_major, int block) {
        int align;
        Type one = t;
        one.dims.clear();
        const int size = std140(s.structs, one, &align), stride = (size + 15) / 16 * 16;
        if (t.base == Base::Struct || t.dims.size() > 1) {
            const int n = t.dims.empty() ? 1 : t.dims[0];
            Type inner = t;
            int step = stride;
            if (!t.dims.empty()) {
                inner.dims.erase(inner.dims.begin());
                for (int d : inner.dims) step *= d;
            }
            for (int i = 0; i < n; ++i) {
                const string at = name + (t.dims.empty() ? "" : "[" + to_string(i) + "]");
                if (!t.dims.empty()) leaves(s, at, inner, offset + i * step, row_major, block);
                else for (const Member& m : s.structs[t.of].members) leaves(s, at + "." + m.name, m.type, offset + m.offset, m.row_major, block);
            }
            return;
        }
        Leaf f;
        f.name = name, f.type = one, f.array = !t.dims.empty(), f.count = f.array ? t.dims[0] : 1, f.offset = offset, f.stride = stride, f.row_major = row_major, f.block = block;
        l.leaves.push_back(f);
    };

    // Uniforms: one buffer for all.
    std::map<string, int> known;
    int at = 0;
    auto uniform = [&](const Shader& s, const Variable& u) {
        if (auto i = known.find(u.name); i != known.end()) {
            const Type &a = l.uniforms[i->second].type, &b = u.type;
            return a.base == b.base && a.rows == b.rows && a.cols == b.cols && a.dims == b.dims;
        }
        int align;
        Place p;
        p.name = u.name, p.type = u.type, p.value = u.value;
        p.size = std140(s.structs, u.type, &align);
        p.offset = at = (at + align - 1) / align * align;
        at += p.size;
        known[u.name] = int(l.uniforms.size());
        l.uniforms.push_back(p);
        const size_t first = l.leaves.size();
        leaves(s, u.name, u.type, p.offset, false, -1);
        int place = u.said;
        for (size_t i = first; place >= 0 && i < l.leaves.size(); ++i) l.leaves[i].said = place, place += l.leaves[i].count;
        return true;
    };
    for (const Shader* s : stages) {
        for (const Variable& u : s->uniforms)
            if (!uniform(*s, u)) return fail("ERROR: '" + u.name + "' has different types in the shaders");
        for (const Old& o : kOldUniforms)
            if (uses(*s, o.name)) {
                Variable u;
                u.name = o.name, u.type = number(Base::Float, o.rows, o.cols);
                if (o.dim) u.type.dims = {o.dim};
                uniform(*s, u);
            }
    }
    l.uniform_bytes = (at + 15) / 16 * 16;

    // Pictures and blocks.
    std::map<string, int> samplers, blocks;
    int next = 0;
    for (const Shader* s : stages) {
        for (const Variable& u : s->samplers)
            if (!samplers.count(u.name)) {
                Variable x = u;
                x.location = samplers[u.name] = next;
                next += u.type.dims.empty() ? 1 : u.type.dims[0];
                l.samplers.push_back(x);
            }
        for (const Block& b : s->blocks)
            if (b.storage) {
                auto i = std::find_if(l.buffers.begin(), l.buffers.end(), [&](const Block& x) { return x.name == b.name; });
                if (i == l.buffers.end()) i = l.buffers.insert(l.buffers.end(), b);
                i->written = i->written || s->writes.count(b.name);
            } else if (!b.name.empty() && !blocks.count(b.name)) {
                Block x = b;
                x.binding = int(l.blocks.size()) + 1;
                blocks[b.name] = x.binding;
                l.blocks.push_back(x);
                for (const Member& m : b.members)
                    leaves(*s, (b.instance.empty() ? "" : b.name + ".") + m.name, m.type, m.offset, m.row_major, x.binding - 1);
            }
    }
    if (next > 16) return fail("ERROR: more than 16 samplers");
    if (blocks.size() > 12) return fail("ERROR: more than 12 uniform blocks");
    for (const Shader* s : stages)
        for (const Variable& i : s->images) {
            auto k = std::find_if(l.images.begin(), l.images.end(), [&](const Variable& x) { return x.name == i.name; });
            if (k == l.images.end()) k = l.images.insert(l.images.end(), i), k->flat = false;
            k->flat = k->flat || s->writes.count(i.name);
        }
    if (!compute) {  // what is written comes after the pictures that are drawn on
        l.first_written = 1;
        for (const Variable& o : f.out) {
            int at = o.location;
            if (auto w = wishes.outputs.find(o.name); at < 0 && w != wishes.outputs.end()) at = w->second & 255;
            l.first_written = std::max(l.first_written, (at < 0 ? int(f.out.size()) - 1 : at) + (o.type.dims.empty() ? 1 : o.type.dims[0]));
        }
        if (uses(f, "gl_FragData")) l.first_written = 8;
    }
    {
        int read = kBuffersAt, looked = kImagesAt;
        for (Block& b : l.buffers) b.binding = b.written ? l.first_written + l.written++ : read++;
        for (Variable& i : l.images) {
            const int n = i.type.dims.empty() ? 1 : i.type.dims[0];
            (i.location = i.flat ? l.first_written + l.written : looked), (i.flat ? l.written : looked) += n;
        }
        if (read > kImagesAt || looked >= kIndirectAt || l.first_written + l.written > 64) return fail("ERROR: too many storage blocks and images");
    }
    const bool later = std::any_of(stages.begin(), stages.end(), [](const Shader* s) { return s->version >= 400 || !s->images.empty() || std::any_of(s->blocks.begin(), s->blocks.end(), [](const Block& b) { return b.storage; }); });

    auto beginning = [&](const Shader& s) {
        string t = string(no_gradients ? "#define NO_GRADIENTS\n" : "") + kHelpers;
        // For who lets all of a group write to the same place, which Direct3D does not take without a condition.
        t += "#ifdef ANY_WRITER\nstatic bool gl_chosen = true;\n#define CHOSEN if (gl_chosen)\n#else\n#define CHOSEN\n#endif\n";
        if (s.body.find("resize") != string::npos) t += resizes();
        std::set<string> left_out;  // too large for Direct3D: whoever declares such a one for storage buffers does not use it here
        for (const Struct& x : s.structs) {
            if (std::any_of(x.members.begin(), x.members.end(), [&](const Member& m) {
                    double n = 1;
                    for (int d : m.type.dims) n *= d;
                    return n > 65536 || (m.type.base == Base::Struct && left_out.count(s.structs[m.type.of].name));
                })) {
                left_out.insert(x.name);
                continue;
            }
            t += "struct " + x.name + "_ {\n" + fields(s.structs, x.members, x.size) + "};\n";
            string a, b;
            for (const Member& m : x.members) {
                a += (a.empty() ? "" : ", ") + plain(s.structs, m.type) + " " + m.name + "_" + brackets(m.type);
                b += "    r." + m.name + "_ = " + m.name + "_;\n";
            }
            t += x.name + "_ make_" + x.name + "(" + a + ") {\n    " + x.name + "_ r = (" + x.name + "_)0;\n" + b + "    return r;\n}\n";
        }
        for (auto& [n, text] : s.helpers) t += text;
        if (later) t += kLater;
        if (later) t += "SamplerState gl_plain : register(s15);\n";
        bool storage = false;
        for (const Block& b : s.blocks) {
            if (!b.storage) continue;
            if (!storage) t += storage_helpers() + structure_helpers(s), storage = true;
            for (const Block& x : l.buffers)
                if (x.name == b.name) t += string(x.written ? "RWByteAddressBuffer " : "ByteAddressBuffer ") + b.name + "_buffer : register(" + (x.written ? "u" : "t") + to_string(x.binding) + ");\n";
        }
        if (!s.images.empty()) t += image_helpers(s.images);
        for (const Variable& i : s.images)
            for (const Variable& x : l.images)
                if (x.name == i.name) t += image_type(i.type, x.flat) + " " + i.name + "_" + brackets(i.type) + " : register(" + (x.flat ? "u" : "t") + to_string(x.location) + ");\n";
        string u;
        auto one = [&](const string& n, const Type& type, const string& as) {
            u += "    " + plain(s.structs, type) + " " + as + brackets(type) + " : " + register_place(l.uniforms[known[n]].offset) + ";\n";
        };
        for (const Variable& x : s.uniforms) one(x.name, x.type, x.name + "_");
        for (const Old& o : kOldUniforms)
            if (uses(s, o.name)) one(o.name, l.uniforms[known[o.name]].type, o.name);
        if (!u.empty()) t += "cbuffer Uniforms : register(b0) {\n" + u + "};\n";
        for (const Block& b : s.blocks) {
            if (b.name.empty() || b.storage) continue;
            t += "cbuffer " + b.name + "_block : register(b" + to_string(blocks[b.name]) + ") {\n";
            for (const Member& m : b.members)
                t += string("    ") + (m.row_major ? "column_major " : "") + plain(s.structs, m.type) + " " + (b.instance.empty() ? "" : b.instance + "_") + m.name + "_" + brackets(m.type) + " : " +
                     register_place(m.offset) + ";\n";
            t += "};\n";
        }
        for (const Variable& x : s.samplers) {
            const string n = to_string(samplers[x.name]);
            t += texture_type(x.type) + " " + x.name + "_" + brackets(x.type) + " : register(t" + n + ");\n";
            t += (shadow(x.type) ? "SamplerComparisonState " : "SamplerState ") + x.name + "_s" + brackets(x.type) + " : register(s" + n + ");\n";
            string each = n;
            for (int k = 1; !x.type.dims.empty() && k < x.type.dims[0]; ++k) each += ", " + to_string(samplers[x.name] + k);
            t += "static const int " + x.name + "_w" + brackets(x.type) + " = " + (x.type.dims.empty() ? each : "{" + each + "}") + ";\n";
        }
        return t;
    };
    auto global = [](string& t, const char* type, const char* name, int dim = 0) {
        t += string("static ") + type + " " + name + (dim ? "[" + to_string(dim) + "]" : "") + " = (" + type + (dim ? "[" + to_string(dim) + "]" : "") + ")0;\n";
    };
    static const char* const floats[] = {"", "float", "float2", "float3", "float4"};

    if (compute) {
        std::copy(compute->group, compute->group + 3, l.group);
        const string x = to_string(l.group[0]), y = to_string(l.group[1]), z = to_string(l.group[2]);
        string t = beginning(*compute);
        for (const char* n : {"gl_NumWorkGroups", "gl_WorkGroupID", "gl_LocalInvocationID", "gl_GlobalInvocationID"}) global(t, "uint3", n);
        global(t, "uint", "gl_LocalInvocationIndex");
        t += "static const uint3 gl_WorkGroupSize = uint3(" + x + ", " + y + ", " + z + ");\n";
        // The GPU's side takes three of these for one that waits (gpu/dxbc.cpp).
        t += "#ifdef OWN_BARRIER\nvoid all_here() { GroupMemoryBarrier(); GroupMemoryBarrier(); GroupMemoryBarrier(); }\n#define GroupMemoryBarrierWithGroupSync all_here\n#endif\n";
        const bool asks = uses(*compute, "gl_NumWorkGroups");
        if (asks) t += "ByteAddressBuffer indirect : register(t" + to_string(kIndirectAt) + ");\n";
        l.compute = t + compute->body + "[numthreads(" + x + ", " + y + ", " + z + ")]\nvoid main(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint3 all : SV_DispatchThreadID, uint number : SV_GroupIndex) {\n" +
                    "    // Where a group is one wide its number does for both, and is the same for all of the group, as barriers want it.\n    gl_WorkGroupID = group, gl_LocalInvocationID = local, gl_GlobalInvocationID = uint3(" + (l.group[0] == 1 ? "group.x" : "all.x") + (l.group[1] == 1 ? ", group.y" : ", all.y") + (l.group[2] == 1 ? ", group.z" : ", all.z") + "), gl_LocalInvocationIndex = number;\n" +
                    (asks ? "    const uint3 said = indirect.Load3(max(indirect_at, 0));\n    gl_NumWorkGroups = indirect_at < 0 ? groups : said;\n" : "") +
             "#ifdef ANY_WRITER\n    gl_chosen = all.x != 0xFFFFFFFFu - groups_fill;\n#endif\n    main_();\n}\n";
        return l;
    }

    // What goes from one stage to the next: in one order in both, with the position before all.
    struct Between { string declared, from, to; };  // to: @ is the number of the corner
    auto semantic = [](char kind, size_t n) { return string(1, kind) + char('A' + n / 26) + char('A' + n % 26) + "_"; };
    string wrong;
    auto connect = [&](const Shader& a, const Shader& b) {
        vector<Between> all;
        for (const Variable& i : b.in) {
            const Variable* o = nullptr;
            for (const Variable& x : a.out) if (x.name == i.name || (i.location >= 0 && x.location == i.location)) o = &x;
            if (!o) continue;  // it reads as zero
            if (o->type.base != i.type.base || o->type.rows != i.type.rows || o->type.cols != i.type.cols || o->type.dims != i.type.dims) wrong = i.name;
            const bool flat = i.flat || o->flat || i.type.base != Base::Float;
            const string n = "b" + to_string(all.size());
            all.push_back({string(flat ? "nointerpolation " : i.noperspective ? "noperspective " : i.centroid ? "centroid " : "") + plain(b.structs, i.type) + " " + n + brackets(i.type) + " : " + semantic('V', all.size()),
                           Parser::key(o->name), i.before.empty() ? Parser::key(i.name) : i.before + "[@]" + i.after});
        }
        return all;
    };
    const Shader& last = g ? *g : v;  // before the pictures
    vector<Between> between = connect(last, f), into = g ? connect(v, *g) : between;
    if (!wrong.empty()) return fail("ERROR: '" + wrong + "' has different types in the shaders");
    if (!g) {
        for (const OldBetween& o : kOldBetween)
            if (uses(v, o.out) && uses(f, o.in))
                between.push_back({string(floats[o.rows]) + " b" + to_string(between.size()) + (o.dim ? "[" + to_string(o.dim) + "]" : "") + " : " + semantic('V', between.size()), o.out, o.in});
        into = between;
    }
    const bool coordinate = uses(f, "gl_PointCoord"), numbered = uses(f, "gl_PrimitiveID"), cut = uses(last, "gl_ClipDistance");
    l.sized = uses(v, "gl_PointSize");
    // The end of the last stage before the pictures; the fragment shader only knows the first part.
    string more, write;
    if (coordinate) more += "    float2 point_at : POINTAT;\n", write += "    o.point_at = 0.5;\n";
    string shown = "    float4 position : SV_Position;\n";
    for (auto& b : between) shown += "    " + b.declared + ";\n";
    const string seen = "struct Between {\n" + shown + more + "};\n";
    for (const string& name : wishes.captured) {
        Captured c;
        c.name = name, c.semantic = semantic('X', l.captured.size());
        const size_t open = name.back() == ']' ? name.rfind('[') : string::npos;
        const string whole = name.substr(0, open);
        string from;
        if (whole == "gl_Position" || whole == "gl_PointSize") from = whole, c.type = number(Base::Float, whole == "gl_Position" ? 4 : 1);
        for (const Variable& o : last.out) if (o.name == whole) from = Parser::key(o.name), c.type = o.type;
        if (from.empty() || c.type.base == Base::Struct) return fail("ERROR: '" + name + "' cannot be captured: it is not written");
        if (open != string::npos && !c.type.dims.empty()) c.type.dims.clear(), from += name.substr(open);
        c.registers = c.type.cols, c.components = c.type.rows;
        for (int d : c.type.dims) c.registers *= d;
        const string n = "x" + to_string(l.captured.size());
        more += "    nointerpolation " + plain(last.structs, c.type) + " " + n + brackets(c.type) + " : " + c.semantic + ";\n", write += "    o." + n + " = " + from + ";\n";
        l.captured.push_back(c);
    }
    if (cut)
        for (int k = 0; k < 2; ++k) {
            const string n = to_string(k);
            more += "    float4 cut" + n + " : SV_ClipDistance" + n + ";\n", write += "    o.cut" + n + " = clip_on[" + n + "] * float4(";
            for (int i = 0; i < 4; ++i) write += (i ? ", gl_ClipDistance[" : "gl_ClipDistance[") + to_string(k * 4 + i) + "]";
            write += ");\n";
        }
    const string size = l.sized ? "    float size : SIZE;\n" : "";
    static const char* const turned = "    o.position = float4(gl_Position.x, gl_Position.y * turned_y, gl_Position.z * depth_from.x + gl_Position.w * depth_from.y, gl_Position.w);\n";
    string pass = "struct Between {\n" + shown + more + size + "};\n";  // out of the vertex shader
    if (g) {
        pass = "struct Between {\n    float4 position : SV_Position;\n";
        for (auto& b : into) pass += "    " + b.declared + ";\n";
        pass += size + "};\n";
    }

    // The vertex shader.
    string t = beginning(v);
    global(t, "float4", "gl_Position"), global(t, "float", "gl_PointSize"), global(t, "int", "gl_VertexID"), global(t, "int", "gl_InstanceID"), global(t, "float4", "gl_ClipVertex");
    static const char* const drawn[] = {"gl_BaseVertexARB", "gl_BaseInstanceARB", "gl_DrawIDARB", "gl_BaseVertex", "gl_BaseInstance", "gl_DrawID"};
    bool asks = uses(v, "gl_VertexID");
    for (const char* n : drawn) if (uses(v, n)) global(t, "int", n), asks = true;
    if (asks) t += "ByteAddressBuffer indirect : register(t" + to_string(kIndirectAt) + ");\n";
    global(t, "float", "gl_ClipDistance", 8);
    for (const char* n : {"gl_FrontColor", "gl_BackColor", "gl_FrontSecondaryColor", "gl_BackSecondaryColor"}) global(t, "float4", n);
    global(t, "float4", "gl_TexCoord", 8), global(t, "float", "gl_FogFragCoord");
    for (const OldIn& o : kOldIn) global(t, floats[o.rows], o.name);
    t += v.body + "struct In {\n";
    string load;
    unsigned taken = 0;
    auto places = [](const Type& x) { int n = x.cols; for (int d : x.dims) n *= d; return n; };
    vector<Variable> inputs = v.in;
    for (auto& i : inputs) {
        if (auto b = wishes.attributes.find(i.name); i.location < 0 && b != wishes.attributes.end()) i.location = b->second;
        if (i.location >= 0) taken |= ((1u << places(i.type)) - 1) << i.location;
    }
    for (const OldIn& o : kOldIn) if (uses(v, o.name)) taken |= 1u << o.place;
    for (auto& i : inputs) {
        const int n = places(i.type);
        for (int p = 0; i.location < 0 && p + n <= 16; ++p)
            if (!(taken & ((1u << n) - 1) << p)) i.location = p, taken |= ((1u << n) - 1) << p;
        if (i.location < 0) return fail("ERROR: too many attributes");
        Type one = i.type;
        one.cols = 1, one.dims.clear();
        for (int k = 0; k < n; ++k) {
            const string a = "a" + to_string(i.location + k);
            t += "    " + plain(v.structs, one) + " " + a + " : ATTR" + to_string(i.location + k) + ";\n";
            const string to = Parser::key(i.name);
            string where;
            if (!i.type.dims.empty()) where = "[" + to_string(k / i.type.cols) + "]" + (i.type.cols > 1 ? "[" + to_string(k % i.type.cols) + "]" : "");
            else if (i.type.cols > 1) where = "[" + to_string(k) + "]";
            load += "    " + to + where + " = i." + a + ";\n";
        }
        l.attributes.push_back(i);
    }
    for (const OldIn& o : kOldIn)
        if (uses(v, o.name)) {
            t += string("    ") + floats[o.rows] + " a" + to_string(o.place) + " : ATTR" + to_string(o.place) + ";\n";
            load += string("    ") + o.name + " = i.a" + to_string(o.place) + ";\n";
            Variable x;
            x.name = o.name, x.type = number(Base::Float, o.rows), x.location = o.place;
            l.attributes.push_back(x);
        }
    t += "    uint vertex : SV_VertexID;\n    uint instance : SV_InstanceID;\n};\n" + pass;
    t += "Between main(In i) {\n    gl_InstanceID = i.instance;\n" + load;
    if (asks) {  // the numbers of a draw that the GPU has written itself are looked up there
        t += "    int first = first_vertex, base = base_instance;\n    // Read in any case, for the compiler does so whatever is said here: then from a place that is there.\n    const int2 said = int2(indirect.Load2(max(indirect_at, 0)));\n    if (indirect_at >= 0) first = said.x, base = said.y;\n    gl_VertexID = i.vertex + first;\n";
        for (int k = 0; k < 6; ++k) if (uses(v, drawn[k])) t += string("    ") + drawn[k] + " = " + (k % 3 == 0 ? "groups.x ? first : 0" : k % 3 == 1 ? "base" : "draw_number") + ";\n";
    }
    t += string("    main_();\n    Between o;\n") + (g ? "    o.position = gl_Position;\n" : turned);
    for (size_t i = 0; i < into.size(); ++i) t += "    o.b" + to_string(i) + " = " + into[i].from + ";\n";
    if (!g) t += write;
    if (l.sized) t += "    o.size = gl_PointSize;\n";
    l.vertex = t + "    return o;\n}\n";

    if (g) {
        static const std::map<string, const char*> takes = {{"points", "point"}, {"lines", "line"}, {"lines_adjacency", "lineadj"}, {"triangles", "triangle"}, {"triangles_adjacency", "triangleadj"}};
        const auto take = takes.find(g->from);
        if (take == takes.end() || g->to.empty() || g->most < 1) return fail("ERROR: a geometry shader without its layouts");
        l.corners = g->corners;
        const string n = to_string(g->corners);
        t = beginning(*g) + pass + "struct After {\n" + shown + more + (numbered ? "    uint primitive : SV_PrimitiveID;\n" : "") + (uses(*g, "gl_Layer") ? "    uint layer : SV_RenderTargetArrayIndex;\n" : "") +
            (uses(*g, "gl_ViewportIndex") ? "    uint port : SV_ViewportArrayIndex;\n" : "") + "};\n";
        t += string("#define STREAM ") + (g->to == "points" ? "PointStream" : g->to == "line_strip" ? "LineStream" : "TriangleStream") + "<After>\nvoid emit_vertex(inout STREAM to_stream);\n";
        global(t, "float4", "gl_Position"), global(t, "float", "gl_PointSize"), global(t, "float", "gl_ClipDistance", 8);
        for (const char* k : {"gl_PrimitiveIDIn", "gl_PrimitiveID", "gl_Layer", "gl_InvocationID", "gl_ViewportIndex"}) global(t, "int", k);
        t += "static gl_PerVertex_ gl_in[" + n + "] = (gl_PerVertex_[" + n + "])0;\n" + g->body;
        t += string("void emit_vertex(inout STREAM to_stream) {\n    After o;\n") + turned;
        for (size_t i = 0; i < between.size(); ++i) t += "    o.b" + to_string(i) + " = " + between[i].from + ";\n";
        t += write;
        if (numbered) t += string("    o.primitive = ") + (uses(*g, "gl_PrimitiveID") ? "gl_PrimitiveID" : "gl_PrimitiveIDIn") + ";\n";
        if (uses(*g, "gl_Layer")) t += "    o.layer = gl_Layer;\n";
        if (uses(*g, "gl_ViewportIndex")) t += "    o.port = gl_ViewportIndex;\n";
        t += "    to_stream.Append(o);\n}\n" + (g->times > 1 ? "[instance(" + to_string(g->times) + ")]\n" : "") + "[maxvertexcount(" + to_string(g->most) + ")]\nvoid main(" + take->second + " Between i[" + n + "], uint primitive : SV_PrimitiveID" +
             (g->times > 1 ? ", uint time : SV_GSInstanceID" : "") + ", inout STREAM to_stream) {\n    gl_PrimitiveIDIn = primitive;\n" + (g->times > 1 ? "    gl_InvocationID = time;\n" : "");
        for (int k = 0; k < g->corners; ++k) {
            const string at = to_string(k);
            t += "    gl_in[" + at + "].gl_Position_ = i[" + at + "].position;\n";
            if (l.sized) t += "    gl_in[" + at + "].gl_PointSize_ = i[" + at + "].size;\n";
            for (size_t b = 0; b < into.size(); ++b) {
                string to = into[b].to;
                if (const size_t p = to.find('@'); p != string::npos) to.replace(p, 1, at);
                t += "    " + to + " = i[" + at + "].b" + to_string(b) + ";\n";
            }
        }
        l.geometry = t + "    main_(to_stream);\n}\n";
    } else {
        // Direct3D's points and lines are one pixel wide, so wider ones are made of two triangles.
        t = beginning(v) + pass + "struct Wide {\n" + shown + (coordinate ? "    float2 point_at : POINTAT;\n" : "") + (numbered ? "    uint primitive : SV_PrimitiveID;\n" : "") + "};\n";
        const string head = "[maxvertexcount(4)]\nvoid main(", body = string(", uint primitive : SV_PrimitiveID, inout TriangleStream<Wide> all) {\n    Wide o;\n") + (numbered ? "    o.primitive = primitive;\n" : "");
        string one, two;
        for (size_t i = 0; i < between.size(); ++i) one += "    o.b" + to_string(i) + " = i[0].b" + to_string(i) + ";\n", two += "        o.b" + to_string(i) + " = i[k >> 1].b" + to_string(i) + ";\n";
        l.points = t + head + "point Between i[1]" + body + one + "    const float2 r = " + (l.sized ? "(drawn_size > 0 ? drawn_size : i[0].size)" : "drawn_size") +
                   " / window_size * i[0].position.w;\n    [unroll] for (int k = 0; k < 4; ++k) {\n        const float2 at = float2(k & 1, k >> 1);\n        o.position = i[0].position;\n        o.position.xy += (at * 2 - 1) * r;\n" +
                   (coordinate ? "        o.point_at = at;\n" : "") + "        all.Append(o);\n    }\n}\n";
        l.lines = t + head + "line Between i[2]" + body + (coordinate ? "    o.point_at = 0.5;\n" : "") +
                  "    float4 p[2] = {i[0].position, i[1].position};\n    if (p[0].w <= 0 && p[1].w <= 0) return;\n"
                  "    if (p[0].w <= 0) p[0] = lerp(p[1], p[0], (p[1].w - 0.0001) / (p[1].w - p[0].w));\n    else if (p[1].w <= 0) p[1] = lerp(p[0], p[1], (p[0].w - 0.0001) / (p[0].w - p[1].w));\n"
                  "    const float2 d = abs((p[1].xy / p[1].w - p[0].xy / p[0].w) * window_size), r = (d.x >= d.y ? float2(0, 1) : float2(1, 0)) * drawn_size / window_size;\n"
                  "    [unroll] for (int k = 0; k < 4; ++k) {\n" + two + "        o.position = p[k >> 1];\n        o.position.xy += (k & 1 ? r : -r) * o.position.w;\n        all.Append(o);\n    }\n}\n";
    }

    // The fragment shader.
    t = beginning(f);
    global(t, "float4", "gl_FragCoord"), global(t, "bool", "gl_FrontFacing"), global(t, "float2", "gl_PointCoord"), global(t, "float", "gl_FragDepth"), global(t, "float4", "gl_FragColor");
    global(t, "float4", "gl_Color"), global(t, "float4", "gl_SecondaryColor"), global(t, "float4", "gl_FragData", 8), global(t, "float4", "gl_TexCoord", 8), global(t, "float", "gl_FogFragCoord");
    for (const char* n : {"gl_PrimitiveID", "gl_Layer", "gl_ViewportIndex", "gl_SampleID"}) global(t, "int", n);
    global(t, "int", "gl_SampleMask", 1), global(t, "int", "gl_SampleMaskIn", 1), global(t, "float2", "gl_SamplePosition");
    global(t, "float", "gl_ClipDistance", 8);
    t += f.body + seen + "struct Out {\n";
    string store;
    unsigned used = 0;
    vector<Variable> outputs = f.out;
    for (auto& o : outputs) {
        if (auto w = wishes.outputs.find(o.name); o.location < 0 && w != wishes.outputs.end()) o.location = w->second & 255, o.index = w->second >> 8;
        if (o.location >= 0 && !o.index) used |= 1u << o.location;
        l.second = l.second || o.index;
    }
    for (auto& o : outputs) {
        for (int p = 0; o.location < 0 && p < 8; ++p) if (!(used & 1u << p)) o.location = p, used |= 1u << p;
        const int n = o.type.dims.empty() ? 1 : o.type.dims[0];
        Type one = o.type;
        one.dims.clear(), one.rows = 4;
        for (int k = 0; k < n; ++k) {
            const string place = to_string(o.index ? 1 : o.location + k), c = "c" + place, from = Parser::key(o.name) + (o.type.dims.empty() ? "" : "[" + to_string(k) + "]");
            t += "    " + plain(f.structs, one) + " " + c + " : SV_Target" + place + ";\n";
            store += "    o." + c + " = " + (o.type.rows == 4 ? from : plain(f.structs, one) + "(" + from + (o.type.rows == 1 ? ", 0, 0, 1)" : o.type.rows == 2 ? ", 0, 1)" : ", 1)")) + ";\n";
        }
        l.outputs.push_back(o);
    }
    if (outputs.empty()) {
        if (uses(f, "gl_FragData"))
            for (int k = 0; k < 8; ++k) t += "    float4 c" + to_string(k) + " : SV_Target" + to_string(k) + ";\n", store += "    o.c" + to_string(k) + " = gl_FragData[" + to_string(k) + "];\n";
        else t += "    float4 c0 : SV_Target0;\n", store += "    o.c0 = gl_FragColor;\n";
    }
    if (uses(f, "gl_FragDepth")) t += "    float depth : SV_Depth;\n", store += "    o.depth = gl_FragDepth;\n";
    if (uses(f, "gl_SampleMask")) t += "    uint mask : SV_Coverage;\n", store += "    o.mask = gl_SampleMask[0];\n";
    const bool layered = g && uses(*g, "gl_Layer") && uses(f, "gl_Layer"), ported = g && uses(*g, "gl_ViewportIndex") && uses(f, "gl_ViewportIndex");
    const bool by_sample = uses(f, "gl_SampleID") || uses(f, "gl_SamplePosition"), covered = uses(f, "gl_SampleMaskIn");
    l.compares_early = f.early;
    t += string("};\n") + (f.early ? "[earlydepthstencil]\n" : "") + "Out main(Between i, bool front : SV_IsFrontFace" + (numbered ? ", uint primitive : SV_PrimitiveID" : "") +
         (layered ? ", uint layer : SV_RenderTargetArrayIndex" : "") + (ported ? ", uint port : SV_ViewportArrayIndex" : "") + (by_sample ? ", uint sample_number : SV_SampleIndex" : "") + (covered ? ", uint covered : SV_Coverage" : "") + ") {\n    gl_FragCoord = float4(i.position.xyz, 1 / i.position.w);\n    gl_FrontFacing = front;\n";
    if (numbered) t += "    gl_PrimitiveID = primitive;\n";
    if (layered) t += "    gl_Layer = layer;\n";
    if (ported) t += "    gl_ViewportIndex = port;\n";
    if (by_sample) t += "    gl_SampleID = sample_number;\n    gl_SamplePosition = GetRenderTargetSamplePosition(sample_number) + 0.5;\n";
    if (covered) t += "    gl_SampleMaskIn[0] = covered;\n";
    if (coordinate) t += "    gl_PointCoord = i.point_at;\n";
    for (size_t i = 0; i < between.size(); ++i) t += "    " + between[i].to + " = i.b" + to_string(i) + ";\n";
    l.fragment = t + "    main_();\n    Out o;\n" + store + "    return o;\n}\n";
    return l;
}
Linked link(const Shader& v, const Shader* g, const Shader& f, const Wishes& wishes, bool no_gradients) { return link_all(v, g, f, nullptr, wishes, no_gradients); }
Linked link_compute(const Shader& compute) { return link_all(compute, nullptr, compute, &compute, {}, false); }

}  // namespace glsl
