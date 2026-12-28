// Unified end-to-end Boss Rush Host implementation (boss_rush_host_v2.hpp).
#include "boss_rush_host.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "boss_loadout_injector.hpp"
#include "boss_manifest.hpp"

namespace ntr::boss_rush_host {

namespace {

int64_t steady_now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::filesystem::path last_attempt_path(const std::filesystem::path& data_dir, remaster::boss_rush::BossGame game) {
    const char* code = remaster::boss_rush::boss_game_code(game);
    return data_dir / (std::string("boss_rush_last_attempt_") + code + ".txt");
}

std::string sanitize_line(std::string s) {
    for (char& c : s) {
        if (c == '\n' || c == '\r' || c == '=') c = ' ';
    }
    return s;
}

}  // namespace

std::string LastAttemptRecord::summary_line() const {
    if (!valid) return "No previous Boss Rush attempt yet.";
    const std::string t = remaster::boss_rush::BossRushTimer::format_igt(igt_frames);
    char buf[256];
    if (won) {
        std::snprintf(buf, sizeof buf, "Last Attempt: CLEARED %d/%d (%s)  •  IGT %s",
                      total_bosses, total_bosses, preset_label.c_str(), t.c_str());
    } else if (!died_on_boss_name.empty()) {
        std::snprintf(buf, sizeof buf, "Last Attempt: Reached %d/%d (%s)  •  Died on %s  •  IGT %s",
                      boss_reached_index, total_bosses, reached_boss_name.c_str(),
                      died_on_boss_name.c_str(), t.c_str());
    } else {
        std::snprintf(buf, sizeof buf, "Last Attempt: Reached %d/%d (%s)  •  Stopped  •  IGT %s",
                      boss_reached_index, total_bosses, reached_boss_name.c_str(), t.c_str());
    }
    return buf;
}

bool save_last_attempt(const std::filesystem::path& data_dir, const LastAttemptRecord& rec) {
    std::error_code ec;
    std::filesystem::create_directories(data_dir, ec);
    std::ofstream out(last_attempt_path(data_dir, rec.game), std::ios::trunc);
    if (!out) return false;
    out << "valid=" << (rec.valid ? 1 : 0) << "\n"
        << "mode=" << sanitize_line(rec.mode_label) << "\n"
        << "preset=" << sanitize_line(rec.preset_label) << "\n"
        << "reached_index=" << rec.boss_reached_index << "\n"
        << "total_bosses=" << rec.total_bosses << "\n"
        << "reached_id=" << sanitize_line(rec.reached_boss_id) << "\n"
        << "reached_name=" << sanitize_line(rec.reached_boss_name) << "\n"
        << "died_id=" << sanitize_line(rec.died_on_boss_id) << "\n"
        << "died_name=" << sanitize_line(rec.died_on_boss_name) << "\n"
        << "won=" << (rec.won ? 1 : 0) << "\n"
        << "aborted=" << (rec.aborted ? 1 : 0) << "\n"
        << "igt_frames=" << rec.igt_frames << "\n"
        << "damage_qh=" << rec.damage_qh << "\n";
    return bool(out);
}

LastAttemptRecord load_last_attempt(const std::filesystem::path& data_dir, remaster::boss_rush::BossGame game) {
    LastAttemptRecord rec;
    rec.game = game;
    std::ifstream in(last_attempt_path(data_dir, game));
    if (!in) return rec;
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq);
        const std::string v = line.substr(eq + 1);
        if (k == "valid") rec.valid = (v == "1");
        else if (k == "mode") rec.mode_label = v;
        else if (k == "preset") rec.preset_label = v;
        else if (k == "reached_index") rec.boss_reached_index = std::atoi(v.c_str());
        else if (k == "total_bosses") rec.total_bosses = std::atoi(v.c_str());
        else if (k == "reached_id") rec.reached_boss_id = v;
        else if (k == "reached_name") rec.reached_boss_name = v;
        else if (k == "died_id") rec.died_on_boss_id = v;
        else if (k == "died_name") rec.died_on_boss_name = v;
        else if (k == "won") rec.won = (v == "1");
        else if (k == "aborted") rec.aborted = (v == "1");
        else if (k == "igt_frames") rec.igt_frames = std::strtoull(v.c_str(), nullptr, 10);
        else if (k == "damage_qh") rec.damage_qh = std::atoi(v.c_str());
    }
    return rec;
}

std::vector<std::string> serialize_cli_args(const remaster::boss_rush::BossRushConfig& cfg) {
    std::vector<std::string> args;
    args.push_back("--boss-rush");
    args.push_back(std::string("--boss-rush-mode=") +
                   (cfg.mode == remaster::boss_rush::BossRushMode::Practice ? "practice" : "gauntlet"));
    if (cfg.mode == remaster::boss_rush::BossRushMode::Practice && !cfg.practice_boss_id.empty()) {
        args.push_back("--boss-rush-boss=" + cfg.practice_boss_id);
    }
    args.push_back(std::string("--boss-rush-preset=") + std::to_string(int(cfg.preset)));
    args.push_back(std::string("--boss-rush-order=") +
                   (cfg.order == remaster::boss_rush::BossOrder::Shuffled ? "shuffled" : "canonical"));
    args.push_back("--boss-rush-hearts=" + std::to_string(cfg.starting_hearts));
    args.push_back("--boss-rush-potions=" + std::to_string(cfg.potion_count));
    args.push_back(std::string("--boss-rush-heal=") +
                   (cfg.heal_between == remaster::boss_rush::HealPolicy::None ? "none" : "full"));
    args.push_back(std::string("--boss-rush-hud=") + (cfg.show_hud_overlay ? "1" : "0"));
    args.push_back(std::string("--boss-rush-skip-intros=") + (cfg.skip_intro_cutscenes ? "1" : "0"));
    return args;
}

