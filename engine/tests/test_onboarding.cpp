// Unit tests for engine/remaster/onboarding/:
// - FeatureAvailabilityMatrix registry integrity (zero empty IDs, zero duplicate IDs/keys, TODO tags on Pending)
// - ApplyClassicPreset 0-overhead parity and RetroAchievements Hardcore eligibility
// - ApplyEnhancedPreset Desktop vs. MobileAndroid GPU performance floor tuning
// - PendingIntegration safety (cannot be mutated or clicked into inconsistent state)
// - RetroAchievements Hardcore eligibility evaluator (every assist toggle detected & reversible)
// - 5-step FirstTimeSetupWizard state machine (Quick Start, Custom walkthrough, Cancel safety, version bump)
// - Settings round-trip persistence via ntr::suite_cfg (shared.ini + per-game settings.ini 1:1 parity)
#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "onboarding/FirstTimeSetupWizard.h"
#include "onboarding/OnboardingRegistry.h"
#include "onboarding/PlaystylePresets.h"
#include "suite_settings.hpp"

namespace fs = std::filesystem;
namespace ob = ntr::remaster::onboarding;

static void test_registry_integrity() {
    const auto& reg = ob::GetFeatureRegistry();
    assert(!reg.empty());
    assert(ob::CountFeaturesByAvailability(ob::SettingAvailability::Wired) > 10);
    assert(ob::CountFeaturesByAvailability(ob::SettingAvailability::PendingIntegration) > 5);

    std::set<std::string> ids;
    std::set<std::string> wired_keys;
    for (const auto& f : reg) {
        assert(f.id != nullptr && f.id[0] != '\0');
        assert(f.label != nullptr && f.label[0] != '\0');
        assert(f.description != nullptr && f.description[0] != '\0');
        assert(!f.choices.empty());
        assert(ids.insert(f.id).second);  // no duplicate feature IDs
        assert(ob::FindFeature(f.id) == &f);

        if (f.is_wired()) {
            assert(f.setting_key != nullptr && f.setting_key[0] != '\0');
            assert(wired_keys.insert(f.setting_key).second);  // zero duplicate config keys
        } else {
            assert(f.pending_todo != nullptr && f.pending_todo[0] != '\0');
            assert(f.setting_key != nullptr && f.setting_key[0] == '\0');
        }
    }

    // Steps 2..4 must all have features, and filtering pending must return only wired items.
    for (ob::WizardStep st : {ob::WizardStep::Visuals, ob::WizardStep::ControlsAccessibility, ob::WizardStep::AudioQol}) {
        const auto all = ob::FeaturesForStep(st, true);
        const auto wired_only = ob::FeaturesForStep(st, false);
        assert(!all.empty());
        assert(!wired_only.empty());
        assert(wired_only.size() < all.size());
        for (const auto* f : wired_only) assert(f->is_wired());
    }
}

static void test_classic_preset_zero_overhead_and_ra_hardcore() {
    ob::SuiteSettings s;
    ob::ApplyEnhancedPreset(s, ob::PlatformProfile::Desktop);
    assert(!ob::EvaluateRetroAchievementsStatus(s).is_hardcore_eligible);

    ob::ApplyClassicPreset(s);
    assert(s.playstyle_preset == ob::PlaystylePreset::Classic);
    assert(s.layout == "both");
    assert(s.renderer == "software");
    assert(!s.wide);
    assert(s.tex_filter == 0);
    assert(!s.hd_text);
    assert(s.fixes == 0);
    assert(s.frame_rate == 0);
    assert(!s.smooth_cuts);
    assert(s.cinema_dof == 0);
    assert(s.cinema_bars == 0);
    assert(s.screen_filter == 0);
    assert(!s.auto_puzzles);
    assert(!s.auto_hourglass);
    assert(!s.auto_duet);
    assert(!s.fishing_assist);
    assert(!s.free_sailing);
    assert(s.sail_speed == 0);
    assert(!s.goron_direct);
    assert(s.zelda_move == 0);
    assert(!s.free_cam);
    assert(!s.lock_on);
    assert(!s.adventure_menu);

    const ob::RetroAchievementsStatus ra = ob::EvaluateRetroAchievementsStatus(s);
    assert(ra.is_hardcore_eligible);
    assert(ra.blocking_toggles.empty());
}

