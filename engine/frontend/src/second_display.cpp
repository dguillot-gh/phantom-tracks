// Android: the second display's EGL surface (second_display.hpp). Java hands its window over (set_window, any
// thread); the game thread takes it up at the start of a frame (begin), so every EGL call on it is on the thread that
// owns SDL's context.
#ifdef __ANDROID__
#include "second_display.hpp"

#include <EGL/egl.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <atomic>
#include <chrono>
#include <EGL/eglext.h>

#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>

namespace ntr::second {
namespace {

std::mutex mutex;
std::condition_variable changed;
// From Java, waiting for the game thread: a new window (or null: none) and its size.
bool has_pending = false;
ANativeWindow* pending = nullptr;
int pending_w = 0, pending_h = 0;
// The game thread's: the window it draws into and its EGL surface (window under the mutex: set_window waits on it).
ANativeWindow* window = nullptr;
EGLSurface surface = EGL_NO_SURFACE;
EGLDisplay display = EGL_NO_DISPLAY;
EGLSurface main_draw = EGL_NO_SURFACE, main_read = EGL_NO_SURFACE;
EGLContext context = EGL_NO_CONTEXT;
int64_t show_at = 0;             // timing()
bool skip_asked = false, was_skipped = false;
int interval_set = 0;
EGLSurface buffered = EGL_NO_SURFACE;  // window_timing(): the surface that has its buffers and swap interval
int window_interval = 0;
bool failed = false;  // this window's surface could not be made: one screen until the next window

std::atomic<bool> drawing{false};
std::atomic<int> shows{0};  // 0: the touch screen on the second display, 1: the top screen
std::atomic<int> width{0}, height{0};
std::atomic<bool> finger_down{false};
std::atomic<float> finger_x{0}, finger_y{0};

// (Under the mutex, on the game thread.) The EGL surface goes; the window too unless `keep`.
void drop_surface(bool keep) {
    if (surface != EGL_NO_SURFACE) {
        if (eglGetCurrentSurface(EGL_DRAW) == surface) eglMakeCurrent(display, main_draw, main_read, context);
        eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
    }
    drawing = false;
    if (!keep && window) {
        ANativeWindow_release(window);
        window = nullptr;
    }
}

}  // namespace

void set_window(void* native_window, int w, int h) {
    auto* win = static_cast<ANativeWindow*>(native_window);
    std::unique_lock<std::mutex> lock(mutex);
    if (has_pending && pending && pending != win) ANativeWindow_release(pending);
    has_pending = true;
    pending = win;
    pending_w = w;
    pending_h = h;
    if (win) return;
    drawing = false;
    if (window && surface == EGL_NO_SURFACE) {  // (no EGL surface on it: the game is paused, or it failed)
        ANativeWindow_release(window);
        window = nullptr;
        has_pending = false;
        width = height = 0;
        return;
    }
    // Gone: wait for the game thread to let the old window go (it does at its next frame, or in release()).
    changed.wait_for(lock, std::chrono::milliseconds(500), [] { return window == nullptr; });
    if (window) std::fprintf(stderr, "video: second display: the game thread kept its surface past surfaceDestroyed\n");
}

void set_shows(int layer_choice) { shows = layer_choice == 1 ? 1 : 0; }

void touch(float x, float y, bool down) {
    finger_x = x;
    finger_y = y;
    finger_down = down;
}

bool active() { return drawing.load(); }
int layer() { return shows.load() == 1 ? 0 : 1; }

void size(int& w, int& h) {
    w = width.load();
    h = height.load();
}

bool finger(float& x, float& y) {
    if (!finger_down.load() || !drawing.load()) return false;
    x = finger_x.load();
    y = finger_y.load();
    return true;
}

bool begin(int& w, int& h) {
    std::lock_guard<std::mutex> lock(mutex);
    was_skipped = false;
    if (!has_pending && !window) return false;  // (one screen: the usual case, nothing else is done)
    if (skip_asked && !has_pending && drawing.load() && surface != EGL_NO_SURFACE) {
        w = width.load(), h = height.load();
        return was_skipped = true;
    }
    // SDL's surface and context, current on this thread now.
    display = eglGetCurrentDisplay();
    context = eglGetCurrentContext();
    main_draw = eglGetCurrentSurface(EGL_DRAW);
    main_read = eglGetCurrentSurface(EGL_READ);
    if (display == EGL_NO_DISPLAY || context == EGL_NO_CONTEXT) return false;
    if (has_pending) {
        has_pending = false;
        if (pending && pending == window) {
            ANativeWindow_release(pending);  // (the same window resized: the reference Java took is not needed)
        } else {
            drop_surface(false);
            window = pending;
            failed = false;
        }
        pending = nullptr;
        width = pending_w;
        height = pending_h;
        changed.notify_all();
    }
    if (!window || failed) return drawing = false;
    if (surface == EGL_NO_SURFACE) {
        const EGLConfig config = static_cast<EGLConfig>(SDL_EGL_GetCurrentConfig());
        EGLint format = 0;
        if (config) eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &format);
        if (format) ANativeWindow_setBuffersGeometry(window, 0, 0, format);
        surface = config ? eglCreateWindowSurface(display, config, window, nullptr) : EGL_NO_SURFACE;
        if (surface == EGL_NO_SURFACE) {
            std::fprintf(stderr, "video: second display: eglCreateWindowSurface failed (0x%x)\n", unsigned(eglGetError()));
            failed = true;
            return drawing = false;
        }
        if (!eglMakeCurrent(display, surface, surface, context)) {
            std::fprintf(stderr, "video: second display: eglMakeCurrent failed (0x%x)\n", unsigned(eglGetError()));
            drop_surface(true);
            failed = true;
            return drawing = false;
        }
        eglSwapInterval(display, interval_set = 0);  // (its own refresh rate must not hold the game back)
        std::fprintf(stderr, "video: second display: %dx%d\n", width.load(), height.load());
    } else if (!eglMakeCurrent(display, surface, surface, context)) {
        std::fprintf(stderr, "video: second display: eglMakeCurrent failed (0x%x)\n", unsigned(eglGetError()));
        drop_surface(true);
        failed = true;
        return drawing = false;
    }
    EGLint sw = 0, sh = 0;
    if (eglQuerySurface(display, surface, EGL_WIDTH, &sw) && eglQuerySurface(display, surface, EGL_HEIGHT, &sh) && sw > 0 &&
        sh > 0)
        width = sw, height = sh;
    w = width.load();
    h = height.load();
    // (stamped pictures wait their turn: none may take another's place)
    if (const int want = show_at ? 1 : 0; want != interval_set) eglSwapInterval(display, interval_set = want);
    drawing = true;
    return true;
}

