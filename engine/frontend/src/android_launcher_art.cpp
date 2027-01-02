// The Android launcher's pictures from the player's ROM: a tiny JNI shim over launcher_art.hpp, in libntrmusic.so beside
// the music, so the phone shows, makes and keeps exactly what the PC launcher does.
#include <jni.h>
#include <sys/resource.h>

#include <atomic>
#include <string>

#include "launcher_art.hpp"
#include "launcher_plain.hpp"

namespace {
std::atomic<long long> g_art{0};  // the job that may go on; any other gives up

std::string utf8(JNIEnv* env, jstring s) {
    const char* c = s ? env->GetStringUTFChars(s, nullptr) : nullptr;
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}
jintArray ints(JNIEnv* env, const ntr::RomPicture& p) {
    const jintArray a = env->NewIntArray(jsize(p.argb.size()));
    if (a) env->SetIntArrayRegion(a, 0, jsize(p.argb.size()), reinterpret_cast<const jint*>(p.argb.data()));
    return a;
}
}  // namespace

extern "C" {

// size: {width, height} comes back in it
JNIEXPORT jintArray JNICALL Java_com_ntrrecomp_engine_LauncherArt_nativePlain(JNIEnv* env, jclass, jstring game, jboolean name,
                                                                              jintArray size) {
    const auto p = name ? ntr::launcher_plain::name(utf8(env, game)) : ntr::launcher_plain::scene(utf8(env, game));
    const jint wh[2] = {p.w, p.h};
    env->SetIntArrayRegion(size, 0, 2, wh);
    return ints(env, p);
}

JNIEXPORT void JNICALL Java_com_ntrrecomp_engine_LauncherArt_nativeAllow(JNIEnv*, jclass, jlong job) { g_art = job; }

JNIEXPORT jint JNICALL Java_com_ntrrecomp_engine_LauncherArt_nativeCount(JNIEnv* env, jclass, jstring game) {
    return jint(ntr::launcher_art::paintings(utf8(env, game)).size());
}

JNIEXPORT jint JNICALL Java_com_ntrrecomp_engine_LauncherArt_nativeNextTurn(JNIEnv* env, jclass, jstring game, jint last) {
    return ntr::launcher_art::next_turn(utf8(env, game), last);
}

// {focus x, focus y, zoom, 1: the logo at the top}
JNIEXPORT jfloatArray JNICALL Java_com_ntrrecomp_engine_LauncherArt_nativePlace(JNIEnv* env, jclass, jstring game, jint turn) {
    const auto all = ntr::launcher_art::paintings(utf8(env, game));
    if (turn < 0 || size_t(turn) >= all.size()) return nullptr;
    const auto& p = all[size_t(turn)];
    const float v[4] = {p.focus_x, p.focus_y, p.zoom, p.logo_top ? 1.0f : 0.0f};
    const jfloatArray a = env->NewFloatArray(4);
    if (a) env->SetFloatArrayRegion(a, 0, 4, v);
    return a;
}

// Blocks; `to` (or null) gets the pictures: LauncherArt.Sink.
JNIEXPORT jboolean JNICALL Java_com_ntrrecomp_engine_LauncherArt_nativeMake(JNIEnv* env, jclass, jlong job, jstring game,
                                                                            jstring rom, jstring dir, jint first, jint count,
                                                                            jint threads, jint nice, jobject to) {
    ntr::launcher_art::Work work;
    work.threads = threads;
    work.on_thread = [nice] { setpriority(PRIO_PROCESS, 0, nice); };  // (Linux: of this thread alone)
    work.cancelled = [job] { return g_art.load() != job; };
    work.on_thread();  // (the caller is LauncherArt's own thread)
    std::function<void(const ntr::launcher_art::Art&, bool)> publish;
    if (to) {
        const jmethodID show = env->GetMethodID(env->GetObjectClass(to), "show", "([III[IIIZ)V");
        if (!show) return JNI_FALSE;
        publish = [=](const ntr::launcher_art::Art& a, bool fine) {
            if (env->ExceptionCheck()) return;
            const jintArray painting = ints(env, a.painting), logo = ints(env, a.logo);
            if (painting && logo)
                env->CallVoidMethod(to, show, painting, a.painting.w, a.painting.h, logo, a.logo.w, a.logo.h, jboolean(fine));
            env->DeleteLocalRef(painting);
            env->DeleteLocalRef(logo);
        };
    }
    return ntr::launcher_art::make(utf8(env, game), utf8(env, rom), utf8(env, dir), first, count, work, publish);
}

}  // extern "C"
