// Android only: the on-screen pad's calls into the game (com.ntrrecomp.engine.NativeInput). (The program's output goes to
// logcat and log.txt: log_file.cpp.)
#ifdef __ANDROID__
#include <android/log.h>
#include <jni.h>

#include <algorithm>
#include <utility>
#include <vector>

#include "achievement_view.hpp"
#include "game.hpp"
#include "game_info.hpp"
#include "music/made_music.h"
#include "ntr/runtime.hpp"
#include "pad_input.hpp"
#include "rom_art.hpp"
#include "single_screen.hpp"
#include "tr.hpp"

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetButtons)(JNIEnv*, jclass, jint held) {
    const uint32_t was = ntr::pad::held.exchange(uint32_t(held));
    ntr::pad::pressed.fetch_or(uint32_t(held) & ~was);  // (a press, kept even if let go before the next frame)
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMic)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::blow.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMicSample)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::blow_sample.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetLid)(JNIEnv*, jclass, jboolean closed) {
    ntr::pad::lid.store(closed != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativePulseLid)(JNIEnv*, jclass) {
    ntr::pulse_lid_close();
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeShowScreen)(JNIEnv*, jclass, jint layout) {
    ntr::pad::show.store(int(layout));
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeMapOffset)(JNIEnv*, jclass) {
    return jint(ntr::pad::map_dy.load());
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeMapHidden)(JNIEnv*, jclass) {
    return ntr::pad::map_hidden.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeStylusScreen)(JNIEnv*, jclass) {
    return ntr::pad::stylus_screen.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeOverFileList)(JNIEnv*, jclass, jfloat x, jfloat y, jfloat reach) {
    const ntr::Rect list{float(ntr::pad::list_x.load()), float(ntr::pad::list_y.load()), float(ntr::pad::list_w.load()),
                         float(ntr::pad::list_h.load())};
    return ntr::button_over(list, x, y, reach) ? JNI_TRUE : JNI_FALSE;
}

// The buttons shown: x, y, w, h of each (DsPad).
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetButtonBoxes)(JNIEnv* env, jclass, jintArray xywh) {
    std::vector<jint> v(xywh ? size_t(env->GetArrayLength(xywh)) : 0);
    if (!v.empty()) env->GetIntArrayRegion(xywh, 0, jsize(v.size()), v.data());
    std::vector<ntr::Rect> boxes;
    for (size_t i = 0; i + 3 < v.size(); i += 4) boxes.push_back({float(v[i]), float(v[i + 1]), float(v[i + 2]), float(v[i + 3])});
    ntr::pad::set_shown_boxes(std::move(boxes));
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWalking)(JNIEnv*, jclass) {
    return ntr::pad::walking.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMap)(JNIEnv*, jclass, jint x, jint y, jint w, jint h) {
    ntr::pad::map_x.store(int(x));
    ntr::pad::map_y.store(int(y));
    ntr::pad::map_h.store(int(h));
    ntr::pad::map_w.store(int(w));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetLeftClear)(JNIEnv*, jclass, jint x, jint top) {
    ntr::pad::left_clear.store(int(x));
    ntr::pad::top_clear.store(int(top));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSmooth)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::smooth.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetStretch)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::stretch.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetDualBoss)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::dual_boss.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetScreenFilter)(JNIEnv*, jclass, jint filter,
                                                                                 jint strength) {
    ntr::pad::screen_filter.store(std::clamp(int(filter), 0, 10));
    ntr::pad::filter_strength.store(std::clamp(int(strength), 0, 100));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetUpscaler)(JNIEnv*, jclass, jint mode,
                                                                              jint sharpness) {
    ntr::pad::upscaler.store(std::clamp(int(mode), 0, 2));
    ntr::pad::upscaler_sharpness.store(std::clamp(int(sharpness), 0, 100));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetLinkOutfit)(JNIEnv*, jclass, jint mode) {
    ntr::pad::link_outfit.store(mode >= 0 && mode <= 2 ? int(mode) : 0);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeLinkOutfitUsable)(JNIEnv*, jclass) {
    return ntr::pad::link_outfit_ok.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMasterVolume)(JNIEnv*, jclass, jint percent) {
    ntr::pad::master_volume.store(std::clamp(int(percent), 0, 100));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMixVolumes)(JNIEnv*, jclass, jint music, jint effects,
                                                                               jint beep) {
    ntr::pad::mix_volumes.store(std::clamp(int(music), 0, 100) | std::clamp(int(effects), 0, 100) << 8 |
                                std::clamp(int(beep), 0, 100) << 16);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetEnhancedAudio)(JNIEnv*, jclass, jint mode,
                                                                                  jint quality) {
    ntr::pad::audio_mode.store(std::clamp(int(mode), 0, 4));
    ntr::pad::audio_quality.store(std::clamp(int(quality), 0, 1));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMusic)(JNIEnv*, jclass, jint choice) {
    ntr::pad::music.store(std::clamp(int(choice), 0, 2));
}