void timing(int64_t at, bool skip) { show_at = at, skip_asked = skip; }

bool skipped() { return was_skipped; }

namespace {
PFNEGLPRESENTATIONTIMEANDROIDPROC stamp() {
    static const auto f = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(eglGetProcAddress("eglPresentationTimeANDROID"));
    return f;
}

// Pictures drawn ahead of their time wait in the window's queue: one on screen, up to three waiting, one being drawn.
// EGL asks for three buffers in all. (native_window_set_buffer_count, system/window.h: not in the NDK, but the window's
// layout is part of Android's fixed ABI.)
void more_buffers(SDL_Window* sdl) {
    struct Window {
        int magic, version;
        void* reserved[4];
        void *inc, *dec;
        uint32_t flags;
        int min_interval, max_interval;
        float xdpi, ydpi;
        intptr_t oem[4];
        void *set_interval, *dequeue0, *lock0, *queue0;
        int (*query)(const Window*, int, int*);
        int (*perform)(Window*, int, ...);
    };
    auto* w = static_cast<Window*>(SDL_GetPointerProperty(SDL_GetWindowProperties(sdl), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr));
    if (!w || w->magic != 0x5F776E64) return;  // "_wnd"
    int held = 0;
    w->query(w, 3 /* MIN_UNDEQUEUED_BUFFERS */, &held);
    const int e = w->perform(w, 4 /* SET_BUFFER_COUNT */, size_t(held + 3));
    std::fprintf(stderr, "video: %d buffers asked for (%d held by the display): %d\n", held + 3, held, e);
}
}  // namespace

namespace {
// When each stamped picture was really shown (EGL_ANDROID_get_frame_timestamps, Android 8).
struct Watch {
    static constexpr EGLint kTimestamps = 0x3430, kPresent = 0x343A;
    static constexpr int64_t kPending = -2, kInvalid = -1;
    struct Picture {
        uint64_t id;
        int64_t at;
    };
    EGLBoolean (*next_id)(EGLDisplay, EGLSurface, uint64_t*) = nullptr;
    EGLBoolean (*times)(EGLDisplay, EGLSurface, uint64_t, EGLint, const EGLint*, int64_t*) = nullptr;
    EGLBoolean (*supported)(EGLDisplay, EGLSurface, EGLint) = nullptr;
    bool on = false, known = true;
    EGLSurface surface = EGL_NO_SURFACE;
    std::deque<Picture> waiting;
    int64_t last_at = 0, last_shown = 0;
    Shown sum;

    void forget() { surface = EGL_NO_SURFACE, waiting.clear(), last_at = last_shown = 0; }