static void test_enhanced_preset_desktop_vs_mobile() {
    ob::SuiteSettings desktop;
    ob::ApplyEnhancedPreset(desktop, ob::PlatformProfile::Desktop);
    assert(desktop.playstyle_preset == ob::PlaystylePreset::Enhanced);
    assert(desktop.layout == "single");
    assert(desktop.renderer == "opengl");
    assert(desktop.scale == 4);
    assert(desktop.tex_filter == 2);  // xBR 2x on Desktop
    assert(desktop.cinema_dof == 1);  // Cutscenes DOF on Desktop
    assert(desktop.wide && desktop.wide_mode == 1);
    assert(desktop.frame_rate == 1);
    assert(desktop.hd_text);
    assert(desktop.auto_puzzles);
    assert(desktop.adventure_menu);

    ob::SuiteSettings mobile;
    ob::ApplyEnhancedPreset(mobile, ob::PlatformProfile::MobileAndroid);
    assert(mobile.playstyle_preset == ob::PlaystylePreset::Enhanced);
    assert(mobile.layout == "single");
    assert(mobile.renderer == "opengl");
    assert(mobile.scale == 2);       // Safe mobile GPU performance floor
    assert(mobile.tex_filter == 1);  // Smooth (lighter than xBR/HQx)
    assert(mobile.cinema_dof == 0);  // DOF off on mobile
    assert(mobile.fixes == 1);
    assert(mobile.wide && mobile.wide_mode == 1);
    assert(mobile.frame_rate == 1);
}

static void test_ra_eligibility_evaluator() {
    ob::SuiteSettings base;
    ob::ApplyClassicPreset(base);
    assert(ob::EvaluateRetroAchievementsStatus(base).is_hardcore_eligible);

    // Every assist toggle must individually flip RA from Hardcore to Softcore and name the blocker.
    auto check_blocker = [&](auto mutate, const char* expected_substr) {
        ob::SuiteSettings s = base;
        mutate(s);
        const auto ra = ob::EvaluateRetroAchievementsStatus(s);
        assert(!ra.is_hardcore_eligible);
        assert(ra.blocking_toggles.size() == 1);
        assert(ra.blocking_toggles[0].find(expected_substr) != std::string::npos);
    };

    check_blocker([](ob::SuiteSettings& s) { s.auto_puzzles = true; }, "Auto-solve");
    check_blocker([](ob::SuiteSettings& s) { s.auto_hourglass = true; }, "Phantom Sphere");
    check_blocker([](ob::SuiteSettings& s) { s.auto_duet = true; }, "Auto Duet");
    check_blocker([](ob::SuiteSettings& s) { s.fishing_assist = true; }, "Fishing");
    check_blocker([](ob::SuiteSettings& s) { s.sail_speed = 1; }, "Sailing speed");
    check_blocker([](ob::SuiteSettings& s) { s.free_sailing = true; }, "free sailing");
    check_blocker([](ob::SuiteSettings& s) { s.goron_direct = true; }, "Gongoron");
    check_blocker([](ob::SuiteSettings& s) { s.zelda_move = 2; }, "Phantom Zelda");
    check_blocker([](ob::SuiteSettings& s) { s.free_cam = true; }, "Free camera");
    check_blocker([](ob::SuiteSettings& s) { s.lock_on = true; }, "lock-on");

    // Visual & accessibility helpers alone must NEVER block RetroAchievements Hardcore.
    ob::SuiteSettings visual_only = base;
    visual_only.renderer = "opengl";
    visual_only.scale = 4;
    visual_only.wide = true;
    visual_only.tex_filter = 2;
    visual_only.hd_text = true;
    visual_only.frame_rate = 1;
    visual_only.subtitles = true;
    visual_only.item_hold = 1;
    visual_only.auto_blow = true;
    visual_only.adventure_menu = true;
    assert(ob::EvaluateRetroAchievementsStatus(visual_only).is_hardcore_eligible);
}

static void test_pending_integration_safety() {
    ob::FirstTimeSetupWizard wiz;
    ob::SuiteSettings initial;
    ob::ApplyClassicPreset(initial);
    wiz.Begin(initial, ob::PlatformProfile::Desktop, false);
    wiz.CustomizeDetails();

    const ob::SuiteSettings snapshot = wiz.DraftSettings();
    for (const auto& f : ob::GetFeatureRegistry()) {
        if (!f.is_pending()) continue;
        assert(ob::ReadFeatureChoiceIndex(f, snapshot, ob::PlatformProfile::Desktop) == -1);
        ob::SuiteSettings copy = snapshot;
        assert(!ob::ApplyFeatureChoiceIndex(f, 1, copy, ob::PlatformProfile::Desktop));
        assert(copy == snapshot);
        assert(!wiz.AdjustFeature(f.id, 1));
        assert(!wiz.SetFeatureChoice(f.id, 1));
        assert(wiz.DraftSettings() == snapshot);

        const auto iv = ob::BuildFeatureItemView(f, snapshot, ob::PlatformProfile::Desktop);
        assert(!iv.interactive);
        assert(iv.badge == "Coming Soon");
    }
    assert(!wiz.ShouldTriggerAssetBake());
}

