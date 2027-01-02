#include "boss_rush_entry.hpp"

#include "boss_manifest.hpp"

namespace ntr::remaster::boss_rush {

BossRushCoordinator::BossRushCoordinator(IGameStateAdapter& adapter, ISandboxSession& sandbox,
                                         std::filesystem::path user_data_dir)
    : user_data_dir_(std::move(user_data_dir)), session_(adapter, sandbox) {
    session_.set_event_callback([this](const BossRushEvent& ev) { on_session_event(ev); });
}

bool BossRushCoordinator::load_manifest(const std::filesystem::path& manifest_path, std::string& error_out) {
    BossManifest loaded;
    if (!load_boss_manifest_file(manifest_path, loaded, error_out)) return false;
    const auto val = validate_boss_manifest(loaded);
    if (!val.ok) {
        error_out = val.errors.front();
        return false;
    }
    manifest_ = std::move(loaded);
    menu_.set_game_manifest(manifest_);
    return true;
}

bool BossRushCoordinator::load_manifest_json(const std::string& json_text, std::string& error_out) {
    BossManifest loaded;
    if (!parse_boss_manifest_json(json_text, loaded, error_out)) return false;
    const auto val = validate_boss_manifest(loaded);
    if (!val.ok) {
        error_out = val.errors.front();
        return false;
    }
    manifest_ = std::move(loaded);
    menu_.set_game_manifest(manifest_);
    return true;
}

bool BossRushCoordinator::load_records(std::string& error_out) {
    return records_.load_from_file(records_path(), error_out);
}

bool BossRushCoordinator::save_records(std::string& error_out) const {
    return records_.save_to_file(records_path(), error_out);
}

bool BossRushCoordinator::dispatch(BossRushAction action, std::string& error_out) {
    switch (action) {
        case BossRushAction::StartRun: {
            const BossRushConfig cfg = menu_.build_config();
            active_category_key_ = BossRushRecordStore::make_category_key(
                manifest_.game, cfg.mode, cfg.preset, cfg.practice_boss_id, cfg.order);
            last_run_new_pb_ = false;
            timer_.reset(records_.find(active_category_key_));
            return session_.start(manifest_, cfg, error_out);
        }
        case BossRushAction::RetryBoss:
            if (session_.config().mode != BossRushMode::Practice) {
                error_out = "retrying a single boss is only available in Practice mode";
                return false;
            }
            last_run_new_pb_ = false;
            timer_.reset(records_.find(active_category_key_));
            return session_.retry_current_boss();
        case BossRushAction::RetryGauntlet:
            last_run_new_pb_ = false;
            timer_.reset(records_.find(active_category_key_));
            return session_.retry_gauntlet();
        case BossRushAction::TogglePause:
            session_.set_paused(!session_.is_paused());
            return true;
        case BossRushAction::ToggleHud:
            menu_.toggle_hud_overlay();
            session_.set_hud_overlay_visible(menu_.config().show_hud_overlay);
            return true;
        case BossRushAction::AbortRun:
            session_.abort();
            return true;
    }
    return false;
}

bool BossRushCoordinator::tick_frame() {
    const bool active = session_.tick();
    if (session_.is_combat_frame_countable()) {
        timer_.set_running(true);
        timer_.tick_active_frame(1);
    } else {
        timer_.set_running(false);
    }
    return active;
}

SplitHudViewModel BossRushCoordinator::hud_view(size_t max_visible_rows) const {
    return build_hud_view_model(session_, timer_, max_visible_rows);
}

RunSummaryCard BossRushCoordinator::summary_card() const {
    return build_summary_card(session_, timer_, last_run_new_pb_);
}

void BossRushCoordinator::on_session_event(const BossRushEvent& ev) {
    switch (ev.type) {
        case BossRushEvent::Type::BossCombatStarted:
            timer_.set_running(true);
            break;
        case BossRushEvent::Type::BossLoadStarted:
        case BossRushEvent::Type::PlayerDied:
        case BossRushEvent::Type::RunAborted:
            timer_.set_running(false);
            break;
        case BossRushEvent::Type::PausedChanged:
            timer_.set_running(!ev.paused && session_.state() == BossRushState::ActiveCombat);
            break;
        case BossRushEvent::Type::BossCleared:
            timer_.set_running(false);
            timer_.split_boss(ev.boss_id);
            session_.advance_after_clear();
            break;
        case BossRushEvent::Type::GauntletCompleted: {
            timer_.set_running(false);
            last_run_new_pb_ = records_.commit_run(active_category_key_, timer_.total_frames(),
                                                   session_.damage_taken_quarter_hearts(), timer_.splits(), ev.ranked);
            std::string ignore_err;
            save_records(ignore_err);
            break;
        }
        case BossRushEvent::Type::RunStarted:
            break;
    }
}

}  // namespace ntr::remaster::boss_rush