    // Before the swap of a picture stamped `at`.
    void picture(EGLDisplay display, EGLSurface s, int64_t at) {
        if (!on || !known) return;
        if (s != surface) {
            forget();
            next_id = reinterpret_cast<decltype(next_id)>(eglGetProcAddress("eglGetNextFrameIdANDROID"));
            times = reinterpret_cast<decltype(times)>(eglGetProcAddress("eglGetFrameTimestampsANDROID"));
            supported = reinterpret_cast<decltype(supported)>(eglGetProcAddress("eglGetFrameTimestampSupportedANDROID"));
            known = next_id && times && supported && eglSurfaceAttrib(display, s, kTimestamps, EGL_TRUE) && supported(display, s, kPresent);
            std::fprintf(stderr, "video: when pictures are shown: %s\n", known ? "told" : "not told");
            if (!known) return;
            surface = s;
        }
        uint64_t id = 0;
        if (next_id(display, s, &id)) waiting.push_back({id, at});
        while (waiting.size() > 6) {  // (told some frames after it was shown)
            int64_t shown = kInvalid;
            if (!times(display, s, waiting.front().id, 1, &kPresent, &shown)) shown = kInvalid;
            if (shown == kPending && waiting.size() < 12) break;
            const int64_t stamped = waiting.front().at;
            waiting.pop_front();
            // Late: never shown, as the one after it was ready for the same refresh; or longer after the one before than it
            // was stamped after it. (Not after a pause.)
            if (shown <= 0) {
                sum.pictures++, sum.late++;
                last_shown = 0;
                continue;
            }
            const int64_t asked = stamped - last_at;
            if (last_shown && asked > 0 && asked < 100000000) {
                sum.pictures++;
                if (shown - last_shown > asked + asked / 2) sum.late++;
            }
            last_at = stamped, last_shown = shown;
        }
    }
} shown_times;
}  // namespace

Shown window_shown(bool watch) {
    if (watch != shown_times.on) shown_times.on = watch, shown_times.forget();
    Shown r = shown_times.sum;
    r.known = shown_times.known;
    shown_times.sum = {};
    return r;
}

void window_timing(SDL_Window* sdl, int64_t at) {
    const EGLSurface s = eglGetCurrentSurface(EGL_DRAW);
    if (s == EGL_NO_SURFACE) return;
    if (!at && s != buffered) return;  // (never stamped: as SDL has it)
    if (s != buffered) buffered = s, window_interval = -1, more_buffers(sdl);
    if (at && stamp()) stamp()(eglGetCurrentDisplay(), s, at);
    if (at) shown_times.picture(eglGetCurrentDisplay(), s, at);
    if (const int want = at ? 1 : 0; want != window_interval) SDL_GL_SetSwapInterval(window_interval = want);
}

void end() {
    std::lock_guard<std::mutex> lock(mutex);
    if (surface != EGL_NO_SURFACE && show_at && stamp()) stamp()(display, surface, show_at);
    if (surface != EGL_NO_SURFACE) eglSwapBuffers(display, surface);
    // Back to SDL's surface with EGL itself: SDL_GL_MakeCurrent believes it is still current and would do nothing.
    eglMakeCurrent(display, main_draw, main_read, context);
}

void release() {
    std::lock_guard<std::mutex> lock(mutex);
    buffered = EGL_NO_SURFACE;  // (SDL's surface goes too)
    shown_times.forget();
    // The window stays for begin() to draw into again unless Java has taken it away meanwhile.
    drop_surface(!(has_pending && !pending));
    if (has_pending && !pending) has_pending = false, width = 0, height = 0;
    changed.notify_all();
}

}  // namespace ntr::second

// ---- the shared engine input class (com.ntrrecomp.engine.NativeInput; DualDisplay.java) ----
#include "game_info.hpp"
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSecondWindow)(JNIEnv* env, jclass, jobject surface,
                                                                                    jint w, jint h) {
    ntr::second::set_window(surface ? ANativeWindow_fromSurface(env, surface) : nullptr, int(w), int(h));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSecondShows)(JNIEnv*, jclass, jint screen) {
    ntr::second::set_shows(int(screen));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSecondLog)(JNIEnv* env, jclass, jstring line) {
    if (!line) return;
    const char* text = env->GetStringUTFChars(line, nullptr);
    if (text) std::fprintf(stderr, "android: %s\n", text);  // (log.txt, for the bug report)
    if (text) env->ReleaseStringUTFChars(line, text);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSecondTouch)(JNIEnv*, jclass, jfloat x, jfloat y,
                                                                                jboolean down) {
    ntr::second::touch(float(x), float(y), down != JNI_FALSE);
}
#endif
