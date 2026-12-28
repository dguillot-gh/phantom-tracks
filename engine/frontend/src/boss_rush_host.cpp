#include "boss_rush_host.hpp"

#include <chrono>
#include <cstdio>

#include "boss_loadout_injector.hpp"
#include "boss_manifest.hpp"

namespace ntr::boss_rush_host {

namespace {

int64_t steady_now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::string format_time_frames(uint64_t frames) {
    const double secs = double(frames) / 60.0;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.2fs (%llu frames)", secs, static_cast<unsigned long long>(frames));
    return buf;
}

}  // namespace

SaveSinkSandboxSession::SaveSinkSandboxSession(SaveSink& save_sink, dev::Adapter& dev_adapter,
                                               RaSuppressCallback on_ra_suppress,
                                               SandboxRestartCallback on_restart)
    : save_sink_(save_sink),
      dev_adapter_(dev_adapter),
      on_ra_suppress_(std::move(on_ra_suppress)),
      on_restart_(std::move(on_restart)) {}

bool SaveSinkSandboxSession::request_restart(bool enter) {
    last_error_.clear();
    if (!on_restart_) {
        last_error_ = "no restart callback configured";
        return false;
    }
    if (!on_restart_(enter)) {
        last_error_ = "failed to schedule safe sandbox restart";
        return false;
    }
    return true;
}

bool SaveSinkSandboxSession::enter_sandbox(remaster::boss_rush::BossGame) {
    last_error_.clear();
    if (on_restart_) {
        if (!request_restart(true)) return false;
        active_ = save_sink_.sandboxed();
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
    cancel_warp();
    if (on_restart_) {
        if (active_ || save_sink_.sandboxed()) {
            on_restart_(false);
            last_real_unchanged_ = save_sink_.real_unchanged();
        }
        active_ = false;
        return;
    }
    if (!active_ && !save_sink_.sandboxed()) return;
    last_real_unchanged_ = save_sink_.exit_sandbox(&last_exit_detail_);
    active_ = false;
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

void SaveSinkSandboxSession::cancel_warp() {
    dev_adapter_.cancel_warp();
    target_scene_id_ = -1;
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
                           SandboxRestartCallback on_restart,
                           remaster::boss_rush::IGameStateAdapter* external_state)
    : game_(game),
      data_dir_(std::move(data_dir)),
      sandbox_(save_sink, dev_adapter, std::move(on_ra_suppress), std::move(on_restart)),
      default_state_(game, dev_adapter),
      state_ref_(external_state ? *external_state : default_state_),
      coord_(state_ref_, sandbox_, data_dir_) {}

void BossRushHost::set_hooks(HostHooks hooks) {
    std::lock_guard<std::mutex> lock(mutex_);
    hooks_ = std::move(hooks);
}

int64_t BossRushHost::now_ms_locked() const {
    return hooks_.now_ms ? hooks_.now_ms() : steady_now_ms();
}

void BossRushHost::emit_log_locked(const std::string& msg) const {
    const std::string line = "boss_rush: " + msg;
    if (hooks_.log) {
        hooks_.log(line);
    } else {
        std::fprintf(stderr, "%s\n", line.c_str());
    }
}

void BossRushHost::notify_locked(const std::string& msg, int duration_ms) const {
    if (hooks_.notify) hooks_.notify(msg, duration_ms);
}

void BossRushHost::finish_failed_locked(const std::string& reason) {
    sandbox_.cancel_warp();
    last_error_ = reason;
    last_result_ = reason;
    emit_log_locked("refused: " + reason);
    notify_locked("Boss Rush: " + reason, 6000);
    sandbox_.set_ra_hardcore_suppressed(false);
    phase_ = RunPhase::Idle;
    active_.store(false, std::memory_order_relaxed);
    cached_overlay_.clear();
}

void BossRushHost::begin_leave_locked(const std::string& result_label) {
    sandbox_.cancel_warp();
    const std::string t = format_time_frames(fight_frames_);
    last_result_ = result_label + " - " + t;
    emit_log_locked("leaving (" + result_label + ", health=" + std::to_string(last_health_) +
                    ", frames=" + std::to_string(fight_frames_) + ")");
    notify_locked("Boss Rush: " + last_result_, 8000);

    if (sandbox_.is_sandboxed()) {
        if (sandbox_.has_restart_callback()) {
            exit_req_sent_ = sandbox_.request_restart(false);
            phase_ = RunPhase::LeavingSandbox;
            phase_start_ms_ = now_ms_locked();
            refresh_overlay_locked();
            return;
        }
        sandbox_.exit_sandbox();
    }
    sandbox_.set_ra_hardcore_suppressed(false);
    emit_log_locked("back on the player's save");
    phase_ = RunPhase::Idle;
    active_.store(false, std::memory_order_relaxed);
    cached_overlay_.clear();
}

bool BossRushHost::try_enter_sandbox_locked() {
    if (hooks_.can_request_restart && !hooks_.can_request_restart()) {
        return false;  // Not ready yet; caller waits in EnteringSandbox with timeout.
    }
    std::filesystem::path copy_path;
    std::string err;
    if (hooks_.prepare_sandbox_save) {
        if (!hooks_.prepare_sandbox_save(copy_path, err)) {
            finish_failed_locked(err.empty() ? "could not copy player save" : err);
            return false;
        }
        emit_log_locked("save copied (" + copy_path.string() + ")");
    }
    if (sandbox_.has_restart_callback()) {
        if (!sandbox_.request_restart(true)) {
            finish_failed_locked(sandbox_.last_error().empty() ? "failed to request sandbox restart"
                                                               : sandbox_.last_error());
            return false;
        }
        phase_ = RunPhase::WaitingSandboxOn;
        phase_start_ms_ = now_ms_locked();
        refresh_overlay_locked();
        return true;
    }
    // Fallback for unit tests without a restart callback.
    if (!sandbox_.enter_sandbox(game_)) {
        finish_failed_locked(sandbox_.last_error().empty() ? "failed to enter sandbox" : sandbox_.last_error());
        return false;
    }
    emit_log_locked("sandbox on");
    phase_ = RunPhase::WaitingForFile;
    emit_log_locked("waiting for file");
    notify_locked("Boss Rush: choose your file", 6000);
    refresh_overlay_locked();
    return true;
}

#ifdef NTR_EMBEDDED_PH_BOSSES
std::string embedded_ph_bosses_json();
#endif

bool BossRushHost::load_manifest_from(const std::filesystem::path& manifest_path, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!coord_.load_manifest(manifest_path, error_out)) return false;
    manifest_loaded_ = true;
    std::string ignore_err;
    coord_.load_records(ignore_err);
    return true;
}

bool BossRushHost::load_manifest_json(const std::string& json_text, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!coord_.load_manifest_json(json_text, error_out)) return false;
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
#ifdef NTR_EMBEDDED_PH_BOSSES
    if (game_ == remaster::boss_rush::BossGame::PhantomHourglass) {
        return load_manifest_json(embedded_ph_bosses_json(), error_out);
    }
#endif
    error_out = std::string("boss rush manifest not found: ") + file;
    return false;
}

bool BossRushHost::start_boss(const std::string& boss_id, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != RunPhase::Idle) {
        error_out = "Boss Rush is already running";
        emit_log_locked("refused: " + error_out);
        return false;
    }
    if (!hooks_.region_supported) {
        error_out = hooks_.region_refusal.empty() ? "unsupported ROM region" : hooks_.region_refusal;
        emit_log_locked("refused: " + error_out);
        notify_locked("Boss Rush: " + error_out, 5000);
        return false;
    }
    if (!manifest_loaded_) {
        error_out = "boss manifest not loaded";
        emit_log_locked("refused: " + error_out);
        notify_locked("Boss Rush: " + error_out, 5000);
        return false;
    }
    const auto* entry = remaster::boss_rush::find_boss_by_id(coord_.manifest(), boss_id);
    if (!entry) {
        error_out = "unknown boss: " + boss_id;
        emit_log_locked("refused: " + error_out);
        notify_locked("Boss Rush: " + error_out, 5000);
        return false;
    }

