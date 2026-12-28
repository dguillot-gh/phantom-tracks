// C++ JNI bridge for Android BossRushBridge.java -> ntr::boss_rush_host::BossRushHost.
// Guarded by __ANDROID__ so desktop builds stay free of JNI headers.
#ifdef __ANDROID__

#include <jni.h>

#include <atomic>
#include <string>

#include "boss_rush_host.hpp"

namespace ntr::boss_rush_jni {

namespace {
std::atomic<ntr::boss_rush_host::BossRushHost*> g_host{nullptr};
}

void register_host(ntr::boss_rush_host::BossRushHost* host) {
    g_host.store(host, std::memory_order_release);
}

}  // namespace ntr::boss_rush_jni

extern "C" {

JNIEXPORT jboolean JNICALL Java_com_ntrrecomp_engine_BossRushBridge_nativeIsActive(JNIEnv*, jclass) {
    auto* h = ntr::boss_rush_jni::g_host.load(std::memory_order_acquire);
    return (h && h->is_active()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL Java_com_ntrrecomp_engine_BossRushBridge_nativeGetPhase(JNIEnv*, jclass) {
    auto* h = ntr::boss_rush_jni::g_host.load(std::memory_order_acquire);
    return h ? static_cast<jint>(h->phase()) : 0;
}

JNIEXPORT jstring JNICALL Java_com_ntrrecomp_engine_BossRushBridge_nativeGetTopBarText(JNIEnv* env, jclass) {
    auto* h = ntr::boss_rush_jni::g_host.load(std::memory_order_acquire);
    const std::string txt = h ? h->top_bar_text() : "";
    return env->NewStringUTF(txt.c_str());
}

JNIEXPORT jstring JNICALL Java_com_ntrrecomp_engine_BossRushBridge_nativeGetLastAttemptSummary(JNIEnv* env, jclass) {
    auto* h = ntr::boss_rush_jni::g_host.load(std::memory_order_acquire);
    const std::string txt = h ? h->last_attempt().summary_line() : "No previous Boss Rush attempt yet.";
    return env->NewStringUTF(txt.c_str());
}

JNIEXPORT jboolean JNICALL Java_com_ntrrecomp_engine_BossRushBridge_nativeStartRun(
    JNIEnv* env, jclass, jint modeIndex, jint presetIndex, jstring practiceBossId,
    jboolean shuffled, jint startingHearts, jint potions) {
    auto* h = ntr::boss_rush_jni::g_host.load(std::memory_order_acquire);
    if (!h) return JNI_FALSE;

    const auto full_mode = (h->game() == ntr::remaster::boss_rush::BossGame::SpiritTracks)
                               ? ntr::remaster::boss_rush::BossRushMode::FullStGauntlet
                               : ntr::remaster::boss_rush::BossRushMode::FullPhGauntlet;
    const auto mode = (modeIndex == 1) ? ntr::remaster::boss_rush::BossRushMode::Practice : full_mode;
    const auto preset = static_cast<ntr::remaster::boss_rush::DifficultyPreset>(
        presetIndex >= 0 && presetIndex <= 4 ? presetIndex : 0);

    auto cfg = ntr::remaster::boss_rush::BossRushConfig::for_preset(mode, preset);
    if (practiceBossId) {
        const char* raw = env->GetStringUTFChars(practiceBossId, nullptr);
        if (raw) {
            cfg.practice_boss_id = raw;
            env->ReleaseStringUTFChars(practiceBossId, raw);
        }
    }
    cfg.order = (shuffled == JNI_TRUE) ? ntr::remaster::boss_rush::BossOrder::Shuffled
                                       : ntr::remaster::boss_rush::BossOrder::Canonical;
    if (preset == ntr::remaster::boss_rush::DifficultyPreset::Custom) {
        cfg.starting_hearts = startingHearts;
        cfg.potion_count = potions;
    }
    std::string err;
    return h->start_run(cfg, err) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_ntrrecomp_engine_BossRushBridge_nativeDispatchAction(
    JNIEnv*, jclass, jint action) {
    auto* h = ntr::boss_rush_jni::g_host.load(std::memory_order_acquire);
    if (!h) return JNI_FALSE;
    switch (action) {
        case 1: return h->retry_current_boss(false) ? JNI_TRUE : JNI_FALSE;
        case 2: return h->retry_gauntlet() ? JNI_TRUE : JNI_FALSE;
        case 3: return h->retry_current_boss(true) ? JNI_TRUE : JNI_FALSE;
        case 6: h->stop_run("android menu"); return JNI_TRUE;
        case 7: h->finish_summary_and_leave(); return JNI_TRUE;
        default: return JNI_FALSE;
    }
}

}  // extern "C"

#endif  // __ANDROID__
