// Unit tests for the First-Time Setup Wizard (PR 461):
//   1. No placeholders ("Coming Soon" / PendingIntegration removed)
//   2. At most 4 short screens (How you play, The look, Help, Summary)
//   3. Skip on every screen leaves all settings untouched
//   4. Existing settings file, save, or save state suppresses auto-open
//   5. Classic matches main's defaults (suite_defaults.hpp) key-for-key
//   6. C++ OnboardingRegistry & defaults match Android OnboardingModel.java 1:1
//   7. Summary lists every setting that will change before writing
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "onboarding/FirstTimeSetupWizard.h"
#include "suite_defaults.hpp"

using namespace ntr::remaster::onboarding;

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

void test_no_placeholders_and_four_screens() {
    check(FirstTimeSetupWizard::StepCount() == 4, "wizard must have exactly 4 screens");
    const auto& reg = GetFeatureRegistry();
    check(!reg.empty(), "feature registry must not be empty");
    for (const auto& f : reg) {
        check(std::string(f.id).size() > 0, "feature id must be non-empty");
        check(std::string(f.setting_key).size() > 0, "every feature must map to a real setting_key");
        check(std::string(f.label).find("Coming Soon") == std::string::npos, "no Coming Soon labels");
        check(f.choices.size() >= 2, "every feature must have >= 2 choices");
    }
    check(FeaturesForStep(WizardStep::HowYouPlay).size() == 1, "Screen 1 has input choice");
    check(FeaturesForStep(WizardStep::TheLook).size() == 1, "Screen 2 has look choice");
    check(FeaturesForStep(WizardStep::Help).size() == 6, "Screen 3 has 6 working helpers");
}

void test_classic_matches_main_defaults_exactly() {
    SuiteSettings s;
    ApplyEnhancedPreset(s, PlatformProfile::Desktop);
    s.auto_puzzles = true;
    s.subtitles = true;
    s.rt_light = true;
    s.contact_shadows = 2;
    s.glow = 1;

    ApplyClassicPreset(s);

    const auto main_defs = ntr::suite_defaults::all_main_defaults();
    const auto classic_pairs = ScopedSettingsPairs(s);
    std::map<std::string, std::string> classic_map(classic_pairs.begin(), classic_pairs.end());
    for (const auto& [k, v] : SharedOnlySettingsPairs(s)) classic_map[k] = v;

    size_t compared = 0;
    for (const auto& [key, expected_val] : main_defs) {
        const auto it = classic_map.find(key);
        if (it == classic_map.end()) continue;
        if (it->second != expected_val) {
            std::fprintf(stderr, "FAIL: Classic drift on key '%s': Classic='%s' vs main='%s'\n",
                         key.c_str(), it->second.c_str(), expected_val.c_str());
            ++g_failures;
        }
        ++compared;
    }
    check(compared >= 40, "must compare at least 40 shared keys between Classic and main defaults");
}

void test_existing_player_guard() {
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "ntr_test_onboarding_guard";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);

    SuiteSettings fresh;
    check(ShouldAutoShowWizard(fresh, DetectExistingPlayerData(tmp)),
          "fresh empty data_root should auto-show wizard");

    // 1. Settings file exists -> do NOT auto-show
    {
        std::ofstream(tmp / "shared.ini") << "layout=bottom\n";
        const auto ex = DetectExistingPlayerData(tmp);
        check(ex.has_settings_file && !ShouldAutoShowWizard(fresh, ex),
              "shared.ini must suppress auto-show");
        std::filesystem::remove(tmp / "shared.ini", ec);
    }

    // 2. Per-game settings.ini exists -> do NOT auto-show
    {
        std::filesystem::create_directories(tmp / "games" / "ph", ec);
        std::ofstream(tmp / "games" / "ph" / "settings.ini") << "scale=4\n";
        const auto ex = DetectExistingPlayerData(tmp);
        check(ex.has_settings_file && !ShouldAutoShowWizard(fresh, ex),
              "game settings.ini must suppress auto-show");
        std::filesystem::remove(tmp / "games" / "ph" / "settings.ini", ec);
    }

    // 3. Save file exists -> do NOT auto-show
    {
        std::filesystem::create_directories(tmp / "games" / "ph" / "saves", ec);
        std::ofstream(tmp / "games" / "ph" / "saves" / "ph.sav") << "data";
        const auto ex = DetectExistingPlayerData(tmp);
        check(ex.has_save_file && !ShouldAutoShowWizard(fresh, ex),
              "existing save file must suppress auto-show");
        std::filesystem::remove(tmp / "games" / "ph" / "saves" / "ph.sav", ec);
    }

    // 4. Save state exists -> do NOT auto-show
    {
        std::filesystem::create_directories(tmp / "games" / "st" / "states", ec);
        std::ofstream(tmp / "games" / "st" / "states" / "resume.state") << "state";
        const auto ex = DetectExistingPlayerData(tmp);
        check(ex.has_save_state && !ShouldAutoShowWizard(fresh, ex),
              "existing save state must suppress auto-show");
    }

    std::filesystem::remove_all(tmp, ec);
}