    active_boss_ = *entry;
    last_error_.clear();
    last_result_.clear();
    fight_frames_ = 0;
    fight_started_ = false;
    in_boss_arena_ = false;
    exit_req_sent_ = false;
    last_health_ = -1;
    phase_ = RunPhase::EnteringSandbox;
    phase_start_ms_ = now_ms_locked();
    active_.store(true, std::memory_order_relaxed);
    sandbox_.set_ra_hardcore_suppressed(true);
    emit_log_locked("started (" + active_boss_.name + ")");

    try_enter_sandbox_locked();
    if (phase_ == RunPhase::Idle) {
        error_out = last_error_;
        return false;
    }
    refresh_overlay_locked();
    return true;
}

void BossRushHost::stop_run(const std::string& reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ == RunPhase::Idle || phase_ == RunPhase::LeavingSandbox) return;
    emit_log_locked("stopped (" + reason + ", health=" + std::to_string(last_health_) +
                    ", frames=" + std::to_string(fight_frames_) + ")");
    begin_leave_locked("STOPPED");
}

bool BossRushHost::dispatch(remaster::boss_rush::BossRushAction action, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool ok = coord_.dispatch(action, error_out);
    active_.store(coord_.session().is_active(), std::memory_order_relaxed);
    refresh_overlay_locked();
    return ok;
}