// How many of the enhanced songs are made, times 65536, plus how many there will be.
extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeMusicMade)(JNIEnv*, jclass) {
    return ntr::pad::music_made.load() << 16 | ntr::pad::music_all.load();
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeCancelMusicBuild)(JNIEnv*, jclass) {
    pt::remaster::audio::MadeMusic::cancelAll();
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetHdText)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::hd_text.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSubtitles)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::subtitles.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMinimap)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::minimap_told.store(-1);  // (the newer word)
    ntr::pad::minimap.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeTakeMinimap)(JNIEnv*, jclass) {
    return jint(ntr::pad::minimap_told.exchange(-1));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMinimapHints)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::minimap_hints.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetTrophyPopups)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::trophy_popups.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetVehicleHints)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::vehicle_hints.store(on != JNI_FALSE ? 1 : 0);
}

// "Two-screen scenes" (GameMenu.java): 0 the two halves one above the other, 1 one camera; `single`: the Single layout's.
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetOneCamera)(JNIEnv*, jclass, jboolean single, jboolean on) {
    (single != JNI_FALSE ? ntr::pad::single_one_camera : ntr::pad::one_camera).store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetPadMode)(JNIEnv*, jclass, jint mode) {
    ntr::pad::pad_mode.store(mode >= 0 && mode <= 2 ? mode : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetPadPlay)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::pad_play.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetTrainOptions)(JNIEnv*, jclass, jint bits) {
    ntr::pad::train_opts.store(bits & 7);
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeVehicleMode)(JNIEnv*, jclass) {
    return ntr::pad::vehicle_mode.load();
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeShipLeft)(JNIEnv*, jclass) {
    return ntr::pad::ship_left.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeVehicleZonesOn)(JNIEnv*, jclass) {
    return ntr::pad::vehicle_zones_on.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetVehicleOverlay)(JNIEnv*, jclass, jint scale,
                                                                                    jint opacity, jint flags) {
    ntr::pad::vehicle_scale.store(scale >= 50 && scale <= 200 ? int(scale) : 100);
    ntr::pad::vehicle_opacity.store(opacity >= 5 && opacity <= 100 ? int(opacity) : 60);
    ntr::pad::vehicle_flags.store(flags & 7);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetAimMode)(JNIEnv*, jclass, jint v) {
    ntr::pad::aim_mode.store(v >= 0 && v <= 3 ? v : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetAimSpeed)(JNIEnv*, jclass, jint v) {
    ntr::pad::aim_speed.store(v >= 0 && v <= 4 ? v : 2);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetPointerSpeed)(JNIEnv*, jclass, jint v) {
    ntr::pad::pointer_speed.store(v >= 0 && v <= 2 ? v : 1);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetVirtualStylus)(JNIEnv*, jclass, jint v) {
    ntr::pad::virtual_stylus.store(v >= 0 && v <= 2 ? v : 1);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetMenuHold)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::menu_hold.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetAutosave)(JNIEnv*, jclass, jint minutes) {
    ntr::pad::autosave_minutes.store(minutes > 0 ? int(minutes) : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetChoiceSelect)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::choice_select.store(on ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetStartHold)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::start_hold.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeMenuChord)(JNIEnv*, jclass) {
    ntr::pad::menu_chord.store(true);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeTakeStartMenuRequest)(JNIEnv*, jclass) {
    return ntr::pad::start_menu_request.exchange(false) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetClock)(JNIEnv*, jclass, jint hour, jint days) {
    ntr::pad::clock_days.store(std::max(0, int(days)));
    ntr::pad::clock_hour.store(int(hour));
}

