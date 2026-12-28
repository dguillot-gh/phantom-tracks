// Unified lifecycle entrypoint wiring BossRushMenuState, BossRushSession, BossRushTimer, and record storage.
// Used by PC launcher/pause menu and Android bridge entrypoints.
#pragma once

#include <filesystem>
#include <string>

#include "boss_rush_hud.hpp"
#include "boss_rush_menu.hpp"
#include "boss_rush_session.hpp"
#include "boss_rush_timer.hpp"

namespace ntr::remaster::boss_rush {

enum class BossRushAction : uint8_t {
    StartRun,
    RetryBoss,
    RetryGauntlet,
    ContinueUnranked,
    TogglePause,
    ToggleHud,
    AbortRun,
};

class BossRushCoordinator {
public:
    BossRushCoordinator(IGameStateAdapter& adapter, ISandboxSession& sandbox,
                        std::filesystem::path user_data_dir);

    bool load_manifest(const std::filesystem::path& manifest_path, std::string& error_out);
    bool load_manifest_json(const std::string& json_text, std::string& error_out);
    bool load_records(std::string& error_out);
    bool save_records(std::string& error_out) const;

    bool dispatch(BossRushAction action, std::string& error_out);
    bool tick_frame();

    BossRushMenuState& menu() { return menu_; }
    const BossRushMenuState& menu() const { return menu_; }
    const BossRushSession& session() const { return session_; }
    const BossRushTimer& timer() const { return timer_; }
    const BossRushRecordStore& records() const { return records_; }
    const BossManifest& manifest() const { return manifest_; }
    bool last_run_was_new_pb() const { return last_run_new_pb_; }

    SplitHudViewModel hud_view(size_t max_visible_rows = 5) const;
    RunSummaryCard summary_card() const;

    std::filesystem::path records_path() const { return user_data_dir_ / "boss_rush_records.json"; }

private:
    void on_session_event(const BossRushEvent& ev);

    std::filesystem::path user_data_dir_;
    BossManifest manifest_;
    BossRushMenuState menu_;
    BossRushRecordStore records_;
    BossRushTimer timer_;
    BossRushSession session_;
    std::string active_category_key_;
    bool last_run_new_pb_ = false;
};

}  // namespace ntr::remaster::boss_rush