static void test_wizard_state_machine_flows() {
    // 1. Fresh user: ShouldAutoShowWizard is true
    ob::SuiteSettings fresh;
    assert(ob::ShouldAutoShowWizard(fresh));
    assert(!ob::HasNewOnboardingCategories(fresh));

    // 2. Quick Start Enhanced
    {
        ob::FirstTimeSetupWizard wiz;
        wiz.Begin(fresh, ob::PlatformProfile::Desktop, false);
        assert(wiz.IsActive());
        assert(wiz.CurrentStep() == ob::WizardStep::Playstyle);
        assert(wiz.SelectedPreset() == ob::PlaystylePreset::Enhanced);
        const auto cards = wiz.BuildPlaystyleCards();
        assert(cards.size() == 3);
        assert(cards[0].supports_quick_start);
        assert(cards[1].supports_quick_start);
        assert(!cards[2].supports_quick_start);

        assert(wiz.QuickStartFinish());
        assert(!wiz.IsActive());
        assert(wiz.IsCompleted());
        assert(!wiz.WasCancelled());
        assert(wiz.FinalSettings().setup_wizard_completed);
        assert(wiz.FinalSettings().setup_wizard_version == ob::kCurrentSetupWizardVersion);
        assert(wiz.FinalSettings().playstyle_preset == ob::PlaystylePreset::Enhanced);
        assert(!ob::ShouldAutoShowWizard(wiz.FinalSettings()));
    }

    // 3. First-run Cancel defaults cleanly to Classic (OFF by default) and never traps the user
    {
        ob::FirstTimeSetupWizard wiz;
        wiz.Begin(fresh, ob::PlatformProfile::Desktop, false);
        wiz.Cancel();
        assert(!wiz.IsActive());
        assert(wiz.WasCancelled());
        assert(wiz.FinalSettings().setup_wizard_completed);
        assert(wiz.FinalSettings().setup_wizard_version == ob::kCurrentSetupWizardVersion);
        assert(wiz.FinalSettings().playstyle_preset == ob::PlaystylePreset::Classic);
        assert(ob::EvaluateRetroAchievementsStatus(wiz.FinalSettings()).is_hardcore_eligible);
    }

    // 4. Re-run Cancel preserves prior user settings untouched
    {
        ob::SuiteSettings saved;
        ob::ApplyEnhancedPreset(saved, ob::PlatformProfile::Desktop);
        saved.setup_wizard_completed = true;
        saved.setup_wizard_version = ob::kCurrentSetupWizardVersion;
        saved.master_volume = 50;

        ob::FirstTimeSetupWizard wiz;
        wiz.Begin(saved, ob::PlatformProfile::Desktop, true);
        wiz.SelectPreset(ob::PlaystylePreset::Classic);
        wiz.Cancel();
        assert(wiz.WasCancelled());
        assert(wiz.FinalSettings() == saved);
    }

    // 5. Full 5-step Custom walkthrough with live edits and Review summary
    {
        ob::FirstTimeSetupWizard wiz;
        wiz.Begin(fresh, ob::PlatformProfile::Desktop, false);
        wiz.SelectPreset(ob::PlaystylePreset::Custom);
        assert(!wiz.QuickStartFinish());  // Custom requires step-by-step
        wiz.CustomizeDetails();
        assert(wiz.CurrentStep() == ob::WizardStep::Visuals);

        assert(wiz.SetFeatureChoice("visuals.renderer", 1));   // OpenGL
        assert(wiz.SetFeatureChoice("visuals.resolution", 2)); // 6x
        assert(wiz.SetFeatureChoice("visuals.widescreen", 2)); // 16:9
        assert(wiz.DraftSettings().scale == 6);
        assert(wiz.DraftSettings().wide && wiz.DraftSettings().wide_mode == 1);

        assert(wiz.NextStep());
        assert(wiz.CurrentStep() == ob::WizardStep::ControlsAccessibility);
        assert(wiz.SetFeatureChoice("accessibility.item_hold", 1));  // Toggle
        assert(wiz.SetFeatureChoice("controls.auto_puzzles", 0));    // Off
        assert(wiz.DraftSettings().item_hold == 1);
        assert(!wiz.DraftSettings().auto_puzzles);

        assert(wiz.NextStep());
        assert(wiz.CurrentStep() == ob::WizardStep::AudioQol);
        assert(wiz.SetFeatureChoice("audio.master_volume", 3));  // 75%
        assert(wiz.DraftSettings().master_volume == 75);

        assert(wiz.NextStep());
        assert(wiz.CurrentStep() == ob::WizardStep::Review);
        const auto sum = wiz.BuildReviewSummary();
        assert(sum.playstyle_name == "Custom");
        assert(sum.visuals_summary.find("OpenGL 6x") != std::string::npos);
        assert(sum.accessibility_summary.find("Toggle") != std::string::npos);
        assert(sum.audio_qol_summary.find("75%") != std::string::npos);

        assert(wiz.NextStep());  // Commits on Review
        assert(wiz.IsCompleted());
        assert(wiz.FinalSettings().setup_wizard_completed);
        assert(wiz.FinalSettings().scale == 6);
        assert(wiz.FinalSettings().item_hold == 1);
        assert(wiz.FinalSettings().master_volume == 75);
    }

    // 6. Version bump detection for returning players
    {
        ob::SuiteSettings old_done;
        old_done.setup_wizard_completed = true;
        old_done.setup_wizard_version = 0;
        assert(ob::HasNewOnboardingCategories(old_done));
        old_done.setup_wizard_version = ob::kCurrentSetupWizardVersion;
        assert(!ob::HasNewOnboardingCategories(old_done));
    }
}

