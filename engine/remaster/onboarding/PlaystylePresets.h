// Typed view over suite_settings INI keys + Classic/Enhanced PlaystylePresets +
// RetroAchievements Hardcore eligibility evaluator.
//
// Zero duplicate config keys: LoadSuiteSettings / WriteSuiteSettings read and
// write the exact keys already persisted in shared.ini and games/*/settings.ini.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "OnboardingRegistry.h"

namespace ntr::remaster::onboarding {

struct SuiteSettings {
    // Lightweight onboarding metadata persisted in shared.ini / suite_shared_pad
    bool setup_wizard_completed = false;
    uint32_t setup_wizard_version = 0;
    PlaystylePreset playstyle_preset = PlaystylePreset::Classic;

    // Visuals & Layout (PRESENT_ON_MAIN keys)
    std::string layout = "bottom";  // bottom, top, both, single, auto
    bool one_camera = false;
    bool single_one_camera = true;
    std::string renderer = "opengl";  // software, opengl
    int scale = 4;                    // 2, 4, 6, 8 (Android caps at 4)
    bool wide = false;
    int wide_mode = 1;                // 1=16:9, 2=21:9, 3=16:10
    int tex_filter = 0;               // 0=Off, 1=Smooth, 2..4=xBR 2x..4x, 5..7=HQ2x..4x
    bool smooth = false;
    bool hd_text = false;
    int fixes = 0;                    // bitmask: 1=seams, 2=warp
    int frame_rate = 0;               // 0=Off (30fps), 1=60, 2=120, 3=144, 4=165, 5=240
    bool smooth_cuts = false;
    int cinema_bars = 0;              // 0=Off, 1=Cutscenes, 2=Always
    int cinema_dof = 0;               // 0=Off, 1=Cutscenes, 2=Always
    int screen_filter = 0;            // 0..10
    int filter_strength = 100;        // 0..100

    // Controls & Auto-Solve Puzzles (PRESENT_ON_MAIN keys)
    int pad_mode = 0;                 // 0=Auto/Hybrid, 1=Controller, 2=Touch
    bool pad_play = true;
    bool stick = false;
    int virtual_stylus = 1;           // 0=Off, 1=Fallback, 2=Always
    bool choice_select = true;
    bool quick_cycle = true;
    bool lock_on = false;
    bool ship_controls = true;
    bool train_controls = true;
    bool free_sailing = true;
    bool free_cam = false;
    bool goron_direct = false;
    int zelda_move = 0;               // 0=Drawn path (DS), 1=Free move, 2=Direct
    bool auto_puzzles = true;
    bool auto_hourglass = false;
    bool auto_duet = false;
    bool fishing_assist = false;

    // Accessibility (PRESENT_ON_MAIN keys)
    bool auto_blow = true;            // Spirit Flute auto-blow + mic button assist
    int blow_key = 16;                // SDL_SCANCODE_M (0 = unbound)
    int lid_key = 6;                  // SDL_SCANCODE_C (0 = unbound)
    int item_hold = 0;                // 0=Hold, 1=Toggle
    bool subtitles = false;
    bool action_prompt = false;
    bool button_text = false;
    bool button_icons = true;
    bool splash_fade = false;         // Reduced launcher intro motion

    // Audio & QoL (PRESENT_ON_MAIN keys)
    int master_volume = 100;          // 0..100
    bool adventure_menu = true;       // Includes progression-respecting Fast Travel tab
    int sail_speed = 0;               // 0=Normal, 1=1.5x, 2=2x

    bool operator==(const SuiteSettings&) const = default;
};

struct RetroAchievementsStatus {
    bool is_hardcore_eligible = true;
    std::vector<std::string> blocking_toggles;
};

// Sets all wired enhancements, upscaling, 60 Hz interpolation, and gameplay/puzzle
// assists to OFF for 0.0 ms Classic parity and RetroAchievements Hardcore eligibility.
void ApplyClassicPreset(SuiteSettings& settings);

// Enables all currently PRESENT_ON_MAIN modern remaster defaults, tuned safely for
// Desktop vs. Mobile/Android GPU performance floors.
void ApplyEnhancedPreset(SuiteSettings& settings, PlatformProfile profile);

// Pure RetroAchievements Hardcore eligibility evaluator shown live in the wizard
// and Settings menu.
RetroAchievementsStatus EvaluateRetroAchievementsStatus(const SuiteSettings& settings);

// Load/save directly from/to the existing suite_settings INI key-value map.
SuiteSettings LoadSuiteSettings(const std::map<std::string, std::string>& ini);
void WriteSuiteSettings(const SuiteSettings& settings, std::map<std::string, std::string>& ini);

// Returns the scoped gameplay/display/control/accessibility key-value pairs to propagate
// through ntr::suite_cfg::write_scoped_key() so shared.ini and games/*/settings.ini stay
// 100% synchronized.
std::vector<std::pair<std::string, std::string>> ScopedSettingsPairs(const SuiteSettings& settings);

// Returns launcher-shared-only keys (setup_wizard_completed, setup_wizard_version,
// playstyle_preset, splash_fade) stored in shared.ini.
std::vector<std::pair<std::string, std::string>> SharedOnlySettingsPairs(const SuiteSettings& settings);

// Helper to map between layout string ("bottom","top","both","single","auto") and 0..4 index.
int LayoutToIndex(const std::string& layout);
const char* IndexToLayout(int index);

// Helper to map between SuiteSettings wide/wide_mode and 0..3 widescreen choice index
// (0=4:3, 1=16:10, 2=16:9, 3=21:9).
int WidescreenChoiceIndex(const SuiteSettings& settings);
void ApplyWidescreenChoice(SuiteSettings& settings, int choice_index);

// Helper to map between SuiteSettings smooth_cuts/cinema_dof and 0..2 Post-FX preset
// (0=Off, 1=Balanced, 2=High).
int PostFxPresetIndex(const SuiteSettings& settings);
void ApplyPostFxPreset(SuiteSettings& settings, int preset_index, PlatformProfile profile);

// Returns true if the wizard should auto-launch on startup.
bool ShouldAutoShowWizard(const SuiteSettings& settings);

// Returns true if the user completed an older wizard version and new categories are now Wired.
bool HasNewOnboardingCategories(const SuiteSettings& settings);

}  // namespace ntr::remaster::onboarding