// The menu's picture in `slot` (rom_art.hpp, from the player's ROM as the game started): {w, h, argb...}, or null.
extern "C" JNIEXPORT jintArray JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeMenuPicture)(JNIEnv* env, jclass, jint slot) {
    const ntr::RomPicture p = ntr::published_menu_picture(slot);
    if (p.empty() || p.argb.size() != size_t(p.w) * size_t(p.h)) return nullptr;
    const jsize n = jsize(2 + p.argb.size());
    jintArray out = env->NewIntArray(n);
    if (!out) return nullptr;
    const jint size[2] = {p.w, p.h};
    env->SetIntArrayRegion(out, 0, 2, size);
    env->SetIntArrayRegion(out, 2, jsize(p.argb.size()), reinterpret_cast<const jint*>(p.argb.data()));
    return out;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetTextSpeed)(JNIEnv*, jclass, jint v) {
    ntr::pad::text_speed.store(v >= 0 && v <= 2 ? v : 0);
}
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetDizziness)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::dizziness.store(on ? 1 : 0);
}
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetHeroMode)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::hero_mode.store(on != JNI_FALSE ? 1 : 0);
}
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetCannonAssist)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::cannon_assist.store(on ? 1 : 0);
}
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetItemHold)(JNIEnv*, jclass, jint v) {
    ntr::pad::item_hold.store(v >= 0 && v <= 1 ? v : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetBombchuMode)(JNIEnv*, jclass, jint v) {
    ntr::pad::bombchu_mode.store(v >= 0 && v <= 1 ? v : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetQuickCycle)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::quick_cycle.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetLockOn)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::lock_on.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetPadMap)(JNIEnv* env, jclass, jstring map) {
    const char* text = env->GetStringUTFChars(map, nullptr);
    {
        std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
        ntr::pad::pad_map_text = text ? text : "";
    }
    if (text) env->ReleaseStringUTFChars(map, text);
    ntr::pad::pad_map_new = true;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSwapTaken)(JNIEnv*, jclass) {
    return ntr::pad::swap_taken.load() ? JNI_TRUE : JNI_FALSE;
}

// The vehicles' buttons (GameMenu: "train_map" / "boat_map" / "salvage_map", as in settings.ini). set: ntr::VehicleSet (0 train, 1 boat, 2 salvage).
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetVehicleMap)(JNIEnv* env, jclass, jint set, jstring map) {
    if (set < 0 || set > 2) return;
    const char* text = env->GetStringUTFChars(map, nullptr);
    {
        std::lock_guard<std::mutex> lock(ntr::pad::pad_map_mutex);
        ntr::pad::vehicle_map_text[set] = text ? text : "";
    }
    if (text) env->ReleaseStringUTFChars(map, text);
    ntr::pad::vehicle_map_new[set] = true;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFps)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::fps.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT jfloat JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeGameFps)(JNIEnv*, jclass) {
    return jfloat(ntr::pad::game_fps10.load()) / 10.0f;
}

