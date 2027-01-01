// OpenGL as it was before shaders: matrices, glBegin and glEnd, lists, light, fog. What the state asks for is written as
// a shader, once for each kind, and goes the way of all others.
#include "gl.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace gl {

Matrix operator*(const Matrix& a, const Matrix& b) {
    Matrix r;
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 4; ++k) r.m[c * 4 + k] = a.m[k] * b.m[c * 4] + a.m[4 + k] * b.m[c * 4 + 1] + a.m[8 + k] * b.m[c * 4 + 2] + a.m[12 + k] * b.m[c * 4 + 3];
    return r;
}

namespace {

void times(const Matrix& a, const float v[4], float to[4]) {
    float r[4];
    for (int k = 0; k < 4; ++k) r[k] = a.m[k] * v[0] + a.m[4 + k] * v[1] + a.m[8 + k] * v[2] + a.m[12 + k] * v[3];
    memcpy(to, r, sizeof r);
}
Matrix turned(const Matrix& a) {
    Matrix r;
    for (int i = 0; i < 16; ++i) r.m[i] = a.m[i % 4 * 4 + i / 4];
    return r;
}
Matrix inverse(const Matrix& a) {
    double w[4][8];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 8; ++c) w[r][c] = c < 4 ? a.m[c * 4 + r] : c - 4 == r;
    for (int i = 0; i < 4; ++i) {
        int best = i;
        for (int r = i + 1; r < 4; ++r) if (fabs(w[r][i]) > fabs(w[best][i])) best = r;
        if (w[best][i] == 0) return Matrix();
        std::swap(w[i], w[best]);
        const double by = 1 / w[i][i];
        for (double& x : w[i]) x *= by;
        for (int r = 0; r < 4; ++r) if (const double f = w[r][i]; r != i && f != 0) for (int c = 0; c < 8; ++c) w[r][c] -= f * w[i][c];
    }
    Matrix r;
    for (int i = 0; i < 16; ++i) r.m[i] = float(w[i % 4][i / 4 + 4]);
    return r;
}

// Something that goes into a list if one is made, and otherwise or also happens now.
template <typename F>
void listed(F f) {
    NEED(c);
    if (c->old.list) {
        c->old.list->commands.push_back(f), c->old.list->open.reset();
        if (!c->old.also_run) return;
    }
    f();
}
#define CHANGED Old& o = c->old; ++o.changes

// ---- matrices ----------------------------------------------------------------------------------

std::vector<Matrix>& stack(Context& c) {
    Old& o = c.old;
    return o.matrix_mode == GL_PROJECTION ? o.projection : o.matrix_mode == GL_TEXTURE ? o.texture[std::min(c.unit, 7)] : o.modelview;
}
void set(const Matrix& m) { NEED(c); CHANGED; stack(*c).back() = m; }
void by(const Matrix& m) { NEED(c); CHANGED; Matrix& t = stack(*c).back(); t = t * m; }
void APIENTRY MatrixMode(GLenum m) { NEED(c); m == GL_MODELVIEW || m == GL_PROJECTION || m == GL_TEXTURE ? void(c->old.matrix_mode = m) : c->fail(GL_INVALID_ENUM); }
void APIENTRY LoadIdentity() { set(Matrix()); }
void APIENTRY PushMatrix() { NEED(c); auto& s = stack(*c); s.size() < 64 ? s.push_back(Matrix(s.back())) : c->fail(GL_STACK_OVERFLOW); }
void APIENTRY PopMatrix() { NEED(c); CHANGED; auto& s = stack(*c); s.size() > 1 ? s.pop_back() : c->fail(GL_STACK_UNDERFLOW); }
template <typename T> Matrix matrix(const T* v) { Matrix m; for (int i = 0; i < 16; ++i) m.m[i] = float(v[i]); return m; }
void APIENTRY LoadMatrixf(const GLfloat* v) { const Matrix m = matrix(v); listed([=] { set(m); }); }
void APIENTRY LoadMatrixd(const GLdouble* v) { const Matrix m = matrix(v); listed([=] { set(m); }); }
void APIENTRY MultMatrixf(const GLfloat* v) { const Matrix m = matrix(v); listed([=] { by(m); }); }
void APIENTRY MultMatrixd(const GLdouble* v) { const Matrix m = matrix(v); listed([=] { by(m); }); }
void APIENTRY LoadTransposeMatrixf(const GLfloat* v) { const Matrix m = turned(matrix(v)); listed([=] { set(m); }); }
void APIENTRY LoadTransposeMatrixd(const GLdouble* v) { const Matrix m = turned(matrix(v)); listed([=] { set(m); }); }
void APIENTRY MultTransposeMatrixd(const GLdouble* v) { const Matrix m = turned(matrix(v)); listed([=] { by(m); }); }
void APIENTRY MultTransposeMatrixf(const GLfloat* v) { const Matrix m = turned(matrix(v)); listed([=] { by(m); }); }
void APIENTRY Translatef(GLfloat x, GLfloat y, GLfloat z) { Matrix m; m.m[12] = x, m.m[13] = y, m.m[14] = z, by(m); }
void APIENTRY Translated(GLdouble x, GLdouble y, GLdouble z) { Translatef(float(x), float(y), float(z)); }
void APIENTRY Scalef(GLfloat x, GLfloat y, GLfloat z) { Matrix m; m.m[0] = x, m.m[5] = y, m.m[10] = z, by(m); }
void APIENTRY Scaled(GLdouble x, GLdouble y, GLdouble z) { Scalef(float(x), float(y), float(z)); }
void APIENTRY Rotated(GLdouble angle, GLdouble x, GLdouble y, GLdouble z) {
    const double n = sqrt(x * x + y * y + z * z);
    if (n == 0) return;
    x /= n, y /= n, z /= n;
    const double a = angle * 3.14159265358979323846 / 180, s = sin(a), k = cos(a), t = 1 - k;
    const double v[16] = {x * x * t + k, y * x * t + z * s, x * z * t - y * s, 0, x * y * t - z * s, y * y * t + k, y * z * t + x * s, 0, x * z * t + y * s, y * z * t - x * s, z * z * t + k, 0, 0, 0, 0, 1};
    by(matrix(v));
}
void APIENTRY Rotatef(GLfloat a, GLfloat x, GLfloat y, GLfloat z) { Rotated(a, x, y, z); }
void APIENTRY Ortho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f) {
    NEED(c);
    if (l == r || b == t || n == f) return c->fail(GL_INVALID_VALUE);
    const double v[16] = {2 / (r - l), 0, 0, 0, 0, 2 / (t - b), 0, 0, 0, 0, -2 / (f - n), 0, -(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1};
    by(matrix(v));
}
void APIENTRY Frustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f) {
    NEED(c);
    if (l == r || b == t || n == f || n <= 0 || f <= 0) return c->fail(GL_INVALID_VALUE);
    const double v[16] = {2 * n / (r - l), 0, 0, 0, 0, 2 * n / (t - b), 0, 0, (r + l) / (r - l), (t + b) / (t - b), -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0};
    by(matrix(v));
}

// ---- vertices ----------------------------------------------------------------------------------

int slot_of(int place) { static const int slots[] = {0, 2, 3, 8, 4, 5}; return place < kTexture1 ? slots[place] : 9 + place - kTexture1; }
int place_of_unit(int u) { return u ? kTexture1 + u - 1 : int(kTexture); }

void start(Context& c, GLenum mode, bool keep) {
    Old& o = c.old;
    if (o.building) return c.fail(GL_INVALID_OPERATION);
    o.building = std::make_shared<Mesh>();
    o.building->mode = mode;
    if (keep) memset(o.now, 0, sizeof o.now);
    else for (int p = 0; p < kPlaces; ++p) memcpy(o.now[p], c.attribute[slot_of(p)].f, 16);
}
void APIENTRY Begin(GLenum mode) { NEED(c); mode > GL_POLYGON ? c->fail(GL_INVALID_ENUM) : start(*c, mode, c->old.list != nullptr); }

void give(int place, float x, float y, float z, float w) {
    NEED(c);
    Old& o = c->old;
    const float v[4] = {x, y, z, w};
    if (!o.building) return listed([=] { NEED(c); const float v[4] = {x, y, z, w}; memcpy(c->attribute[slot_of(place)].f, v, sizeof v); });
    Mesh& m = *o.building;
    memcpy(o.now[place], v, sizeof v);
    m.touched |= 1u << place;
    if (place >= kNarrow && !m.wide) {  // those before have what is current
        std::vector<float> wide;
        for (int i = 0; i < m.count; ++i) {
            const size_t at = wide.size();
            wide.insert(wide.end(), &o.now[0][0], &o.now[0][0] + kPlaces * 4);
            memcpy(&wide[at], &m.data[size_t(i) * kNarrow * 4], kNarrow * 16);
        }
        m.data.swap(wide), m.wide = true;
    }
    if (place != kVertex) return;
    m.data.insert(m.data.end(), &o.now[0][0], &o.now[0][0] + (m.wide ? kPlaces : kNarrow) * 4);
    ++m.count;
}

void show(Context& c, Mesh& m) {
    if (!m.count) return;
    if (!m.array) {
        m.array = std::make_shared<VertexArray>();
        const int stride = (m.wide ? kPlaces : kNarrow) * 16;
        for (int p = 0; p < (m.wide ? kPlaces : kNarrow); ++p) {
            if (!(m.touched >> p & 1)) continue;
            Attribute& a = m.array->a[slot_of(p)];
            a.on = true, a.size = p == kNormal ? 3 : 4, a.stride = stride, a.pointer = reinterpret_cast<const u_char*>(m.data.data()) + p * 16;
        }
    }
    const auto before = std::exchange(c.array, m.array);
    draw({m.mode, 0, m.count});
    c.array = before;
}
void APIENTRY End() {
    NEED(c);
    Old& o = c->old;
    if (!o.building) return c->fail(GL_INVALID_OPERATION);
    const auto m = std::exchange(o.building, nullptr);
    memcpy(m->last, o.now, sizeof m->last);
    auto after = [](Context& c, const Mesh& m) { for (int p = 1; p < kPlaces; ++p) if (m.touched >> p & 1) memcpy(c.attribute[slot_of(p)].f, m.last[p], 16); };
    if (!o.list) return show(*c, *m), after(*c, *m);
    if (o.also_run) show(*c, *m), after(*c, *m), m->array.reset();
    // Many small ones become one.
    if (Mesh* b = o.list->open.get(); b && b->mode == m->mode && b->touched == m->touched && b->wide == m->wide && (m->mode == GL_POINTS || m->mode == GL_LINES || m->mode == GL_TRIANGLES || m->mode == GL_QUADS)) {
        const int whole = m->mode == GL_LINES ? 2 : m->mode == GL_TRIANGLES ? 3 : m->mode == GL_QUADS ? 4 : 1;
        if (b->count % whole == 0) return b->data.insert(b->data.end(), m->data.begin(), m->data.end()), b->count += m->count, void(memcpy(b->last, m->last, sizeof m->last));
    }
    o.list->open = m;
    o.list->commands.push_back([m, after] {
        NEED(c);
        if (!m->array && m->count) {  // from now on the GPU has them
            auto b = std::make_shared<Buffer>();
            const auto bytes = reinterpret_cast<const u_char*>(m->data.data());
            b->data.assign(bytes, bytes + m->data.size() * 4);
            m->data = {};
            m->array = std::make_shared<VertexArray>();
            const int n = m->wide ? kPlaces : kNarrow;
            for (int p = 0; p < n; ++p) {
                if (!(m->touched >> p & 1)) continue;
                Attribute& a = m->array->a[slot_of(p)];
                a.on = true, a.size = p == kNormal ? 3 : 4, a.stride = n * 16, a.pointer = reinterpret_cast<const u_char*>(size_t(p) * 16), a.buffer = b;
            }
        }
        show(*c, *m), after(*c, *m);
    });
}

template <typename T>
float part(T v) {  // of a color or normal
    if constexpr (std::is_floating_point_v<T>) return float(v);
    else if constexpr (std::is_unsigned_v<T>) return float(double(v) / double(T(~T(0))));
    else return float((2. * double(v) + 1) / (2. * double(std::numeric_limits<T>::max()) + 1));
}
#define COLORS(T, s)                                                                                                        \
    void APIENTRY Color3##s(T r, T g, T b) { give(kColor, part(r), part(g), part(b), 1); }                                  \
    void APIENTRY Color3##s##v(const T* v) { give(kColor, part(v[0]), part(v[1]), part(v[2]), 1); }                         \
    void APIENTRY Color4##s(T r, T g, T b, T a) { give(kColor, part(r), part(g), part(b), part(a)); }                       \
    void APIENTRY Color4##s##v(const T* v) { give(kColor, part(v[0]), part(v[1]), part(v[2]), part(v[3])); }                \
    void APIENTRY SecondaryColor3##s(T r, T g, T b) { give(kSecond, part(r), part(g), part(b), 1); }                        \
    void APIENTRY SecondaryColor3##s##v(const T* v) { give(kSecond, part(v[0]), part(v[1]), part(v[2]), 1); }
COLORS(GLbyte, b) COLORS(GLdouble, d) COLORS(GLfloat, f) COLORS(GLint, i) COLORS(GLshort, s) COLORS(GLubyte, ub) COLORS(GLuint, ui) COLORS(GLushort, us)
#define NORMALS(T, s)                                                                                                       \
    void APIENTRY Normal3##s(T x, T y, T z) { give(kNormal, part(x), part(y), part(z), 1); }                                \
    void APIENTRY Normal3##s##v(const T* v) { give(kNormal, part(v[0]), part(v[1]), part(v[2]), 1); }
NORMALS(GLbyte, b) NORMALS(GLdouble, d) NORMALS(GLfloat, f) NORMALS(GLint, i) NORMALS(GLshort, s)

