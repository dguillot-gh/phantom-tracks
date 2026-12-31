// Unified end-to-end Boss Rush Host (replaces split single-boss vs coordinator paths).
// Drives both Full Gauntlet and Practice runs through the safe async SaveSink restart lifecycle,
// accurate DS-rate IGT splits, PB persistence, Last Attempt tracking, vehicle death checks,
// incoming damage multipliers, and launcher CLI handoff.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "boss_rush_entry.hpp"
#include "dev_menu.hpp"
#include "save_sink.hpp"

namespace ntr::boss_rush_host {

using RaSuppressCallback = std::function<void(bool suppressed)>;
using SandboxRestartCallback = std::function<bool(bool enter_sandbox)>;

enum class RunPhase : uint8_t {
    Idle,
    EnteringSandbox,          // Copy player save -> request sandbox restart
    WaitingSandboxOn,         // Wait for save_sink.sandboxed() && restart == 0
    WaitingForFile,           // Player chooses file at title; wait for is_in_game()
    WarpingToBoss,            // Loadout applied, defeat flag cleared, warp issued; wait for arena arrival
    ActiveFight,              // In boss arena; clock ticks on active combat frames
    BossDefeatedWaitCutscene, // Boss defeated; clock stopped while death cutscene finishes
    NextBossModal,            // Paused on Next Boss card awaiting Next boss / End run
    PlayerDeadModal,          // Paused on defeat results card awaiting Start over / Try again / Exit
    SummaryScreen,            // Run complete; showing results card before leaving sandbox
    LeavingSandbox,           // Restore player save & RA Hardcore
};

// Persisted record of the player's most recent Boss Rush attempt (per game).
// Stored at <data_dir>/boss_rush_last_attempt_<game>.json so both the main launcher
// and in-game UI can show which boss the player reached and which boss killed them.
struct LastAttemptRecord {
    bool valid = false;
    remaster::boss_rush::BossGame game = remaster::boss_rush::BossGame::PhantomHourglass;
    std::string mode_label;
    std::string preset_label;
    int boss_reached_index = 0;  // 1-based index of furthest boss reached
    int total_bosses = 0;
    std::string reached_boss_id;
    std::string reached_boss_name;
    std::string died_on_boss_id;    // empty if won or aborted before dying
    std::string died_on_boss_name;  // empty if won or aborted before dying
    bool won = false;
    bool aborted = false;
    uint64_t igt_frames = 0;
    int damage_qh = 0;

    std::string summary_line() const;
};

struct NextBossCardView {
    bool valid = false;
    std::string defeated_boss_name;
    std::string next_boss_name;
    int defeated_index = 0;  // 1-based
    int total_bosses = 0;
    std::string fight_time_text;
    std::string total_time_text;
    std::string this_fight_line;
    std::string run_delta_line;
    bool has_fight_delta = false;
    bool fight_is_ahead = false;
    bool has_run_delta = false;
    bool run_is_ahead = false;
    int hearts_left_qh = 0;
    std::string hearts_left_text;
};

bool save_last_attempt(const std::filesystem::path& data_dir, const LastAttemptRecord& rec);
LastAttemptRecord load_last_attempt(const std::filesystem::path& data_dir, remaster::boss_rush::BossGame game);

// Launcher -> Game CLI handoff flags (e.g. --boss-rush --boss-rush-mode=gauntlet --boss-rush-preset=standard).
struct CliLaunchConfig {
    bool enabled = false;
    remaster::boss_rush::BossRushConfig config{};
    std::string disabled_message;
};

std::vector<std::string> serialize_cli_args(const remaster::boss_rush::BossRushConfig& cfg);
bool is_boss_rush_cli_arg(const std::string& arg);
CliLaunchConfig parse_cli_args(int argc, char** argv, remaster::boss_rush::BossGame game);

struct HostHooks {
    bool region_supported = true;
    std::string region_refusal = "USA ROM only";