bool is_boss_rush_cli_arg(const std::string& arg) {
    if (arg == "--boss-rush") return true;
    static constexpr const char* kPrefixes[] = {
        "--boss-rush-mode=",
        "--boss-rush-boss=",
        "--boss-rush-preset=",
        "--boss-rush-order=",
        "--boss-rush-hearts=",
        "--boss-rush-potions=",
        "--boss-rush-heal=",
        "--boss-rush-hud=",
        "--boss-rush-skip-intros=",
    };
    for (const char* prefix : kPrefixes) {
        if (arg.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

CliLaunchConfig parse_cli_args(int argc, char** argv, remaster::boss_rush::BossGame game) {
    CliLaunchConfig out;
    const auto default_mode = (game == remaster::boss_rush::BossGame::SpiritTracks)
                                  ? remaster::boss_rush::BossRushMode::FullStGauntlet
                                  : remaster::boss_rush::BossRushMode::FullPhGauntlet;
    out.config = remaster::boss_rush::BossRushConfig::for_preset(
        default_mode, remaster::boss_rush::DifficultyPreset::Normal);
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i] ? argv[i] : "";
        if (a == "--boss-rush") {
            out.enabled = true;
        } else if (a.rfind("--boss-rush-mode=", 0) == 0) {
            const std::string v = a.substr(17);
            out.config.mode = (v == "practice") ? remaster::boss_rush::BossRushMode::Practice : default_mode;
        } else if (a.rfind("--boss-rush-boss=", 0) == 0) {
            out.config.practice_boss_id = a.substr(17);
        } else if (a.rfind("--boss-rush-preset=", 0) == 0) {
            const int p = std::clamp(std::atoi(a.substr(19).c_str()), 0, 4);
            const auto mode = out.config.mode;
            const auto boss = out.config.practice_boss_id;
            out.config = remaster::boss_rush::BossRushConfig::for_preset(
                mode, static_cast<remaster::boss_rush::DifficultyPreset>(p));
            out.config.practice_boss_id = boss;
        } else if (a.rfind("--boss-rush-order=", 0) == 0) {
            out.config.order = (a.substr(18) == "shuffled")
                                   ? remaster::boss_rush::BossOrder::Shuffled
                                   : remaster::boss_rush::BossOrder::Canonical;
        } else if (a.rfind("--boss-rush-hearts=", 0) == 0) {
            out.config.starting_hearts = std::clamp(std::atoi(a.substr(19).c_str()), 3, 16);
        } else if (a.rfind("--boss-rush-potions=", 0) == 0) {
            out.config.potion_count = std::clamp(std::atoi(a.substr(20).c_str()), 0, 2);
        } else if (a.rfind("--boss-rush-heal=", 0) == 0) {
            out.config.heal_between = (a.substr(17) == "none")
                                          ? remaster::boss_rush::HealPolicy::None
                                          : remaster::boss_rush::HealPolicy::Full;
        } else if (a.rfind("--boss-rush-hud=", 0) == 0) {
            out.config.show_hud_overlay = (a.substr(16) != "0");
        } else if (a.rfind("--boss-rush-skip-intros=", 0) == 0) {
            out.config.skip_intro_cutscenes = (a.substr(24) != "0");
        }
    }
    if (game == remaster::boss_rush::BossGame::SpiritTracks) {
        bool any_br_arg = out.enabled;
        for (int i = 1; i < argc && !any_br_arg; ++i) {
            if (argv[i] && is_boss_rush_cli_arg(argv[i])) any_br_arg = true;
        }
        if (any_br_arg) {
            out.enabled = false;
            out.disabled_message = "Boss Rush is coming soon for Spirit Tracks";
        }
    }
    return out;
}

// ---- SaveSinkSandboxSession -----------------------------------------------------------------------------------------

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
    return active_;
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
    return dev_adapter_.where().scene == target_scene_id_;
}

// ---- DevAdapterBossState --------------------------------------------------------------------------------------------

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

// ---- BossRushHost ---------------------------------------------------------------------------------------------------

#ifdef NTR_EMBEDDED_PH_BOSSES
std::string embedded_ph_bosses_json();
#endif
#ifdef NTR_EMBEDDED_ST_BOSSES
std::string embedded_st_bosses_json();
#endif