void test_skip_and_diff_preview_flow() {
    SuiteSettings existing;
    ApplyClassicPreset(existing);
    existing.scale = 6;
    existing.subtitles = true;

    // Skip on every screen leaves all settings untouched
    for (int step_i = 0; step_i < FirstTimeSetupWizard::StepCount(); ++step_i) {
        FirstTimeSetupWizard wiz;
        wiz.Begin(existing, PlatformProfile::Desktop, true);
        wiz.GoToStep(static_cast<WizardStep>(step_i));
        wiz.SelectLook(PlaystylePreset::Enhanced);
        wiz.AdjustFeature("help.auto_puzzles", 1);
        wiz.Skip();
        check(!wiz.IsActive() && wiz.WasSkipped(), "Skip must close wizard and mark skipped");
        check(wiz.FinalSettings() == existing, "Skip must leave all settings untouched");
    }

    // Full 4-screen flow with diff preview before writing
    FirstTimeSetupWizard wiz;
    SuiteSettings start;
    ApplyClassicPreset(start);
    wiz.Begin(start, PlatformProfile::Desktop, false);
    check(wiz.CurrentStep() == WizardStep::HowYouPlay, "starts on Screen 1");
    wiz.SelectInput(InputChoice::Controller);
    wiz.NextStep();
    check(wiz.CurrentStep() == WizardStep::TheLook, "advances to Screen 2");
    wiz.SelectLook(PlaystylePreset::Enhanced);
    wiz.NextStep();
    check(wiz.CurrentStep() == WizardStep::Help, "advances to Screen 3");
    wiz.AdjustFeature("help.subtitles", 1);
    wiz.NextStep();
    check(wiz.CurrentStep() == WizardStep::Summary, "advances to Screen 4");

    const SetupSummary sum = wiz.BuildSummary();
    check(sum.input_name == "Controller", "summary reports Controller");
    check(sum.look_name == "Enhanced for this PC", "summary reports Enhanced for this PC");
    check(sum.help_summary == "Dialogue subtitles", "summary reports enabled helper");
    check(!sum.changes.empty(), "summary must list settings that will change before writing");

    wiz.ChangeSomething();
    check(wiz.CurrentStep() == WizardStep::HowYouPlay, "Change something returns to Screen 1");
    wiz.GoToStep(WizardStep::Help);
    wiz.SelectNoHelpers();
    check(!AnyHelperEnabled(wiz.DraftSettings()), "No helpers clears all helpers");
    wiz.NextStep();
    wiz.CommitAndFinish();

    check(wiz.IsCompleted(), "Start commits and finishes");
    check(wiz.FinalSettings().setup_wizard_completed, "marks wizard completed");
    check(wiz.FinalSettings().wide && wiz.FinalSettings().frame_rate == 1, "Enhanced look saved");
    check(!wiz.FinalSettings().subtitles, "cleared helper stays off");
}

void test_housekeeping_shared_ini_does_not_suppress_wizard() {
    const auto tmp = std::filesystem::temp_directory_path() / "pt_onboarding_housekeeping_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);

    // Launcher writes update_last_check before the player finishes setup: must still show wizard.
    {
        std::ofstream f(tmp / "shared.ini");
        f << "# launcher update check\nupdate_last_check=1700000000\n";
    }
    {
        const auto d = DetectExistingPlayerData(tmp);
        check(!d.has_settings_file, "update_last_check alone must not count as player settings");
        check(!d.any(), "update_last_check alone must not count as existing player data");
        SuiteSettings s;
        check(ShouldAutoShowWizard(s, d), "wizard must return if closed halfway after update_last_check");
    }

    // Adding a real player setting counts as existing player data.
    {
        std::ofstream f(tmp / "shared.ini", std::ios::app);
        f << "scale=4\n";
    }
    {
        const auto d = DetectExistingPlayerData(tmp);
        check(d.has_settings_file, "real player setting in shared.ini must count as existing settings");
        SuiteSettings s;
        check(!ShouldAutoShowWizard(s, d), "wizard must stay hidden when real player settings exist");
    }

    std::filesystem::remove_all(tmp, ec);
}

