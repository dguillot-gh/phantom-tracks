#include "PlaystylePresets.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <system_error>

#include "suite_defaults.hpp"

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

bool dir_has_regular_file(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return false;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec)) return true;
    }
    return false;
}

bool is_housekeeping_ini_key(const std::string& key) {
    return key == "update_last_check" || key == "update_last" || key == "update_code" ||
           key == "update_tag" || key == "update_url";
}

bool ini_has_player_settings(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) return false;
    std::ifstream in(path);
    if (!in.is_open()) return false;
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        size_t b = 0;
        while (b < eq && std::isspace(static_cast<unsigned char>(line[b]))) ++b;
        if (b < eq && (line[b] == '#' || line[b] == ';')) continue;
        size_t e = eq;
        while (e > b && std::isspace(static_cast<unsigned char>(line[e - 1]))) --e;
        if (e <= b) continue;
        const std::string key = line.substr(b, e - b);
        if (!is_housekeeping_ini_key(key)) return true;
    }
    return false;
}

void scan_game_dir(const std::filesystem::path& dir, ExistingPlayerData& out) {
    if (ini_has_player_settings(dir / "settings.ini")) out.has_settings_file = true;
    if (dir_has_regular_file(dir / "saves")) out.has_save_file = true;
    if (dir_has_regular_file(dir / "states")) out.has_save_state = true;
}

}  // namespace

void ApplyClassicPreset(SuiteSettings& s) {
    const bool completed = s.setup_wizard_completed;
    const uint32_t version = s.setup_wizard_version;
    s = LoadSuiteSettings(ntr::suite_defaults::all_main_defaults());
    s.setup_wizard_completed = completed;
    s.setup_wizard_version = version;
    s.playstyle_preset = PlaystylePreset::Classic;
}

void ApplyClassicLook(SuiteSettings& s) {
    const SuiteSettings def = LoadSuiteSettings(ntr::suite_defaults::all_main_defaults());
    s.playstyle_preset = PlaystylePreset::Classic;
    s.layout = def.layout;
    s.one_camera = def.one_camera;
    s.single_one_camera = def.single_one_camera;
    s.renderer = def.renderer;
    s.scale = def.scale;
    s.wide = def.wide;
    s.wide_mode = def.wide_mode;
    s.tex_filter = def.tex_filter;
    s.smooth = def.smooth;
    s.hd_text = def.hd_text;
    s.fixes = def.fixes;
    s.frame_rate = def.frame_rate;
    s.smooth_cuts = def.smooth_cuts;
    s.cinema_bars = def.cinema_bars;
    s.cinema_dof = def.cinema_dof;
    s.rt_light = def.rt_light;
    s.contact_shadows = def.contact_shadows;
    s.glow = def.glow;
    s.screen_filter = def.screen_filter;
    s.filter_strength = def.filter_strength;
}

void ApplyEnhancedLook(SuiteSettings& s, PlatformProfile profile) {
    s.playstyle_preset = PlaystylePreset::Enhanced;
    s.layout = "single";
    s.one_camera = true;
    s.single_one_camera = true;
    s.renderer = "opengl";
    s.wide = true;
    s.wide_mode = 1;  // 16:9
    s.smooth = false;
    s.hd_text = true;
    s.frame_rate = 1;  // 60 Hz
    s.smooth_cuts = true;
    s.cinema_bars = 0;
    s.screen_filter = 0;
    s.filter_strength = 100;

    if (profile == PlatformProfile::Desktop) {
        s.scale = 4;
        s.tex_filter = 2;  // xBR 2x
        s.fixes = 3;       // Seams + Warp
        s.cinema_dof = 1;  // Cutscenes
    } else {
        // Mobile / Android floor: keep shader cost light for Adreno/Mali GPUs.
        s.scale = 2;
        s.tex_filter = 1;  // Smooth
        s.fixes = 1;       // Seams
        s.cinema_dof = 0;  // Off on mobile
    }
}

void ApplyEnhancedPreset(SuiteSettings& s, PlatformProfile profile) {
    ApplyClassicPreset(s);
    ApplyEnhancedLook(s, profile);
}