bool BossRushHost::tick_staged_locked() {
    switch (phase_) {
        case RunPhase::Idle:
            active_.store(false, std::memory_order_relaxed);
            return false;

        case RunPhase::EnteringSandbox:
            if (now_ms_locked() - phase_start_ms_ >= kSandboxTimeoutMs) {
                finish_failed_locked("timed out waiting to start sandbox restart (20s)");
                return false;
            }
            try_enter_sandbox_locked();
            return phase_ != RunPhase::Idle;

        case RunPhase::WaitingSandboxOn: {
            const int restart = hooks_.restart_state ? hooks_.restart_state() : 0;
            const int req = hooks_.sandbox_req_state ? hooks_.sandbox_req_state() : 0;
            if (sandbox_.is_sandboxed() && restart == 0) {
                emit_log_locked("sandbox on");
                phase_ = RunPhase::WaitingForFile;
                emit_log_locked("waiting for file");
                notify_locked("Boss Rush: choose your file", 8000);
                refresh_overlay_locked();
                return true;
            }
            if (req == 0 && !sandbox_.is_sandboxed() && restart == 0) {
                finish_failed_locked("sandbox restart was refused by the game");
                return false;
            }
            if (now_ms_locked() - phase_start_ms_ >= kSandboxTimeoutMs) {
                finish_failed_locked("timed out waiting for sandbox restart (20s)");
                return false;
            }
            refresh_overlay_locked();
            return true;
        }

        case RunPhase::WaitingForFile: {
            const bool in_game = hooks_.is_in_game ? hooks_.is_in_game() : false;
            if (!in_game) {
                refresh_overlay_locked();
                return true;
            }
            emit_log_locked("in the game");
            // Step 2d: ONLY NOW (sandbox is on and player is in the game) write hearts/items,
            // clear the defeated flag, and warp to the boss arena.
            const auto cfg = remaster::boss_rush::BossRushConfig::for_preset(
                remaster::boss_rush::BossRushMode::Practice,
                remaster::boss_rush::DifficultyPreset::Standard);
            remaster::boss_rush::BossLoadoutInjector::apply(state_ref_, active_boss_, cfg, true);
            emit_log_locked("items written");

            if (hooks_.clear_defeated_flag) {
                hooks_.clear_defeated_flag(active_boss_.boss_id);
                emit_log_locked("flag cleared");
            }
            if (!sandbox_.warp_to(active_boss_.warp_request)) {
                const std::string err = sandbox_.last_error().empty() ? "warp failed" : sandbox_.last_error();
                emit_log_locked("refused: warp failed: " + err);
                begin_leave_locked("WARP FAILED");
                return phase_ != RunPhase::Idle;
            }
            emit_log_locked("warp (" + active_boss_.warp_request.scene + ")");
            fight_frames_ = 0;
            fight_started_ = false;
            in_boss_arena_ = false;
            phase_ = RunPhase::ActiveFight;
            refresh_overlay_locked();
            return true;
        }

        case RunPhase::ActiveFight: {
            auto tel = state_ref_.sample_telemetry(active_boss_);
            tel.is_paused = tel.is_paused || host_paused_;
            in_boss_arena_ = tel.in_boss_arena;
            if (!tel.is_loading_or_fading) {
                last_health_ = tel.player_quarter_hearts;
            }
            if (!fight_started_) {
                if (tel.in_boss_arena && !tel.is_loading_or_fading) {
                    fight_started_ = true;
                    if (hooks_.on_arena_arrive) {
                        hooks_.on_arena_arrive();
                    }
                    emit_log_locked("fight started");
                }
                refresh_overlay_locked();
                return true;
            }
            if (tel.is_paused || tel.is_loading_or_fading || tel.is_cutscene_active) {
                refresh_overlay_locked();
                return true;
            }
            if (tel.player_quarter_hearts <= 0) {
                emit_log_locked("death (health=" + std::to_string(tel.player_quarter_hearts) +
                                ", frames=" + std::to_string(fight_frames_) + ")");
                begin_leave_locked("DEFEAT");
                return phase_ != RunPhase::Idle;
            }
            if (tel.death_flag_set || tel.boss_hp <= 0) {
                emit_log_locked("win (health=" + std::to_string(tel.player_quarter_hearts) +
                                ", frames=" + std::to_string(fight_frames_) + ")");
                begin_leave_locked("VICTORY");
                return phase_ != RunPhase::Idle;
            }
            if (!tel.in_boss_arena) {
                emit_log_locked("stopped (left arena, health=" + std::to_string(tel.player_quarter_hearts) +
                                ", frames=" + std::to_string(fight_frames_) + ")");
                begin_leave_locked("STOPPED");
                return phase_ != RunPhase::Idle;
            }
            fight_frames_++;
            refresh_overlay_locked();
            return true;
        }

        case RunPhase::LeavingSandbox: {
            const int restart = hooks_.restart_state ? hooks_.restart_state() : 0;
            if (!sandbox_.is_sandboxed() && restart == 0) {
                sandbox_.cancel_warp();
                sandbox_.set_ra_hardcore_suppressed(false);
                emit_log_locked("back on the player's save");
                // (said again: the sandbox's own "back on your own save" has just replaced it)
                notify_locked("Boss Rush: " + last_result_, 8000);
                phase_ = RunPhase::Idle;
                exit_req_sent_ = false;
                active_.store(false, std::memory_order_relaxed);
                cached_overlay_.clear();
                return false;
            }
            if (!exit_req_sent_ && sandbox_.has_restart_callback()) {
                exit_req_sent_ = sandbox_.request_restart(false);
            }
            if (now_ms_locked() - phase_start_ms_ >= kSandboxTimeoutMs) {
                sandbox_.cancel_warp();
                emit_log_locked("refused: timed out leaving sandbox (20s)");
                sandbox_.set_ra_hardcore_suppressed(false);
                phase_ = RunPhase::Idle;
                exit_req_sent_ = false;
                active_.store(false, std::memory_order_relaxed);
                cached_overlay_.clear();
                return false;
            }
            refresh_overlay_locked();
            return true;
        }
    }
    return false;
}