void test_cpp_java_registry_parity() {
#ifdef NTR_ONBOARDING_JAVA_PATH
    const std::filesystem::path java_path = NTR_ONBOARDING_JAVA_PATH;
#else
    const std::filesystem::path java_path =
        std::filesystem::path(__FILE__).parent_path().parent_path() /
        "android/src/main/java/com/ntrrecomp/engine/OnboardingModel.java";
#endif
    std::ifstream in(java_path);
    check(in.is_open(), "OnboardingModel.java must be readable for C++/Java parity test");
    if (!in.is_open()) return;
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string src = ss.str();

    // Verify no Coming Soon / PendingIntegration remains in Java
    check(src.find("PendingIntegration") == std::string::npos, "Java must not contain PendingIntegration");
    check(src.find("Coming Soon") == std::string::npos, "Java must not contain Coming Soon");

    // Extract BEGIN_PARITY_REGISTRY .. END_PARITY_REGISTRY block
    const size_t bpos = src.find("BEGIN_PARITY_REGISTRY");
    const size_t epos = src.find("END_PARITY_REGISTRY");
    check(bpos != std::string::npos && epos != std::string::npos && epos > bpos,
          "Java parity registry markers must exist");
    if (bpos == std::string::npos || epos == std::string::npos) return;

    const std::string block = src.substr(bpos, epos - bpos);
    struct JavaEntry {
        std::string id;
        std::string key;
        int default_choice = -1;
        std::vector<std::string> choices;
    };
    std::vector<JavaEntry> java_entries;

    // Parse each `new FeatureDescriptor("id", "key", "label", "desc", STEP_*, KIND_*, defaultInt, new String[]{...})`
    const std::regex entry_re(
        R"re(new\s+FeatureDescriptor\(\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"[^"]*"\s*,\s*"[^"]*"\s*,\s*[A-Z_]+\s*,\s*[A-Z_]+\s*,\s*(\d+)\s*,\s*new\s+String\[\]\{([^}]*)\}\))re");
    const std::regex str_re(R"re("([^"]+)")re");

    for (auto it = std::sregex_iterator(block.begin(), block.end(), entry_re);
         it != std::sregex_iterator(); ++it) {
        JavaEntry e;
        e.id = (*it)[1].str();
        e.key = (*it)[2].str();
        e.default_choice = std::stoi((*it)[3].str());
        const std::string arr = (*it)[4].str();
        for (auto sit = std::sregex_iterator(arr.begin(), arr.end(), str_re);
             sit != std::sregex_iterator(); ++sit) {
            e.choices.push_back((*sit)[1].str());
        }
        java_entries.push_back(std::move(e));
    }

    const auto& cpp_reg = GetFeatureRegistry();
    check(java_entries.size() == cpp_reg.size(),
          "C++ and Java OnboardingModel must have the exact same number of features");
    if (java_entries.size() != cpp_reg.size()) {
        std::fprintf(stderr, "  C++ count=%zu, Java count=%zu\n", cpp_reg.size(), java_entries.size());
        return;
    }

    for (size_t i = 0; i < cpp_reg.size(); ++i) {
        const auto& c = cpp_reg[i];
        const auto& j = java_entries[i];
        if (j.id != c.id || j.key != c.setting_key || j.default_choice != c.default_choice ||
            j.choices.size() != c.choices.size()) {
            std::fprintf(stderr, "FAIL: C++/Java mismatch at index %zu (C++=%s/%s def=%d vs Java=%s/%s def=%d)\n",
                         i, c.id, c.setting_key, c.default_choice, j.id.c_str(), j.key.c_str(), j.default_choice);
            ++g_failures;
            continue;
        }
        for (size_t k = 0; k < c.choices.size(); ++k) {
            if (j.choices[k] != c.choices[k]) {
                std::fprintf(stderr, "FAIL: C++/Java choice mismatch on '%s'[%zu]: C++='%s' vs Java='%s'\n",
                             c.id, k, c.choices[k], j.choices[k].c_str());
                ++g_failures;
            }
        }
    }
}

}  // namespace

int main() {
    test_no_placeholders_and_four_screens();
    test_classic_matches_main_defaults_exactly();
    test_existing_player_guard();
    test_skip_and_diff_preview_flow();
    test_housekeeping_shared_ini_does_not_suppress_wizard();
    test_cpp_java_registry_parity();

    if (g_failures == 0) {
        std::printf("test_onboarding: ALL PASSED\n");
        return 0;
    }
    std::fprintf(stderr, "test_onboarding: %d FAILURE(S)\n", g_failures);
    return 1;
}
