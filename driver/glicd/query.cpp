// What the GPU has counted, and how far it has come.
#include "gl.hpp"

#include <string.h>

namespace gl {
namespace {

void APIENTRY GenQueries(GLsizei n, GLuint* to) { NEED(c); for (GLsizei i = 0; i < n; ++i) c->queries[to[i] = c->next_query++] = std::make_shared<Query>(); }
void APIENTRY DeleteQueries(GLsizei n, const GLuint* names) { NEED(c); for (GLsizei i = 0; i < n; ++i) c->queries.erase(names[i]); }
GLboolean APIENTRY IsQuery(GLuint n) { NEED(c) 0; const auto q = c->queries.find(n); return q != c->queries.end() && q->second->target; }

bool make(Device& d, D3D11_QUERY kind, Com<ID3D11Query>& to) {
    const D3D11_QUERY_DESC q{kind, 0};
    return SUCCEEDED(d.device->CreateQuery(&q, to.put()));
}
bool timed(GLenum t) { return t == GL_TIME_ELAPSED || t == GL_TIMESTAMP; }

void APIENTRY BeginQuery(GLenum target, GLuint n) {
    NEED(c);
    const auto i = c->queries.find(n);
    if (i == c->queries.end() || c->asking[target]) return c->fail(GL_INVALID_OPERATION);
    D3D11_QUERY kind;
    switch (target) {
    case GL_SAMPLES_PASSED: case GL_ANY_SAMPLES_PASSED: case GL_ANY_SAMPLES_PASSED_CONSERVATIVE: kind = D3D11_QUERY_OCCLUSION; break;
    case GL_PRIMITIVES_GENERATED: kind = D3D11_QUERY_PIPELINE_STATISTICS; break;
    case GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN: kind = D3D11_QUERY_SO_STATISTICS; break;
    case GL_TIME_ELAPSED: kind = D3D11_QUERY_TIMESTAMP; break;
    default: return c->fail(GL_INVALID_ENUM);
    }
    Device& d = *Device::get();
    Lock l(d);
    Query& q = *i->second;
    q = {}, q.target = target, q.active = true;
    if (!make(d, kind, q.first)) return c->fail(GL_OUT_OF_MEMORY);
    if (timed(target)) {
        if (!make(d, kind, q.last) || !make(d, D3D11_QUERY_TIMESTAMP_DISJOINT, q.clock)) return c->fail(GL_OUT_OF_MEMORY);
        d.context->Begin(q.clock.get()), d.context->End(q.first.get());
    } else d.context->Begin(q.first.get());
    c->asking[target] = n;
}
void APIENTRY EndQuery(GLenum target) {
    NEED(c);
    const GLuint n = c->asking[target];
    if (!n) return c->fail(GL_INVALID_OPERATION);
    c->asking[target] = 0;
    const auto i = c->queries.find(n);
    if (i == c->queries.end()) return;
    Device& d = *Device::get();
    Lock l(d);
    Query& q = *i->second;
    q.active = false;
    if (timed(target)) d.context->End(q.last.get()), d.context->End(q.clock.get());
    else d.context->End(q.first.get());
}
void APIENTRY QueryCounter(GLuint n, GLenum target) {
    NEED(c);
    const auto i = c->queries.find(n);
    if (i == c->queries.end() || target != GL_TIMESTAMP) return c->fail(GL_INVALID_OPERATION);
    Device& d = *Device::get();
    Lock l(d);
    Query& q = *i->second;
    q = {}, q.target = target;
    if (!make(d, D3D11_QUERY_TIMESTAMP, q.first) || !make(d, D3D11_QUERY_TIMESTAMP_DISJOINT, q.clock)) return c->fail(GL_OUT_OF_MEMORY);
    d.context->Begin(q.clock.get()), d.context->End(q.first.get()), d.context->End(q.clock.get());
}

// Whether the answer is there; with `wait` it is when this returns.
bool answer(Query& q, bool wait) {
    if (q.done || !q.first) return true;
    Device& d = *Device::get();
    auto ask = [&](ID3D11Query* a, void* to, UINT n) {
        for (;;) {
            HRESULT r;
            { Lock l(d); r = d.context->GetData(a, to, n, 0); }
            if (r == S_OK) return true;
            if (!wait || FAILED(r)) return false;
            SwitchToThread();
        }
    };
    if (timed(q.target)) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
        UINT64 a = 0, b = 0;
        if (!ask(q.clock.get(), &clock, sizeof clock) || !ask(q.first.get(), &a, sizeof a) || (q.last && !ask(q.last.get(), &b, sizeof b))) return false;
        const double tick = clock.Frequency ? 1e9 / double(clock.Frequency) : 1;
        q.value = ULONGLONG(double(q.last ? b - a : a) * tick);
    } else if (q.target == GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN) {
        D3D11_QUERY_DATA_SO_STATISTICS s{};
        if (!ask(q.first.get(), &s, sizeof s)) return false;
        q.value = s.NumPrimitivesWritten;
    } else if (q.target == GL_PRIMITIVES_GENERATED) {
        D3D11_QUERY_DATA_PIPELINE_STATISTICS s{};
        if (!ask(q.first.get(), &s, sizeof s)) return false;
        q.value = s.GSPrimitives ? s.GSPrimitives : s.IAPrimitives;
    } else {
        UINT64 n = 0;
        if (!ask(q.first.get(), &n, sizeof n)) return false;
        q.value = q.target == GL_SAMPLES_PASSED ? n : n != 0;
    }
    return q.done = true;
}
template <typename T>
void get(GLuint n, GLenum what, T* to) {
    NEED(c);
    const auto i = c->queries.find(n);
    if (i == c->queries.end() || i->second->active) return c->fail(GL_INVALID_OPERATION);
    switch (what) {
    case GL_QUERY_RESULT_AVAILABLE: *to = T(answer(*i->second, false)); return;
    case GL_QUERY_RESULT: answer(*i->second, true), *to = T(i->second->value); return;
    case GL_QUERY_RESULT_NO_WAIT: if (answer(*i->second, false)) *to = T(i->second->value); return;
    }
    c->fail(GL_INVALID_ENUM);
}
void APIENTRY GetQueryObjectiv(GLuint n, GLenum w, GLint* to) { get(n, w, to); }
void APIENTRY GetQueryObjectuiv(GLuint n, GLenum w, GLuint* to) { get(n, w, to); }
void APIENTRY GetQueryObjecti64v(GLuint n, GLenum w, GLint64* to) { get(n, w, to); }
void APIENTRY GetQueryObjectui64v(GLuint n, GLenum w, GLuint64* to) { get(n, w, to); }
void APIENTRY GetQueryiv(GLenum target, GLenum what, GLint* to) { NEED(c); *to = what == GL_CURRENT_QUERY ? GLint(c->asking[target]) : what == GL_QUERY_COUNTER_BITS ? 64 : 0; }

struct Fence { DWORD magic = 0x45434E46; Com<ID3D11Query> q; bool done = false; };
Fence* fence(Context& c, GLsync s) {
    auto f = reinterpret_cast<Fence*>(s);
    return f && f->magic == Fence().magic ? f : (c.fail(GL_INVALID_VALUE), nullptr);
}
bool reached(Fence& f) {
    Device& d = *Device::get();
    Lock l(d);
    f.done = f.done || d.context->GetData(f.q.get(), nullptr, 0, 0) != S_FALSE;
    if (f.done) Buffer::arrived(d);
    return f.done;
}
GLsync APIENTRY FenceSync(GLenum, GLbitfield) {
    NEED(c) nullptr;
    Device& d = *Device::get();
    Lock l(d);
    auto f = std::make_unique<Fence>();
    if (!make(d, D3D11_QUERY_EVENT, f->q)) return c->fail(GL_OUT_OF_MEMORY), nullptr;
    d.context->End(f->q.get());
    return reinterpret_cast<GLsync>(f.release());
}
void APIENTRY DeleteSync(GLsync s) {
    NEED(c);
    if (!s) return;
    if (Fence* f = fence(*c, s)) { Lock l(*Device::get()); f->magic = 0; delete f; }
}
GLboolean APIENTRY IsSync(GLsync s) { return s && reinterpret_cast<Fence*>(s)->magic == Fence().magic; }
GLenum APIENTRY ClientWaitSync(GLsync s, GLbitfield, GLuint64 ns) {
    NEED(c) GL_WAIT_FAILED;
    Fence* f = fence(*c, s);
    if (!f) return GL_WAIT_FAILED;
    if (reached(*f)) return GL_ALREADY_SIGNALED;
    LARGE_INTEGER per, from, now;
    QueryPerformanceFrequency(&per), QueryPerformanceCounter(&from);
    for (;;) {
        QueryPerformanceCounter(&now);
        if (double(now.QuadPart - from.QuadPart) * 1e9 / double(per.QuadPart) >= double(ns)) return GL_TIMEOUT_EXPIRED;
        SwitchToThread();
        if (reached(*f)) return GL_CONDITION_SATISFIED;
    }
}
void APIENTRY WaitSync(GLsync, GLbitfield, GLuint64) {}  // all contexts draw one after the other
void APIENTRY GetSynciv(GLsync s, GLenum what, GLsizei, GLsizei* n, GLint* to) {
    NEED(c);
    Fence* f = fence(*c, s);
    if (!f) return;
    if (n) *n = 1;
    *to = what == GL_SYNC_STATUS ? reached(*f) ? GL_SIGNALED : GL_UNSIGNALED : what == GL_OBJECT_TYPE ? GL_SYNC_FENCE : what == GL_SYNC_CONDITION ? GL_SYNC_GPU_COMMANDS_COMPLETE : 0;
}
void APIENTRY BeginConditionalRender(GLuint, GLenum) {}  // drawing what is not seen changes nothing
void APIENTRY EndConditionalRender() {}

}  // namespace

const Entry query_functions[] = {
#define F(name) {"gl" #name, reinterpret_cast<PROC>(name)}
    F(GenQueries), F(DeleteQueries), F(IsQuery), F(BeginQuery), F(EndQuery), F(QueryCounter), F(GetQueryObjectiv), F(GetQueryObjectuiv), F(GetQueryObjecti64v), F(GetQueryObjectui64v),
    F(GetQueryiv), F(FenceSync), F(DeleteSync), F(IsSync), F(ClientWaitSync), F(WaitSync), F(GetSynciv), F(BeginConditionalRender), F(EndConditionalRender),
#undef F
    {}};

}  // namespace gl