extern "C" JNIEXPORT jfloat JNICALL NTR_JNI(NTR_INPUT_CLASS, nativePictureFps)(JNIEnv*, jclass) {
    return jfloat(ntr::pad::picture_fps10.load()) / 10.0f;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeRefresh)(JNIEnv*, jclass, jlong at, jdouble every) {
    // (two refreshes more or less with the other's value: the next frame has both)
    ntr::pad::panel_every.store(double(every));
    ntr::pad::panel_at.store(int64_t(at));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSaveState)(JNIEnv*, jclass, jint slot) {
    ntr::pad::state_save.store(int(slot));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeLoadState)(JNIEnv*, jclass, jint slot) {
    ntr::pad::state_load.store(int(slot));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetVideo)(JNIEnv*, jclass, jboolean gpu, jint scale) {
    ntr::pad::video.store((gpu != JNI_FALSE ? 1 << 8 : 0) | (int(scale) & 0xFF));
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeGpuFailed)(JNIEnv*, jclass) {
    return ntr::pad::gpu_failed.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFpsCorner)(JNIEnv*, jclass, jint corner) {
    ntr::pad::fps_corner.store(int(corner) & 3);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetUnpaced)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::unpaced.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetStick)(JNIEnv*, jclass, jfloat x, jfloat y) {
    ntr::pad::stick_x.store(int(x * 1000.0f));
    ntr::pad::stick_y.store(int(y * 1000.0f));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetCompute)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::compute.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeComputeFailed)(JNIEnv*, jclass) {
    return ntr::pad::compute_failed.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetTextures)(JNIEnv*, jclass, jint mode) {
    ntr::pad::textures.store(std::clamp(int(mode), 0, 7));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetLinkClothes)(JNIEnv*, jclass, jint mode) {
    ntr::pad::link_clothes.store(std::clamp(int(mode), 0, 3));
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeLinkClothesAvailable)(JNIEnv*, jclass) {
    return ntr::pad::link_clothes_ok.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetInterpolate)(JNIEnv*, jclass, jboolean on) {
    const int v = on != JNI_FALSE ? 1 : 0;
    ntr::pad::interpolate.store(v);
    ntr::pad::frame_rate.store(v);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFrameRate)(JNIEnv*, jclass, jint rateIndex) {
    const int idx = std::clamp(int(rateIndex), 0, 5);
    ntr::pad::frame_rate.store(idx);
    ntr::pad::interpolate.store(idx > 0 ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSmoothCuts)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::smooth_cuts.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetCinema)(JNIEnv*, jclass, jint bars, jint dof) {
    ntr::pad::cinema_bars.store(std::clamp(int(bars), 0, 2));
    ntr::pad::cinema_dof.store(std::clamp(int(dof), 0, 2));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetLighting)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::rt_light.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetContactShadows)(JNIEnv*, jclass, jint mode) {
    ntr::pad::contact_shadows.store(std::clamp(int(mode), 0, 2));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetGlow)(JNIEnv*, jclass, jint mode) {
    ntr::pad::glow.store(std::clamp(int(mode), 0, 2));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSailSpeed)(JNIEnv*, jclass, jint speed) {
    ntr::pad::sail_speed.store(std::clamp(int(speed), 0, 2));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSeaCamInvert)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::sea_cam_invert.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFishingAssist)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::fishing_assist.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetAutoHourglass)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::auto_hourglass.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetAutoPuzzles)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::auto_puzzles.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetGoronDirect)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::goron_direct.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFreeSailing)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::free_sailing.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSailingCalls)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::sailing_calls.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFreeCam)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::free_cam.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFirstPersonAim)(JNIEnv*, jclass, jint v) {
    ntr::pad::first_person_aim.store(std::clamp(int(v), 0, 1));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetAdventureMenu)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::adventure_menu.store(on != JNI_FALSE ? 1 : 0);
}