bool BossRushHost::tick_frame() {
    if (!active_.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != RunPhase::Idle) {
        return tick_staged_locked();
    }
    const bool still_active = coord_.tick_frame();
    active_.store(still_active, std::memory_order_relaxed);
    refresh_overlay_locked();
    return still_active;
}

void BossRushHost::abort() {
    std::lock_guard<std::mutex> lock(mutex_);
    sandbox_.cancel_warp();
    if (phase_ != RunPhase::Idle) {
        if (phase_ != RunPhase::LeavingSandbox) {
            emit_log_locked("stopped (abort, health=" + std::to_string(last_health_) +
                            ", frames=" + std::to_string(fight_frames_) + ")");
            begin_leave_locked("STOPPED");
        }
        return;
    }
    std::string ignore_err;
    coord_.dispatch(remaster::boss_rush::BossRushAction::AbortRun, ignore_err);
    active_.store(false, std::memory_order_relaxed);
    cached_overlay_.clear();
}

void BossRushHost::set_host_paused(bool paused) {
    if (!active_.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    host_paused_ = paused;
    default_state_.set_host_paused(paused);
}

std::vector<std::string> BossRushHost::overlay_lines() const {
    if (!active_.load(std::memory_order_relaxed)) return {};
    std::lock_guard<std::mutex> lock(mutex_);
    return cached_overlay_;
}

void BossRushHost::refresh_overlay_locked() {
    cached_overlay_.clear();
    if (phase_ != RunPhase::Idle) {
        switch (phase_) {
            case RunPhase::EnteringSandbox:
            case RunPhase::WaitingSandboxOn:
                cached_overlay_.push_back("Boss Rush: starting sandbox...");
                return;
            case RunPhase::WaitingForFile:
                cached_overlay_.push_back("Boss Rush: choose your file");
                return;
            case RunPhase::ActiveFight: {
                char line[160];
                if (!fight_started_) {
                    if (in_boss_arena_) {
                        std::snprintf(line, sizeof line, "Boss Rush: walk up to %s",
                                      active_boss_.name.c_str());
                    } else {
                        std::snprintf(line, sizeof line, "Boss Rush: walk through any door or exit");
                    }
                } else {
                    const std::string t = format_time_frames(fight_frames_);
                    if (fight_frames_ < 5u * 60u) {
                        std::snprintf(line, sizeof line, "Boss Rush: walk up to %s  %s%s",
                                      active_boss_.name.c_str(), t.c_str(),
                                      host_paused_ ? "  PAUSED" : "");
                    } else {
                        std::snprintf(line, sizeof line, "Boss Rush: %s  %s%s", active_boss_.name.c_str(), t.c_str(),
                                      host_paused_ ? "  PAUSED" : "");
                    }
                }
                cached_overlay_.push_back(line);
                return;
            }
            case RunPhase::LeavingSandbox:
                cached_overlay_.push_back("Boss Rush: " + last_result_);
                cached_overlay_.push_back("Returning to your save...");
                return;
            case RunPhase::Idle:
                return;
        }
    }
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