void ApplyInputChoice(SuiteSettings& s, InputChoice choice) {
    switch (choice) {
        case InputChoice::KeyboardMouse:
            s.pad_mode = 0;
            s.pad_play = true;
            s.stick = false;
            s.virtual_stylus = 1;
            s.choice_select = true;
            s.quick_cycle = true;
            s.ship_controls = true;
            s.train_controls = true;
            break;
        case InputChoice::Controller:
            s.pad_mode = 1;
            s.pad_play = true;
            s.stick = true;
            s.virtual_stylus = 1;
            s.choice_select = true;
            s.quick_cycle = true;
            s.ship_controls = true;
            s.train_controls = true;
            break;
        case InputChoice::Touch:
            s.pad_mode = 2;
            s.pad_play = false;
            s.stick = false;
            s.choice_select = false;
            s.quick_cycle = false;
            s.ship_controls = false;
            s.train_controls = false;
            break;
    }
}

InputChoice DetectInputChoice(const SuiteSettings& s) {
    if (s.pad_mode == 2) return InputChoice::Touch;
    if (s.pad_mode == 1) return InputChoice::Controller;
    return InputChoice::KeyboardMouse;
}

void ClearAllHelpers(SuiteSettings& s) {
    s.auto_puzzles = false;
    s.auto_hourglass = false;
    s.auto_duet = false;
    s.fishing_assist = false;
    s.subtitles = false;
    s.button_text = false;
    s.action_prompt = false;
}

bool AnyHelperEnabled(const SuiteSettings& s) {
    return s.auto_puzzles || s.auto_hourglass || s.auto_duet || s.fishing_assist || s.subtitles ||
           s.button_text || s.action_prompt;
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
    s.rt_light = parse_on(ini, "rt_light", false);
    s.contact_shadows = std::clamp(parse_int(ini, "contact_shadows", 0), 0, 2);
    s.glow = std::clamp(parse_int(ini, "glow", 0), 0, 2);
    s.screen_filter = std::clamp(parse_int(ini, "screen_filter", 0), 0, 10);
    s.filter_strength = std::clamp(parse_int(ini, "filter_strength", 100), 0, 100);

    s.master_volume = std::clamp(parse_int(ini, "master_volume", 100), 0, 100);
    s.music_volume = std::clamp(parse_int(ini, "music_volume", 100), 0, 100);
    s.sfx_volume = std::clamp(parse_int(ini, "sfx_volume", 100), 0, 100);
    s.beep_volume = std::clamp(parse_int(ini, "beep_volume", 100), 0, 100);
    s.mute_background = parse_on(ini, "mute_background", false);

    s.pad_mode = std::clamp(parse_int(ini, "pad_mode", 0), 0, 2);
    s.pad_play = parse_on(ini, "pad_play", true);
    s.stick = parse_on(ini, "stick", false);
    s.virtual_stylus = std::clamp(parse_int(ini, "virtual_stylus", 1), 0, 2);
    s.choice_select = parse_on(ini, "choice_select", true);
    s.quick_cycle = parse_on(ini, "quick_cycle", true);
    s.lock_on = parse_on(ini, "lock_on", false);
    s.wheel_cycle = std::clamp(parse_int(ini, "wheel_cycle", 0), 0, 2);
    s.ship_controls = parse_on(ini, "ship_controls", true);
    s.train_controls = parse_on(ini, "train_controls", true);
    s.free_sailing = parse_on(ini, "free_sailing", true);
    s.free_cam = parse_on(ini, "free_cam", false);
    s.goron_direct = parse_on(ini, "goron_direct", false);
    s.zelda_move = std::clamp(parse_int(ini, "zelda_move", 0), 0, 2);

    s.auto_puzzles = parse_on(ini, "auto_puzzles", ntr::kAutoPuzzlesDefault);
    s.auto_hourglass = parse_on(ini, "auto_hourglass", false);
    s.auto_duet = parse_on(ini, "auto_duet", false);
    s.fishing_assist = parse_on(ini, "fishing_assist", false);
    s.auto_blow = parse_on(ini, "auto_blow", true);
    s.blow_key = std::max(0, parse_int(ini, "blow_key", 16));
    s.lid_key = std::max(0, parse_int(ini, "lid_key", 6));
    s.item_hold = std::clamp(parse_int(ini, "item_hold", 0), 0, 1);
    s.subtitles = parse_on(ini, "subtitles", false);
    s.action_prompt = parse_on(ini, "action_prompt", false);
    s.button_text = parse_on(ini, "button_text", false);
    s.button_icons = parse_on(ini, "button_icons", true);
    s.splash_fade = parse_on(ini, "splash_fade", false);

    s.adventure_menu = parse_on(ini, "adventure_menu", true);
    s.sail_speed = std::clamp(parse_int(ini, "sail_speed", 0), 0, 2);
    return s;
}