void raster(float x, float y, float z, float w) { listed([=] {
    NEED(c);
    Old& o = c->old;
    const float v[4] = {x, y, z, w};
    float e[4];
    times(o.modelview.back(), v, e), times(o.projection.back(), e, e);
    auto& r = o.raster;
    r.good = e[3] > 0 && fabsf(e[0]) <= e[3] && fabsf(e[1]) <= e[3] && fabsf(e[2]) <= e[3];
    if (!r.good) return;
    r.at[0] = float(c->viewport[0]) + (e[0] / e[3] + 1) / 2 * float(c->viewport[2]), r.at[1] = float(c->viewport[1]) + (e[1] / e[3] + 1) / 2 * float(c->viewport[3]);
    r.at[2] = float(c->depth_range[0] + (e[2] / e[3] + 1) / 2 * (c->depth_range[1] - c->depth_range[0]));
    memcpy(r.color, c->attribute[3].f, 16), memcpy(r.texture, c->attribute[8].f, 16);
}); }
void texture(GLenum unit, float s, float t, float r, float q) { if (unit - GL_TEXTURE0 < 8) give(place_of_unit(int(unit - GL_TEXTURE0)), s, t, r, q); }
#define NUMBERS(T, s)                                                                                                       \
    void APIENTRY Vertex2##s(T x, T y) { give(kVertex, float(x), float(y), 0, 1); }                                         \
    void APIENTRY Vertex2##s##v(const T* v) { give(kVertex, float(v[0]), float(v[1]), 0, 1); }                              \
    void APIENTRY Vertex3##s(T x, T y, T z) { give(kVertex, float(x), float(y), float(z), 1); }                             \
    void APIENTRY Vertex3##s##v(const T* v) { give(kVertex, float(v[0]), float(v[1]), float(v[2]), 1); }                    \
    void APIENTRY Vertex4##s(T x, T y, T z, T w) { give(kVertex, float(x), float(y), float(z), float(w)); }                 \
    void APIENTRY Vertex4##s##v(const T* v) { give(kVertex, float(v[0]), float(v[1]), float(v[2]), float(v[3])); }          \
    void APIENTRY TexCoord1##s(T x) { give(kTexture, float(x), 0, 0, 1); }                                                  \
    void APIENTRY TexCoord1##s##v(const T* v) { give(kTexture, float(v[0]), 0, 0, 1); }                                     \
    void APIENTRY TexCoord2##s(T x, T y) { give(kTexture, float(x), float(y), 0, 1); }                                      \
    void APIENTRY TexCoord2##s##v(const T* v) { give(kTexture, float(v[0]), float(v[1]), 0, 1); }                           \
    void APIENTRY TexCoord3##s(T x, T y, T z) { give(kTexture, float(x), float(y), float(z), 1); }                          \
    void APIENTRY TexCoord3##s##v(const T* v) { give(kTexture, float(v[0]), float(v[1]), float(v[2]), 1); }                 \
    void APIENTRY TexCoord4##s(T x, T y, T z, T w) { give(kTexture, float(x), float(y), float(z), float(w)); }              \
    void APIENTRY TexCoord4##s##v(const T* v) { give(kTexture, float(v[0]), float(v[1]), float(v[2]), float(v[3])); }       \
    void APIENTRY MultiTexCoord1##s(GLenum u, T x) { texture(u, float(x), 0, 0, 1); }                                       \
    void APIENTRY MultiTexCoord1##s##v(GLenum u, const T* v) { texture(u, float(v[0]), 0, 0, 1); }                          \
    void APIENTRY MultiTexCoord2##s(GLenum u, T x, T y) { texture(u, float(x), float(y), 0, 1); }                           \
    void APIENTRY MultiTexCoord2##s##v(GLenum u, const T* v) { texture(u, float(v[0]), float(v[1]), 0, 1); }                \
    void APIENTRY MultiTexCoord3##s(GLenum u, T x, T y, T z) { texture(u, float(x), float(y), float(z), 1); }               \
    void APIENTRY MultiTexCoord3##s##v(GLenum u, const T* v) { texture(u, float(v[0]), float(v[1]), float(v[2]), 1); }      \
    void APIENTRY MultiTexCoord4##s(GLenum u, T x, T y, T z, T w) { texture(u, float(x), float(y), float(z), float(w)); }   \
    void APIENTRY MultiTexCoord4##s##v(GLenum u, const T* v) { texture(u, float(v[0]), float(v[1]), float(v[2]), float(v[3])); } \
    void APIENTRY RasterPos2##s(T x, T y) { raster(float(x), float(y), 0, 1); }                                             \
    void APIENTRY RasterPos2##s##v(const T* v) { raster(float(v[0]), float(v[1]), 0, 1); }                                  \
    void APIENTRY RasterPos3##s(T x, T y, T z) { raster(float(x), float(y), float(z), 1); }                                 \
    void APIENTRY RasterPos3##s##v(const T* v) { raster(float(v[0]), float(v[1]), float(v[2]), 1); }                        \
    void APIENTRY RasterPos4##s(T x, T y, T z, T w) { raster(float(x), float(y), float(z), float(w)); }                     \
    void APIENTRY RasterPos4##s##v(const T* v) { raster(float(v[0]), float(v[1]), float(v[2]), float(v[3])); }              \
    void APIENTRY Rect##s(T a, T b, T c, T d) { Begin(GL_QUADS), Vertex2##s(a, b), Vertex2##s(c, b), Vertex2##s(c, d), Vertex2##s(a, d), End(); } \
    void APIENTRY Rect##s##v(const T* v, const T* w) { Rect##s(v[0], v[1], w[0], w[1]); }
NUMBERS(GLdouble, d) NUMBERS(GLfloat, f) NUMBERS(GLint, i) NUMBERS(GLshort, s)
void APIENTRY FogCoordf(GLfloat v) { give(kFogAt, v, 0, 0, 1); }
void APIENTRY FogCoordfv(const GLfloat* v) { give(kFogAt, *v, 0, 0, 1); }
void APIENTRY FogCoordd(GLdouble v) { give(kFogAt, float(v), 0, 0, 1); }
void APIENTRY WindowPos3f(GLfloat x, GLfloat y, GLfloat z) { listed([=] { NEED(c); auto& r = c->old.raster; r.good = true, r.at[0] = x, r.at[1] = y, r.at[2] = z; memcpy(r.color, c->attribute[3].f, 16); }); }
#define WINDOW(T, s)                                                                                                        \
    void APIENTRY WindowPos2##s(T x, T y) { WindowPos3f(float(x), float(y), 0); }                                           \
    void APIENTRY WindowPos2##s##v(const T* v) { WindowPos3f(float(v[0]), float(v[1]), 0); }                                \
    void APIENTRY WindowPos3##s##v(const T* v) { WindowPos3f(float(v[0]), float(v[1]), float(v[2])); }
WINDOW(GLdouble, d) WINDOW(GLfloat, f) WINDOW(GLint, i) WINDOW(GLshort, s)
#undef WINDOW
void APIENTRY WindowPos3d(GLdouble x, GLdouble y, GLdouble z) { WindowPos3f(float(x), float(y), float(z)); }
void APIENTRY WindowPos3i(GLint x, GLint y, GLint z) { WindowPos3f(float(x), float(y), float(z)); }
void APIENTRY WindowPos3s(GLshort x, GLshort y, GLshort z) { WindowPos3f(float(x), float(y), float(z)); }
void APIENTRY FogCoorddv(const GLdouble* v) { give(kFogAt, float(*v), 0, 0, 1); }
void packed(int place, int n, GLenum type, bool normalized, GLuint v) {
    NEED(c);
    if (type != GL_INT_2_10_10_10_REV && type != GL_UNSIGNED_INT_2_10_10_10_REV) return c->fail(GL_INVALID_ENUM);
    float f[4];
    unpack(type, normalized, v, f);
    if (place >= 0) give(Place(place), f[0], n > 1 ? f[1] : 0, n > 2 ? f[2] : 0, n > 3 ? f[3] : 1);
}
#define PACKED(name, place, n, normalized)                                                                                  \
    void APIENTRY name##ui(GLenum type, GLuint v) { packed(place, n, type, normalized, v); }                                \
    void APIENTRY name##uiv(GLenum type, const GLuint* v) { packed(place, n, type, normalized, *v); }
PACKED(VertexP2, kVertex, 2, false) PACKED(VertexP3, kVertex, 3, false) PACKED(VertexP4, kVertex, 4, false) PACKED(NormalP3, kNormal, 3, true)
PACKED(ColorP3, kColor, 3, true) PACKED(ColorP4, kColor, 4, true) PACKED(SecondaryColorP3, kSecond, 3, true)
PACKED(TexCoordP1, kTexture, 1, false) PACKED(TexCoordP2, kTexture, 2, false) PACKED(TexCoordP3, kTexture, 3, false) PACKED(TexCoordP4, kTexture, 4, false)
#undef PACKED
#define PACKED(n)                                                                                                           \
    void APIENTRY MultiTexCoordP##n##ui(GLenum u, GLenum type, GLuint v) { packed(u - GL_TEXTURE0 < 8 ? place_of_unit(int(u - GL_TEXTURE0)) : -1, n, type, false, v); } \
    void APIENTRY MultiTexCoordP##n##uiv(GLenum u, GLenum type, const GLuint* v) { MultiTexCoordP##n##ui(u, type, *v); }
PACKED(1) PACKED(2) PACKED(3) PACKED(4)
#undef PACKED

void APIENTRY EdgeFlag(GLboolean) {}
void APIENTRY EdgeFlagv(const GLboolean*) {}
void APIENTRY EdgeFlagPointer(GLsizei, const void*) {}

// ---- arrays ------------------------------------------------------------------------------------