// Back with a menu the game draws open (the adventure menu): it closes that menu (true), else false.
extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeOverlayBack)(JNIEnv*, jclass) {
    if (!ntr::pad::overlay_open.load()) return JNI_FALSE;
    ntr::pad::overlay_back.store(true);
    return JNI_TRUE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetRumble)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::rumble.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetActionPrompt)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::action_prompt.store(on != JNI_FALSE ? 1 : 0);
}
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetPromptStyle)(JNIEnv*, jclass, jint v) {
    ntr::pad::prompt_style.store(v >= 0 && v <= 3 ? v : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetZeldaMove)(JNIEnv*, jclass, jint mode) {
    ntr::pad::zelda_move.store(mode >= 0 && mode <= 2 ? mode : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetZeldaKey)(JNIEnv*, jclass, jboolean held) {
    ntr::pad::zelda_key.store(held != JNI_FALSE);
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeZeldaHud)(JNIEnv*, jclass) {
    return ntr::pad::zelda_hud.load();
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetButtonText)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::button_text.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetButtonIcons)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::button_icons.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeButtonTextRules)(JNIEnv*, jclass) {
    return ntr::pad::button_text_rules.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetWide)(JNIEnv*, jclass, jint mode) {
    ntr::pad::wide_mode.store(std::clamp(int(mode), 0, 3));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetStickMode)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::stick_mode.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeRequestResume)(JNIEnv*, jclass) {
    ntr::pad::resume_done.store(false);
    ntr::pad::resume_request.store(true);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeFluteActive)(JNIEnv*, jclass) {
    return ntr::pad::flute_active.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFlutePipe)(JNIEnv*, jclass, jint pipe) {
    ntr::pad::flute_pipe.store(pipe >= 0 && pipe < 6 ? int(pipe) : -1);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativePlayFluteSong)(JNIEnv*, jclass, jint song) {
    ntr::pad::flute_song.store(song >= 0 && song < 5 ? int(song) : -1);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFluteSingleScreen)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::flute_single.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFluteAutoDuet)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::flute_auto_duet.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFluteAutoBlow)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::flute_auto_blow.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFluteButtons)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::flute_buttons.store(on != JNI_FALSE);
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeFlutePipeAt)(JNIEnv*, jclass, jfloat x, jfloat y) {
    return ntr::pad::flute_pipe_at(x, y);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeFluteButtonsOk)(JNIEnv*, jclass) {
    return ntr::pad::flute_buttons_ok.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeResumeDone)(JNIEnv*, jclass) {
    return ntr::pad::resume_done.load() && !ntr::pad::resume_request.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeAchievementsData)(JNIEnv* env, jclass) {
    std::string out;
    if (ntr::AchievementsSnapshot snap; ntr::game::achievements(snap)) {
        out.reserve(snap.items.size() * 120);
        out += std::to_string(snap.unlocked_count) + "\t" + std::to_string(snap.total_count) + "\t" +
               std::to_string(snap.unlocked_points) + "\t" + std::to_string(snap.total_points) + "\n";
        for (const auto& a : snap.items) {
            out += std::to_string(a.number) + "\t" + a.id + "\t" + a.title + "\t" + a.description + "\t" +
                   std::to_string(a.points) + "\t" + a.category + "\t" +
                   (a.unlocked ? "1" : "0") + "\t" + std::to_string(a.progress_cur) + "\t" +
                   std::to_string(a.progress_max) + "\n";
        }
    }
    return env->NewStringUTF(out.c_str());
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeResetAchievements)(JNIEnv*, jclass) {
    ntr::game::reset_achievements();
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetFixes)(JNIEnv*, jclass, jint fixes) {
    ntr::pad::fixes.store(std::clamp(int(fixes), 0, 3));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetUiSpanish)(JNIEnv*, jclass, jboolean on) {
    ntr::set_ui_spanish(on != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetKeyMap)(JNIEnv* env, jclass, jstring map) {
    const char* text = map ? env->GetStringUTFChars(map, nullptr) : nullptr;
    {
        std::lock_guard<std::mutex> lock(ntr::pad::key_map_mutex);
        ntr::pad::key_map_text = text ? text : "";
    }
    if (text) env->ReleaseStringUTFChars(map, text);
    ntr::pad::key_map_new = true;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeIsDevEnabled)(JNIEnv*, jclass) {
    return ntr::pad::dev_enabled.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDebugOverlay)(JNIEnv*, jclass) {
    return ntr::pad::debug_overlay_state.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetDebugOverlay)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::debug_overlay_req.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDebugSpeed)(JNIEnv*, jclass) {
    return jint(ntr::pad::debug_speed_state.load());
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetDebugSpeed)(JNIEnv*, jclass, jint idx) {
    ntr::pad::debug_speed_req.store(std::clamp(int(idx), 0, 3));
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDebugHold)(JNIEnv*, jclass) {
    return ntr::pad::debug_hold_state.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetDebugHold)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::debug_hold_req.store(on != JNI_FALSE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDebugStep)(JNIEnv*, jclass) {
    ntr::pad::debug_step_req.fetch_add(1);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDebugSave)(JNIEnv*, jclass) {
    ntr::pad::debug_save_req.store(true);
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDebugLoad)(JNIEnv*, jclass) {
    ntr::pad::debug_load_req.store(true);
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSandbox)(JNIEnv*, jclass) {
    return ntr::pad::sandbox_state.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSandboxAvailable)(JNIEnv*, jclass) {
    return ntr::pad::sandbox_available.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSetSandbox)(JNIEnv*, jclass, jboolean on) {
    ntr::pad::sandbox_req.store(on != JNI_FALSE ? 1 : 2);
}