    std::function<bool(std::filesystem::path& copy_path_out, std::string& error_out)> prepare_sandbox_save;
    std::function<bool()> can_request_restart;
    std::function<int()> restart_state;
    std::function<int()> sandbox_req_state;
    std::function<bool()> is_in_game;
    std::function<bool(const std::string& boss_id)> clear_defeated_flag;
    std::function<void()> on_arena_arrive;
    // The run's start point, for a retry after the ship sank (what the game keeps of a sunk ship leaves the sea fight
    // empty on the next visit): keep it, ask for it back, and whether it is (0 not yet, 1 back, -1 there is none).
    std::function<void()> keep_start;
    std::function<void()> back_to_start;
    std::function<int()> start_is_back;
    std::function<void(const std::string& msg, int duration_ms)> notify;
    std::function<void(const std::string& line)> log;
    std::function<int64_t()> now_ms;
};

class SaveSinkSandboxSession final : public remaster::boss_rush::ISandboxSession {
public:
    SaveSinkSandboxSession(SaveSink& save_sink, dev::Adapter& dev_adapter,
                           RaSuppressCallback on_ra_suppress = {},
                           SandboxRestartCallback on_restart = {});

    bool enter_sandbox(remaster::boss_rush::BossGame game) override;
    void exit_sandbox() override;
    bool is_active() const override { return active_; }

    bool request_restart(bool enter);
    bool is_sandboxed() const { return save_sink_.sandboxed(); }
    bool has_restart_callback() const { return static_cast<bool>(on_restart_); }

    void set_ra_hardcore_suppressed(bool suppressed) override;
    bool is_ra_hardcore_suppressed() const override { return ra_suppressed_; }

    bool warp_to(const remaster::boss_rush::WarpRequest& request) override;
    void cancel_warp();
    // The game goes to this scene by itself (Bellum's three fights): no jump is asked for, only the arrival awaited.
    void await_scene(const std::string& scene);
    bool is_warp_complete() const override;
    bool has_warp_scene(const std::string& scene) const;
    bool is_in_scene(const std::string& scene) const;
    std::string pick_intermediate_scene(const std::string& target_scene) const;

    bool last_real_unchanged() const { return last_real_unchanged_; }
    const std::string& last_exit_detail() const { return last_exit_detail_; }
    const std::string& last_error() const { return last_error_; }

private:
    SaveSink& save_sink_;
    dev::Adapter& dev_adapter_;
    RaSuppressCallback on_ra_suppress_;
    SandboxRestartCallback on_restart_;
    bool active_ = false;
    bool ra_suppressed_ = false;
    bool last_real_unchanged_ = true;
    int target_scene_id_ = -1;
    std::string last_exit_detail_;
    std::string last_error_;
};

class DevAdapterBossState final : public remaster::boss_rush::IGameStateAdapter {
public:
    DevAdapterBossState(remaster::boss_rush::BossGame game, dev::Adapter& dev_adapter);

    remaster::boss_rush::BossGame game() const override { return game_; }
    remaster::boss_rush::BossLoadoutState read_loadout() const override { return loadout_; }
    void write_loadout(const remaster::boss_rush::BossLoadoutState& loadout) override { loadout_ = loadout; }
    void set_flag(const std::string& flag_key, bool value) override {
        if (value) loadout_.flags.insert(flag_key);
        else loadout_.flags.erase(flag_key);
    }
    bool get_flag(const std::string& flag_key) const override { return loadout_.flags.count(flag_key) > 0; }
    remaster::boss_rush::BossFrameTelemetry sample_telemetry(
        const remaster::boss_rush::BossManifestEntry& boss) const override;
    void apply_arena_reset(const remaster::boss_rush::ArenaResetState&) override {}
    void set_host_paused(bool paused) { host_paused_ = paused; }

private:
    remaster::boss_rush::BossGame game_;
    dev::Adapter& dev_adapter_;
    remaster::boss_rush::BossLoadoutState loadout_;
    bool host_paused_ = false;
};

class BossRushHost {
public:
    static constexpr int64_t kSandboxTimeoutMs = 20000;

    BossRushHost(remaster::boss_rush::BossGame game, SaveSink& save_sink, dev::Adapter& dev_adapter,
                 std::filesystem::path data_dir, RaSuppressCallback on_ra_suppress = {},
                 SandboxRestartCallback on_restart = {},
                 remaster::boss_rush::IGameStateAdapter* external_state = nullptr);

    void set_hooks(HostHooks hooks);
    bool load_manifest_from(const std::filesystem::path& manifest_path, std::string& error_out);
    bool load_manifest_json(const std::string& json_text, std::string& error_out);
    bool load_default_manifest(const std::filesystem::path& exe_dir, std::string& error_out);

    // Unified entry point for both Practice and Full Gauntlet runs.
    bool start_run(const remaster::boss_rush::BossRushConfig& config, std::string& error_out);
    // Backwards-compatible single-boss helper (used by script `bossrush start [BOSS_ID]`).
    bool start_boss(const std::string& boss_id, std::string& error_out);

