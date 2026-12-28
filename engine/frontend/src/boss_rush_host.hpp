// Frontend bridge connecting ntr::remaster::boss_rush to ntr::SaveSink and ntr::dev::Adapter.
// Portable C++20: no SDL, OpenGL, melonDS, fixed paths, or fixed memory addresses.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "boss_rush_entry.hpp"
#include "dev_menu.hpp"
#include "save_sink.hpp"

namespace ntr::boss_rush_host {

using RaSuppressCallback = std::function<void(bool suppressed)>;

// Callback fired on sandbox enter/exit so the host can route through the real game-thread
// restart path (flush_save -> switch SaveSink -> restart game on target save memory).
using SandboxRestartCallback = std::function<bool(bool enter_sandbox)>;

// Staged lifecycle phases for a single-boss run (Steps 2-4).
enum class RunPhase : uint8_t {
    Idle,
    EnteringSandbox,   // (a) copy player save, set sandbox_file, request sandbox_req = 1
    WaitingSandboxOn,  // (b) wait for save_sink.sandboxed() && restart == 0 (or refused / timeout)
    WaitingForFile,    // (c) game at title; show "Boss Rush: choose your file"; wait for in_game()
    ActiveFight,       // (d) items written, flag cleared, warped; (e) timer starts in boss arena
    LeavingSandbox,    // show result/time, request sandbox_req = 2, wait for !sandboxed() && restart == 0
};

// Optional host hooks used by the staged single-boss runner.
// Keeps BossRushHost free of game-specific headers, memory addresses, or SDL.
struct HostHooks {
    bool region_supported = true;
    std::string region_refusal = "USA ROM only";

    // Step 2a: copy the player's own save file into <data_dir>/dev/ and set sandbox_file.
    std::function<bool(std::filesystem::path& copy_path_out, std::string& error_out)> prepare_sandbox_save;

    // Step 2a / 2b / 4: query host restart state.
    std::function<bool()> can_request_restart;  // shared.can_restart && restart == 0 && started == 1
    std::function<int()> restart_state;         // shared.restart.load()
    std::function<int()> sandbox_req_state;     // shared.sandbox_req.load()

    // Step 2c: true when player is standing in the game (e.g. kGameModeId == 2 && valid player manager).
    std::function<bool()> is_in_game;

    // Step 2d: clear the boss's defeated flag right before warping so victory can be observed.
    std::function<bool(const std::string& boss_id)> clear_defeated_flag;

    // Step 2e: called once on arrival in the boss's course (e.g. re-apply PlayerManager + actor health).
    std::function<void()> on_arena_arrive;

    // Optional UI notification banner (shared.say).
    std::function<void(const std::string& msg, int duration_ms)> notify;

    // Optional log callback; defaults to stderr. Messages already start with "boss_rush:".
    std::function<void(const std::string& line)> log;

    // Optional millisecond clock for timeouts; defaults to std::chrono::steady_clock.
    std::function<int64_t()> now_ms;
};

// ISandboxSession backed by ntr::SaveSink (real save file is never written while active)
// and ntr::dev::Adapter (dispatches boss arena warps using real course/scene ids).
class SaveSinkSandboxSession final : public remaster::boss_rush::ISandboxSession {
public:
    SaveSinkSandboxSession(SaveSink& save_sink, dev::Adapter& dev_adapter,
                           RaSuppressCallback on_ra_suppress = {},
                           SandboxRestartCallback on_restart = {});

    bool enter_sandbox(remaster::boss_rush::BossGame game) override;
    void exit_sandbox() override;
    bool is_active() const override { return active_; }

    // Requests the host restart path without claiming sandbox is already active.
    bool request_restart(bool enter);
    bool is_sandboxed() const { return save_sink_.sandboxed(); }
    bool has_restart_callback() const { return static_cast<bool>(on_restart_); }

    void set_ra_hardcore_suppressed(bool suppressed) override;
    bool is_ra_hardcore_suppressed() const override { return ra_suppressed_; }

    bool warp_to(const remaster::boss_rush::WarpRequest& request) override;
    void cancel_warp();
    bool is_warp_complete() const override;

    bool last_real_unchanged() const { return last_real_unchanged_; }
    const std::string& last_exit_detail() const { return last_exit_detail_; }
    const std::string& last_error() const { return last_error_; }
    int target_scene_id() const { return target_scene_id_; }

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

// Read-only arena state adapter backed by ntr::dev::Adapter::where().
// Used as fallback when a game has not provided a real memory adapter (e.g. Spirit Tracks).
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

// Per-game Boss Rush host owned by PH/ST main.cpp.
// OFF by default: tick_frame() is a single atomic check when inactive.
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

    // Staged single-boss entry (used for PH Blaaz test run).
    bool start_boss(const std::string& boss_id, std::string& error_out);
    void stop_run(const std::string& reason = "stopped");

    bool dispatch(remaster::boss_rush::BossRushAction action, std::string& error_out);
    bool tick_frame();
    void abort();

    bool is_active() const { return active_.load(std::memory_order_relaxed); }
    bool manifest_loaded() const { return manifest_loaded_; }
    RunPhase phase() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return phase_;
    }
    uint64_t fight_frames() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return fight_frames_;
    }
    bool fight_started() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return fight_started_;
    }
    int last_health() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_health_;
    }
    const std::string& last_result() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_result_;
    }
    const std::string& last_error() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return last_error_;
    }
    void set_host_paused(bool paused);

    // Thread-safe snapshot of corner HUD overlay lines (empty when inactive or HUD hidden).
    std::vector<std::string> overlay_lines() const;

    remaster::boss_rush::BossRushCoordinator& coordinator() { return coord_; }
    const remaster::boss_rush::BossRushCoordinator& coordinator() const { return coord_; }
    const SaveSinkSandboxSession& sandbox() const { return sandbox_; }

private:
    int64_t now_ms_locked() const;
    void emit_log_locked(const std::string& msg) const;
    void notify_locked(const std::string& msg, int duration_ms = 5000) const;
    void finish_failed_locked(const std::string& reason);
    void begin_leave_locked(const std::string& result_label);
    bool try_enter_sandbox_locked();
    bool tick_staged_locked();
    void refresh_overlay_locked();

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
    remaster::boss_rush::BossManifestEntry active_boss_;
    int64_t phase_start_ms_ = 0;
    uint64_t fight_frames_ = 0;
    bool fight_started_ = false;
    bool in_boss_arena_ = false;
    bool exit_req_sent_ = false;
    int last_health_ = -1;
    std::string last_result_;
    std::string last_error_;
    std::vector<std::string> cached_overlay_;
};

}  // namespace ntr::boss_rush_host
