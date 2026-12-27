#include "PlaystylePresets.h"

#include <algorithm>
#include <cstdlib>

namespace ntr::remaster::onboarding {
namespace {

bool parse_on(const std::map<std::string, std::string>& ini, const char* key, bool def) {
    const auto it = ini.find(key);
    if (it == ini.end() || it->second.empty()) return def;
    return it->second == "1" || it->second == "on" || it->second == "true";
}

int parse_int(const std::map<std::string, std::string>& ini, const char* key, int def) {
    const auto it = ini.find(key);
    if (it == ini.end() || it->second.empty()) return def;
    return std::atoi(it->second.c_str());
}

std::string parse_str(const std::map<std::string, std::string>& ini, const char* key, const char* def) {
    const auto it = ini.find(key);
    if (it == ini.end() || it->second.empty()) return def;
    return it->second;
}

int parse_tex_filter(const std::map<std::string, std::string>& ini) {
    if (const auto it = ini.find("tex_filter"); it != ini.end() && !it->second.empty()) {
        const std::string& v = it->second;
        if (v == "1" || v == "smooth") return 1;
        if (v == "2" || v == "xbr2") return 2;
        if (v == "3" || v == "xbr3") return 3;
        if (v == "4" || v == "xbr4") return 4;
        if (v == "5" || v == "hq2") return 5;
        if (v == "6" || v == "hq3") return 6;
        if (v == "7" || v == "hq4") return 7;
        return 0;
    }
    if (const auto it = ini.find("textures"); it != ini.end() && !it->second.empty()) {
        const std::string& v = it->second;
        if (v == "1" || v == "smooth" || v == "2" || v == "sharp") return 1;
        if (v == "3" || v == "xbr") return 2;
    }
    return 0;
}

int parse_frame_rate(const std::map<std::string, std::string>& ini) {
    if (const auto it = ini.find("frame_rate"); it != ini.end() && !it->second.empty()) {
        const std::string& v = it->second;
        if (v == "1" || v == "60") return 1;
        if (v == "2" || v == "120") return 2;
        if (v == "3" || v == "144") return 3;
        if (v == "4" || v == "165") return 4;
        if (v == "5" || v == "240") return 5;
        return 0;
    }
    if (const auto it = ini.find("interpolate"); it != ini.end() && !it->second.empty()) {
        return (it->second == "1" || it->second == "on") ? 1 : 0;
    }
    return 0;
}

}  // namespace

void ApplyClassicPreset(SuiteSettings& s) {
    s.playstyle_preset = PlaystylePreset::Classic;

    // Visuals: authentic original DS presentation, 0.0 ms enhancement overhead.
    s.layout = "both";
    s.one_camera = false;
    s.single_one_camera = false;
    s.renderer = "software";
    s.scale = 2;
    s.wide = false;
    s.wide_mode = 1;
    s.tex_filter = 0;
    s.smooth = false;
    s.hd_text = false;
    s.fixes = 0;
    s.frame_rate = 0;
    s.smooth_cuts = false;
    s.cinema_bars = 0;
    s.cinema_dof = 0;
    s.screen_filter = 0;
    s.filter_strength = 100;

    // Controls & Assists: all gameplay assists and puzzle auto-solves OFF for Classic parity
    // and RetroAchievements Hardcore eligibility.
    s.pad_mode = 0;  // Auto lets touch/mouse stylus or controller work naturally
    s.pad_play = false;
    s.stick = false;
    s.virtual_stylus = 1;
    s.choice_select = false;
    s.quick_cycle = false;
    s.lock_on = false;
    s.ship_controls = false;
    s.train_controls = false;
    s.free_sailing = false;
    s.free_cam = false;
    s.goron_direct = false;
    s.zelda_move = 0;  // Drawn path (DS)
    s.auto_puzzles = false;
    s.auto_hourglass = false;
    s.auto_duet = false;
    s.fishing_assist = false;

    // Accessibility: keep physical-hardware replacement keys available (non-gameplay cheats)
    // while keeping visual overlays off.
    s.auto_blow = false;
    s.blow_key = 16;  // M
    s.lid_key = 6;    // C
    s.item_hold = 0;
    s.subtitles = false;
    s.action_prompt = false;
    s.button_text = false;
    s.button_icons = true;

    // Audio & QoL
    s.master_volume = 100;
    s.adventure_menu = false;
    s.sail_speed = 0;

    // TODO(wire-when-merged: painted-kuwahara-textures) -> ensure painted upscaler OFF
    // TODO(wire-when-merged: external-hd-texture-packs) -> ensure external HD packs OFF
    // TODO(wire-when-merged: rom-asset-bake-cache) -> ensure first-boot bake OFF
    // TODO(wire-when-merged: remaster-lighting-shadows-mxao) -> ensure shadows/rim/MXAO OFF
    // TODO(wire-when-merged: audio-remaster-48-96khz-hrtf) -> ensure native DS audio, HRTF OFF
    // TODO(wire-when-merged: qol-skip-repeat-tutorials) -> ensure skip repeat tutorials OFF
}

void ApplyEnhancedPreset(SuiteSettings& s, PlatformProfile profile) {
    s.playstyle_preset = PlaystylePreset::Enhanced;

    // Visuals: modern Pure Single-Screen widescreen remaster tuned to platform GPU floor.
    s.layout = "single";
    s.one_camera = true;
    s.single_one_camera = true;
    s.renderer = "opengl";
    s.wide = true;
    s.wide_mode = 1;  // 16:9
    s.smooth = false;
    s.hd_text = true;
    s.frame_rate = 1;  // 60 Hz gx_interp
    s.smooth_cuts = true;
    s.cinema_bars = 0;
    s.screen_filter = 0;
    s.filter_strength = 100;

    if (profile == PlatformProfile::Desktop) {
        s.scale = 4;
        s.tex_filter = 2;  // xBR 2x
        s.fixes = 3;       // Seams + Warp
        s.cinema_dof = 1;  // Cutscenes (High)
    } else {
        // Mobile / Android performance floor: keep GPU shader cost balanced for Adreno/Mali.
        s.scale = 2;
        s.tex_filter = 1;  // Smooth (lighter than xBR/HQx on mobile tile GPUs)
        s.fixes = 1;       // Seams
        s.cinema_dof = 0;  // Off on mobile to preserve 60 fps headroom
    }

    // Controls & Companion Controls: full modern gamepad-first experience.
    s.pad_mode = 0;  // Hybrid (Auto)
    s.pad_play = true;
    s.stick = true;
    s.virtual_stylus = 1;
    s.choice_select = true;
    s.quick_cycle = true;
    s.lock_on = true;
    s.ship_controls = true;
    s.train_controls = true;
    s.free_sailing = true;
    s.free_cam = true;
    s.goron_direct = true;
    s.zelda_move = 2;  // Direct
    s.auto_puzzles = true;
    s.auto_hourglass = false;
    s.auto_duet = false;
    s.fishing_assist = false;

    // Accessibility defaults for seamless stylus-free & single-screen play.
    s.auto_blow = true;
    s.blow_key = 16;  // M
    s.lid_key = 6;    // C
    s.item_hold = 0;
    s.subtitles = true;
    s.action_prompt = true;
    s.button_text = true;
    s.button_icons = true;

    // Audio & QoL
    s.master_volume = 100;
    s.adventure_menu = true;
    s.sail_speed = 0;

    // TODO(wire-when-merged: painted-kuwahara-textures) -> enable Painted/Kuwahara on Desktop
    // TODO(wire-when-merged: external-hd-texture-packs) -> enable external HD pack auto-load
    // TODO(wire-when-merged: rom-asset-bake-cache) -> enable first-boot cache bake when upscaler active
    // TODO(wire-when-merged: remaster-lighting-shadows-mxao) -> Desktop: High, MobileAndroid: Balanced
    // TODO(wire-when-merged: discovery-gated-puzzle-autosolve) -> default to Discovery-Gated mode
    // TODO(wire-when-merged: audio-remaster-48-96khz-hrtf) -> Desktop: 96 kHz + HRTF, MobileAndroid: 48 kHz
    // TODO(wire-when-merged: qol-skip-repeat-tutorials) -> enable skip repeat tutorials
}

RetroAchievementsStatus EvaluateRetroAchievementsStatus(const SuiteSettings& s) {
    RetroAchievementsStatus st;
    if (s.auto_puzzles) st.blocking_toggles.emplace_back("Auto-solve touch & drawing puzzles");
    if (s.auto_hourglass) st.blocking_toggles.emplace_back("Phantom Sphere auto-draw (PH)");
    if (s.auto_duet) st.blocking_toggles.emplace_back("Spirit Flute Auto Duet (ST)");
    if (s.fishing_assist) st.blocking_toggles.emplace_back("Fishing assist (PH)");
    if (s.sail_speed > 0) st.blocking_toggles.emplace_back("Sailing speed boost (PH)");
    if (s.free_sailing) st.blocking_toggles.emplace_back("Direct free sailing (PH)");
    if (s.goron_direct) st.blocking_toggles.emplace_back("Gongoron direct controls (PH)");
    if (s.zelda_move > 0) st.blocking_toggles.emplace_back("Phantom Zelda Free/Direct controls (ST)");
    if (s.free_cam) st.blocking_toggles.emplace_back("Free camera");
    if (s.lock_on) st.blocking_toggles.emplace_back("Enemy lock-on (PH)");

    st.is_hardcore_eligible = st.blocking_toggles.empty();
    return st;
}

SuiteSettings LoadSuiteSettings(const std::map<std::string, std::string>& ini) {
    SuiteSettings s;
    s.setup_wizard_completed = parse_on(ini, "setup_wizard_completed", false);
    const int ver = parse_int(ini, "setup_wizard_version", 0);
    s.setup_wizard_version = ver > 0 ? static_cast<uint32_t>(ver) : 0u;
    s.playstyle_preset = ParsePlaystylePreset(parse_str(ini, "playstyle_preset", "classic"));

    const std::string lay = parse_str(ini, "layout", "bottom");
    if (lay == "top" || lay == "both" || lay == "single" || lay == "auto" || lay == "bottom") {
        s.layout = lay;
    } else {
        s.layout = "bottom";
    }
    s.one_camera = parse_on(ini, "one_camera", false);
    s.single_one_camera = parse_on(ini, "single_one_camera", true);

    const std::string ren = parse_str(ini, "renderer", "opengl");
    s.renderer = (ren == "software") ? "software" : "opengl";

    const int sc = parse_int(ini, "scale", 4);
    s.scale = (sc == 2 || sc == 4 || sc == 6 || sc == 8) ? sc : 4;
    s.wide = parse_on(ini, "wide", false);
    s.wide_mode = std::clamp(parse_int(ini, "wide_mode", 1), 1, 3);
    s.tex_filter = std::clamp(parse_tex_filter(ini), 0, 7);
    s.smooth = parse_on(ini, "smooth", false);
    s.hd_text = parse_on(ini, "hd_text", false);
    s.fixes = std::clamp(parse_int(ini, "fixes", 0), 0, 3);
    s.frame_rate = std::clamp(parse_frame_rate(ini), 0, 5);
    s.smooth_cuts = parse_on(ini, "smooth_cuts", false);
    s.cinema_bars = std::clamp(parse_int(ini, "cinema_bars", 0), 0, 2);
    s.cinema_dof = std::clamp(parse_int(ini, "cinema_dof", 0), 0, 2);
    s.screen_filter = std::clamp(parse_int(ini, "screen_filter", 0), 0, 10);
    s.filter_strength = std::clamp(parse_int(ini, "filter_strength", 100), 0, 100);

    s.pad_mode = std::clamp(parse_int(ini, "pad_mode", 0), 0, 2);
    s.pad_play = parse_on(ini, "pad_play", true);
    s.stick = parse_on(ini, "stick", false);
    s.virtual_stylus = std::clamp(parse_int(ini, "virtual_stylus", 1), 0, 2);
    s.choice_select = parse_on(ini, "choice_select", true);
    s.quick_cycle = parse_on(ini, "quick_cycle", true);
    s.lock_on = parse_on(ini, "lock_on", false);
    s.ship_controls = parse_on(ini, "ship_controls", true);
    s.train_controls = parse_on(ini, "train_controls", true);
    s.free_sailing = parse_on(ini, "free_sailing", true);
    s.free_cam = parse_on(ini, "free_cam", false);
    s.goron_direct = parse_on(ini, "goron_direct", false);
    s.zelda_move = std::clamp(parse_int(ini, "zelda_move", 0), 0, 2);
    s.auto_puzzles = parse_on(ini, "auto_puzzles", true);
    s.auto_hourglass = parse_on(ini, "auto_hourglass", false);
    s.auto_duet = parse_on(ini, "auto_duet", false);
    s.fishing_assist = parse_on(ini, "fishing_assist", false);

    s.auto_blow = parse_on(ini, "auto_blow", true);
    s.blow_key = std::clamp(parse_int(ini, "blow_key", 16), 0, 511);
    s.lid_key = std::clamp(parse_int(ini, "lid_key", 6), 0, 511);
    s.item_hold = std::clamp(parse_int(ini, "item_hold", 0), 0, 1);
    s.subtitles = parse_on(ini, "subtitles", false);
    s.action_prompt = parse_on(ini, "action_prompt", false);
    s.button_text = parse_on(ini, "button_text", false);
    s.button_icons = parse_on(ini, "button_icons", true);
    s.splash_fade = parse_on(ini, "splash_fade", false);

    s.master_volume = std::clamp(parse_int(ini, "master_volume", 100), 0, 100);
    s.adventure_menu = parse_on(ini, "adventure_menu", true);
    s.sail_speed = std::clamp(parse_int(ini, "sail_speed", 0), 0, 2);
    return s;
}

std::vector<std::pair<std::string, std::string>> ScopedSettingsPairs(const SuiteSettings& s) {
    auto b = [](bool v) -> std::string { return v ? "1" : "0"; };
    return {
        {"layout", s.layout},
        {"one_camera", b(s.one_camera)},
        {"single_one_camera", b(s.single_one_camera)},
        {"renderer", s.renderer == "software" ? "software" : "opengl"},
        {"scale", std::to_string((s.scale == 2 || s.scale == 4 || s.scale == 6 || s.scale == 8) ? s.scale : 4)},
        {"wide", b(s.wide)},
        {"wide_mode", std::to_string(std::clamp(s.wide_mode, 1, 3))},
        {"tex_filter", std::to_string(std::clamp(s.tex_filter, 0, 7))},
        {"smooth", b(s.smooth)},
        {"hd_text", b(s.hd_text)},
        {"fixes", std::to_string(std::clamp(s.fixes, 0, 3))},
        {"frame_rate", std::to_string(std::clamp(s.frame_rate, 0, 5))},
        {"smooth_cuts", b(s.smooth_cuts)},
        {"cinema_bars", std::to_string(std::clamp(s.cinema_bars, 0, 2))},
        {"cinema_dof", std::to_string(std::clamp(s.cinema_dof, 0, 2))},
        {"screen_filter", std::to_string(std::clamp(s.screen_filter, 0, 10))},
        {"filter_strength", std::to_string(std::clamp(s.filter_strength, 0, 100))},
        {"pad_mode", std::to_string(std::clamp(s.pad_mode, 0, 2))},
        {"pad_play", b(s.pad_play)},
        {"stick", b(s.stick)},
        {"virtual_stylus", std::to_string(std::clamp(s.virtual_stylus, 0, 2))},
        {"choice_select", b(s.choice_select)},
        {"quick_cycle", b(s.quick_cycle)},
        {"lock_on", b(s.lock_on)},
        {"ship_controls", b(s.ship_controls)},
        {"train_controls", b(s.train_controls)},
        {"free_sailing", b(s.free_sailing)},
        {"free_cam", b(s.free_cam)},
        {"goron_direct", b(s.goron_direct)},
        {"zelda_move", std::to_string(std::clamp(s.zelda_move, 0, 2))},
        {"auto_puzzles", b(s.auto_puzzles)},
        {"auto_hourglass", b(s.auto_hourglass)},
        {"auto_duet", b(s.auto_duet)},
        {"fishing_assist", b(s.fishing_assist)},
        {"auto_blow", b(s.auto_blow)},
        {"blow_key", std::to_string(std::clamp(s.blow_key, 0, 511))},
        {"lid_key", std::to_string(std::clamp(s.lid_key, 0, 511))},
        {"item_hold", std::to_string(std::clamp(s.item_hold, 0, 1))},
        {"subtitles", b(s.subtitles)},
        {"action_prompt", b(s.action_prompt)},
        {"button_text", b(s.button_text)},
        {"button_icons", b(s.button_icons)},
        {"master_volume", std::to_string(std::clamp(s.master_volume, 0, 100))},
        {"adventure_menu", b(s.adventure_menu)},
        {"sail_speed", std::to_string(std::clamp(s.sail_speed, 0, 2))},
    };
}

std::vector<std::pair<std::string, std::string>> SharedOnlySettingsPairs(const SuiteSettings& s) {
    return {
        {"setup_wizard_completed", s.setup_wizard_completed ? "1" : "0"},
        {"setup_wizard_version", std::to_string(s.setup_wizard_version)},
        {"playstyle_preset", PlaystylePresetKey(s.playstyle_preset)},
        {"splash_fade", s.splash_fade ? "1" : "0"},
    };
}

void WriteSuiteSettings(const SuiteSettings& s, std::map<std::string, std::string>& ini) {
    for (const auto& [k, v] : ScopedSettingsPairs(s)) ini[k] = v;
    for (const auto& [k, v] : SharedOnlySettingsPairs(s)) ini[k] = v;
    // Remove legacy aliases superseded by tex_filter / frame_rate
    ini.erase("textures");
    ini.erase("interpolate");
}

int LayoutToIndex(const std::string& layout) {
    if (layout == "top") return 1;
    if (layout == "both") return 2;
    if (layout == "single") return 3;
    if (layout == "auto") return 4;
    return 0;
}

const char* IndexToLayout(int index) {
    switch (index) {
        case 1: return "top";
        case 2: return "both";
        case 3: return "single";
        case 4: return "auto";
        default: return "bottom";
    }
}

int WidescreenChoiceIndex(const SuiteSettings& s) {
    if (!s.wide || s.renderer == "software") return 0;
    if (s.wide_mode == 3) return 1;  // 16:10
    if (s.wide_mode == 1) return 2;  // 16:9
    if (s.wide_mode == 2) return 3;  // 21:9
    return 0;
}

void ApplyWidescreenChoice(SuiteSettings& s, int choice_index) {
    const int c = std::clamp(choice_index, 0, 3);
    if (c == 0) {
        s.wide = false;
        return;
    }
    s.wide = true;
    s.renderer = "opengl";
    if (c == 1) s.wide_mode = 3;
    else if (c == 2) s.wide_mode = 1;
    else if (c == 3) s.wide_mode = 2;
}

int PostFxPresetIndex(const SuiteSettings& s) {
    if (s.cinema_dof > 0) return 2;
    if (s.smooth_cuts) return 1;
    return 0;
}

void ApplyPostFxPreset(SuiteSettings& s, int preset_index, PlatformProfile profile) {
    (void)profile;
    const int p = std::clamp(preset_index, 0, 2);
    if (p == 0) {
        s.smooth_cuts = false;
        s.cinema_dof = 0;
        s.cinema_bars = 0;
    } else if (p == 1) {
        s.smooth_cuts = true;
        s.cinema_dof = 0;
    } else {
        s.smooth_cuts = true;
        s.cinema_dof = 1;
    }
}

bool ShouldAutoShowWizard(const SuiteSettings& settings) { return !settings.setup_wizard_completed; }

bool HasNewOnboardingCategories(const SuiteSettings& settings) {
    return settings.setup_wizard_completed && settings.setup_wizard_version < kCurrentSetupWizardVersion;
}

}  // namespace ntr::remaster::onboarding
