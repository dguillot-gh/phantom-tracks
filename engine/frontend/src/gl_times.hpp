// Which OpenGL calls the time goes to: on a Mac (Apple's OpenGL runs on top of Metal, and some calls wait for the GPU),
// and anywhere with NTR_GL_TIMES set. The calls that can wait are timed, and the longest ones are named in each line of
// the frame timing log (perf_log.hpp): "gl glDrawArrays 35.1 ms x40" is per frame.
#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>

#include "frontend/glad/glad.h"
#include "perf_log.hpp"

namespace ntr::gl_times {

struct Call {
    const char* name = nullptr;
    uint64_t ns = 0;
    int count = 0;
};
inline std::array<Call, 24> g_calls{};
inline int g_frames = 0;
inline bool g_on = false;

template <int Slot, class F>
struct Timed;  // (64-bit systems have one calling convention)
template <int Slot, class Result, class... Args>
struct Timed<Slot, Result (*)(Args...)> {
    static inline Result (*real)(Args...) = nullptr;
    static Result call(Args... a) {
        struct Clock {
            uint64_t from = SDL_GetTicksNS();
            ~Clock() { g_calls[Slot].ns += SDL_GetTicksNS() - from, g_calls[Slot].count++; }
        } clock;
        return real(a...);
    }
};
template <int Slot, class F>
void time_call(F& function, const char* name) {
    static_assert(Slot < 24);
    if (!function || function == &Timed<Slot, F>::call) return;
    g_calls[Slot] = {name};
    Timed<Slot, F>::real = function;
    function = &Timed<Slot, F>::call;
}

// Once the loader has the functions (again, after a new context).
inline void start() {
#ifndef __APPLE__
    if (!std::getenv("NTR_GL_TIMES")) return;
#endif
    g_on = true;
#define NTR_GL_TIME(n, f) time_call<n>(glad_##f, #f)
    NTR_GL_TIME(0, glBufferSubData);
    NTR_GL_TIME(1, glBufferData);
    NTR_GL_TIME(2, glMapBufferRange);
    NTR_GL_TIME(3, glMapBuffer);
    NTR_GL_TIME(4, glUnmapBuffer);
    NTR_GL_TIME(5, glDrawArrays);
    NTR_GL_TIME(6, glDrawElements);
    NTR_GL_TIME(7, glBlitFramebuffer);
    NTR_GL_TIME(8, glClear);
    NTR_GL_TIME(9, glTexSubImage2D);
    NTR_GL_TIME(10, glTexSubImage3D);
    NTR_GL_TIME(11, glTexImage2D);
    NTR_GL_TIME(12, glTexImage3D);
    NTR_GL_TIME(13, glGetTexLevelParameteriv);
    NTR_GL_TIME(14, glGetIntegerv);
    NTR_GL_TIME(15, glGetError);
    NTR_GL_TIME(16, glReadPixels);
    NTR_GL_TIME(17, glClientWaitSync);
    NTR_GL_TIME(18, glFlush);
    NTR_GL_TIME(19, glUseProgram);
    NTR_GL_TIME(20, glBindFramebuffer);
    NTR_GL_TIME(21, glDeleteTextures);
    NTR_GL_TIME(22, glDrawBuffers);
    NTR_GL_TIME(23, glCheckFramebufferStatus);
#undef NTR_GL_TIME
}

// After each swap: once in 60 pictures, the four longest go to the frame timing log.
inline void frame() {
    if (!g_on || ++g_frames < 60) return;
    std::array<int, 24> order{};
    for (int i = 0; i < 24; i++) order[i] = i;
    std::partial_sort(order.begin(), order.begin() + 4, order.end(), [](int a, int b) { return g_calls[a].ns > g_calls[b].ns; });
    std::string note = "gl";
    for (int k = 0; k < 4; k++) {
        const Call& c = g_calls[order[k]];
        if (!c.count) break;
        char text[80];
        std::snprintf(text, sizeof text, "%s %s %.2f ms x%d", k ? "," : "", c.name, double(c.ns) / 1e6 / g_frames, c.count / g_frames);
        note += text;
    }
    ntr::perf::g_note = note;
    for (Call& c : g_calls) c.ns = 0, c.count = 0;
    g_frames = 0;
}

}  // namespace ntr::gl_times