BossRushHost::BossRushHost(remaster::boss_rush::BossGame game, SaveSink& save_sink, dev::Adapter& dev_adapter,
                           std::filesystem::path data_dir, RaSuppressCallback on_ra_suppress,
                           SandboxRestartCallback on_restart,
                           remaster::boss_rush::IGameStateAdapter* external_state)
    : game_(game),
      data_dir_(std::move(data_dir)),
      sandbox_(save_sink, dev_adapter, std::move(on_ra_suppress), std::move(on_restart)),
      default_state_(game, dev_adapter),
      state_ref_(external_state ? *external_state : default_state_),
      coord_(state_ref_, sandbox_, data_dir_),
      last_attempt_(load_last_attempt(data_dir_, game)) {}

void BossRushHost::set_hooks(HostHooks hooks) {
    std::lock_guard<std::mutex> lock(mutex_);
    hooks_ = std::move(hooks);
}

int64_t BossRushHost::now_ms_locked() const {
    return hooks_.now_ms ? hooks_.now_ms() : steady_now_ms();
}

void BossRushHost::emit_log_locked(const std::string& msg) const {
    const std::string line = "boss_rush: " + msg;
    if (hooks_.log) hooks_.log(line);
    else std::fprintf(stderr, "%s\n", line.c_str());
}

void BossRushHost::notify_locked(const std::string& msg, int duration_ms) const {
    if (hooks_.notify) hooks_.notify(msg, duration_ms);
}

void BossRushHost::record_last_attempt_locked(bool won, bool aborted, const std::string& died_boss_id,
                                              const std::string& died_boss_name,
                                              const std::string& history_result) {
    if (attempt_recorded_) return;
    attempt_recorded_ = true;
    if (playlist_.empty()) return;
    const size_t idx = std::min(current_idx_, playlist_.size() - 1);
    LastAttemptRecord rec;
    rec.valid = true;
    rec.game = game_;
    rec.mode_label = remaster::boss_rush::boss_rush_mode_name(active_cfg_.mode);
    rec.preset_label = remaster::boss_rush::difficulty_preset_name(active_cfg_.preset);
    rec.boss_reached_index = int(idx) + 1;
    rec.total_bosses = int(playlist_.size());
    rec.reached_boss_id = playlist_[idx].boss_id;
    rec.reached_boss_name = playlist_[idx].name;
    rec.died_on_boss_id = died_boss_id;
    rec.died_on_boss_name = died_boss_name;
    rec.won = won;
    rec.aborted = aborted;
    rec.igt_frames = timer_.total_frames();
    rec.damage_qh = damage_taken_qh_;
    last_attempt_ = rec;
    save_last_attempt(data_dir_, rec);

    if (!data_dir_.empty()) {
        remaster::boss_rush::AttemptHistoryEntry entry;
        entry.timestamp_utc = remaster::boss_rush::AttemptHistoryStore::current_utc_timestamp();
        entry.game = game_;
        entry.mode = active_cfg_.mode;
        entry.preset = active_cfg_.preset;
        entry.starting_hearts = active_cfg_.starting_hearts;
        entry.order = active_cfg_.order;
        entry.boss_reached_index = rec.boss_reached_index;
        entry.total_bosses = rec.total_bosses;
        entry.boss_reached_id = rec.reached_boss_id;
        entry.boss_reached_name = rec.reached_boss_name;
        entry.result = history_result.empty() ? (won ? "won" : (aborted ? "stopped" : "died")) : history_result;
        entry.total_frames = rec.igt_frames;
        entry.damage_taken_qh = rec.damage_qh;
        for (const auto& sp : timer_.splits()) {
            entry.boss_splits.push_back({sp.boss_id, sp.segment_frames});
        }
        const auto hpath = remaster::boss_rush::AttemptHistoryStore::history_path(data_dir_, game_);
        remaster::boss_rush::AttemptHistoryStore hstore;
        std::string herr;
        hstore.load_from_file(hpath, herr);
        hstore.append_and_save(hpath, entry, herr);
    }
}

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
    const char* file = (game_ == remaster::boss_rush::BossGame::SpiritTracks) ? "st_bosses.json" : "ph_bosses.json";
    const std::filesystem::path candidates[] = {
        data_dir_ / "boss_rush" / file,
        exe_dir / "data" / "boss_rush" / file,
        std::filesystem::current_path() / "data" / "boss_rush" / file,
    };
    for (const auto& p : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) return load_manifest_from(p, error_out);
    }
#ifdef NTR_EMBEDDED_PH_BOSSES
    if (game_ == remaster::boss_rush::BossGame::PhantomHourglass) {
        return load_manifest_json(embedded_ph_bosses_json(), error_out);
    }
#endif
#ifdef NTR_EMBEDDED_ST_BOSSES
    if (game_ == remaster::boss_rush::BossGame::SpiritTracks) {
        return load_manifest_json(embedded_st_bosses_json(), error_out);
    }
#endif
    error_out = std::string("boss rush manifest not found: ") + file;
    return false;
}