extern "C" JNIEXPORT jint JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDevStates)(JNIEnv*, jclass) {
    return jint(ntr::pad::dev_states_count.load());
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeDevQuickState)(JNIEnv*, jclass, jboolean load) {
    ntr::pad::dev_state_req.store(load != JNI_FALSE ? 2 : 1);
}

extern "C" JNIEXPORT jobjectArray JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeTestStates)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(jsize(ntr::pad::test_states_list.size()), strCls, nullptr);
    for (size_t i = 0; i < ntr::pad::test_states_list.size(); i++) {
        jstring s = env->NewStringUTF(ntr::pad::test_states_list[i].c_str());
        env->SetObjectArrayElement(arr, jsize(i), s);
        env->DeleteLocalRef(s);
    }
    return arr;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeLoadTestState)(JNIEnv* env, jclass, jstring name) {
    const char* text = name ? env->GetStringUTFChars(name, nullptr) : nullptr;
    {
        std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
        ntr::pad::load_test_state_req = text ? text : "";
    }
    if (text) env->ReleaseStringUTFChars(name, text);
}

// The dev sandbox's story saves (dev/saves/): their labels, and starting the sandbox on one (by its place in the list).
extern "C" JNIEXPORT jobjectArray JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeSandboxSaves)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(jsize(ntr::pad::sandbox_saves_list.size()), strCls, nullptr);
    for (size_t i = 0; i < ntr::pad::sandbox_saves_list.size(); i++) {
        jstring s = env->NewStringUTF(ntr::pad::sandbox_saves_list[i].c_str());
        env->SetObjectArrayElement(arr, jsize(i), s);
        env->DeleteLocalRef(s);
    }
    return arr;
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeLoadSandboxSave)(JNIEnv*, jclass, jint index) {
    std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
    ntr::pad::load_sandbox_save_req = int(index);
}

extern "C" JNIEXPORT jobjectArray JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpCourses)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(jsize(ntr::pad::warp_courses_list.size()), strCls, nullptr);
    for (size_t i = 0; i < ntr::pad::warp_courses_list.size(); i++) {
        jstring s = env->NewStringUTF(ntr::pad::warp_courses_list[i].c_str());
        env->SetObjectArrayElement(arr, jsize(i), s);
        env->DeleteLocalRef(s);
    }
    return arr;
}

extern "C" JNIEXPORT jstring JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpWhere)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
    return env->NewStringUTF(ntr::pad::warp_where_text.c_str());
}

extern "C" JNIEXPORT jstring JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpArmed)(JNIEnv* env, jclass) {
    std::lock_guard<std::mutex> lock(ntr::pad::dev_data_mutex);
    return env->NewStringUTF(ntr::pad::warp_armed_text.c_str());
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpArm)(JNIEnv*, jclass, jint course, jint exitIdx) {
    ntr::pad::warp_arm_exit_req.store(int(exitIdx));
    ntr::pad::warp_arm_course_req.store(int(course));
}

extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpCancel)(JNIEnv*, jclass) {
    ntr::pad::warp_cancel_req.store(true);
}

// "Go now": the game's own warp at once (a game whose adapter can, nativeWarpNowSupported). The flag is stored before
// the course, which the game thread takes first.
extern "C" JNIEXPORT void JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpGo)(JNIEnv*, jclass, jint course, jint exitIdx) {
    ntr::pad::warp_now_req.store(true);
    ntr::pad::warp_arm_exit_req.store(int(exitIdx));
    ntr::pad::warp_arm_course_req.store(int(course));
}

extern "C" JNIEXPORT jboolean JNICALL NTR_JNI(NTR_INPUT_CLASS, nativeWarpNowSupported)(JNIEnv*, jclass) {
    return ntr::pad::warp_now_supported.load() ? JNI_TRUE : JNI_FALSE;
}

#endif
