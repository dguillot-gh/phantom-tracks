#include "boss_rush_host.hpp"

#include <cstdio>

namespace ntr::boss_rush_host {

SaveSinkSandboxSession::SaveSinkSandboxSession(SaveSink& save_sink, dev::Adapter& dev_adapter,
                                               RaSuppressCallback on_ra_suppress,
                                               SandboxRestartCallback on_restart)
    : save_sink_(save_sink),
      dev_adapter_(dev_adapter),
      on_ra_suppress_(std::move(on_ra_suppress)),
      on_restart_(std::move(on_restart)) {}

bool SaveSinkSandboxSession::enter_sandbox(remaster::boss_rush::BossGame) {
    last_error_.clear();
    if (on_restart_) {
        if (!on_restart_(true)) {
            last_error_ = "failed to schedule safe sandbox restart";
            return false;
        }
        active_ = true;
        return true;
    }
    save_sink_.enter_sandbox();
    active_ = save_sink_.sandboxed();
    if (!active_) {
        last_error_ = "failed to enter SaveSink sandbox";
        return false;
    }
    return true;
}

void SaveSinkSandboxSession::exit_sandbox() {
    if (on_restart_) {
        if (active_) {
            on_restart_(false);
            last_real_unchanged_ = save_sink_.real_unchanged();
        }
        active_ = false;
        target_scene_id_ = -1;
        return;
    }
    if (!active_ && !save_sink_.sandboxed()) return;
    last_real_unchanged_ = save_sink_.exit_sandbox(&last_exit_detail_);
    active_ = false;
    target_scene_id_ = -1;
}

void SaveSinkSandboxSession::set_ra_hardcore_suppressed(bool suppressed) {
    if (ra_suppressed_ == suppressed) return;
    ra_suppressed_ = suppressed;
    if (on_ra_suppress_) on_ra_suppress_(suppressed);
}

bool SaveSinkSandboxSession::warp_to(const remaster::boss_rush::WarpRequest& request) {
    last_error_.clear();
    const int idx = dev_adapter_.find_warp(request.scene);
    if (idx < 0) {
        last_error_ = "unknown boss scene: " + request.scene;
        return false;
    }
    const auto mode = dev_adapter_.can_warp_now() ? dev::WarpMode::Now : dev::WarpMode::Armed;
    std::string why;
    if (!dev_adapter_.warp(idx, request.room, request.entrance, mode, why)) {
        last_error_ = why.empty() ? "warp rejected by dev adapter" : why;
        return false;
    }
    target_scene_id_ = dev_adapter_.warps()[size_t(idx)].scene;
    return true;
}

bool SaveSinkSandboxSession::is_warp_complete() const {
    if (target_scene_id_ < 0) return false;
    const dev::Where at = dev_adapter_.where();
    return at.scene == target_scene_id_;
}

DevAdapterBossState::DevAdapterBossState(remaster::boss_rush::BossGame game, dev::Adapter& dev_adapter)
    : game_(game), dev_adapter_(dev_adapter) {}

remaster::boss_rush::BossFrameTelemetry DevAdapterBossState::sample_telemetry(
    const remaster::boss_rush::BossManifestEntry& boss) const {
    remaster::boss_rush::BossFrameTelemetry tel;
    const dev::Where at = dev_adapter_.where();
    const int target_idx = dev_adapter_.find_warp(boss.warp_request.scene);
    const int target_scene = target_idx >= 0 ? dev_adapter_.warps()[size_t(target_idx)].scene : -1;
    tel.in_boss_arena = (target_scene >= 0 && at.scene == target_scene);
    tel.boss_entity_present = tel.in_boss_arena;
    tel.player_quarter_hearts = loadout_.current_quarter_hearts;
    tel.is_vehicle_battle = (boss.arena_reset_state.vehicle_mode != "foot");
    tel.vehicle_hp = (boss.arena_reset_state.vehicle_mode == "spirit_train_cannon")
                         ? loadout_.train_hp
                         : loadout_.ship_hp;
    tel.is_paused = host_paused_;
    return tel;
}

BossRushHost::BossRushHost(remaster::boss_rush::BossGame game, SaveSink& save_sink, dev::Adapter& dev_adapter,
                           std::filesystem::path data_dir, RaSuppressCallback on_ra_suppress,
                           SandboxRestartCallback on_restart)
    : game_(game),
      data_dir_(std::move(data_dir)),
      sandbox_(save_sink, dev_adapter, std::move(on_ra_suppress), std::move(on_restart)),
      state_(game, dev_adapter),
      coord_(state_, sandbox_, data_dir_) {}

bool BossRushHost::load_manifest_from(const std::filesystem::path& manifest_path, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!coord_.load_manifest(manifest_path, error_out)) return false;
    manifest_loaded_ = true;
    std::string ignore_err;
    coord_.load_records(ignore_err);
    return true;
}

bool BossRushHost::load_default_manifest(const std::filesystem::path& exe_dir, std::string& error_out) {
    const char* file = (game_ == remaster::boss_rush::BossGame::SpiritTracks)
                           ? "st_bosses.json"
                           : "ph_bosses.json";
    const std::filesystem::path candidates[] = {
        data_dir_ / "boss_rush" / file,
        exe_dir / "data" / "boss_rush" / file,
        std::filesystem::current_path() / "data" / "boss_rush" / file,
    };
    for (const auto& p : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) {
            return load_manifest_from(p, error_out);
        }
    }
    error_out = std::string("boss rush manifest not found: ") + file;
    return false;
}

bool BossRushHost::dispatch(remaster::boss_rush::BossRushAction action, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool ok = coord_.dispatch(action, error_out);
    active_.store(coord_.session().is_active(), std::memory_order_relaxed);
    refresh_overlay_locked();
    return ok;
}

bool BossRushHost::tick_frame() {
    if (!active_.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    const bool still_active = coord_.tick_frame();
    active_.store(still_active, std::memory_order_relaxed);
    refresh_overlay_locked();
    return still_active;
}

void BossRushHost::abort() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string ignore_err;
    coord_.dispatch(remaster::boss_rush::BossRushAction::AbortRun, ignore_err);
    active_.store(false, std::memory_order_relaxed);
    cached_overlay_.clear();
}

void BossRushHost::set_host_paused(bool paused) {
    if (!active_.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    state_.set_host_paused(paused);
}

std::vector<std::string> BossRushHost::overlay_lines() const {
    if (!active_.load(std::memory_order_relaxed)) return {};
    std::lock_guard<std::mutex> lock(mutex_);
    return cached_overlay_;
}

void BossRushHost::refresh_overlay_locked() {
    cached_overlay_.clear();
    const auto vm = coord_.hud_view(5);
    if (!vm.visible) return;
    char head[160];
    std::snprintf(head, sizeof head, "BOSS RUSH [%s] %s  IGT %s%s",
                  vm.title.c_str(), vm.progress_text.c_str(), vm.igt_text.c_str(),
                  vm.paused ? "  PAUSED" : (vm.ranked ? "" : "  UNRANKED"));
    cached_overlay_.push_back(head);
    for (const auto& r : vm.rows) {
        char line[160];
        std::snprintf(line, sizeof line, "%s %s  %s%s",
                      r.is_current ? ">" : (r.is_cleared ? "*" : " "),
                      r.boss_name.c_str(), r.time_text.c_str(),
                      r.has_delta ? (" " + r.delta_text).c_str() : "");
        cached_overlay_.push_back(line);
    }
    if (vm.show_death_prompt) {
        cached_overlay_.push_back("Defeated - Retry or Continue in pause menu");
    }
}

}  // namespace ntr::boss_rush_host