bool BossRushHost::start_run(const remaster::boss_rush::BossRushConfig& config, std::string& error_out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != RunPhase::Idle) {
        error_out = "Boss Rush is already running";
        return false;
    }
    if (!hooks_.region_supported) {
        error_out = hooks_.region_refusal.empty() ? "unsupported ROM region" : hooks_.region_refusal;
        notify_locked("Boss Rush: " + error_out, 5000);
        return false;
    }
    if (!manifest_loaded_) {
        error_out = "boss manifest not loaded";
        return false;
    }
    const auto list = remaster::boss_rush::BossRushSession::build_playlist(coord_.manifest(), config);
    if (list.empty()) {
        error_out = "no bosses matched the selected mode/boss";
        return false;
    }

    active_cfg_ = config;
    playlist_ = list;
    current_idx_ = 0;
    ranked_ = (config.order == remaster::boss_rush::BossOrder::Canonical) &&
              (config.preset != remaster::boss_rush::DifficultyPreset::Custom);
    last_new_pb_ = false;
    damage_taken_qh_ = 0;
    last_player_qh_ = -1;
    carried_quarter_hearts_ = -1;
    attempt_recorded_ = false;
    fight_arrival_frames_ = 0;
    exit_req_sent_ = false;
    last_error_.clear();
    last_result_.clear();

    category_key_ = remaster::boss_rush::BossRushRecordStore::make_category_key(
        game_, config.mode, config.preset, config.practice_boss_id, config.order);
    timer_.reset(coord_.records().find(category_key_));

    phase_ = RunPhase::EnteringSandbox;
    phase_start_ms_ = now_ms_locked();
    active_.store(true, std::memory_order_relaxed);
    sandbox_.set_ra_hardcore_suppressed(true);
    emit_log_locked("started (" + std::to_string(playlist_.size()) + " boss(es))");

    try_enter_sandbox_locked();
    if (phase_ == RunPhase::Idle) {
        error_out = last_error_;
        return false;
    }
    return true;
}

bool BossRushHost::start_boss(const std::string& boss_id, std::string& error_out) {
    auto cfg = remaster::boss_rush::BossRushConfig::for_preset(
        remaster::boss_rush::BossRushMode::Practice, remaster::boss_rush::DifficultyPreset::Normal);
    cfg.practice_boss_id = boss_id;
    return start_run(cfg, error_out);
}

bool BossRushHost::warp_to_current_boss_locked(bool is_first_boss) {
    if (current_idx_ >= playlist_.size()) return false;
    const auto& boss = playlist_[current_idx_];

    victory_.reset();
    death_.reset();
    last_player_qh_ = -1;
    room_entry_qh_ = -1;
    fight_arrival_frames_ = 0;
    room_wait_frames_ = 0;
    intro_cutscene_seen_ = false;
    left_room_before_start_ = false;
    pending_victory_ = false;

    {
        auto current_loadout = state_ref_.read_loadout();
        if (!is_first_boss && active_cfg_.heal_between == remaster::boss_rush::HealPolicy::None &&
            carried_quarter_hearts_ > 0) {
            current_loadout.current_quarter_hearts = carried_quarter_hearts_;
        }
        const auto next_loadout =
            remaster::boss_rush::BossLoadoutInjector::build_loadout(current_loadout, boss, active_cfg_, is_first_boss);
        state_ref_.write_loadout(next_loadout);
        for (const auto& flag : boss.intro_cutscene_skip_flags) {
            state_ref_.set_flag(flag, active_cfg_.skip_intro_cutscenes);
        }
    }
    state_ref_.apply_arena_reset(boss.arena_reset_state);
    if (hooks_.clear_defeated_flag) {
        hooks_.clear_defeated_flag(boss.boss_id);
    }
    // If the game has already moved Link to the next boss's stage (e.g. Bellum 1 -> 2 -> 3),
    // do not issue or wait for another warp.
    const auto pre_tel = state_ref_.sample_telemetry(boss);
    if (!is_first_boss && pre_tel.in_boss_arena && !pre_tel.is_loading_or_fading) {
        sandbox_.cancel_warp();
        if (hooks_.on_arena_arrive) hooks_.on_arena_arrive();
        last_player_qh_ = std::max(0, pre_tel.player_quarter_hearts);
        fight_arrival_frames_ = 0;
        phase_ = RunPhase::WarpingToBoss;
        emit_log_locked("already in arena for " + boss.name + " (" + boss.warp_request.scene + ")");
        return true;
    }
    if (!sandbox_.warp_to(boss.warp_request)) {
        emit_log_locked("warp failed: " + sandbox_.last_error());
        begin_leave_locked("WARP FAILED");
        return false;
    }
    phase_ = RunPhase::WarpingToBoss;
    emit_log_locked("warping to " + boss.name + " (" + boss.warp_request.scene + ")");
    return true;
}

bool BossRushHost::advance_to_next_boss() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ != RunPhase::NextBossModal) return false;
    if (current_idx_ + 1 >= playlist_.size()) {
        complete_run_locked();
        return true;
    }
    current_idx_++;
    next_boss_card_ = NextBossCardView{};
    return warp_to_current_boss_locked(false);
}

bool BossRushHost::retry_current_boss() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (active_cfg_.mode != remaster::boss_rush::BossRushMode::Practice) return false;
    if (phase_ != RunPhase::PlayerDeadModal && phase_ != RunPhase::ActiveFight) return false;
    damage_taken_qh_ = 0;
    last_player_qh_ = -1;
    carried_quarter_hearts_ = -1;
    attempt_recorded_ = false;
    last_new_pb_ = false;
    next_boss_card_ = NextBossCardView{};
    timer_.reset(coord_.records().find(category_key_));
    return warp_to_current_boss_locked(true);
}