void array(int slot, GLint size, GLenum type, bool normalized, GLsizei stride, const void* at) {
    NEED(c);
    if (stride < 0) return c->fail(GL_INVALID_VALUE);
    Attribute& a = c->array->a[slot];
    a.size = size, a.type = type, a.normalized = normalized && type != GL_FLOAT && type != GL_DOUBLE, a.integer = false, a.stride = stride;
    a.pointer = static_cast<const u_char*>(at), a.buffer = c->bound[GL_ARRAY_BUFFER];
}
void APIENTRY VertexPointer(GLint n, GLenum t, GLsizei s, const void* p) { array(0, n, t, false, s, p); }
void APIENTRY NormalPointer(GLenum t, GLsizei s, const void* p) { array(2, 3, t, true, s, p); }
void APIENTRY ColorPointer(GLint n, GLenum t, GLsizei s, const void* p) { array(3, n, t, true, s, p); }
void APIENTRY SecondaryColorPointer(GLint n, GLenum t, GLsizei s, const void* p) { array(4, n, t, true, s, p); }
void APIENTRY FogCoordPointer(GLenum t, GLsizei s, const void* p) { array(5, 1, t, false, s, p); }
void APIENTRY TexCoordPointer(GLint n, GLenum t, GLsizei s, const void* p) { NEED(c); array(8 + c->old.client_unit, n, t, false, s, p); }
void APIENTRY ClientActiveTexture(GLenum u) { NEED(c); u - GL_TEXTURE0 < 8 ? void(c->old.client_unit = int(u - GL_TEXTURE0)) : c->fail(GL_INVALID_ENUM); }
int client_slot(Context& c, GLenum what) {
    switch (what) {
    case GL_VERTEX_ARRAY: return 0;
    case GL_NORMAL_ARRAY: return 2;
    case GL_COLOR_ARRAY: return 3;
    case GL_SECONDARY_COLOR_ARRAY: return 4;
    case GL_FOG_COORD_ARRAY: return 5;
    case GL_TEXTURE_COORD_ARRAY: return 8 + c.old.client_unit;
    }
    return -1;
}
void client(GLenum what, bool on) {
    NEED(c);
    if (const int s = client_slot(*c, what); s >= 0) c->array->a[s].on = on;
    else if (what != GL_EDGE_FLAG_ARRAY && what != GL_INDEX_ARRAY) c->fail(GL_INVALID_ENUM);
}
void APIENTRY EnableClientState(GLenum what) { client(what, true); }
void APIENTRY DisableClientState(GLenum what) { client(what, false); }
void APIENTRY ArrayElement(GLint i) {
    NEED(c);
    auto one = [&](int place, const Attribute& a) {
        if (!a.on) return;
        if (a.buffer && a.buffer->newer) { Lock l(*Device::get()); a.buffer->here(*Device::get()); }
        const u_char* base = a.buffer ? a.buffer->data.data() + reinterpret_cast<size_t>(a.pointer) : a.pointer;
        if (!base) return;
        float v[4];
        convert(a, base + ptrdiff_t(i) * (a.stride ? a.stride : bytes_of(a)), v);
        give(place, v[0], v[1], v[2], v[3]);
    };
    for (int p = kPlaces; p-- > 0;) one(p, c->array->a[slot_of(p)]);
}
void APIENTRY InterleavedArrays(GLenum f, GLsizei stride, const void* at) {
    NEED(c);
    static const struct { GLenum f; int texture, color, normal, vertex, t, c, n, v, stride; GLenum type; } all[] = {
        {GL_V2F, 0, 0, 0, 2, 0, 0, 0, 0, 8, 0}, {GL_V3F, 0, 0, 0, 3, 0, 0, 0, 0, 12, 0}, {GL_C4UB_V2F, 0, 4, 0, 2, 0, 0, 0, 4, 12, GL_UNSIGNED_BYTE}, {GL_C4UB_V3F, 0, 4, 0, 3, 0, 0, 0, 4, 16, GL_UNSIGNED_BYTE},
        {GL_C3F_V3F, 0, 3, 0, 3, 0, 0, 0, 12, 24, GL_FLOAT}, {GL_N3F_V3F, 0, 0, 3, 3, 0, 0, 0, 12, 24, 0}, {GL_C4F_N3F_V3F, 0, 4, 3, 3, 0, 0, 16, 28, 40, GL_FLOAT}, {GL_T2F_V3F, 2, 0, 0, 3, 0, 0, 0, 8, 20, 0},
        {GL_T4F_V4F, 4, 0, 0, 4, 0, 0, 0, 16, 32, 0}, {GL_T2F_C4UB_V3F, 2, 4, 0, 3, 0, 8, 0, 12, 24, GL_UNSIGNED_BYTE}, {GL_T2F_C3F_V3F, 2, 3, 0, 3, 0, 8, 0, 20, 32, GL_FLOAT}, {GL_T2F_N3F_V3F, 2, 0, 3, 3, 0, 0, 8, 20, 32, 0},
        {GL_T2F_C4F_N3F_V3F, 2, 4, 3, 3, 0, 8, 24, 36, 48, GL_FLOAT}, {GL_T4F_C4F_N3F_V4F, 4, 4, 3, 4, 0, 16, 32, 44, 60, GL_FLOAT}};
    for (auto& a : all) {
        if (a.f != f) continue;
        const auto p = static_cast<const u_char*>(at);
        const int s = stride ? stride : a.stride;
        client(GL_TEXTURE_COORD_ARRAY, a.texture), client(GL_COLOR_ARRAY, a.color), client(GL_NORMAL_ARRAY, a.normal), client(GL_VERTEX_ARRAY, true);
        if (a.texture) TexCoordPointer(a.texture, GL_FLOAT, s, p + a.t);
        if (a.color) ColorPointer(a.color, a.type, s, p + a.c);
        if (a.normal) NormalPointer(GL_FLOAT, s, p + a.n);
        return VertexPointer(a.vertex, GL_FLOAT, s, p + a.v);
    }
    c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetPointerv(GLenum what, void** to) {
    NEED(c);
    const int slot = what == GL_VERTEX_ARRAY_POINTER ? 0 : what == GL_NORMAL_ARRAY_POINTER ? 2 : what == GL_COLOR_ARRAY_POINTER ? 3 : what == GL_TEXTURE_COORD_ARRAY_POINTER ? 8 + c->old.client_unit : -1;
    *to = slot < 0 ? nullptr : const_cast<u_char*>(c->array->a[slot].pointer);
}

// ---- lists -------------------------------------------------------------------------------------

void run(GLuint n) {
    NEED(c);
    const auto i = c->share->lists.find(n);
    if (i == c->share->lists.end() || !i->second || c->old.depth >= 64) return;
    const auto l = i->second;  // it may be deleted meanwhile
    // What a list does is not to go into another one again.
    const auto making = std::exchange(c->old.list, nullptr);
    ++c->old.depth;
    for (auto& f : l->commands) f();
    --c->old.depth;
    c->old.list = making;
}
void APIENTRY NewList(GLuint n, GLenum mode) {
    NEED(c);
    if (!n) return c->fail(GL_INVALID_VALUE);
    if (c->old.list || c->old.building) return c->fail(GL_INVALID_OPERATION);
    c->old.list = std::make_shared<List>(), c->old.list_name = n, c->old.also_run = mode == GL_COMPILE_AND_EXECUTE;
}
void APIENTRY EndList() {
    NEED(c);
    if (!c->old.list) return c->fail(GL_INVALID_OPERATION);
    c->old.list->open.reset();
    c->share->lists[c->old.list_name] = std::exchange(c->old.list, nullptr);
}
void APIENTRY CallList(GLuint n) { listed([=] { run(n); }); }
void APIENTRY CallLists(GLsizei n, GLenum type, const void* names) {
    std::vector<GLuint> all;
    const auto p = static_cast<const u_char*>(names);
    for (GLsizei i = 0; i < n; ++i) switch (type) {
        case GL_BYTE: all.push_back(GLuint(reinterpret_cast<const signed char*>(p)[i])); break;
        case GL_UNSIGNED_BYTE: all.push_back(p[i]); break;
        case GL_SHORT: all.push_back(GLuint(reinterpret_cast<const short*>(p)[i])); break;
        case GL_UNSIGNED_SHORT: all.push_back(reinterpret_cast<const u_short*>(p)[i]); break;
        case GL_FLOAT: all.push_back(GLuint(reinterpret_cast<const float*>(p)[i])); break;
        case GL_2_BYTES: all.push_back(p[i * 2] * 256u + p[i * 2 + 1]); break;
        case GL_3_BYTES: all.push_back((p[i * 3] * 256u + p[i * 3 + 1]) * 256u + p[i * 3 + 2]); break;
        case GL_4_BYTES: all.push_back(((p[i * 4] * 256u + p[i * 4 + 1]) * 256u + p[i * 4 + 2]) * 256u + p[i * 4 + 3]); break;
        default: all.push_back(reinterpret_cast<const GLuint*>(p)[i]);
        }
    listed([all] { NEED(c); for (GLuint l : all) run(c->old.list_base + l); });
}
void APIENTRY ListBase(GLuint n) { NEED(c); c->old.list_base = n; }
GLuint APIENTRY GenLists(GLsizei n) {
    NEED(c) 0;
    if (n <= 0) return 0;
    auto& all = c->share->lists;
    const GLuint first = all.empty() ? 1 : all.rbegin()->first + 1;
    for (GLsizei i = 0; i < n; ++i) all[first + GLuint(i)] = std::make_shared<List>();
    return first;
}
void APIENTRY DeleteLists(GLuint first, GLsizei n) { NEED(c); auto& all = c->share->lists; if (n > 0) all.erase(all.lower_bound(first), all.lower_bound(first + GLuint(n))); }
GLboolean APIENTRY IsList(GLuint n) { NEED(c) 0; return c->share->lists.count(n) != 0; }

// ---- light, material, fog, pictures' colors ------------------------------------------------------

struct Four { float v[4]; };
template <typename T>
Four four(const T* v, int n, bool colors) {  // whole numbers stand for parts of one in colors
    Four f{};
    for (int i = 0; i < n; ++i) f.v[i] = colors ? part(v[i]) : float(v[i]);
    return f;
}
void light(GLenum which, GLenum what, Four f) {
    NEED(c);
    CHANGED;
    if (which - GL_LIGHT0 >= 8) return c->fail(GL_INVALID_ENUM);
    Light& l = o.lights[which - GL_LIGHT0];
    switch (what) {
    case GL_AMBIENT: return void(memcpy(l.ambient, f.v, 16));
    case GL_DIFFUSE: return void(memcpy(l.diffuse, f.v, 16));
    case GL_SPECULAR: return void(memcpy(l.specular, f.v, 16));
    case GL_POSITION: return times(o.modelview.back(), f.v, l.position);
    case GL_SPOT_DIRECTION: {
        const Matrix& m = o.modelview.back();
        for (int k = 0; k < 3; ++k) l.direction[k] = m.m[k] * f.v[0] + m.m[4 + k] * f.v[1] + m.m[8 + k] * f.v[2];
        return;
    }
    case GL_SPOT_EXPONENT: return void(l.exponent = f.v[0]);
    case GL_SPOT_CUTOFF: return void(l.cutoff = f.v[0]);
    case GL_CONSTANT_ATTENUATION: case GL_LINEAR_ATTENUATION: case GL_QUADRATIC_ATTENUATION: return void(l.fade[what - GL_CONSTANT_ATTENUATION] = f.v[0]);
    }
    c->fail(GL_INVALID_ENUM);
}
int light_size(GLenum what) { return what == GL_AMBIENT || what == GL_DIFFUSE || what == GL_SPECULAR || what == GL_POSITION ? 4 : what == GL_SPOT_DIRECTION ? 3 : 1; }
bool is_color(GLenum what) { return what == GL_AMBIENT || what == GL_DIFFUSE || what == GL_SPECULAR || what == GL_EMISSION || what == GL_AMBIENT_AND_DIFFUSE; }
template <typename T> void lights(GLenum l, GLenum w, const T* v) { const Four f = four(v, light_size(w), is_color(w)); listed([=] { light(l, w, f); }); }
void APIENTRY Lightfv(GLenum l, GLenum w, const GLfloat* v) { lights(l, w, v); }
void APIENTRY Lightiv(GLenum l, GLenum w, const GLint* v) { lights(l, w, v); }
void APIENTRY Lightf(GLenum l, GLenum w, GLfloat v) { listed([=] { light(l, w, {{v}}); }); }
void APIENTRY Lighti(GLenum l, GLenum w, GLint v) { Lightf(l, w, float(v)); }

void light_model(GLenum what, Four f) {
    NEED(c);
    CHANGED;
    switch (what) {
    case GL_LIGHT_MODEL_AMBIENT: return void(memcpy(o.scene, f.v, 16));
    case GL_LIGHT_MODEL_LOCAL_VIEWER: return void(o.local_viewer = f.v[0] != 0);
    case GL_LIGHT_MODEL_TWO_SIDE: return void(o.two_sides = f.v[0] != 0);
    case GL_LIGHT_MODEL_COLOR_CONTROL: return void(o.separate = f.v[0] == float(GL_SEPARATE_SPECULAR_COLOR));
    }
    c->fail(GL_INVALID_ENUM);
}
template <typename T> void light_models(GLenum w, const T* v) { const bool a = w == GL_LIGHT_MODEL_AMBIENT; const Four f = four(v, a ? 4 : 1, a); listed([=] { light_model(w, f); }); }
void APIENTRY LightModelfv(GLenum w, const GLfloat* v) { light_models(w, v); }
void APIENTRY LightModeliv(GLenum w, const GLint* v) { light_models(w, v); }
void APIENTRY LightModelf(GLenum w, GLfloat v) { listed([=] { light_model(w, {{v}}); }); }
void APIENTRY LightModeli(GLenum w, GLint v) { LightModelf(w, float(v)); }

void material(GLenum face, GLenum what, Four f) {
    NEED(c);
    CHANGED;
    for (int k = 0; k < 2; ++k) {
        if (face == (k ? GL_FRONT : GL_BACK)) continue;
        Material& m = o.material[k];
        switch (what) {
        case GL_AMBIENT: memcpy(m.ambient, f.v, 16); break;
        case GL_DIFFUSE: memcpy(m.diffuse, f.v, 16); break;
        case GL_AMBIENT_AND_DIFFUSE: memcpy(m.ambient, f.v, 16), memcpy(m.diffuse, f.v, 16); break;
        case GL_SPECULAR: memcpy(m.specular, f.v, 16); break;
        case GL_EMISSION: memcpy(m.emission, f.v, 16); break;
        case GL_SHININESS: m.shininess = f.v[0]; break;
        case GL_COLOR_INDEXES: break;
        default: return c->fail(GL_INVALID_ENUM);
        }
    }
}
template <typename T> void materials(GLenum s, GLenum w, const T* v) { const Four f = four(v, w == GL_SHININESS ? 1 : w == GL_COLOR_INDEXES ? 3 : 4, is_color(w)); listed([=] { material(s, w, f); }); }
void APIENTRY Materialfv(GLenum s, GLenum w, const GLfloat* v) { materials(s, w, v); }
void APIENTRY Materialiv(GLenum s, GLenum w, const GLint* v) { materials(s, w, v); }
void APIENTRY Materialf(GLenum s, GLenum w, GLfloat v) { listed([=] { material(s, w, {{v}}); }); }
void APIENTRY Materiali(GLenum s, GLenum w, GLint v) { Materialf(s, w, float(v)); }
void APIENTRY ColorMaterial(GLenum face, GLenum mode) { NEED(c); c->old.color_face = face, c->old.color_mode = mode; }
void APIENTRY ShadeModel(GLenum m) { NEED(c); c->old.shade = m; }

void fog(GLenum what, Four f) {
    NEED(c);
    CHANGED;
    switch (what) {
    case GL_FOG_MODE: return void(o.fog_mode = GLenum(f.v[0]));
    case GL_FOG_DENSITY: return void(o.fog_density = f.v[0]);
    case GL_FOG_START: return void(o.fog_start = f.v[0]);
    case GL_FOG_END: return void(o.fog_end = f.v[0]);
    case GL_FOG_COLOR: return void(memcpy(o.fog_color, f.v, 16));
    case GL_FOG_COORD_SRC: return void(o.fog_from = GLenum(f.v[0]));
    case GL_FOG_INDEX: return;
    }
    c->fail(GL_INVALID_ENUM);
}
template <typename T> void fogs(GLenum w, const T* v) { const Four f = four(v, w == GL_FOG_COLOR ? 4 : 1, w == GL_FOG_COLOR); listed([=] { fog(w, f); }); }
void APIENTRY Fogfv(GLenum w, const GLfloat* v) { fogs(w, v); }
void APIENTRY Fogiv(GLenum w, const GLint* v) { fogs(w, v); }
void APIENTRY Fogf(GLenum w, GLfloat v) { listed([=] { fog(w, {{v}}); }); }
void APIENTRY Fogi(GLenum w, GLint v) { Fogf(w, float(v)); }

void environment(GLenum target, GLenum what, Four f) {
    NEED(c);
    CHANGED;
    if (target == GL_TEXTURE_FILTER_CONTROL || target == GL_POINT_SPRITE) return;
    if (target != GL_TEXTURE_ENV) return c->fail(GL_INVALID_ENUM);
    if (c->unit >= 8) return;
    OldUnit& u = o.units[c->unit];
    const GLenum e = GLenum(f.v[0]);
    switch (what) {
    case GL_TEXTURE_ENV_MODE: return void(u.mode = e);
    case GL_TEXTURE_ENV_COLOR: return void(memcpy(u.color, f.v, 16));
    case GL_COMBINE_RGB: return void(u.combine[0] = e);
    case GL_COMBINE_ALPHA: return void(u.combine[1] = e);
    case GL_RGB_SCALE: return void(u.scale[0] = f.v[0]);
    case GL_ALPHA_SCALE: return void(u.scale[1] = f.v[0]);
    case GL_SRC0_RGB: case GL_SRC1_RGB: case GL_SRC2_RGB: return void(u.source[0][what - GL_SRC0_RGB] = e);
    case GL_SRC0_ALPHA: case GL_SRC1_ALPHA: case GL_SRC2_ALPHA: return void(u.source[1][what - GL_SRC0_ALPHA] = e);
    case GL_OPERAND0_RGB: case GL_OPERAND1_RGB: case GL_OPERAND2_RGB: return void(u.operand[0][what - GL_OPERAND0_RGB] = e);
    case GL_OPERAND0_ALPHA: case GL_OPERAND1_ALPHA: case GL_OPERAND2_ALPHA: return void(u.operand[1][what - GL_OPERAND0_ALPHA] = e);
    }
    c->fail(GL_INVALID_ENUM);
}
template <typename T> void environments(GLenum t, GLenum w, const T* v) { const bool a = w == GL_TEXTURE_ENV_COLOR; const Four f = four(v, a ? 4 : 1, a); listed([=] { environment(t, w, f); }); }
void APIENTRY TexEnvfv(GLenum t, GLenum w, const GLfloat* v) { environments(t, w, v); }
void APIENTRY TexEnviv(GLenum t, GLenum w, const GLint* v) { environments(t, w, v); }
void APIENTRY TexEnvf(GLenum t, GLenum w, GLfloat v) { listed([=] { environment(t, w, {{v}}); }); }
void APIENTRY TexEnvi(GLenum t, GLenum w, GLint v) { TexEnvf(t, w, float(v)); }

void generate(GLenum coord, GLenum what, Four f) {
    NEED(c);
    CHANGED;
    if (coord - GL_S >= 4) return c->fail(GL_INVALID_ENUM);
    if (c->unit >= 8) return;
    auto& g = o.units[c->unit].gen[coord - GL_S];
    if (what == GL_TEXTURE_GEN_MODE) g.mode = GLenum(f.v[0]);
    else if (what == GL_OBJECT_PLANE) memcpy(g.object, f.v, 16);
    else if (what == GL_EYE_PLANE) times(turned(inverse(o.modelview.back())), f.v, g.eye);
    else c->fail(GL_INVALID_ENUM);
}
template <typename T> void generates(GLenum k, GLenum w, const T* v) { const Four f = four(v, w == GL_TEXTURE_GEN_MODE ? 1 : 4, false); listed([=] { generate(k, w, f); }); }
void APIENTRY TexGenfv(GLenum k, GLenum w, const GLfloat* v) { generates(k, w, v); }
void APIENTRY TexGendv(GLenum k, GLenum w, const GLdouble* v) { generates(k, w, v); }
void APIENTRY TexGeniv(GLenum k, GLenum w, const GLint* v) { generates(k, w, v); }
void APIENTRY TexGeni(GLenum k, GLenum w, GLint v) { generates(k, w, &v); }
void APIENTRY TexGenf(GLenum k, GLenum w, GLfloat v) { generates(k, w, &v); }
void APIENTRY TexGend(GLenum k, GLenum w, GLdouble v) { generates(k, w, &v); }

void APIENTRY AlphaFunc(GLenum f, GLclampf ref) { NEED(c); CHANGED; o.alpha = f, o.alpha_ref = std::clamp(ref, 0.f, 1.f); }
void APIENTRY ClipPlane(GLenum p, const GLdouble* v) {
    const Four f = four(v, 4, false);
    listed([=] { NEED(c); CHANGED; p - GL_CLIP_PLANE0 < 6 ? times(turned(inverse(o.modelview.back())), f.v, o.clip[p - GL_CLIP_PLANE0]) : c->fail(GL_INVALID_ENUM); });
}
void APIENTRY GetClipPlane(GLenum p, GLdouble* to) { NEED(c); if (p - GL_CLIP_PLANE0 < 6) std::copy(c->old.clip[p - GL_CLIP_PLANE0], c->old.clip[p - GL_CLIP_PLANE0] + 4, to); }

template <typename T>
void get_light(GLenum which, GLenum what, T* to) {
    NEED(c);
    if (which - GL_LIGHT0 >= 8) return c->fail(GL_INVALID_ENUM);
    const Light& l = c->old.lights[which - GL_LIGHT0];
    const float* from = what == GL_AMBIENT ? l.ambient : what == GL_DIFFUSE ? l.diffuse : what == GL_SPECULAR ? l.specular : what == GL_POSITION ? l.position : what == GL_SPOT_DIRECTION ? l.direction :
        what == GL_SPOT_EXPONENT ? &l.exponent : what == GL_SPOT_CUTOFF ? &l.cutoff : what >= GL_CONSTANT_ATTENUATION && what <= GL_QUADRATIC_ATTENUATION ? &l.fade[what - GL_CONSTANT_ATTENUATION] : nullptr;
    if (!from) return c->fail(GL_INVALID_ENUM);
    std::copy(from, from + light_size(what), to);
}
void APIENTRY GetLightfv(GLenum l, GLenum w, GLfloat* to) { get_light(l, w, to); }
void APIENTRY GetLightiv(GLenum l, GLenum w, GLint* to) { get_light(l, w, to); }
template <typename T>
void get_material(GLenum face, GLenum what, T* to) {
    NEED(c);
    const Material& m = c->old.material[face == GL_BACK];
    const float* from = what == GL_AMBIENT ? m.ambient : what == GL_DIFFUSE ? m.diffuse : what == GL_SPECULAR ? m.specular : what == GL_EMISSION ? m.emission : what == GL_SHININESS ? &m.shininess : nullptr;
    if (!from) return c->fail(GL_INVALID_ENUM);
    std::copy(from, from + (what == GL_SHININESS ? 1 : 4), to);
}
void APIENTRY GetMaterialfv(GLenum s, GLenum w, GLfloat* to) { get_material(s, w, to); }
void APIENTRY GetMaterialiv(GLenum s, GLenum w, GLint* to) { get_material(s, w, to); }
template <typename T>
void get_environment(GLenum what, T* to) {
    NEED(c);
    const OldUnit& u = c->old.units[std::min(c->unit, 7)];
    if (what == GL_TEXTURE_ENV_COLOR) std::copy(u.color, u.color + 4, to);
    else *to = what == GL_TEXTURE_ENV_MODE ? T(u.mode) : what == GL_COMBINE_RGB ? T(u.combine[0]) : what == GL_COMBINE_ALPHA ? T(u.combine[1]) : what == GL_RGB_SCALE ? T(u.scale[0]) : what == GL_ALPHA_SCALE ? T(u.scale[1]) : T(0);
}
void APIENTRY GetTexEnvfv(GLenum, GLenum w, GLfloat* to) { get_environment(w, to); }
void APIENTRY GetTexEnviv(GLenum, GLenum w, GLint* to) { get_environment(w, to); }
template <typename T>
void get_generate(GLenum coord, GLenum what, T* to) {
    NEED(c);
    if (coord - GL_S >= 4) return c->fail(GL_INVALID_ENUM);
    const auto& g = c->old.units[std::min(c->unit, 7)].gen[coord - GL_S];
    if (what == GL_TEXTURE_GEN_MODE) *to = T(g.mode);
    else std::copy(what == GL_OBJECT_PLANE ? g.object : g.eye, (what == GL_OBJECT_PLANE ? g.object : g.eye) + 4, to);
}
void APIENTRY GetTexGenfv(GLenum k, GLenum w, GLfloat* to) { get_generate(k, w, to); }
void APIENTRY GetTexGeniv(GLenum k, GLenum w, GLint* to) { get_generate(k, w, to); }
void APIENTRY GetTexGendv(GLenum k, GLenum w, GLdouble* to) { get_generate(k, w, to); }

// ---- keeping and bringing back ---------------------------------------------------------------------

void APIENTRY PushAttrib(GLbitfield what) {
    NEED(c);
    Old& o = c->old;
    if (o.pushed.size() >= 16) return c->fail(GL_STACK_OVERFLOW);
    std::vector<std::function<void()>> back;
    auto keep = [&](GLbitfield bits, auto&... x) { if (what & bits) back.push_back([=, ... p = &x, ... v = x] { ((void)(*p = v), ...); }); };
    auto ones = [&](GLbitfield bits, std::initializer_list<GLenum> all) { if (what & bits) for (GLenum e : all) back.push_back([c, e, v = c->enabled(e)] { c->on[e] = v; }); };
    struct Colors { bool m[8][4]; };
    if (what & GL_CURRENT_BIT) {
        std::vector<Context::Value> v(c->attribute, c->attribute + 16);
        back.push_back([c, v] { std::copy(v.begin(), v.end(), c->attribute); });
    }
    keep(GL_CURRENT_BIT, o.raster);
    if (what & GL_ENABLE_BIT) {
        keep(GL_ENABLE_BIT, c->on);
        for (OldUnit& u : o.units) keep(GL_ENABLE_BIT, u.on);
    }
    ones(GL_COLOR_BUFFER_BIT, {GL_BLEND, GL_ALPHA_TEST, GL_DITHER, GL_COLOR_LOGIC_OP, GL_INDEX_LOGIC_OP});
    ones(GL_DEPTH_BUFFER_BIT, {GL_DEPTH_TEST}), ones(GL_STENCIL_BUFFER_BIT, {GL_STENCIL_TEST}), ones(GL_SCISSOR_BIT, {GL_SCISSOR_TEST}), ones(GL_FOG_BIT, {GL_FOG});
    ones(GL_POLYGON_BIT, {GL_CULL_FACE, GL_POLYGON_OFFSET_FILL, GL_POLYGON_OFFSET_LINE, GL_POLYGON_OFFSET_POINT, GL_POLYGON_SMOOTH, GL_POLYGON_STIPPLE});
    ones(GL_LIGHTING_BIT, {GL_LIGHTING, GL_COLOR_MATERIAL, GL_LIGHT0, GL_LIGHT1, GL_LIGHT2, GL_LIGHT3, GL_LIGHT4, GL_LIGHT5, GL_LIGHT6, GL_LIGHT7});
    ones(GL_TRANSFORM_BIT, {GL_NORMALIZE, GL_RESCALE_NORMAL, GL_CLIP_PLANE0, GL_CLIP_PLANE1, GL_CLIP_PLANE2, GL_CLIP_PLANE3, GL_CLIP_PLANE4, GL_CLIP_PLANE5});
    ones(GL_LINE_BIT, {GL_LINE_SMOOTH, GL_LINE_STIPPLE}), ones(GL_POINT_BIT, {GL_POINT_SMOOTH});
    if (what & GL_COLOR_BUFFER_BIT) {
        Colors m;
        memcpy(m.m, c->color_mask, sizeof m.m);
        back.push_back([c, m] { memcpy(c->color_mask, m.m, sizeof m.m); });
        const std::vector<float> v{c->clear_color[0], c->clear_color[1], c->clear_color[2], c->clear_color[3], c->blend_color[0], c->blend_color[1], c->blend_color[2], c->blend_color[3]};
        back.push_back([c, v] { std::copy(v.begin(), v.begin() + 4, c->clear_color), std::copy(v.begin() + 4, v.end(), c->blend_color); });
    }
    keep(GL_COLOR_BUFFER_BIT, c->blend_src, c->blend_dst, c->blend_src_alpha, c->blend_dst_alpha, c->blend_op, c->blend_op_alpha, o.alpha, o.alpha_ref);
    if (what & GL_COLOR_BUFFER_BIT) {
        const GLenum d = c->draw_to ? c->draw_to->draw[0] : c->window_draw;
        back.push_back([c, d] { (c->draw_to ? c->draw_to->draw[0] : c->window_draw) = d; });
    }
    keep(GL_DEPTH_BUFFER_BIT, c->depth_func, c->clear_depth, c->depth_mask);
    keep(GL_STENCIL_BUFFER_BIT, c->stencil[0], c->stencil[1], c->clear_stencil);
    keep(GL_POLYGON_BIT, c->cull, c->front, c->polygon, c->offset_factor, c->offset_units);
    if (what & GL_VIEWPORT_BIT) for (int& v : c->viewport) keep(GL_VIEWPORT_BIT, v);
    keep(GL_VIEWPORT_BIT, c->depth_range[0], c->depth_range[1]);
    if (what & GL_SCISSOR_BIT) for (int& v : c->scissor) keep(GL_SCISSOR_BIT, v);
    keep(GL_LIST_BIT, o.list_base), keep(GL_TRANSFORM_BIT, o.matrix_mode);
    if (what & GL_TRANSFORM_BIT) for (auto& p : o.clip) for (float& v : p) keep(GL_TRANSFORM_BIT, v);
    keep(GL_FOG_BIT, o.fog_mode, o.fog_from, o.fog_density, o.fog_start, o.fog_end, o.fog_color[0], o.fog_color[1], o.fog_color[2], o.fog_color[3]);
    if (what & GL_LIGHTING_BIT) for (Light& l : o.lights) keep(GL_LIGHTING_BIT, l);
    keep(GL_LIGHTING_BIT, o.material[0], o.material[1], o.scene[0], o.scene[1], o.scene[2], o.scene[3], o.local_viewer, o.two_sides, o.separate, o.color_face, o.color_mode, o.shade);
    keep(GL_PIXEL_MODE_BIT, o.zoom[0], o.zoom[1], c->window_read);
    if (what & GL_PIXEL_MODE_BIT) for (int i = 0; i < 4; ++i) keep(GL_PIXEL_MODE_BIT, o.scale[i], o.bias[i]);
    if (what & GL_TEXTURE_BIT) {
        for (OldUnit& u : o.units) keep(GL_TEXTURE_BIT, u);
        for (int i = 0; i < 8; ++i) {
            for (int k = 0; k < kTargets; ++k) if (auto t = c->units[i].t[k]) back.push_back([t, s = t->s, b = t->base, m = t->max] { t->s = s, t->base = b, t->max = m; });
            keep(GL_TEXTURE_BIT, c->units[i]);
        }
        keep(GL_TEXTURE_BIT, c->unit);
    }
    o.pushed.push_back([back] { for (auto& f : back) f(); });
}
void APIENTRY PopAttrib() {
    NEED(c);
    CHANGED;
    if (o.pushed.empty()) return c->fail(GL_STACK_UNDERFLOW);
    const auto f = std::move(o.pushed.back());
    o.pushed.pop_back(), f();
}
void APIENTRY PushClientAttrib(GLbitfield what) {
    NEED(c);
    if (c->old.pushed_client.size() >= 16) return c->fail(GL_STACK_OVERFLOW);
    const auto a = c->array;
    c->old.pushed_client.push_back([=, pack = c->pack, unpack = c->unpack, kept = *a, name = c->array_name, bound = c->bound[GL_ARRAY_BUFFER], unit = c->old.client_unit] {
        if (what & GL_CLIENT_PIXEL_STORE_BIT) c->pack = pack, c->unpack = unpack;
        if (what & GL_CLIENT_VERTEX_ARRAY_BIT) *a = kept, c->array = a, c->array_name = name, c->bound[GL_ARRAY_BUFFER] = bound, c->old.client_unit = unit;
    });
}
void APIENTRY PopClientAttrib() {
    NEED(c);
    auto& all = c->old.pushed_client;
    if (all.empty()) return c->fail(GL_STACK_UNDERFLOW);
    const auto f = std::move(all.back());
    all.pop_back(), f();
}

// ---- pictures at the raster position ------------------------------------------------------------------

// A texture's rectangle on the window's, with the state there is but without its matrices and pictures.
void place(const std::shared_ptr<Texture>& t, float x, float y, float w, float h, const float color[4], bool bits) {
    NEED(c);
    Device& d = *Device::get();
    Lock l(d);
    static std::shared_ptr<Program>* const programs = new std::shared_ptr<Program>[2];  // never freed: when a process ends, it is too late for Direct3D
    auto& p = programs[bits];
    if (!p) p = build("in vec4 at; in vec4 ink; out vec2 st; out vec4 tint; void main() { st = at.xy; tint = ink; gl_Position = vec4(at.z, at.w, ink.w, 1.0); }",
                      bits ? "uniform sampler2D t; in vec2 st; in vec4 tint; out vec4 c; void main() { if (texture(t, st).a < 0.5) discard; c = vec4(tint.rgb, 1.0); }"
                           : "uniform sampler2D t; in vec2 st; out vec4 c; void main() { c = texture(t, st); }");
    if (!p) return;
    const Targets on = drawn_on(*c, d);
    const float W = float(on.w), H = float(on.h), z = c->old.raster.at[2] * 2 - 1;
    const float l0 = 2 * x / W - 1, r0 = 2 * (x + w) / W - 1, b0 = 2 * y / H - 1, t0 = 2 * (y + h) / H - 1;
    const float v[4][8] = {{0, 0, l0, b0, color[0], color[1], color[2], z}, {1, 0, r0, b0, color[0], color[1], color[2], z}, {1, 1, r0, t0, color[0], color[1], color[2], z}, {0, 1, l0, t0, color[0], color[1], color[2], z}};
    auto a = std::make_shared<VertexArray>();
    for (auto& i : p->l.attributes) {
        Attribute& k = a->a[i.location];
        k.on = true, k.stride = 32, k.pointer = reinterpret_cast<const u_char*>(v) + (i.name == "at" ? 0 : 16);
    }
    int port[4];
    std::copy(c->viewport, c->viewport + 4, port);
    double range[2] = {c->depth_range[0], c->depth_range[1]};
    const auto before = std::exchange(c->array, a);
    const auto program = std::exchange(c->program, p);
    const auto picture = std::exchange(c->units[0].t[1], t);
    const auto how = std::exchange(c->units[0].sampler, nullptr);
    const bool cull = std::exchange(c->on[GL_CULL_FACE], false);
    const GLenum fill = std::exchange(c->polygon, GLenum(GL_FILL));
    c->viewport[0] = c->viewport[1] = 0, c->viewport[2] = on.w, c->viewport[3] = on.h, c->depth_range[0] = 0, c->depth_range[1] = 1;
    draw({GL_QUADS, 0, 4});
    std::copy(port, port + 4, c->viewport), c->depth_range[0] = range[0], c->depth_range[1] = range[1];
    c->array = before, c->program = program, c->units[0].t[1] = picture, c->units[0].sampler = how, c->on[GL_CULL_FACE] = cull, c->polygon = fill;
}
std::shared_ptr<Texture> picture(int w, int h, const u_char* rgba) {
    Device& d = *Device::get();
    Lock l(d);
    auto t = std::make_shared<Texture>();
    t->target = GL_TEXTURE_2D, t->s.min = t->s.mag = GL_NEAREST, t->s.wrap[0] = t->s.wrap[1] = GL_CLAMP_TO_EDGE;
    if (!t->make(d, texture_format(GL_RGBA8), w, h, 1, 1)) return nullptr;
    t->present = 1;
    d.context->UpdateSubresource(t->gpu.get(), 0, nullptr, rgba, UINT(w) * 4, 0);
    return t;
}
void APIENTRY Bitmap(GLsizei w, GLsizei h, GLfloat ox, GLfloat oy, GLfloat mx, GLfloat my, const GLubyte* bits) {
    NEED(c);
    if (w < 0 || h < 0) return c->fail(GL_INVALID_VALUE);
    std::shared_ptr<Texture> t;
    const auto& s = c->unpack;
    const size_t row = (size_t(s.row ? s.row : w) + 7) / 8, step = (row + s.alignment - 1) / s.alignment * s.alignment;
    if (w && h && bits) {
        std::vector<u_char> p(size_t(w) * h * 4);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int at = x + s.skip_pixels;
                if (bits[(y + s.skip_rows) * step + at / 8] >> (7 - at % 8) & 1) memset(&p[(size_t(y) * w + x) * 4], 255, 4);
            }
        t = picture(w, h, p.data());
    }
    listed([=] {
        NEED(c);
        auto& r = c->old.raster;
        if (!r.good) return;
        if (t) place(t, floorf(r.at[0] - ox + 0.001f), floorf(r.at[1] - oy + 0.001f), float(w), float(h), r.color, true);
        r.at[0] += mx, r.at[1] += my;
    });
}
void APIENTRY DrawPixels(GLsizei w, GLsizei h, GLenum format, GLenum type, const void* data) {
    NEED(c);
    if (w < 0 || h < 0) return c->fail(GL_INVALID_VALUE);
    if (format == GL_DEPTH_COMPONENT || format == GL_STENCIL_INDEX || format == GL_COLOR_INDEX) return say("[pntgl] glDrawPixels of %04x is not there yet", format);
    const int bytes = pixel_bytes(format, type);
    if (!bytes) return c->fail(GL_INVALID_ENUM);
    size_t row, image;
    const u_char* from = c->pixels(c->unpack, GL_PIXEL_UNPACK_BUFFER, data, w, h, 1, bytes, &row, &image);
    if (!from || !w || !h) return;
    std::vector<u_char> p(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y) convert({format, type}, from + y * row, {GL_RGBA, GL_UNSIGNED_BYTE}, &p[size_t(y) * w * 4], w, GL_RGBA);
    const Old& o = c->old;
    for (int k = 0; k < 4; ++k)
        if (o.scale[k] != 1 || o.bias[k] != 0) for (size_t i = size_t(k); i < p.size(); i += 4) p[i] = u_char(lrintf(std::clamp(float(p[i]) * o.scale[k] / 255 + o.bias[k], 0.f, 1.f) * 255));
    const auto t = picture(w, h, p.data());
    listed([=] { NEED(c); Old& o = c->old; if (o.raster.good && t) place(t, o.raster.at[0], o.raster.at[1], float(w) * o.zoom[0], float(h) * o.zoom[1], o.raster.color, false); });
}
void APIENTRY CopyPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum what) {
    NEED(c);
    if (what != GL_COLOR) return say("[pntgl] glCopyPixels of %04x is not there yet", what);
    if (w <= 0 || h <= 0 || !c->old.raster.good) return;
    Device& d = *Device::get();
    Lock l(d);
    const std::vector<u_char> none(size_t(w) * h * 4);
    const auto t = picture(w, h, none.data());
    const auto& r = c->old.raster;
    if (t && copy_to_texture(*c, d, *t, 0, 0, 0, 0, x, y, w, h)) place(t, r.at[0], r.at[1], float(w) * c->old.zoom[0], float(h) * c->old.zoom[1], r.color, false);
}
void APIENTRY PixelZoom(GLfloat x, GLfloat y) { NEED(c); c->old.zoom[0] = x, c->old.zoom[1] = y; }
void APIENTRY PixelTransferf(GLenum what, GLfloat v) {
    NEED(c);
    static const GLenum scales[] = {GL_RED_SCALE, GL_GREEN_SCALE, GL_BLUE_SCALE, GL_ALPHA_SCALE}, biases[] = {GL_RED_BIAS, GL_GREEN_BIAS, GL_BLUE_BIAS, GL_ALPHA_BIAS};
    for (int i = 0; i < 4; ++i) if (what == scales[i]) c->old.scale[i] = v; else if (what == biases[i]) c->old.bias[i] = v;
}
void APIENTRY PixelTransferi(GLenum what, GLint v) { PixelTransferf(what, float(v)); }

