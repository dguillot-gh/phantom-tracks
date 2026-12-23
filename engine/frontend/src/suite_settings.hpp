// Scoped INI settings helpers for Phantom Tracks (All games shared.ini + per-game settings.ini).
#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace ntr::suite_cfg {

inline std::map<std::string, std::string> load_ini(const std::filesystem::path& p) {
    std::map<std::string, std::string> m;
    std::ifstream f(p);
    for (std::string line; std::getline(f, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        m[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return m;
}

inline void save_ini(const std::filesystem::path& p, const std::map<std::string, std::string>& m) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::trunc);
    for (const auto& [k, v] : m) f << k << '=' << v << '\n';
}

inline std::map<std::string, std::string> merged_for_game(const std::filesystem::path& shared_ini,
                                                          const std::filesystem::path& game_ini) {
    auto m = load_ini(shared_ini);
    for (const auto& [k, v] : load_ini(game_ini)) m[k] = v;
    return m;
}

// The same setting spelled two ways: the OpenGL renderer is "gpu" in Phantom Hourglass's settings.ini and "opengl"
// in Spirit Tracks's and the launcher's.
inline bool same_setting(const std::string& key, const std::string& a, const std::string& b) {
    if (a == b) return true;
    if (key == "renderer") return (a == "gpu" || a == "opengl") && (b == "gpu" || b == "opengl");
    return false;
}

// Writes `key = val` for either scope 0 (All games -> updates shared.ini and propagates to every game that does not
// override it: no value, or the old shared value), or scope > 0 (specific game -> writes only game_ini). A game writes
// every key to its settings.ini, so before shared.ini has the key (no All-games value yet) a game's value is not an
// override and is replaced.
inline void write_scoped_key(const std::filesystem::path& shared_ini,
                             const std::vector<std::filesystem::path>& game_inis, int scope,
                             const std::string& key, const std::string& val) {
    if (scope <= 0) {
        auto sh = load_ini(shared_ini);
        const auto old_it = sh.find(key);
        const bool had_old = (old_it != sh.end());
        const std::string old_val = had_old ? old_it->second : "";
        sh[key] = val;
        save_ini(shared_ini, sh);
        for (const auto& gp : game_inis) {
            auto gc = load_ini(gp);
            auto git = gc.find(key);
            if (git == gc.end() || !had_old || same_setting(key, git->second, old_val)) {
                gc[key] = val;
                save_ini(gp, gc);
            }
        }
        return;
    }
    const size_t idx = size_t(scope - 1);
    if (idx < game_inis.size()) {
        auto gc = load_ini(game_inis[idx]);
        gc[key] = val;
        save_ini(game_inis[idx], gc);
    }
}

// Restores a list of keys in the active scope back to built-in defaults (scope 0) or shared.ini (scope > 0).
inline void restore_scoped_keys(const std::filesystem::path& shared_ini,
                                const std::vector<std::filesystem::path>& game_inis, int scope,
                                const std::vector<std::pair<std::string, std::string>>& defaults) {
    if (scope <= 0) {
        auto sh = load_ini(shared_ini);
        for (const auto& [k, def_v] : defaults) {
            sh[k] = def_v;
        }
        save_ini(shared_ini, sh);
        for (const auto& gp : game_inis) {
            auto gc = load_ini(gp);
            for (const auto& [k, def_v] : defaults) gc[k] = def_v;
            save_ini(gp, gc);
        }
        return;
    }
    const size_t idx = size_t(scope - 1);
    if (idx < game_inis.size()) {
        const auto sh = load_ini(shared_ini);
        auto gc = load_ini(game_inis[idx]);
        for (const auto& [k, def_v] : defaults) {
            auto it = sh.find(k);
            gc[k] = (it != sh.end()) ? it->second : def_v;
        }
        save_ini(game_inis[idx], gc);
    }
}

// ---------------------------------------------------------------------------
// Remaster stack configuration scaffold (Phases 1-5): names only, nothing reads or writes these keys yet.
// Every Enhanced toggle MUST remain defaulted to OFF (false / Classic / 0)
// so Classic mode runs with 0.0 ms overhead and skips ROM Asset Cache baking.
// ---------------------------------------------------------------------------
//
// [Phase 1: HD Texture / Asset Replacement & Camera Suite]
// tex_filter_mode=0              # 0 = Off, 1 = Smooth, 2-4 = xBR, 5-7 = HQx, 8 = Painted 2x, 9 = Painted 4x
// remaster_hd_textures=0         # 0 = Off (Classic), 1 = On (requires ROM asset cache)
// remaster_texture_pack_mode=0   # 0 = Classic, 1 = Enhanced
// enhanced_camera_override=0     # 0 = Off (Classic), 1 = Enable Zoom Out / Perspective overrides
// camera_zoom_out=1.0            # [1.0 .. 1.45] Zoom Out multiplier (applied when override is enabled)
// camera_perspective=1.0         # [1.0 .. 1.35] Perspective/FOV multiplier (applied when override is enabled)
// enhanced_connected_screens=0   # 0 = Off (Classic), 1 = Merge stacked dual-screen 3D views
//
// [Phase 2: Remastered Lighting / Shadows / AO / Post-FX]
// remaster_enhanced_lighting=0   # 0 = Classic, 1 = Enhanced dynamic lighting
// remaster_shadow_mode=0         # 0 = Classic (blob shadows), 1 = Directional sun shadow map
// remaster_suppress_blob=0       # 0 = Keep DS blob shadows, 1 = Suppress via kDrawBlobShadow
// remaster_rim_lighting=0        # 0 = Off (Classic), 1 = Stylized Fresnel rim lighting
// remaster_ao_enabled=0          # 0 = Off (Classic), 1 = Half-res MXAO/SSAO
// remaster_ao_strength=0.60      # [0.0 .. 1.5] AO strength
// remaster_ao_distance=1.00      # [0.25 .. 4.0] AO sample distance
// remaster_flatten_vertex_ao=0   # 0 = Off (Classic), 1 = Flatten blotchy baked DS vertex AO
// remaster_post_fx=0             # 0 = Off (Classic), 1 = Master 3D Post-FX toggle
// remaster_bloom=0               # 0 = Off (Classic), 1 = Half-res ping-pong Bloom
// remaster_dof=0                 # 0 = Off (Classic), 1 = 4-tap Tilt-Shift DoF (before 2D)
// remaster_aces_grading=0        # 0 = Off (Classic), 1 = Warm Wind Waker + ACES grading
//
// [Phase 3: Geometry / CPU Subdivision / 3D Billboards]
// mesh_subdiv_level=0            # 0 = Off (Classic), 1 = Medium/Android (4x tris), 2 = High/PC (16x tris)
// enhanced_3d_billboards=0       # 0 = Off (Classic), 1 = Procedural 3D billboard replacements
//
// [Phase 4: Camera / Presentation / Remastered HUD / Flex Font]
// remaster_enhanced_camera=0     # 0 = Classic, 1 = Enhanced camera override
// hud_mode=0                     # 0 = Classic (default), 1 = Remastered single-screen HUD
// hud_safe_margin=0              # Extra HUD safe margin in logical px (notches / TV overscan)
// enhanced_flex_font=0           # 0 = Off (Classic NFTR bitmap), 1 = Smooth SDF Flex Font
//
// [Phase 5: 60 FPS Matrix Interpolation / Motion Vectors / Replay Clips]
// enhanced_60fps_interp=0        # 0 = Off (Classic 30 Hz), 1 = 60 FPS gx_match matrix interpolation
// interp_cut_threshold=4.0       # Camera translation jump threshold triggering snap to alpha=1.0
// remaster_enhanced_audio=0      # 0 = Classic, 1 = Enhanced audio pipeline

}  // namespace ntr::suite_cfg