bool BossRushHost::retry_gauntlet() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (playlist_.empty()) return false;
    current_idx_ = 0;
    damage_taken_qh_ = 0;
    last_player_qh_ = -1;
    last_new_pb_ = false;
    ranked_ = (active_cfg_.order == remaster::boss_rush::BossOrder::Canonical) &&
              (active_cfg_.preset != remaster::boss_rush::DifficultyPreset::Custom);
    carried_quarter_hearts_ = -1;
    attempt_recorded_ = false;
    next_boss_card_ = NextBossCardView{};
    timer_.reset(coord_.records().find(category_key_));
    return warp_to_current_boss_locked(true);
}

void BossRushHost::finish_summary_and_leave() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ == RunPhase::SummaryScreen) {
        begin_leave_locked("VICTORY");
    }
}

void BossRushHost::stop_run(const std::string& reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (phase_ == RunPhase::Idle || phase_ == RunPhase::LeavingSandbox) return;
    if (phase_ == RunPhase::ActiveFight || phase_ == RunPhase::WaitingFightStart ||
        phase_ == RunPhase::WarpingToBoss || phase_ == RunPhase::BossDefeatedWaitCutscene || phase_ == RunPhase::NextBossModal) {
        record_last_attempt_locked(false, true, {}, {}, "stopped");
    }
    emit_log_locked("stopped (" + reason + ")");
    begin_leave_locked("STOPPED");
}

void BossRushHost::abort() {
    stop_run("abort");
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
}

void BossRushHost::begin_leave_locked(const std::string& result_label) {
    sandbox_.cancel_warp();
    timer_.set_running(false);
    last_result_ = result_label + " - " + remaster::boss_rush::BossRushTimer::format_igt(timer_.total_frames());
    if (sandbox_.is_sandboxed()) {
        if (sandbox_.has_restart_callback()) {
            exit_req_sent_ = sandbox_.request_restart(false);
            phase_ = RunPhase::LeavingSandbox;
            phase_start_ms_ = now_ms_locked();
            return;
        }
        sandbox_.exit_sandbox();
    }
    sandbox_.set_ra_hardcore_suppressed(false);
    phase_ = RunPhase::Idle;
    active_.store(false, std::memory_order_relaxed);
}

bool BossRushHost::try_enter_sandbox_locked() {
    if (hooks_.can_request_restart && !hooks_.can_request_restart()) return false;
    std::filesystem::path copy_path;
    std::string err;
    if (hooks_.prepare_sandbox_save) {
        if (!hooks_.prepare_sandbox_save(copy_path, err)) {
            finish_failed_locked(err.empty() ? "could not copy player save" : err);
            return false;
        }
    }
    if (sandbox_.has_restart_callback()) {
        if (!sandbox_.request_restart(true)) {
            finish_failed_locked(sandbox_.last_error().empty() ? "failed to request sandbox restart"
                                                               : sandbox_.last_error());
            return false;
        }
        phase_ = RunPhase::WaitingSandboxOn;
        phase_start_ms_ = now_ms_locked();
        return true;
    }
    if (!sandbox_.enter_sandbox(game_)) {
        finish_failed_locked("failed to enter sandbox");
        return false;
    }
    phase_ = RunPhase::WaitingForFile;
    return true;
}

void BossRushHost::complete_run_locked() {
    timer_.set_running(false);
    auto& mutable_records = const_cast<remaster::boss_rush::BossRushRecordStore&>(coord_.records());
    last_new_pb_ = mutable_records.commit_run(category_key_, timer_.total_frames(), damage_taken_qh_,
                                              timer_.splits(), ranked_);
    std::string ignore_err;
    coord_.save_records(ignore_err);
    record_last_attempt_locked(true, false, {}, {}, "won");
    phase_ = RunPhase::SummaryScreen;
}