// ---- curves and surfaces ---------------------------------------------------------------------------------

int map_size(GLenum target) {  // how many numbers a point has
    static const int sizes[] = {4, 1, 3, 1, 2, 3, 4, 3, 4};  // COLOR_4, INDEX, NORMAL, TEXTURE_COORD_1 to 4, VERTEX_3, VERTEX_4
    const GLenum i = target >= GL_MAP2_COLOR_4 ? target - GL_MAP2_COLOR_4 : target - GL_MAP1_COLOR_4;
    return i < 9 ? sizes[i] : 0;
}
template <typename T>
void map(GLenum target, T u1, T u2, int us, int un, T v1, T v2, int vs, int vn, const T* p) {
    NEED(c);
    const int size = map_size(target);
    if (!size) return c->fail(GL_INVALID_ENUM);
    if (u1 == u2 || v1 == v2 || un < 1 || vn < 1 || un > 30 || vn > 30) return c->fail(GL_INVALID_VALUE);
    Old::Map m;
    m.order[0] = un, m.order[1] = vn, m.size = size, m.from[0] = float(u1), m.to[0] = float(u2), m.from[1] = float(v1), m.to[1] = float(v2);
    for (int i = 0; i < un; ++i) for (int j = 0; j < vn; ++j) for (int k = 0; k < size; ++k) m.points.push_back(float(p[i * us + j * vs + k]));
    listed([=] { NEED(c); c->old.maps[target] = m; });
}
void APIENTRY Map1f(GLenum t, GLfloat a, GLfloat b, GLint s, GLint n, const GLfloat* p) { map(t, a, b, s, n, 0.f, 1.f, 0, 1, p); }
void APIENTRY Map1d(GLenum t, GLdouble a, GLdouble b, GLint s, GLint n, const GLdouble* p) { map(t, a, b, s, n, 0., 1., 0, 1, p); }
void APIENTRY Map2f(GLenum t, GLfloat a, GLfloat b, GLint s, GLint n, GLfloat e, GLfloat f, GLint q, GLint m, const GLfloat* p) { map(t, a, b, s, n, e, f, q, m, p); }
void APIENTRY Map2d(GLenum t, GLdouble a, GLdouble b, GLint s, GLint n, GLdouble e, GLdouble f, GLint q, GLint m, const GLdouble* p) { map(t, a, b, s, n, e, f, q, m, p); }
// The point at u, v, and where asked the ways it goes with each.
void point(const Old::Map& m, float u, float v, float* to, float* du = nullptr, float* dv = nullptr) {
    float weight[2][30], slope[2][30];
    const float at[2] = {(u - m.from[0]) / (m.to[0] - m.from[0]), (v - m.from[1]) / (m.to[1] - m.from[1])};
    for (int k = 0; k < 2; ++k) {
        const int n = m.order[k];
        float low[30] = {1};  // of one degree less
        weight[k][0] = 1;
        for (int d = 1; d < n; ++d) {
            memcpy(low, weight[k], sizeof(float) * size_t(d));
            weight[k][d] = 0;
            for (int i = d; i >= 0; --i) weight[k][i] = (i < d ? low[i] * (1 - at[k]) : 0) + (i ? low[i - 1] * at[k] : 0);
        }
        for (int i = 0; i < n; ++i) slope[k][i] = float(n - 1) * ((i ? low[i - 1] : 0) - (i < n - 1 ? low[i] : 0));
        if (n == 1) slope[k][0] = 0;
    }
    for (int s = 0; s < m.size; ++s) {
        float p = 0, a = 0, b = 0;
        for (int i = 0; i < m.order[0]; ++i)
            for (int j = 0; j < m.order[1]; ++j) {
                const float x = m.points[size_t(i * m.order[1] + j) * size_t(m.size) + size_t(s)];
                p += x * weight[0][i] * weight[1][j], a += x * slope[0][i] * weight[1][j], b += x * weight[0][i] * slope[1][j];
            }
        to[s] = p;
        if (du) du[s] = a, dv[s] = b;
    }
}
void evaluate(GLenum first, float u, float v) {
    NEED(c);
    Old& o = c->old;
    auto on = [&](int i) -> const Old::Map* { const auto m = o.maps.find(first + GLenum(i)); return m != o.maps.end() && c->enabled(first + GLenum(i)) ? &m->second : nullptr; };
    float p[4] = {0, 0, 0, 1};
    if (auto m = on(0)) point(*m, u, v, p), give(kColor, p[0], p[1], p[2], p[3]);
    for (int i = 6; i >= 3; --i)
        if (auto m = on(i)) { float t[4] = {0, 0, 0, 1}; point(*m, u, v, t), give(kTexture, t[0], t[1], t[2], t[3]); break; }
    const Old::Map* m = on(8) ? on(8) : on(7);
    float du[4] = {}, dv[4] = {};
    p[0] = p[1] = p[2] = 0, p[3] = 1;
    if (m) point(*m, u, v, p, du, dv);
    if (first == GL_MAP2_COLOR_4 && c->enabled(GL_AUTO_NORMAL) && m) {
        float n[3] = {du[1] * dv[2] - du[2] * dv[1], du[2] * dv[0] - du[0] * dv[2], du[0] * dv[1] - du[1] * dv[0]};
        const float size = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (size > 0) give(kNormal, n[0] / size, n[1] / size, n[2] / size, 1);
    } else if (auto k = on(2)) { float n[4]; point(*k, u, v, n), give(kNormal, n[0], n[1], n[2], 1); }
    if (m) give(kVertex, p[0], p[1], p[2], p[3]);
}
void APIENTRY EvalCoord1f(GLfloat u) { evaluate(GL_MAP1_COLOR_4, u, 0); }
void APIENTRY EvalCoord1d(GLdouble u) { EvalCoord1f(float(u)); }
void APIENTRY EvalCoord1fv(const GLfloat* u) { EvalCoord1f(*u); }
void APIENTRY EvalCoord1dv(const GLdouble* u) { EvalCoord1f(float(*u)); }
void APIENTRY EvalCoord2f(GLfloat u, GLfloat v) { evaluate(GL_MAP2_COLOR_4, u, v); }
void APIENTRY EvalCoord2d(GLdouble u, GLdouble v) { EvalCoord2f(float(u), float(v)); }
void APIENTRY EvalCoord2fv(const GLfloat* u) { EvalCoord2f(u[0], u[1]); }
void APIENTRY EvalCoord2dv(const GLdouble* u) { EvalCoord2f(float(u[0]), float(u[1])); }
void APIENTRY MapGrid2f(GLint n, GLfloat a, GLfloat b, GLint m, GLfloat e, GLfloat f) { NEED(c); Old& o = c->old; o.steps[0] = std::max(n, 1), o.steps[1] = std::max(m, 1), o.grid[0][0] = a, o.grid[0][1] = b, o.grid[1][0] = e, o.grid[1][1] = f; }
void APIENTRY MapGrid2d(GLint n, GLdouble a, GLdouble b, GLint m, GLdouble e, GLdouble f) { MapGrid2f(n, float(a), float(b), m, float(e), float(f)); }
void APIENTRY MapGrid1f(GLint n, GLfloat a, GLfloat b) { NEED(c); Old& o = c->old; o.steps[0] = std::max(n, 1), o.grid[0][0] = a, o.grid[0][1] = b; }
void APIENTRY MapGrid1d(GLint n, GLdouble a, GLdouble b) { MapGrid1f(n, float(a), float(b)); }
float grid(const Old& o, int k, int i) { return i == o.steps[k] ? o.grid[k][1] : o.grid[k][0] + float(i) * (o.grid[k][1] - o.grid[k][0]) / float(o.steps[k]); }
void APIENTRY EvalPoint1(GLint i) { NEED(c); EvalCoord1f(grid(c->old, 0, i)); }
void APIENTRY EvalPoint2(GLint i, GLint j) { NEED(c); EvalCoord2f(grid(c->old, 0, i), grid(c->old, 1, j)); }
void APIENTRY EvalMesh1(GLenum mode, GLint a, GLint b) { Begin(mode == GL_POINT ? GL_POINTS : GL_LINE_STRIP); for (int i = a; i <= b; ++i) EvalPoint1(i); End(); }
void APIENTRY EvalMesh2(GLenum mode, GLint a, GLint b, GLint e, GLint f) {
    if (mode == GL_FILL) for (int j = e; j < f; ++j) { Begin(GL_QUAD_STRIP); for (int i = a; i <= b; ++i) EvalPoint2(i, j), EvalPoint2(i, j + 1); End(); }
    else if (mode == GL_LINE) {
        for (int j = e; j <= f; ++j) { Begin(GL_LINE_STRIP); for (int i = a; i <= b; ++i) EvalPoint2(i, j); End(); }
        for (int i = a; i <= b; ++i) { Begin(GL_LINE_STRIP); for (int j = e; j <= f; ++j) EvalPoint2(i, j); End(); }
    } else { Begin(GL_POINTS); for (int j = e; j <= f; ++j) for (int i = a; i <= b; ++i) EvalPoint2(i, j); End(); }
}

