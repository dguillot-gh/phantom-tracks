// Typed view over suite_settings INI keys + Classic/Enhanced presets +
// existing-player detection.
// Classic matches main's defaults exactly (from suite_defaults.hpp).
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "OnboardingRegistry.h"

namespace ntr::remaster::onboarding {

struct SuiteSettings {
    // Onboarding metadata persisted in shared.ini
    bool setup_wizard_completed = false;
    uint32_t setup_wizard_version = 0;
    PlaystylePreset playstyle_preset = PlaystylePreset::Classic;

    // Display & Graphics (exact main defaults)
    std::string layout = "bottom";
    bool one_camera = false;
    bool single_one_camera = true;
    std::string renderer = "opengl";
    int scale = 4;
    bool wide = false;
    int wide_mode = 1;
    int tex_filter = 0;
    bool smooth = false;
    bool hd_text = false;
    int fixes = 0;
    int frame_rate = 0;
    bool smooth_cuts = false;
    int cinema_bars = 0;
    int cinema_dof = 0;
    bool rt_light = false;
    int contact_shadows = 0;
    int glow = 0;
    int screen_filter = 0;
    int filter_strength = 100;

    // Audio (exact main defaults)
    int master_volume = 100;
    int music_volume = 100;
    int sfx_volume = 100;
    int beep_volume = 100;
    bool mute_background = false;

    // Controls (exact main defaults)
    int pad_mode = 0;
    bool pad_play = true;
    bool stick = false;
    int virtual_stylus = 1;
    bool choice_select = true;
    bool quick_cycle = true;
    bool lock_on = false;
    int wheel_cycle = 0;
    bool ship_controls = true;
    bool train_controls = true;
    bool free_sailing = true;
    bool free_cam = false;
    bool goron_direct = false;
    int zelda_move = 0;

    // Accessibility & Helpers (exact main defaults)
    bool auto_puzzles = false;
    bool auto_hourglass = false;
    bool auto_duet = false;
    bool fishing_assist = false;
    bool auto_blow = true;
    int blow_key = 16;
    int lid_key = 6;
    int item_hold = 0;
    bool subtitles = false;
    bool action_prompt = false;
    bool button_text = false;
    bool button_icons = true;
    bool splash_fade = false;

    // QoL (exact main defaults)
    bool adventure_menu = true;
    int sail_speed = 0;

    bool operator==(const SuiteSettings&) const = default;
};

struct ExistingPlayerData {
    bool has_settings_file = false;
    bool has_save_file = false;
    bool has_save_state = false;

    bool any() const { return has_settings_file || has_save_file || has_save_state; }
};

// Sets every setting to the exact defaults of main (verified by unit test).
void ApplyClassicPreset(SuiteSettings& settings);

// Applies only the visual look of Classic (main's visual defaults), keeping input and helpers intact.
void ApplyClassicLook(SuiteSettings& settings);

// Applies Enhanced visuals tuned for Desktop vs. MobileAndroid, keeping input and helpers intact.
void ApplyEnhancedLook(SuiteSettings& settings, PlatformProfile profile);

// Applies full Enhanced preset (main defaults + Enhanced look for the platform).
void ApplyEnhancedPreset(SuiteSettings& settings, PlatformProfile profile);

// Applies Screen 1 input choice (Keyboard & mouse, Controller, or Touch).
void ApplyInputChoice(SuiteSettings& settings, InputChoice choice);

// Infers the current Screen 1 input choice from SuiteSettings.
InputChoice DetectInputChoice(const SuiteSettings& settings);

// Clears all Screen 3 optional helpers (sets them back to main's OFF default).
void ClearAllHelpers(SuiteSettings& settings);

// Returns true if any Screen 3 helper is currently enabled.
bool AnyHelperEnabled(const SuiteSettings& settings);

// Load/save directly from/to the existing suite_settings INI key-value map.
SuiteSettings LoadSuiteSettings(const std::map<std::string, std::string>& ini);
void WriteSuiteSettings(const SuiteSettings& settings, std::map<std::string, std::string>& ini);

// Scoped gameplay/display/control/accessibility key-value pairs for shared.ini + games/*/settings.ini.
std::vector<std::pair<std::string, std::string>> ScopedSettingsPairs(const SuiteSettings& settings);

// Launcher-shared-only keys (setup_wizard_completed, setup_wizard_version, playstyle_preset, splash_fade).
std::vector<std::pair<std::string, std::string>> SharedOnlySettingsPairs(const SuiteSettings& settings);

// Helper to map between layout string ("bottom","top","both","single","auto") and 0..4 index.
int LayoutToIndex(const std::string& layout);
const char* IndexToLayout(int index);

// Checks data_root (shared.ini, games/*/settings.ini, saves, states) and any legacy directories.
ExistingPlayerData DetectExistingPlayerData(const std::filesystem::path& data_root,
                                            const std::vector<std::filesystem::path>& extra_game_dirs = {});

// Returns true only on a true first start: wizard not completed AND no settings file, save, or save state exists.
bool ShouldAutoShowWizard(const SuiteSettings& settings, const ExistingPlayerData& existing);

}  // namespace ntr::remaster::onboarding