bool BossRushHost::tick_locked() {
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
                phase_ = RunPhase::WaitingForFile;
                notify_locked("Boss Rush Mode: choose your save file", 6000);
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
            return true;
        }

        case RunPhase::WaitingForFile: {
            const bool in_game = hooks_.is_in_game ? hooks_.is_in_game() : false;
            if (!in_game) return true;
            warp_to_current_boss_locked(true);
            return phase_ != RunPhase::Idle;
        }

        case RunPhase::WarpingToBoss: {
            if (current_idx_ >= playlist_.size()) {
                begin_leave_locked("ERROR");
                return false;
            }
            const auto& boss = playlist_[current_idx_];
            auto tel = state_ref_.sample_telemetry(boss);
            if (tel.in_boss_arena && !tel.is_loading_or_fading) {
                if (hooks_.on_arena_arrive) hooks_.on_arena_arrive();
                last_player_qh_ = std::max(0, tel.player_quarter_hearts);
                room_entry_qh_ = last_player_qh_;
                fight_arrival_frames_ = 0;
                room_wait_frames_ = 0;
                intro_cutscene_seen_ = tel.is_cutscene_active;
                left_room_before_start_ = false;
                pending_victory_ = false;
                timer_.set_running(false);
                phase_ = RunPhase::WaitingFightStart;
                emit_log_locked("entered arena for " + boss.name + ", waiting for fight start");
            }
            return true;
        }

        case RunPhase::WaitingFightStart: {
            const auto& boss = playlist_[current_idx_];
            auto tel = state_ref_.sample_telemetry(boss);
            tel.is_paused = tel.is_paused || host_paused_;
            if (tel.is_paused || tel.is_loading_or_fading) {
                timer_.set_running(false);
                return true;
            }

            // Before the fight starts, leaving the room prompts the player to go back.
            if (!tel.in_boss_arena) {
                left_room_before_start_ = true;
                timer_.set_running(false);
                return true;
            }
            left_room_before_start_ = false;

            if (tel.is_cutscene_active) {
                intro_cutscene_seen_ = true;
                timer_.set_running(false);
                return true;
            }

            const int cur_qh = std::max(0, tel.player_quarter_hearts);
            bool start_now = false;
            const char* start_rule = nullptr;
            if (intro_cutscene_seen_) {
                if (tel.player_can_move) {
                    start_now = true;
                    start_rule = "intro cutscene ended";
                }
            } else {
                if (room_entry_qh_ >= 0 && cur_qh < room_entry_qh_) {
                    damage_taken_qh_ += (room_entry_qh_ - cur_qh);
                    last_player_qh_ = cur_qh;
                    start_now = true;
                    start_rule = "fallback first lost heart";
                } else {
                    room_wait_frames_++;
                    if (room_wait_frames_ >= kFightStartFallbackFrames) {
                        start_now = true;
                        start_rule = "fallback 20s timeout";
                    }
                }
            }

            if (start_now) {
                last_player_qh_ = cur_qh;
                phase_ = RunPhase::ActiveFight;
                timer_.set_running(true);
                emit_log_locked("fight started: " + boss.name + " (rule: " + start_rule + ")");
                // Check immediate death if the triggering hit dropped hearts to 0.
                if (cur_qh <= 0 || (tel.is_vehicle_battle && tel.vehicle_hp <= 0)) {
                    timer_.set_running(false);
                    record_last_attempt_locked(false, false, boss.boss_id, boss.name, "died");
                    emit_log_locked("player died on " + boss.name);
                    phase_ = RunPhase::PlayerDeadModal;
                    return true;
                }
            } else {
                timer_.set_running(false);
            }
            return true;
        }

        case RunPhase::ActiveFight: {
            const auto& boss = playlist_[current_idx_];
            auto tel = state_ref_.sample_telemetry(boss);
            tel.is_paused = tel.is_paused || host_paused_;

            // Check victory BEFORE any early return on cutscene/fade so a defeat flag rising
            // during the boss's death scene is never lost and adds zero cutscene frames.
            if (victory_.update(boss, tel) || tel.death_flag_set || tel.boss_hp <= 0) {
                pending_victory_ = true;
            }
            if (pending_victory_) {
                pending_victory_ = false;
                timer_.set_running(false);
                const int hearts_left_qh = std::max(0, tel.player_quarter_hearts);
                carried_quarter_hearts_ = std::max(1, hearts_left_qh);
                const uint64_t fight_frames = timer_.current_segment_frames();
                timer_.split_boss(boss.boss_id);
                const uint64_t total_frames = timer_.total_frames();
                emit_log_locked("cleared " + boss.name);

                next_boss_card_ = NextBossCardView{};
                if (current_idx_ + 1 < playlist_.size()) {
                    next_boss_card_.valid = true;
                    next_boss_card_.defeated_boss_name = boss.name;
                    next_boss_card_.next_boss_name = playlist_[current_idx_ + 1].name;
                    next_boss_card_.defeated_index = int(current_idx_ + 1);
                    next_boss_card_.total_bosses = int(playlist_.size());
                    next_boss_card_.fight_time_text = remaster::boss_rush::BossRushTimer::format_igt(fight_frames);
                    next_boss_card_.total_time_text = remaster::boss_rush::BossRushTimer::format_igt(total_frames);
                    next_boss_card_.hearts_left_qh = hearts_left_qh;
                    char hbuf[32];
                    if (hearts_left_qh % 4 == 0) {
                        std::snprintf(hbuf, sizeof hbuf, "%d", hearts_left_qh / 4);
                    } else {
                        std::snprintf(hbuf, sizeof hbuf, "%.2g", double(hearts_left_qh) / 4.0);
                    }
                    next_boss_card_.hearts_left_text = std::string(hbuf) + " hearts";
                }

                if (tel.is_cutscene_active || tel.is_loading_or_fading) {
                    phase_ = RunPhase::BossDefeatedWaitCutscene;
                } else if (current_idx_ + 1 < playlist_.size()) {
                    phase_ = RunPhase::NextBossModal;
                } else {
                    complete_run_locked();
                }
                return true;
            }

            if (tel.is_paused || tel.is_loading_or_fading || tel.is_cutscene_active) {
                timer_.set_running(false);
                return true;
            }

            // Track damage taken.
            const int cur_qh = std::max(0, tel.player_quarter_hearts);
            if (last_player_qh_ >= 0 && cur_qh < last_player_qh_) {
                damage_taken_qh_ += (last_player_qh_ - cur_qh);
            }
            last_player_qh_ = cur_qh;

            // Death detection (both on-foot Link HP AND vehicle HP for Ghost Ship / Demon Train).
            // Reaching 0 hearts always counts as dying, even if a potion/fairy would revive Link.
            const bool dead = death_.update(tel) || tel.player_quarter_hearts <= 0 ||
                              (tel.is_vehicle_battle && tel.vehicle_hp <= 0);
            if (dead) {
                timer_.set_running(false);
                record_last_attempt_locked(false, false, boss.boss_id, boss.name, "died");
                emit_log_locked("player died on " + boss.name);
                phase_ = RunPhase::PlayerDeadModal;
                return true;
            }

            // Leaving the boss room after the fight has started ends the run.
            if (!tel.in_boss_arena) {
                timer_.set_running(false);
                record_last_attempt_locked(false, true, {}, {}, "left");
                emit_log_locked("left the fight on " + boss.name);
                begin_leave_locked("LEFT THE FIGHT");
                return phase_ != RunPhase::Idle;
            }

            // Do NOT stop the clock merely because Link cannot move (being hit still costs time).
            timer_.set_running(true);
            timer_.tick_active_frame(1);
            fight_arrival_frames_++;
            return true;
        }

        case RunPhase::BossDefeatedWaitCutscene: {
            timer_.set_running(false);
            if (current_idx_ >= playlist_.size()) {
                complete_run_locked();
                return true;
            }
            const auto& boss = playlist_[current_idx_];
            auto tel = state_ref_.sample_telemetry(boss);
            if (!tel.is_cutscene_active && !tel.is_loading_or_fading) {
                if (current_idx_ + 1 < playlist_.size()) {
                    phase_ = RunPhase::NextBossModal;
                } else {
                    complete_run_locked();
                }
            }
            return true;
        }

        case RunPhase::NextBossModal:
        case RunPhase::PlayerDeadModal:
        case RunPhase::SummaryScreen:
            timer_.set_running(false);
            return true;

        case RunPhase::LeavingSandbox: {
            const int restart = hooks_.restart_state ? hooks_.restart_state() : 0;
            if (!sandbox_.is_sandboxed() && restart == 0) {
                sandbox_.cancel_warp();
                sandbox_.set_ra_hardcore_suppressed(false);
                notify_locked("Boss Rush: " + last_result_, 7000);
                phase_ = RunPhase::Idle;
                exit_req_sent_ = false;
                active_.store(false, std::memory_order_relaxed);
                return false;
            }
            if (!exit_req_sent_ && sandbox_.has_restart_callback()) {
                exit_req_sent_ = sandbox_.request_restart(false);
            }
            if (now_ms_locked() - phase_start_ms_ >= kSandboxTimeoutMs) {
                sandbox_.cancel_warp();
                sandbox_.set_ra_hardcore_suppressed(false);
                phase_ = RunPhase::Idle;
                active_.store(false, std::memory_order_relaxed);
                return false;
            }
            return true;
        }
    }
    return false;
}