// ---- finding what is under the mouse -----------------------------------------------------------------------

void end_hit(Old& o) {
    if (!o.hit) return;
    o.hit = false, ++o.hit_count;
    o.hits.push_back(GLuint(o.names.size())), o.hits.push_back(GLuint(double(o.nearest) * 4294967295.)), o.hits.push_back(GLuint(double(o.farthest) * 4294967295.));
    o.hits.insert(o.hits.end(), o.names.begin(), o.names.end());
    o.nearest = 1, o.farthest = 0;
}
void APIENTRY SelectBuffer(GLsizei n, GLuint* to) { NEED(c); c->old.select = to, c->old.select_room = n; }
void APIENTRY FeedbackBuffer(GLsizei, GLenum, GLfloat*) {}
GLint APIENTRY RenderMode(GLenum mode) {
    NEED(c) 0;
    Old& o = c->old;
    int r = 0;
    if (o.render == GL_SELECT) {
        end_hit(o);
        const bool fits = o.hits.size() <= size_t(o.select_room);
        if (o.select) std::copy_n(o.hits.begin(), std::min(o.hits.size(), size_t(o.select_room)), o.select);
        r = fits ? o.hit_count : -1;
    }
    if (mode == GL_FEEDBACK) say("[pntgl] glRenderMode of GL_FEEDBACK is not there yet");
    o.render = mode, o.names.clear(), o.hits.clear(), o.hit_count = 0, o.hit = false, o.nearest = 1, o.farthest = 0;
    return r;
}
void APIENTRY InitNames() { NEED(c); end_hit(c->old), c->old.names.clear(); }
void APIENTRY PushName(GLuint n) { NEED(c); if (c->old.render != GL_SELECT) return; end_hit(c->old), c->old.names.size() < 64 ? c->old.names.push_back(n) : c->fail(GL_STACK_OVERFLOW); }
void APIENTRY PopName() { NEED(c); if (c->old.render != GL_SELECT) return; end_hit(c->old), c->old.names.empty() ? c->fail(GL_STACK_UNDERFLOW) : c->old.names.pop_back(); }
void APIENTRY LoadName(GLuint n) { NEED(c); if (c->old.render != GL_SELECT) return; end_hit(c->old), c->old.names.empty() ? c->fail(GL_INVALID_OPERATION) : void(c->old.names.back() = n); }
void APIENTRY PassThrough(GLfloat) {}

