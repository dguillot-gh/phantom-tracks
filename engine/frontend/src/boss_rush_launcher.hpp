// Main Launcher Boss Rush Mode controller & state (wired into pc_launcher & pc_suite_main).
// Lets players pick Phantom Hourglass vs Spirit Tracks, inspect their Last Attempt (boss reached &
// boss died on) + Personal Best, configure Mode / Difficulty Preset / Boss Roster, and launch the
// chosen game directly into Boss Rush Mode via --boss-rush-* CLI flags.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "boss_rush_host.hpp"
#include "boss_rush_menu.hpp"
#include "boss_rush_timer.hpp"
#include "boss_rush_types.hpp"

namespace ntr::launcher {

struct BossRushGameSlot {
    std::string id;       // "ph" or "st"
    std::string title;    // "Phantom Hourglass" or "Spirit Tracks"
    remaster::boss_rush::BossGame game = remaster::boss_rush::BossGame::PhantomHourglass;
    bool installed = false;
    bool playable = false;
    bool coming_later = false;
    remaster::boss_rush::BossManifest manifest;
    remaster::boss_rush::BossRushRecordStore records;
    remaster::boss_rush::AttemptHistoryStore history;
    boss_rush_host::LastAttemptRecord last_attempt;
};

struct BossRushLaunchRequest {
    std::string game_id;                 // "ph" or "st"
    std::vector<std::string> cli_args;   // passed straight to PhantomHourglass / SpiritTracks
    std::string error;
    bool ok = false;
};

class BossRushLauncherModel {
public:
    // Loads PH & ST manifests, PB records, and Last Attempt summaries from data_dir / exe_dir.
    void refresh(const std::filesystem::path& data_dir, const std::filesystem::path& exe_dir,
                 bool ph_installed, bool ph_playable, bool st_installed, bool st_playable);

    // Selects which game to run Boss Rush for (0 = Phantom Hourglass, 1 = Spirit Tracks).
    void select_game(int index);
    void cycle_game(int dir);
    int selected_game_index() const { return selected_game_; }
    const BossRushGameSlot& selected_slot() const { return slots_[size_t(selected_game_)]; }
    const std::vector<BossRushGameSlot>& slots() const { return slots_; }

    remaster::boss_rush::BossRushMenuState& menu() { return menu_; }
    const remaster::boss_rush::BossRushMenuState& menu() const { return menu_; }

    // Human-readable Last Attempt line for the currently selected game
    // (e.g. "Last Attempt: Reached 4/10 (Cubus Sisters) • Died on Cubus Sisters • IGT 04:12.35").
    std::string last_attempt_text() const;

    // Human-readable PB and furthest boss line for the currently selected game + settings.
    std::string personal_best_text() const;

    // Formatted lines for the last N attempts of the currently selected game (newest first).
    std::vector<std::string> recent_attempts_lines(size_t max_count = 5) const;

    // Builds the CLI launch request for pc_suite_main.cpp to spawn the chosen game in Boss Rush Mode.
    BossRushLaunchRequest build_launch_request() const;

private:
    void load_slot_data(BossRushGameSlot& slot, const std::filesystem::path& data_dir,
                        const std::filesystem::path& exe_dir, const char* manifest_filename);

    std::vector<BossRushGameSlot> slots_;
    int selected_game_ = 0;
    remaster::boss_rush::BossRushMenuState menu_;
};

}  // namespace ntr::launcher