bool BossRushHost::tick_frame() {
    if (!active_.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    return tick_locked();
}

void BossRushHost::set_host_paused(bool paused) {
    std::lock_guard<std::mutex> lock(mutex_);
    host_paused_ = paused;
    default_state_.set_host_paused(paused);
}

RunPhase BossRushHost::phase() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return phase_;
}

remaster::boss_rush::BossRushConfig BossRushHost::active_config() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_cfg_;
}

std::string BossRushHost::current_boss_name() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (current_idx_ < playlist_.size()) return playlist_[current_idx_].name;
    return "";
}

int BossRushHost::current_boss_index() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (playlist_.empty()) return 0;
    return int(std::min(current_idx_ + 1, playlist_.size()));
}

int BossRushHost::total_bosses() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return int(playlist_.size());
}

std::string BossRushHost::live_igt_text() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return remaster::boss_rush::BossRushTimer::format_igt(timer_.total_frames());
}

std::string BossRushHost::top_bar_text() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string t = remaster::boss_rush::BossRushTimer::format_igt(timer_.total_frames());
    if (current_idx_ < playlist_.size()) {
        return "Boss Rush - " + playlist_[current_idx_].name + " - " + t;
    }
    return "Boss Rush - " + t;
}

std::string BossRushHost::status_banner() const {
    std::lock_guard<std::mutex> lock(mutex_);
    switch (phase_) {
        case RunPhase::EnteringSandbox:
        case RunPhase::WaitingSandboxOn:
            return "Starting Boss Rush Mode...";
        case RunPhase::WaitingForFile:
            return "Choose your save file to enter the arena";
        case RunPhase::WarpingToBoss:
            return current_idx_ < playlist_.size()
                       ? ("Walk through any door or exit to reach " + playlist_[current_idx_].name)
                       : "Loading arena...";
        case RunPhase::WaitingFightStart:
            if (current_idx_ < playlist_.size()) {
                return left_room_before_start_ ? ("Go back to " + playlist_[current_idx_].name)
                                               : ("Walk up to " + playlist_[current_idx_].name);
            }
            return "";
        case RunPhase::ActiveFight:
            return "";
        case RunPhase::BossDefeatedWaitCutscene:
            return current_idx_ < playlist_.size() ? (playlist_[current_idx_].name + " defeated") : "Boss defeated";
        case RunPhase::NextBossModal:
            return "";
        case RunPhase::LeavingSandbox:
            return "Returning to your save...";
        default:
            return "";
    }
}