// ---- things nobody misses ------------------------------------------------------------------------------------

void APIENTRY LineStipple(GLint, GLushort) {}
void APIENTRY PolygonStipple(const GLubyte*) {}
void APIENTRY GetPolygonStipple(GLubyte* to) { memset(to, 255, 128); }
void APIENTRY LogicOp(GLenum) {}
void APIENTRY ClearAccum(GLfloat, GLfloat, GLfloat, GLfloat) {}
void APIENTRY Accum(GLenum, GLfloat) { say("[pntgl] there is no accumulation buffer"); }
void APIENTRY ClearIndex(GLfloat) {}
void APIENTRY IndexMask(GLuint) {}
void APIENTRY PixelMapfv(GLenum, GLsizei, const GLfloat*) {}
void APIENTRY PixelMapuiv(GLenum, GLsizei, const GLuint*) {}
void APIENTRY PixelMapusv(GLenum, GLsizei, const GLushort*) {}
GLboolean APIENTRY AreTexturesResident(GLsizei, const GLuint*, GLboolean*) { return 1; }
void APIENTRY PrioritizeTextures(GLsizei, const GLuint*, const GLclampf*) {}

}  // namespace

bool sets_unit(Context& c, GLenum what, int on) {
    switch (what) {
    case GL_TEXTURE_1D: case GL_TEXTURE_2D: case GL_TEXTURE_3D: case GL_TEXTURE_CUBE_MAP: case GL_TEXTURE_RECTANGLE:
    case GL_TEXTURE_GEN_S: case GL_TEXTURE_GEN_T: case GL_TEXTURE_GEN_R: case GL_TEXTURE_GEN_Q: break;
    case GL_COLOR_MATERIAL:  // what it has given stays
        if (!on && c.enabled(what)) {
            Old& o = c.old;
            const Four f = four(c.attribute[3].f, 4, false);
            material(o.color_face, o.color_mode, f);
        }
        return false;
    default: return false;
    }
    if (c.unit >= 8) return on >= 0;
    bool& b = c.old.units[c.unit].on[what];
    if (on >= 0) b = on != 0;
    return on >= 0 || b;
}

int old_value(Context& c, GLenum what, double* v) {
    const Old& o = c.old;
    auto many = [&](const float* from, int n) { return std::copy(from, from + n, v), n; };
    switch (what) {
    case GL_MODELVIEW_MATRIX: return many(o.modelview.back().m, 16);
    case GL_PROJECTION_MATRIX: return many(o.projection.back().m, 16);
    case GL_TEXTURE_MATRIX: return many(o.texture[std::min(c.unit, 7)].back().m, 16);
    case GL_TRANSPOSE_MODELVIEW_MATRIX: return many(turned(o.modelview.back()).m, 16);
    case GL_TRANSPOSE_PROJECTION_MATRIX: return many(turned(o.projection.back()).m, 16);
    case GL_MATRIX_MODE: return *v = o.matrix_mode, 1;
    case GL_MODELVIEW_STACK_DEPTH: return *v = double(o.modelview.size()), 1;
    case GL_PROJECTION_STACK_DEPTH: return *v = double(o.projection.size()), 1;
    case GL_TEXTURE_STACK_DEPTH: return *v = double(o.texture[std::min(c.unit, 7)].size()), 1;
    case GL_ATTRIB_STACK_DEPTH: return *v = double(o.pushed.size()), 1;
    case GL_CLIENT_ATTRIB_STACK_DEPTH: return *v = double(o.pushed_client.size()), 1;
    case GL_MAX_MODELVIEW_STACK_DEPTH: case GL_MAX_PROJECTION_STACK_DEPTH: case GL_MAX_TEXTURE_STACK_DEPTH: case GL_MAX_LIST_NESTING: case GL_MAX_NAME_STACK_DEPTH: return *v = 64, 1;
    case GL_MAX_ATTRIB_STACK_DEPTH: case GL_MAX_CLIENT_ATTRIB_STACK_DEPTH: return *v = 16, 1;
    case GL_MAX_LIGHTS: case GL_MAX_TEXTURE_UNITS: case GL_MAX_TEXTURE_COORDS: return *v = 8, 1;
    case GL_MAX_CLIP_PLANES: return *v = 6, 1;
    case GL_MAX_EVAL_ORDER: return *v = 30, 1;
    case GL_CURRENT_COLOR: return many(c.attribute[3].f, 4);
    case GL_CURRENT_SECONDARY_COLOR: return many(c.attribute[4].f, 4);
    case GL_CURRENT_NORMAL: return many(c.attribute[2].f, 3);
    case GL_CURRENT_TEXTURE_COORDS: return many(c.attribute[8 + std::min(c.unit, 7)].f, 4);
    case GL_CURRENT_RASTER_POSITION: many(o.raster.at, 3); return v[3] = 1, 4;
    case GL_CURRENT_RASTER_COLOR: return many(o.raster.color, 4);
    case GL_CURRENT_RASTER_POSITION_VALID: return *v = o.raster.good, 1;
    case GL_SHADE_MODEL: return *v = o.shade, 1;
    case GL_ALPHA_TEST_FUNC: return *v = o.alpha, 1;
    case GL_ALPHA_TEST_REF: return *v = o.alpha_ref, 1;
    case GL_FOG_MODE: return *v = o.fog_mode, 1;
    case GL_FOG_DENSITY: return *v = o.fog_density, 1;
    case GL_FOG_START: return *v = o.fog_start, 1;
    case GL_FOG_END: return *v = o.fog_end, 1;
    case GL_FOG_COLOR: return many(o.fog_color, 4);
    case GL_LIGHT_MODEL_AMBIENT: return many(o.scene, 4);
    case GL_LIGHT_MODEL_TWO_SIDE: return *v = o.two_sides, 1;
    case GL_LIGHT_MODEL_LOCAL_VIEWER: return *v = o.local_viewer, 1;
    case GL_COLOR_MATERIAL_FACE: return *v = o.color_face, 1;
    case GL_COLOR_MATERIAL_PARAMETER: return *v = o.color_mode, 1;
    case GL_LIST_BASE: return *v = o.list_base, 1;
    case GL_LIST_INDEX: return *v = o.list ? o.list_name : 0, 1;
    case GL_LIST_MODE: return *v = o.list ? o.also_run ? GL_COMPILE_AND_EXECUTE : GL_COMPILE : 0, 1;
    case GL_RENDER_MODE: return *v = o.render, 1;
    case GL_NAME_STACK_DEPTH: return *v = double(o.names.size()), 1;
    case GL_CLIENT_ACTIVE_TEXTURE: return *v = GL_TEXTURE0 + o.client_unit, 1;
    case GL_ZOOM_X: return *v = o.zoom[0], 1;
    case GL_ZOOM_Y: return *v = o.zoom[1], 1;
    case GL_RGBA_MODE: return *v = 1, 1;
    case GL_INDEX_MODE: case GL_AUX_BUFFERS: case GL_INDEX_BITS: case GL_ACCUM_RED_BITS: case GL_ACCUM_GREEN_BITS: case GL_ACCUM_BLUE_BITS: case GL_ACCUM_ALPHA_BITS: return *v = 0, 1;
    }
    if (const int s = client_slot(c, what); s >= 0) return *v = c.array->a[s].on, 1;
    return 0;
}

// ---- the shader for a state ----------------------------------------------------------------------------------