std::vector<std::pair<std::string, std::string>> ScopedSettingsPairs(const SuiteSettings& s) {
    auto b = [](bool v) { return std::string(v ? "1" : "0"); };
    auto i = [](int v) { return std::to_string(v); };
    return {
        {"layout", s.layout},
        {"one_camera", b(s.one_camera)},
        {"single_one_camera", b(s.single_one_camera)},
        {"renderer", s.renderer},
        {"scale", i(s.scale)},
        {"wide", b(s.wide)},
        {"wide_mode", i(s.wide_mode)},
        {"tex_filter", i(s.tex_filter)},
        {"smooth", b(s.smooth)},
        {"hd_text", b(s.hd_text)},
        {"fixes", i(s.fixes)},
        {"frame_rate", i(s.frame_rate)},
        {"smooth_cuts", b(s.smooth_cuts)},
        {"cinema_bars", i(s.cinema_bars)},
        {"cinema_dof", i(s.cinema_dof)},
        {"rt_light", b(s.rt_light)},
        {"contact_shadows", i(s.contact_shadows)},
        {"glow", i(s.glow)},
        {"screen_filter", i(s.screen_filter)},
        {"filter_strength", i(s.filter_strength)},
        {"master_volume", i(s.master_volume)},
        {"music_volume", i(s.music_volume)},
        {"sfx_volume", i(s.sfx_volume)},
        {"beep_volume", i(s.beep_volume)},
        {"mute_background", b(s.mute_background)},
        {"pad_mode", i(s.pad_mode)},
        {"pad_play", b(s.pad_play)},
        {"stick", b(s.stick)},
        {"virtual_stylus", i(s.virtual_stylus)},
        {"choice_select", b(s.choice_select)},
        {"quick_cycle", b(s.quick_cycle)},
        {"lock_on", b(s.lock_on)},
        {"wheel_cycle", i(s.wheel_cycle)},
        {"ship_controls", b(s.ship_controls)},
        {"train_controls", b(s.train_controls)},
        {"free_sailing", b(s.free_sailing)},
        {"free_cam", b(s.free_cam)},
        {"goron_direct", b(s.goron_direct)},
        {"zelda_move", i(s.zelda_move)},
        {"auto_puzzles", b(s.auto_puzzles)},
        {"auto_hourglass", b(s.auto_hourglass)},
        {"auto_duet", b(s.auto_duet)},
        {"fishing_assist", b(s.fishing_assist)},
        {"auto_blow", b(s.auto_blow)},
        {"blow_key", i(s.blow_key)},
        {"lid_key", i(s.lid_key)},
        {"item_hold", i(s.item_hold)},
        {"subtitles", b(s.subtitles)},
        {"action_prompt", b(s.action_prompt)},
        {"button_text", b(s.button_text)},
        {"button_icons", b(s.button_icons)},
        {"adventure_menu", b(s.adventure_menu)},
        {"sail_speed", i(s.sail_speed)},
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
}

int LayoutToIndex(const std::string& layout) {
    if (layout == "top") return 1;
    if (layout == "both") return 2;
    if (layout == "single") return 3;
    if (layout == "auto") return 4;
    return 0;
}

const char* IndexToLayout(int index) {
    static constexpr const char* kLayouts[5] = {"bottom", "top", "both", "single", "auto"};
    return kLayouts[std::clamp(index, 0, 4)];
}

ExistingPlayerData DetectExistingPlayerData(const std::filesystem::path& data_root,
                                            const std::vector<std::filesystem::path>& extra_game_dirs) {
    ExistingPlayerData out;
    std::error_code ec;
    if (!data_root.empty()) {
        if (ini_has_player_settings(data_root / "shared.ini")) out.has_settings_file = true;
        const std::filesystem::path games_dir = data_root / "games";
        if (std::filesystem::is_directory(games_dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(games_dir, ec)) {
                if (entry.is_directory(ec)) scan_game_dir(entry.path(), out);
            }
        }
    }
    for (const auto& dir : extra_game_dirs) {
        if (!dir.empty()) scan_game_dir(dir, out);
    }
    return out;
}

bool ShouldAutoShowWizard(const SuiteSettings& s, const ExistingPlayerData& existing) {
    if (s.setup_wizard_completed) return false;
    if (existing.any()) return false;
    return true;
}

}  // namespace ntr::remaster::onboarding
