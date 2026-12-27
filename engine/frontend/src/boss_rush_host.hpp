// Frontend bridge connecting ntr::remaster::boss_rush to ntr::SaveSink and ntr::dev::Adapter.
// Portable C++20: no SDL, OpenGL, melonDS, fixed paths, or fixed memory addresses.
#pragma once

#include <atomic>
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

    void set_ra_hardcore_suppressed(bool suppressed) override;
    bool is_ra_hardcore_suppressed() const override { return ra_suppressed_; }

    bool warp_to(const remaster::boss_rush::WarpRequest& request) override;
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
// Loadout and flag states are maintained in-memory until direct ARM9 write hooks are connected.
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
    BossRushHost(remaster::boss_rush::BossGame game, SaveSink& save_sink, dev::Adapter& dev_adapter,
                 std::filesystem::path data_dir, RaSuppressCallback on_ra_suppress = {},
                 SandboxRestartCallback on_restart = {});

    bool load_manifest_from(const std::filesystem::path& manifest_path, std::string& error_out);
    bool load_default_manifest(const std::filesystem::path& exe_dir, std::string& error_out);

    bool dispatch(remaster::boss_rush::BossRushAction action, std::string& error_out);
    bool tick_frame();
    void abort();

    bool is_active() const { return active_.load(std::memory_order_relaxed); }
    bool manifest_loaded() const { return manifest_loaded_; }
    void set_host_paused(bool paused);

    // Thread-safe snapshot of corner HUD overlay lines (empty when inactive or HUD hidden).
    std::vector<std::string> overlay_lines() const;

    remaster::boss_rush::BossRushCoordinator& coordinator() { return coord_; }
    const remaster::boss_rush::BossRushCoordinator& coordinator() const { return coord_; }
    const SaveSinkSandboxSession& sandbox() const { return sandbox_; }

private:
    void refresh_overlay_locked();

    remaster::boss_rush::BossGame game_;
    std::filesystem::path data_dir_;
    SaveSinkSandboxSession sandbox_;
    DevAdapterBossState state_;
    remaster::boss_rush::BossRushCoordinator coord_;
    bool manifest_loaded_ = false;
    std::atomic<bool> active_{false};
    mutable std::mutex mutex_;
    std::vector<std::string> cached_overlay_;
};

}  // namespace ntr::boss_rush_host