namespace {

struct Key {  // all that changes the text
    u_char light = 0, lights = 0, spots = 0, near_lights = 0, local = 0, two = 0, separate = 0, normalize = 0, colors = 0 /*1 ambient, 2 diffuse, 4 specular, 8 emission*/, color_front = 0, color_back = 0;
    u_char flat = 0, fog = 0, fog_given = 0, alpha = 0, clip = 0, second = 0;
    struct Unit { u_char target = 0, base = 0, gen[4] = {}; u_short mode = 0, combine[2] = {}, source[2][3] = {}, operand[2][3] = {}; u_char scale[2] = {}; } u[8];
};
const char* const kTexels[] = {"", "sampler1D", "sampler2D", "sampler3D", "samplerCube", "sampler2DRect"};

std::string number(double v) { char b[32]; snprintf(b, sizeof b, "%.1f", v); return b; }

std::string vertex_text(const Key& k) {
    std::string t = "uniform vec4 old_scene, old_ambient[8], old_diffuse[8], old_specular[8], old_position[8], old_spot[8], old_fade[8];\n"
                    "uniform vec4 old_m_ambient[2], old_m_diffuse[2], old_m_specular[2], old_m_emission[2], old_object[32], old_eye[32], old_clip[6];\n";
    const std::string how = k.flat ? "flat " : "";
    t += how + "out vec4 color; " + how + "out vec4 second; " + how + "out vec4 color_back; " + how + "out vec4 second_back; out float fog;\n";
    for (int i = 0; i < 8; ++i) if (k.u[i].target) t += "out vec4 st" + std::to_string(i) + ";\n";
    for (int i = 0; i < 6; ++i) if (k.clip >> i & 1) t += "out float cut" + std::to_string(i) + ";\n";
    if (k.light) {
        t += "vec4 lit(vec3 n, vec3 eye, int side, bool own, out vec4 shine) {\n";
        auto of = [&](int bit, const char* name) { return k.colors & bit ? std::string("(own ? gl_Color : ") + name + "[side])" : std::string(name) + "[side]"; };
        t += "  vec4 ambient = " + of(1, "old_m_ambient") + ", diffuse = " + of(2, "old_m_diffuse") + ", specular = " + of(4, "old_m_specular") + ", emission = " + of(8, "old_m_emission") + ";\n";
        t += "  vec3 all = emission.rgb + ambient.rgb * old_scene.rgb, bright = vec3(0.0), l, h; float fade, d, s; shine = vec4(0.0);\n";
        t += std::string("  vec3 v = ") + (k.local ? "normalize(-eye)" : "vec3(0.0, 0.0, 1.0)") + ";\n";
        for (int i = 0; i < 8; ++i) {
            if (!(k.lights >> i & 1)) continue;
            const std::string at = "[" + std::to_string(i) + "]";
            if (k.near_lights >> i & 1)
                t += "  l = old_position" + at + ".xyz / old_position" + at + ".w - eye; d = length(l); l = l / max(d, 1e-9); fade = 1.0 / (old_fade" + at + ".x + d * (old_fade" + at + ".y + d * old_fade" + at + ".z));\n";
            else t += "  l = normalize(old_position" + at + ".xyz); fade = 1.0;\n";
            if (k.spots >> i & 1) t += "  s = dot(-l, normalize(old_spot" + at + ".xyz)); fade = s < old_fade" + at + ".w ? 0.0 : fade * pow(max(s, 1e-6), old_spot" + at + ".w);\n";
            t += "  d = max(dot(n, l), 0.0); all += fade * (ambient.rgb * old_ambient" + at + ".rgb + d * diffuse.rgb * old_diffuse" + at + ".rgb);\n";
            t += "  if (d > 0.0) { h = normalize(l + v); bright += fade * pow(max(dot(n, h), 1e-6), old_m_emission[side].w) * specular.rgb * old_specular" + at + ".rgb; }\n";
        }
        t += k.separate ? "  shine = vec4(clamp(bright, 0.0, 1.0), 0.0);\n" : "  all += bright;\n";
        t += "  return vec4(clamp(all, 0.0, 1.0), clamp(diffuse.a, 0.0, 1.0));\n}\n";
    }
    t += "void main() {\n  vec4 eye4 = gl_ModelViewMatrix * gl_Vertex; vec3 eye = eye4.xyz / (eye4.w == 0.0 ? 1.0 : eye4.w);\n  gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex;\n";
    bool normal = k.light;
    for (auto& u : k.u) for (auto g : u.gen) normal |= u.target && g >= 3;
    if (normal) t += std::string("  vec3 n = gl_NormalMatrix * gl_Normal;") + (k.normalize ? " n = n / max(length(n), 1e-20);\n" : "\n");
    if (k.light) {
        t += std::string("  color = lit(n, eye, 0, ") + (k.color_front ? "true" : "false") + ", second);\n";
        t += k.two ? std::string("  color_back = lit(-n, eye, 1, ") + (k.color_back ? "true" : "false") + ", second_back);\n" : "  color_back = color; second_back = second;\n";
    } else t += std::string("  color = clamp(gl_Color, 0.0, 1.0); second = ") + (k.second ? "vec4(gl_SecondaryColor.rgb, 0.0)" : "vec4(0.0)") + "; color_back = color; second_back = second;\n";
    t += k.fog_given ? "  fog = gl_FogCoord;\n" : "  fog = abs(eye.z);\n";
    for (int i = 0; i < 8; ++i) {
        const auto& u = k.u[i];
        if (!u.target) continue;
        const std::string s = std::to_string(i);
        t += "  { vec4 c = gl_MultiTexCoord" + s + ";\n";
        for (int g = 0; g < 4; ++g) {
            if (!u.gen[g]) continue;
            const std::string to = std::string("    c.") + "xyzw"[g] + " = ", at = "[" + std::to_string(i * 4 + g) + "]";
            if (u.gen[g] == 1) t += to + "dot(gl_Vertex, old_object" + at + ");\n";
            else if (u.gen[g] == 2) t += to + "dot(eye4, old_eye" + at + ");\n";
            else if (u.gen[g] == 3) t += "    { vec3 r = reflect(normalize(eye), n); float m = 2.0 * sqrt(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0)); " + to.substr(4) + "r." + "xy"[g & 1] + " / m + 0.5; }\n";
            else if (u.gen[g] == 4) t += to + "reflect(normalize(eye), n)." + "xyz"[g % 3] + ";\n";
            else t += to + "n." + "xyz"[g % 3] + ";\n";
        }
        t += "    st" + s + " = gl_TextureMatrix[" + s + "] * c; }\n";
    }
    for (int i = 0; i < 6; ++i) if (k.clip >> i & 1) t += "  cut" + std::to_string(i) + " = dot(eye4, old_clip[" + std::to_string(i) + "]);\n";
    return t + "}\n";
}

std::string fragment_text(const Key& k) {
    std::string t = "uniform vec4 old_env[8], old_fog_color, old_fog, old_alpha; out vec4 result;\n";
    const std::string how = k.flat ? "flat " : "";
    t += how + "in vec4 color; " + how + "in vec4 second; " + how + "in vec4 color_back; " + how + "in vec4 second_back; in float fog;\n";
    for (int i = 0; i < 8; ++i) if (k.u[i].target) t += std::string("uniform ") + kTexels[k.u[i].target] + " t" + std::to_string(i) + "; in vec4 st" + std::to_string(i) + ";\n";
    for (int i = 0; i < 6; ++i) if (k.clip >> i & 1) t += "in float cut" + std::to_string(i) + ";\n";
    t += "void main() {\n";
    for (int i = 0; i < 6; ++i) if (k.clip >> i & 1) t += "  if (cut" + std::to_string(i) + " < 0.0) discard;\n";
    t += k.two ? "  vec4 first = gl_FrontFacing ? color : color_back, more = gl_FrontFacing ? second : second_back;\n" : "  vec4 first = color, more = second;\n";
    t += "  vec4 c = first;\n";
    for (int i = 0; i < 8; ++i) {
        if (!k.u[i].target) continue;
        const std::string s = std::to_string(i), st = "st" + s;
        static const char* const at[] = {"", ".x / @.w", ".xy / @.w", ".xyz / @.w", ".xyz", ".xy / @.w"};
        std::string p = at[k.u[i].target];
        if (const size_t w = p.find('@'); w != p.npos) p.replace(w, 1, st);
        t += "  vec4 x" + s + " = texture(t" + s + ", " + st + p + ");\n";
        if (k.u[i].base == 5) t += "  x" + s + " = vec4(x" + s + ".rrr, 1.0);\n";
    }
    for (int i = 0; i < 8; ++i) {
        const auto& u = k.u[i];
        if (!u.target) continue;
        const std::string s = std::to_string(i), x = "x" + s, env = "old_env[" + s + "]";
        const bool has_color = u.base != 1, has_alpha = u.base != 2;  // 1: alpha alone, 2: without alpha
        switch (u.mode) {
        case GL_REPLACE: t += "  c = vec4(" + (has_color ? x : "c") + ".rgb, " + (has_alpha ? x : "c") + ".a);\n"; break;
        case GL_ADD: t += std::string("  c = clamp(vec4(c.rgb") + (has_color ? " + " + x + ".rgb" : "") + ", c.a * " + x + ".a), 0.0, 1.0);\n"; break;
        case GL_DECAL: t += "  c = vec4(mix(c.rgb, " + x + ".rgb, " + x + ".a), c.a);\n"; break;
        case GL_BLEND: t += "  c = vec4(" + std::string(has_color ? "mix(c.rgb, " + env + ".rgb, " + x + ".rgb)" : "c.rgb") + ", c.a * " + x + ".a);\n"; break;
        case GL_COMBINE: {
            t += "  { vec4 a0, a1, a2; vec3 rgb; float a;\n";
            for (int m = 0; m < 2; ++m) {
                for (int n = 0; n < 3; ++n) {
                    const GLenum from = u.source[m][n];
                    const std::string v = from == GL_TEXTURE ? x : from == GL_CONSTANT ? env : from == GL_PRIMARY_COLOR ? "first" : from - GL_TEXTURE0 < 8 && k.u[from - GL_TEXTURE0].target ? "x" + std::to_string(from - GL_TEXTURE0) : "c";
                    const GLenum op = u.operand[m][n];
                    t += "    a" + std::to_string(n) + " = " + (op == GL_SRC_COLOR ? v : op == GL_ONE_MINUS_SRC_COLOR ? "vec4(1.0) - " + v : op == GL_SRC_ALPHA ? "vec4(" + v + ".a)" : "vec4(1.0 - " + v + ".a)") + ";\n";
                }
                std::string r;
                const GLenum f = u.combine[m];
                switch (f) {
                case GL_REPLACE: r = "a0"; break;
                case GL_ADD: r = "a0 + a1"; break;
                case GL_ADD_SIGNED: r = "a0 + a1 - 0.5"; break;
                case GL_INTERPOLATE: r = "a0 * a2 + a1 * (1.0 - a2)"; break;
                case GL_SUBTRACT: r = "a0 - a1"; break;
                case GL_DOT3_RGB: case GL_DOT3_RGBA: r = "vec4(4.0 * dot(a0.rgb - 0.5, a1.rgb - 0.5))"; break;
                default: r = "a0 * a1";
                }
                t += std::string("    ") + (m ? "a" : "rgb") + " = (" + r + ")" + (m ? ".a" : ".rgb") + " * " + number(u.scale[m]) + ";\n";
            }
            t += std::string("    c = clamp(vec4(rgb, ") + (u.combine[0] == GL_DOT3_RGBA ? "rgb.r" : "a") + "), 0.0, 1.0); }\n";
            break;
        }
        default: t += std::string("  c = vec4(c.rgb") + (has_color ? " * " + x + ".rgb" : "") + ", c.a * " + x + ".a);\n";
        }
    }
    t += "  c.rgb = clamp(c.rgb + more.rgb, 0.0, 1.0);\n";
    if (k.alpha) {
        static const char* const tests[] = {"", "true", "c.a >= old_alpha.x", "c.a != old_alpha.x", "c.a > old_alpha.x", "c.a <= old_alpha.x", "c.a == old_alpha.x", "c.a < old_alpha.x"};
        t += std::string("  if (") + tests[k.alpha] + ") discard;\n";
    }
    if (k.fog) {
        static const char* const by[] = {"", "(old_fog.z - fog) * old_fog.w", "exp(-old_fog.x * fog)", "exp(-(old_fog.x * fog) * (old_fog.x * fog))"};
        t += std::string("  c.rgb = mix(old_fog_color.rgb, c.rgb, clamp(") + by[k.fog] + ", 0.0, 1.0));\n";
    }
    return t + "  result = c;\n}\n";
}

}  // namespace

std::shared_ptr<Program> old_program(Context& c) {
    if (c.core) return nullptr;
    const Old& o = c.old;
    Key k;
    memset(static_cast<void*>(&k), 0, sizeof k);
    k.flat = o.shade == GL_FLAT;
    if (c.enabled(GL_LIGHTING)) {
        k.light = 1, k.local = o.local_viewer, k.two = o.two_sides, k.separate = o.separate;
        k.normalize = c.enabled(GL_NORMALIZE) || c.enabled(GL_RESCALE_NORMAL);
        for (int i = 0; i < 8; ++i) {
            if (!c.enabled(GL_LIGHT0 + GLenum(i))) continue;
            k.lights |= 1 << i, k.near_lights |= (o.lights[i].position[3] != 0) << i, k.spots |= (o.lights[i].cutoff != 180) << i;
        }
        if (c.enabled(GL_COLOR_MATERIAL)) {
            const GLenum m = o.color_mode;
            k.colors = m == GL_AMBIENT ? 1 : m == GL_DIFFUSE ? 2 : m == GL_AMBIENT_AND_DIFFUSE ? 3 : m == GL_SPECULAR ? 4 : 8;
            k.color_front = o.color_face != GL_BACK, k.color_back = o.color_face != GL_FRONT;
        }
    } else k.second = c.enabled(GL_COLOR_SUM);
    if (c.enabled(GL_FOG)) k.fog = o.fog_mode == GL_LINEAR ? 1 : o.fog_mode == GL_EXP ? 2 : 3, k.fog_given = o.fog_from == GL_FOG_COORD;
    if (c.enabled(GL_ALPHA_TEST) && o.alpha != GL_ALWAYS) k.alpha = u_char(o.alpha - GL_NEVER + 1);
    for (int i = 0; i < 6; ++i) k.clip |= c.enabled(GL_CLIP_PLANE0 + GLenum(i)) << i;
    for (int i = 0; i < 8; ++i) {
        const OldUnit& u = o.units[i];
        auto on = [&](GLenum what) { const auto f = u.on.find(what); return f != u.on.end() && f->second; };
        static const struct { GLenum target; u_char kind; } all[] = {{GL_TEXTURE_CUBE_MAP, 4}, {GL_TEXTURE_3D, 3}, {GL_TEXTURE_RECTANGLE, 5}, {GL_TEXTURE_2D, 2}, {GL_TEXTURE_1D, 1}};
        auto& to = k.u[i];
        for (auto& a : all) {
            if (!on(a.target)) continue;
            const Texture* t = c.units[i].t[target_slot(a.target)].get();
            if (t && t->gpu) {
                to.target = a.kind;
                const GLenum b = t->f->base;
                to.base = b == GL_ALPHA ? 1 : b == GL_RGB || b == GL_LUMINANCE || b == GL_RED || b == GL_RG ? 2 : t->f->depth() ? 5 : 0;
            }
            break;
        }
        if (!to.target) continue;
        to.mode = u_short(u.mode);
        for (int g = 0; g < 4; ++g) {
            if (!on(GL_TEXTURE_GEN_S + GLenum(g))) continue;
            const GLenum m = u.gen[g].mode;
            to.gen[g] = m == GL_OBJECT_LINEAR ? 1 : m == GL_EYE_LINEAR ? 2 : m == GL_SPHERE_MAP ? 3 : m == GL_REFLECTION_MAP ? 4 : 5;
        }
        if (u.mode == GL_COMBINE)
            for (int m = 0; m < 2; ++m) {
                to.combine[m] = u_short(u.combine[m]), to.scale[m] = u_char(u.scale[m]);
                for (int n = 0; n < 3; ++n) to.source[m][n] = u_short(u.source[m][n]), to.operand[m][n] = u_short(u.operand[m][n]);
            }
    }
    static auto& all = *new std::map<std::string, std::shared_ptr<Program>>;  // never freed, as above
    auto [i, fresh] = all.try_emplace(std::string(reinterpret_cast<const char*>(&k), sizeof k));
    if (fresh) {
        i->second = build(vertex_text(k), fragment_text(k));
        if (Program* p = i->second.get()) {
            p->flat = k.flat;
            for (auto& s : p->l.samplers) p->units[s.location] = s.name[1] - '0';
        }
    }
    return i->second;
}

