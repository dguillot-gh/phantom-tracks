// Canonical default settings shared by the PC launcher (pc_suite_main.cpp),
// the First-Time Setup Classic preset (PlaystylePresets.cpp), and unit tests.
// Keeping one list ensures Classic never drifts away from main's defaults.
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "setting_defaults.hpp"

namespace ntr::suite_defaults {

inline std::vector<std::pair<std::string, std::string>> display_defaults() {
    return {
        {"layout", "bottom"},
        {"fullscreen", "0"},
        {"fps", "0"},
        {"fps_corner", "1"},
    };
}

inline std::vector<std::pair<std::string, std::string>> graphics_defaults() {
    return {
        {"renderer", "opengl"},
        {"scale", "4"},
        {"tex_filter", "0"},
        {"smooth", "0"},
        {"screen_filter", "0"},
        {"filter_strength", "100"},
        {"fixes", "0"},
        {"wide", "0"},
        {"wide_mode", "1"},
        {"frame_rate", "0"},
        {"smooth_cuts", "0"},
        {"cinema_bars", "0"},
        {"cinema_dof", "0"},
        {"rt_light", "0"},
        {"contact_shadows", "0"},
        {"glow", "0"},
    };
}

inline std::vector<std::pair<std::string, std::string>> audio_defaults() {
    return {
        {"master_volume", "100"},
        {"music_volume", "100"},
        {"sfx_volume", "100"},
        {"beep_volume", "100"},
        {"mute_background", "0"},
    };
}

inline std::vector<std::pair<std::string, std::string>> controls_base_defaults() {
    return {
        {"pad_mode", "0"},
        {"pad_play", "1"},
        {"stick", "0"},
        {"item_hold", "0"},
        {"quick_cycle", "1"},
        {"lock_on", "0"},
        {"wheel_cycle", "0"},
        {"pointer_speed", "1"},
        {"virtual_stylus", "1"},
        {"choice_select", "1"},
        {"mouse_cursor", "0"},
        {"train_controls", "1"},
        {"reverse_detent", "1"},
        {"queued_switches", "1"},
        {"ship_controls", "1"},
        {"blow_key", "16"},
        {"lid_key", "6"},
        {"zelda_key", "21"},
        {"cursor_key", "0"},
        {"cursor_pad", "none"},
        {"save_pad", "none"},
        {"load_pad", "none"},
        {"lid_pad", "none"},
        {"shout_pad", "none"},
    };
}

inline std::vector<std::pair<std::string, std::string>> accessibility_defaults(const std::string& game_id = "") {
    std::vector<std::pair<std::string, std::string>> defs = {
        {"hd_text", "0"},
        {"subtitles", "0"},
        {"vehicle_hints", "1"},
        {"button_text", "0"},
        {"button_icons", "1"},
        {"action_prompt", "0"},
        {"prompt_style", "0"},
    };
    if (game_id.empty() || game_id == "ph") {
        defs.push_back({"auto_puzzles", ntr::kAutoPuzzlesDefault ? "1" : "0"});
        defs.push_back({"fishing_assist", "0"});
        defs.push_back({"auto_hourglass", "0"});
    }
    if (game_id.empty() || game_id == "st") {
        defs.push_back({"auto_blow", "1"});
        defs.push_back({"auto_duet", "0"});
    }
    return defs;
}

inline std::vector<std::pair<std::string, std::string>> game_defaults(const std::string& game_id = "") {
    std::vector<std::pair<std::string, std::string>> defs = {
        {"language", "auto"},
        {"slot", "1"},
        {"join_screens", "0"},
        {"one_camera", "0"},
        {"single_one_camera", "1"},
        {"adventure_menu", "1"},
        {"free_cam", "0"},
    };
    if (game_id.empty() || game_id == "st") {
        defs.push_back({"zelda_move", "0"});
    }
    if (game_id.empty() || game_id == "ph") {
        defs.push_back({"free_sailing", "1"});
        defs.push_back({"sail_speed", "0"});
        defs.push_back({"sea_cam_invert", "0"});
        defs.push_back({"goron_direct", "0"});
        defs.push_back({"rumble", "0"});
    }
    return defs;
}

inline std::vector<std::pair<std::string, std::string>> launcher_defaults() {
    return {
        {"update_auto", "1"},
        {"splash_fade", "0"},
    };
}

inline std::vector<std::pair<std::string, std::string>> advanced_defaults() {
    return {
        {"dev", "0"},
        {"perf_log", "0"},
    };
}

// Flat map of every default setting on main (used to keep Classic preset 1:1 with main).
inline std::map<std::string, std::string> all_main_defaults() {
    std::map<std::string, std::string> m;
    auto add = [&](const std::vector<std::pair<std::string, std::string>>& list) {
        for (const auto& [k, v] : list) m[k] = v;
    };
    add(display_defaults());
    add(graphics_defaults());
    add(audio_defaults());
    add(controls_base_defaults());
    add(accessibility_defaults());
    add(game_defaults());
    add(launcher_defaults());
    add(advanced_defaults());
    return m;
}

}  // namespace ntr::suite_defaults