static void test_settings_roundtrip_persistence() {
    std::error_code ec;
    const fs::path tmp = fs::temp_directory_path() / "pt_onboarding_roundtrip_test";
    fs::remove_all(tmp, ec);
    const fs::path shared_ini = tmp / "shared.ini";
    const fs::path ph_ini = tmp / "games" / "ph" / "settings.ini";
    const fs::path st_ini = tmp / "games" / "st" / "settings.ini";
    const std::vector<fs::path> game_inis = {ph_ini, st_ini};

    ob::SuiteSettings expected;
    ob::ApplyEnhancedPreset(expected, ob::PlatformProfile::Desktop);
    expected.setup_wizard_completed = true;
    expected.setup_wizard_version = ob::kCurrentSetupWizardVersion;
    expected.item_hold = 1;
    expected.master_volume = 75;
    expected.splash_fade = true;
    expected.auto_hourglass = true;

    // Persist through ntr::suite_cfg (exact same path used by Desktop launcher)
    for (const auto& [k, v] : ob::ScopedSettingsPairs(expected)) {
        ntr::suite_cfg::write_scoped_key(shared_ini, game_inis, 0, k, v);
    }
    auto sh = ntr::suite_cfg::load_ini(shared_ini);
    for (const auto& [k, v] : ob::SharedOnlySettingsPairs(expected)) {
        sh[k] = v;
    }
    ntr::suite_cfg::save_ini(shared_ini, sh);

    // Reload from disk for shared, PH, and ST and verify 100% 1:1 parity
    const ob::SuiteSettings reloaded_shared = ob::LoadSuiteSettings(ntr::suite_cfg::load_ini(shared_ini));
    assert(reloaded_shared == expected);

    const auto ph_merged = ntr::suite_cfg::merged_for_game(shared_ini, ph_ini);
    const auto st_merged = ntr::suite_cfg::merged_for_game(shared_ini, st_ini);
    assert(ob::LoadSuiteSettings(ph_merged) == expected);
    assert(ob::LoadSuiteSettings(st_merged) == expected);

    // Editing a single setting in Settings reflects identically when loaded back into the Wizard
    ntr::suite_cfg::write_scoped_key(shared_ini, game_inis, 0, "auto_puzzles", "0");
    const ob::SuiteSettings after_settings_edit = ob::LoadSuiteSettings(ntr::suite_cfg::load_ini(shared_ini));
    assert(!after_settings_edit.auto_puzzles);

    fs::remove_all(tmp, ec);
}

int main() {
    test_registry_integrity();
    test_classic_preset_zero_overhead_and_ra_hardcore();
    test_enhanced_preset_desktop_vs_mobile();
    test_ra_eligibility_evaluator();
    test_pending_integration_safety();
    test_wizard_state_machine_flows();
    test_settings_roundtrip_persistence();
    std::printf("test_onboarding: all checks passed\n");
    return 0;
}