    // Modal / in-run actions.
    bool advance_to_next_boss();
    bool retry_current_boss();
    bool retry_gauntlet();
    void finish_summary_and_leave();
    void stop_run(const std::string& reason = "stopped");
    void abort();

    bool tick_frame();
    void set_host_paused(bool paused);

    remaster::boss_rush::BossGame game() const { return game_; }
    bool is_active() const { return active_.load(std::memory_order_relaxed); }
    bool manifest_loaded() const { return manifest_loaded_; }
    RunPhase phase() const;
    remaster::boss_rush::BossRushConfig active_config() const;
    std::string current_boss_name() const;
    int current_boss_index() const;
    int total_bosses() const;
    std::string live_igt_text() const;
    // Formatted top-center bar string: "Boss Rush - <Boss Name> - <MM:SS.cc>"
    std::string top_bar_text() const;
    std::string status_banner() const;
    bool show_ready_curtain() const;
    int damage_taken_quarter_hearts() const;
    LastAttemptRecord last_attempt() const;
    remaster::boss_rush::SplitHudViewModel live_hud_view(size_t max_rows = 4) const;
    NextBossCardView next_boss_card() const;
    remaster::boss_rush::RunSummaryCard summary_card() const;

    remaster::boss_rush::BossRushCoordinator& coordinator() { return coord_; }
    const remaster::boss_rush::BossRushCoordinator& coordinator() const { return coord_; }

private:
    int64_t now_ms_locked() const;
    void emit_log_locked(const std::string& msg) const;
    void notify_locked(const std::string& msg, int duration_ms = 5000) const;
    void record_last_attempt_locked(bool won, bool aborted, const std::string& died_boss_id,
                                    const std::string& died_boss_name,
                                    const std::string& history_result);
    void finish_failed_locked(const std::string& reason);
    void begin_leave_locked(const std::string& result_label);
    bool try_enter_sandbox_locked();
    bool warp_to_current_boss_locked(bool is_first_boss, bool force_reload = false);
    remaster::boss_rush::BossLoadoutState apply_boss_loadout_locked(const remaster::boss_rush::BossManifestEntry& boss,
                                                                    bool is_first_boss);
    void complete_run_locked();
    bool tick_locked();

    remaster::boss_rush::BossGame game_;
    std::filesystem::path data_dir_;
    SaveSinkSandboxSession sandbox_;
    DevAdapterBossState default_state_;
    remaster::boss_rush::IGameStateAdapter& state_ref_;
    remaster::boss_rush::BossRushCoordinator coord_;
    HostHooks hooks_;
    bool manifest_loaded_ = false;
    bool host_paused_ = false;
    std::atomic<bool> active_{false};

    mutable std::mutex mutex_;
    RunPhase phase_ = RunPhase::Idle;
    remaster::boss_rush::BossRushConfig active_cfg_{};
    std::vector<remaster::boss_rush::BossManifestEntry> playlist_;
    size_t current_idx_ = 0;
    std::string category_key_;
    remaster::boss_rush::BossRushTimer timer_;
    remaster::boss_rush::VictoryDetector victory_;
    remaster::boss_rush::DeathDetector death_;
    bool ranked_ = true;
    bool last_new_pb_ = false;
    bool run_won_ = false;
    int damage_taken_qh_ = 0;
    int current_boss_damage_qh_ = 0;
    int last_player_qh_ = -1;
    int carried_quarter_hearts_ = -1;
    uint64_t fight_arrival_frames_ = 0;
    int64_t phase_start_ms_ = 0;
    bool exit_req_sent_ = false;
    static constexpr int kIntroMinFrames = 60;  // (a walk through a door is shorter, a boss's intro much longer)
    int arena_scene_frames_ = 0;
    bool boss_intro_seen_ = false;
    bool left_arena_warning_ = false;
    bool intermediate_warp_active_ = false;
    bool wait_leave_arena_before_arrive_ = false;
    bool current_boss_is_first_ = true;
    bool start_kept_ = false;       // hooks_.keep_start was asked for in this run
    bool ship_sunk_ = false;        // ...and a ship sank since
    bool waiting_for_start_ = false;  // hooks_.back_to_start is under way
    std::string last_boss_scene_;
    bool pending_victory_ = false;
    bool attempt_recorded_ = false;
    NextBossCardView next_boss_card_{};
    std::string last_result_;
    std::string last_error_;
    LastAttemptRecord last_attempt_{};
};

}  // namespace ntr::boss_rush_host