int BossRushHost::damage_taken_quarter_hearts() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return damage_taken_qh_;
}

LastAttemptRecord BossRushHost::last_attempt() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_attempt_;
}

remaster::boss_rush::SplitHudViewModel BossRushHost::live_hud_view(size_t max_rows) const {
    std::lock_guard<std::mutex> lock(mutex_);
    remaster::boss_rush::SplitHudViewModel vm;
    if (!active_cfg_.show_hud_overlay || playlist_.empty() ||
        phase_ == RunPhase::Idle || phase_ == RunPhase::EnteringSandbox ||
        phase_ == RunPhase::WaitingSandboxOn || phase_ == RunPhase::WaitingForFile) {
        return vm;
    }
    vm.visible = true;
    vm.title = (active_cfg_.mode == remaster::boss_rush::BossRushMode::Practice) ? "PRACTICE" : "GAUNTLET";
    vm.progress_text = std::to_string(std::min(current_idx_ + 1, playlist_.size())) + "/" +
                       std::to_string(playlist_.size());
    vm.igt_text = remaster::boss_rush::BossRushTimer::format_igt(timer_.total_frames());
    vm.segment_text = remaster::boss_rush::BossRushTimer::format_igt(timer_.current_segment_frames());
    char dmg[32];
    std::snprintf(dmg, sizeof dmg, "%.2f hearts", double(damage_taken_qh_) / 4.0);
    vm.damage_text = dmg;
    vm.ranked = ranked_;
    vm.paused = host_paused_;

    const size_t start = (current_idx_ >= max_rows) ? (current_idx_ - max_rows + 1) : 0;
    for (size_t i = start; i < playlist_.size() && vm.rows.size() < max_rows; ++i) {
        remaster::boss_rush::SplitHudRow row;
        row.boss_id = playlist_[i].boss_id;
        row.boss_name = playlist_[i].name;
        row.is_current = (i == current_idx_);
        row.is_cleared = (i < timer_.splits().size());
        if (row.is_cleared) {
            const auto& sp = timer_.splits()[i];
            row.time_text = remaster::boss_rush::BossRushTimer::format_igt(sp.cumulative_frames);
            row.has_delta = sp.has_pb_delta;
            if (sp.has_pb_delta) {
                row.delta_text = remaster::boss_rush::BossRushTimer::format_delta(sp.delta_vs_pb_frames);
                row.is_ahead = sp.delta_vs_pb_frames <= 0;
            }
            row.is_gold = sp.is_gold_split;
        } else if (row.is_current) {
            row.time_text = vm.segment_text;
        } else {
            row.time_text = "--:--.--";
        }
        vm.rows.push_back(std::move(row));
    }
    return vm;
}

NextBossCardView BossRushHost::next_boss_card() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return next_boss_card_;
}

remaster::boss_rush::RunSummaryCard BossRushHost::summary_card() const {
    std::lock_guard<std::mutex> lock(mutex_);
    remaster::boss_rush::RunSummaryCard card;
    card.title = (active_cfg_.mode == remaster::boss_rush::BossRushMode::Practice)
                     ? "BOSS DEFEATED"
                     : "GAUNTLET COMPLETE";
    card.mode_label = remaster::boss_rush::boss_rush_mode_name(active_cfg_.mode);
    card.preset_label = remaster::boss_rush::difficulty_preset_name(active_cfg_.preset);
    card.total_igt_text = remaster::boss_rush::BossRushTimer::format_igt(timer_.total_frames());
    char dmg[32];
    std::snprintf(dmg, sizeof dmg, "%.2f", double(damage_taken_qh_) / 4.0);
    card.damage_hearts_text = dmg;
    card.is_new_pb = last_new_pb_;
    card.ranked = ranked_;
    for (size_t i = 0; i < timer_.splits().size() && i < playlist_.size(); ++i) {
        const auto& sp = timer_.splits()[i];
        remaster::boss_rush::SplitHudRow row;
        row.boss_id = sp.boss_id;
        row.boss_name = playlist_[i].name;
        row.time_text = remaster::boss_rush::BossRushTimer::format_igt(sp.segment_frames);
        row.has_delta = sp.has_pb_delta;
        if (sp.has_pb_delta) {
            row.delta_text = remaster::boss_rush::BossRushTimer::format_delta(sp.delta_vs_pb_frames);
            row.is_ahead = sp.delta_vs_pb_frames <= 0;
        }
        row.is_gold = sp.is_gold_split;
        row.is_cleared = true;
        card.splits.push_back(std::move(row));
    }
    return card;
}

}  // namespace ntr::boss_rush_host
