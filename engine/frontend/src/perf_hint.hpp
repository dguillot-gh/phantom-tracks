// perf_hint.hpp -- Android's performance hint (ADPF) for the game thread.
//
// The game thread works for part of each frame, then sleeps until the next one (pace). Android's CPU governor sees a
// thread that is only partly busy and keeps the cores' clocks low (on a Moto G Stylus 2025, mostly 0.7-1.3 GHz of
// 2.4), so the heavier frames miss the 60 Hz deadline. A hint session tells the system the deadline (one DS frame)
// and, every frame, how long the work really took; the system then raises the clocks just enough to meet it.
//
// APerformanceHint is in libandroid from Android 13 (API 33), and APerformanceHint_setThreads from Android 14 (API 34).
// Both are looked up at run time, so the app still runs on Android 8+: without them (or anywhere but Android) every
// call here does nothing.
#pragma once

#include <cstddef>
#include <cstdint>

#ifdef __ANDROID__
#include <cstdio>
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace ntr {

// One DS frame's real CPU/GPU work duration for ADPF, without Android headers so unit tests can check the arithmetic.
// Excludes blocked VSync swaps (subtracted only when VSync is on), excludes sleeps between 120+ Hz pictures, sums the
// drawing work of present_between() pictures into the same DS frame, clamps the final report to at least 1 ms, and
// suppresses reports during or immediately after a pause, menu hold, or fast-forward.
class FrameWork {
public:
    static constexpr int64_t kMinWorkNs = 1'000'000;  // 1 ms floor (a swap still contains real work)

    // Start a DS frame with its main work duration (from end of previous pace wait until pace() starts).
    void begin_frame(int64_t elapsed_ns, bool vsync, int64_t swap_ns) {
        active_ = true;
        work_ns_ = strip_swap(elapsed_ns, vsync, swap_ns);
    }

    // Add one interpolated picture drawn in present_between() (draw duration only, excluding sleeps).
    void add_between(int64_t draw_ns, bool vsync, int64_t swap_ns) {
        if (!active_) return;
        work_ns_ += strip_swap(draw_ns, vsync, swap_ns);
    }

    // Discard any in-progress frame and suppress the next `frames` calls to finish().
    // Pass 1 after a pause/hold/fast-forward at the end of pace(), or 2 when resuming mid-frame before pace().
    void skip_next(int frames = 1) {
        active_ = false;
        work_ns_ = 0;
        if (frames > skip_) skip_ = frames;
    }

    // Finish the current DS frame. Returns nanoseconds to report (>= kMinWorkNs), or 0 if suppressed/inactive.
    int64_t finish() {
        const bool was_active = active_;
        const int64_t total = work_ns_;
        active_ = false;
        work_ns_ = 0;
        if (skip_ > 0) {
            --skip_;
            return 0;
        }
        if (!was_active) return 0;
        return total < kMinWorkNs ? kMinWorkNs : total;
    }

    static int64_t ms_to_ns(double ms) {
        return ms > 0.0 ? static_cast<int64_t>(ms * 1e6) : 0;
    }

private:
    static int64_t strip_swap(int64_t elapsed_ns, bool vsync, int64_t swap_ns) {
        const int64_t e = elapsed_ns > 0 ? elapsed_ns : 0;
        if (!vsync || swap_ns <= 0) return e;
        return e > swap_ns ? e - swap_ns : 0;
    }

    int64_t work_ns_ = 0;
    int skip_ = 0;
    bool active_ = false;
};

class PerfHint {
public:
    PerfHint() = default;
    ~PerfHint() { close(); }
    PerfHint(const PerfHint&) = delete;
    PerfHint& operator=(const PerfHint&) = delete;

    // Call on the thread to boost, once it is running. target_ns: the time one frame's work may take.
    void start(int64_t target_ns) {
#ifdef __ANDROID__
        if (session_ || tried_) return;
        tried_ = true;
        lib_ = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        if (!lib_) return;
        using GetManager = void* (*)();
        using CreateSession = void* (*)(void*, const int32_t*, size_t, int64_t);
        auto get_manager = reinterpret_cast<GetManager>(dlsym(lib_, "APerformanceHint_getManager"));
        auto create = reinterpret_cast<CreateSession>(dlsym(lib_, "APerformanceHint_createSession"));
        report_ = reinterpret_cast<Report>(dlsym(lib_, "APerformanceHint_reportActualWorkDuration"));
        close_ = reinterpret_cast<CloseSession>(dlsym(lib_, "APerformanceHint_closeSession"));
        set_threads_ = reinterpret_cast<SetThreads>(dlsym(lib_, "APerformanceHint_setThreads"));  // Android 14+ (optional)
        if (!get_manager || !create || !report_) {
            std::fprintf(stderr, "perf hint: not available (Android 13+ only)\n");
            dlclose(lib_);
            lib_ = nullptr;
            report_ = nullptr;
            close_ = nullptr;
            set_threads_ = nullptr;
            return;
        }
        void* manager = get_manager();
        const int32_t tid = int32_t(gettid());
        if (manager) session_ = create(manager, &tid, 1, target_ns);
        std::fprintf(stderr, session_ ? "perf hint: on for the game thread (target %.1f ms)\n"
                                      : "perf hint: the system refused a session (target %.1f ms)\n",
                     double(target_ns) / 1e6);
        if (!session_) {
            dlclose(lib_);
            lib_ = nullptr;
            report_ = nullptr;
            close_ = nullptr;
            set_threads_ = nullptr;
        }
#else
        (void)target_ns;
#endif
    }

    // Once per DS frame: how long this frame's work took (without sleeps or blocked VSync swaps).
    void report(int64_t work_ns) {
#ifdef __ANDROID__
        if (session_ && report_ && work_ns > 0) report_(session_, work_ns);
#else
        (void)work_ns;
#endif
    }

    // Android 14+ (API 34): update the thread IDs participating in this hint session. No-op on older Android.
    bool set_threads(const int32_t* tids, size_t count) {
#ifdef __ANDROID__
        if (!session_ || !set_threads_ || !tids || count == 0) return false;
        return set_threads_(session_, tids, count) == 0;
#else
        (void)tids;
        (void)count;
        return false;
#endif
    }

    // Close the ADPF session when the game thread ends (idempotent).
    void close() {
#ifdef __ANDROID__
        if (session_ && close_) close_(session_);
        session_ = nullptr;
        if (lib_) dlclose(lib_);
        lib_ = nullptr;
        report_ = nullptr;
        close_ = nullptr;
        set_threads_ = nullptr;
        tried_ = false;
#endif
    }

private:
#ifdef __ANDROID__
    using Report = int (*)(void*, int64_t);
    using CloseSession = void (*)(void*);
    using SetThreads = int (*)(void*, const int32_t*, size_t);
    void* lib_ = nullptr;
    void* session_ = nullptr;
    Report report_ = nullptr;
    CloseSession close_ = nullptr;
    SetThreads set_threads_ = nullptr;
    bool tried_ = false;
#endif
};

}  // namespace ntr