void old_uniforms(Context& c, Program& p) {
    if (p.old.empty() || (p.old_seen == c.old.changes && p.old_from == &c)) return;
    p.old_seen = c.old.changes, p.old_from = &c;
    const Old& o = c.old;
    const Matrix &m = o.modelview.back(), &q = o.projection.back();
    float v[128];
    auto from = [&](int n, auto f) { for (int i = 0; i < n; ++i) { const float* a = f(i); memcpy(v + i * 4, a, 16); } };
    for (auto [leaf, what] : p.old) {
        const glsl::Leaf& f = p.l.leaves[leaf];
        Matrix r;
        switch (what) {
        case 0: r = m; break;
        case 1: r = q; break;
        case 2: r = q * m; break;
        case 3: r = inverse(m); break;
        case 4: r = inverse(q); break;
        case 5: r = inverse(q * m); break;
        case 6: r = turned(m); break;
        case 7: r = turned(q); break;
        case 8: r = turned(q * m); break;
        case 9: r = turned(inverse(m)); break;
        case 10: {
            r = turned(inverse(m));
            for (int k = 0; k < 9; ++k) v[k] = r.m[k / 3 * 4 + k % 3];
            put(p, f, 1, v);
            continue;
        }
        case 11: for (int k = 0; k < 8; ++k) memcpy(v + k * 16, o.texture[k].back().m, 64); put(p, f, 8, v); continue;
        case 12: put(p, f, 1, o.scene); continue;
        case 13: from(8, [&](int i) { return o.lights[i].ambient; }), put(p, f, 8, v); continue;
        case 14: from(8, [&](int i) { return o.lights[i].diffuse; }), put(p, f, 8, v); continue;
        case 15: from(8, [&](int i) { return o.lights[i].specular; }), put(p, f, 8, v); continue;
        case 16: from(8, [&](int i) { return o.lights[i].position; }), put(p, f, 8, v); continue;
        case 17: from(8, [&](int i) { return o.lights[i].direction; }); for (int i = 0; i < 8; ++i) v[i * 4 + 3] = o.lights[i].exponent; put(p, f, 8, v); continue;
        case 18: for (int i = 0; i < 8; ++i) memcpy(v + i * 4, o.lights[i].fade, 12), v[i * 4 + 3] = cosf(o.lights[i].cutoff * 3.14159265f / 180); put(p, f, 8, v); continue;
        case 19: from(2, [&](int i) { return o.material[i].ambient; }), put(p, f, 2, v); continue;
        case 20: from(2, [&](int i) { return o.material[i].diffuse; }), put(p, f, 2, v); continue;
        case 21: from(2, [&](int i) { return o.material[i].specular; }), put(p, f, 2, v); continue;
        case 22: from(2, [&](int i) { return o.material[i].emission; }), v[3] = o.material[0].shininess, v[7] = o.material[1].shininess, put(p, f, 2, v); continue;
        case 23: put(p, f, 1, o.fog_color); continue;
        case 24: v[0] = o.fog_density, v[1] = o.fog_start, v[2] = o.fog_end, v[3] = o.fog_end == o.fog_start ? 0 : 1 / (o.fog_end - o.fog_start), put(p, f, 1, v); continue;
        case 25: v[0] = o.alpha_ref, v[1] = v[2] = v[3] = 0, put(p, f, 1, v); continue;
        case 26: from(8, [&](int i) { return o.units[i].color; }), put(p, f, 8, v); continue;
        case 27: from(32, [&](int i) { return o.units[i / 4].gen[i % 4].object; }), put(p, f, 32, v); continue;
        case 28: from(32, [&](int i) { return o.units[i / 4].gen[i % 4].eye; }), put(p, f, 32, v); continue;
        case 29: from(6, [&](int i) { return o.clip[i]; }), put(p, f, 6, v); continue;
        }
        put(p, f, 1, r.m);
    }
}

// Nothing is drawn: does something of it lie within what would be seen?
void old_select(Context& c, const Draw& w) {
    Old& o = c.old;
    const Attribute& a = c.array->a[0];
    if (o.render != GL_SELECT || !a.on) return;
    if (a.buffer && a.buffer->newer) { Lock l(*Device::get()); a.buffer->here(*Device::get()); }
        const u_char* base = a.buffer ? a.buffer->data.data() + reinterpret_cast<size_t>(a.pointer) : a.pointer;
    if (!base) return;
    const u_char* e = !w.type ? nullptr : c.array->elements ? c.array->elements->data.data() + reinterpret_cast<size_t>(w.at) : static_cast<const u_char*>(w.at);
    const Matrix all = o.projection.back() * o.modelview.back();
    struct P { float v[4]; };
    std::vector<P> p;
    for (int i = 0; i < w.count; ++i) {
        const int n = !e ? w.first + i : w.base + int(w.type == GL_UNSIGNED_BYTE ? e[i] : w.type == GL_UNSIGNED_SHORT ? reinterpret_cast<const u_short*>(e)[i] : reinterpret_cast<const u_int*>(e)[i]);
        P q;
        convert(a, base + ptrdiff_t(n) * (a.stride ? a.stride : bytes_of(a)), q.v), times(all, q.v, q.v);
        p.push_back(q);
    }
    auto test = [&](std::initializer_list<int> corners) {
        std::vector<P> s;
        for (int i : corners) s.push_back(p[size_t(i)]);
        for (int side = 0; side < 6 && !s.empty(); ++side) {  // cut by each side of the volume
            auto in = [&](const P& q) { return side % 2 ? q.v[3] - q.v[side / 2] : q.v[3] + q.v[side / 2]; };
            std::vector<P> n;
            for (size_t i = 0; i < s.size(); ++i) {
                const P &x = s[i], &y = s[(i + 1) % s.size()];
                const float dx = in(x), dy = in(y);
                if (dx >= 0) n.push_back(x);
                if (s.size() > 1 && (dx >= 0) != (dy >= 0)) { P m; for (int k = 0; k < 4; ++k) m.v[k] = x.v[k] + (y.v[k] - x.v[k]) * dx / (dx - dy); n.push_back(m); }
            }
            s.swap(n);
        }
        for (const P& q : s) {
            const float z = q.v[3] != 0 ? std::clamp((q.v[2] / q.v[3] + 1) / 2, 0.f, 1.f) : 0;
            o.hit = true, o.nearest = std::min(o.nearest, z), o.farthest = std::max(o.farthest, z);
        }
    };
    const int n = int(p.size());
    switch (w.mode) {
    case GL_POINTS: for (int i = 0; i < n; ++i) test({i}); break;
    case GL_LINES: for (int i = 0; i + 1 < n; i += 2) test({i, i + 1}); break;
    case GL_LINE_STRIP: case GL_LINE_LOOP: for (int i = 0; i + 1 < n; ++i) test({i, i + 1}); if (w.mode == GL_LINE_LOOP && n > 2) test({n - 1, 0}); break;
    case GL_TRIANGLES: for (int i = 0; i + 2 < n; i += 3) test({i, i + 1, i + 2}); break;
    case GL_TRIANGLE_STRIP: case GL_QUAD_STRIP: for (int i = 0; i + 2 < n; ++i) test({i, i + 1, i + 2}); break;
    case GL_QUADS: for (int i = 0; i + 3 < n; i += 4) test({i, i + 1, i + 2, i + 3}); break;
    default: for (int i = 1; i + 1 < n; ++i) test({0, i, i + 1});
    }
}

const Entry old_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
#define L(name) {"gl" #name, reinterpret_cast<PROC>(Listed<name>::f)}
#define FV(name) F(name), F(name##v)
#define COLOR(s) FV(Color3##s), FV(Color4##s), FV(SecondaryColor3##s)
#define NUMBER(s) FV(Vertex2##s), FV(Vertex3##s), FV(Vertex4##s), FV(TexCoord1##s), FV(TexCoord2##s), FV(TexCoord3##s), FV(TexCoord4##s), FV(MultiTexCoord1##s), FV(MultiTexCoord2##s), \
    FV(MultiTexCoord3##s), FV(MultiTexCoord4##s), FV(RasterPos2##s), FV(RasterPos3##s), FV(RasterPos4##s), FV(Rect##s)
    L(MatrixMode), L(LoadIdentity), L(PushMatrix), L(PopMatrix), F(LoadMatrixf), F(LoadMatrixd), F(MultMatrixf), F(MultMatrixd), F(LoadTransposeMatrixf), F(MultTransposeMatrixf), L(Translatef),
    L(Translated), L(Scalef), L(Scaled), L(Rotated), L(Rotatef), L(Ortho), L(Frustum), F(Begin), F(End), COLOR(b), COLOR(d), COLOR(f), COLOR(i), COLOR(s), COLOR(ub), COLOR(ui), COLOR(us),
    FV(Normal3b), FV(Normal3d), FV(Normal3f), FV(Normal3i), FV(Normal3s), NUMBER(d), NUMBER(f), NUMBER(i), NUMBER(s), FV(FogCoordf), F(FogCoordd), F(WindowPos3f), F(LoadTransposeMatrixd), F(MultTransposeMatrixd), F(FogCoorddv),
#define W(s) FV(WindowPos2##s), F(WindowPos3##s##v)
#define P(name) F(name##ui), F(name##uiv)
    W(d), W(f), W(i), W(s), F(WindowPos3d), F(WindowPos3i), F(WindowPos3s), P(VertexP2), P(VertexP3), P(VertexP4), P(NormalP3), P(ColorP3), P(ColorP4), P(SecondaryColorP3),
    P(TexCoordP1), P(TexCoordP2), P(TexCoordP3), P(TexCoordP4), P(MultiTexCoordP1), P(MultiTexCoordP2), P(MultiTexCoordP3), P(MultiTexCoordP4),
#undef P
#undef W

    F(EdgeFlag), F(EdgeFlagv), F(EdgeFlagPointer), F(VertexPointer), F(NormalPointer), F(ColorPointer), F(SecondaryColorPointer), F(FogCoordPointer), F(TexCoordPointer), F(ClientActiveTexture),
    F(EnableClientState), F(DisableClientState), F(ArrayElement), F(InterleavedArrays), F(GetPointerv), F(NewList), F(EndList), F(CallList), F(CallLists), L(ListBase), F(GenLists), F(DeleteLists), F(IsList),
    F(Lightfv), F(Lightiv), F(Lightf), F(Lighti), F(LightModelfv), F(LightModeliv), F(LightModelf), F(LightModeli), F(Materialfv), F(Materialiv), F(Materialf), F(Materiali), L(ColorMaterial), L(ShadeModel),
    F(Fogfv), F(Fogiv), F(Fogf), F(Fogi), F(TexEnvfv), F(TexEnviv), F(TexEnvf), F(TexEnvi), F(TexGenfv), F(TexGendv), F(TexGeniv), F(TexGeni), F(TexGenf), F(TexGend), L(AlphaFunc), F(ClipPlane), F(GetClipPlane),
    F(GetLightfv), F(GetLightiv), F(GetMaterialfv), F(GetMaterialiv), F(GetTexEnvfv), F(GetTexEnviv), F(GetTexGenfv), F(GetTexGeniv), F(GetTexGendv), L(PushAttrib), L(PopAttrib), F(PushClientAttrib),
    F(PopClientAttrib), F(Bitmap), F(DrawPixels), L(CopyPixels), L(PixelZoom), L(PixelTransferf), L(PixelTransferi), F(Map1f), F(Map1d), F(Map2f), F(Map2d), F(EvalCoord1f), F(EvalCoord1d), F(EvalCoord1fv),
    F(EvalCoord1dv), F(EvalCoord2f), F(EvalCoord2d), F(EvalCoord2fv), F(EvalCoord2dv), F(MapGrid1f), F(MapGrid1d), F(MapGrid2f), F(MapGrid2d), F(EvalPoint1), F(EvalPoint2), F(EvalMesh1), F(EvalMesh2),
    F(SelectBuffer), F(FeedbackBuffer), F(RenderMode), L(InitNames), L(PushName), L(PopName), L(LoadName), F(PassThrough), F(LineStipple), F(PolygonStipple), F(GetPolygonStipple), F(LogicOp), F(ClearAccum),
    F(Accum), F(ClearIndex), F(IndexMask), F(PixelMapfv), F(PixelMapuiv), F(PixelMapusv), F(AreTexturesResident), F(PrioritizeTextures),
#undef NUMBER
#undef COLOR
#undef FV
#undef L
#undef F
    {}};

}  // namespace gl
