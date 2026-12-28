#include "boss_rush_session.hpp"

#include <algorithm>
#include <random>

#include "boss_manifest.hpp"

namespace ntr::remaster::boss_rush {

BossRushSession::BossRushSession(IGameStateAdapter& adapter, ISandboxSession& sandbox)
    : adapter_(adapter), sandbox_(sandbox) {}

std::vector<BossManifestEntry> BossRushSession::build_playlist(const BossManifest& manifest,
                                                               const BossRushConfig& config) {
    std::vector<BossManifestEntry> list;
    if (config.mode == BossRushMode::Practice) {
        if (const BossManifestEntry* found = find_boss_by_id(manifest, config.practice_boss_id)) {
            list.push_back(*found);
        }
        return list;
    }

    list = manifest.bosses;
    std::sort(list.begin(), list.end(),
              [](const BossManifestEntry& a, const BossManifestEntry& b) { return a.order < b.order; });

    if (config.order == BossOrder::Shuffled && list.size() > 1) {
        std::mt19937 rng(config.shuffle_seed);
        std::shuffle(list.begin(), list.end(), rng);
    }
    return list;
}

bool BossRushSession::start(const BossManifest& manifest, const BossRushConfig& config, std::string& error_out) {
    const auto validation = validate_boss_manifest(manifest);
    if (!validation.ok) {
        error_out = validation.errors.front();
        return false;
    }

    if (config.mode == BossRushMode::FullPhGauntlet && manifest.game != BossGame::PhantomHourglass) {
        error_out = "FullPhGauntlet requires a Phantom Hourglass manifest";
        return false;
    }
    if (config.mode == BossRushMode::FullStGauntlet && manifest.game != BossGame::SpiritTracks) {
        error_out = "FullStGauntlet requires a Spirit Tracks manifest";
        return false;
    }

    const auto list = build_playlist(manifest, config);
    if (list.empty()) {
        error_out = (config.mode == BossRushMode::Practice)
                        ? ("unknown practice boss_id: " + config.practice_boss_id)
                        : "empty boss playlist";
        return false;
    }

    if (!sandbox_.is_active() && !sandbox_.enter_sandbox(manifest.game)) {
        error_out = "failed to enter sandbox session";
        return false;
    }
    sandbox_.set_ra_hardcore_suppressed(true);

    manifest_ = manifest;
    config_ = config;
    playlist_ = list;
    current_index_ = 0;
    damage_taken_quarter_hearts_ = 0;
    last_player_qh_ = -1;
    combat_frame_countable_ = false;
    last_error_.clear();
    ranked_ = (config.order == BossOrder::Canonical);

    emit(BossRushEvent::Type::RunStarted);
    if (!enter_current_boss(true)) {
        error_out = "failed to warp to initial boss arena";
        abort();
        return false;
    }
    return true;
}

bool BossRushSession::enter_current_boss(bool is_first_boss) {
    if (current_index_ >= playlist_.size()) return false;
    const BossManifestEntry& boss = playlist_[current_index_];

    victory_.reset();
    death_.reset();
    last_player_qh_ = -1;

    BossLoadoutInjector::apply(adapter_, boss, config_, is_first_boss);
    adapter_.apply_arena_reset(boss.arena_reset_state);

    if (!sandbox_.warp_to(boss.warp_request)) return false;

    state_ = BossRushState::LoadingBoss;
    emit(BossRushEvent::Type::BossLoadStarted);
    return true;
}

bool BossRushSession::tick() {
    combat_frame_countable_ = false;
    if (!is_active()) return false;
    if (state_ == BossRushState::Paused) return true;

    const BossManifestEntry* boss = current_boss();
    if (!boss) {
        abort();
        return false;
    }

    if (state_ == BossRushState::LoadingBoss) {
        if (sandbox_.is_warp_complete()) {
            const BossFrameTelemetry tel = adapter_.sample_telemetry(*boss);
            if (!tel.is_loading_or_fading && tel.in_boss_arena) {
                last_player_qh_ = std::max(0, tel.player_quarter_hearts);
                state_ = BossRushState::ActiveCombat;
                emit(BossRushEvent::Type::BossCombatStarted);
            }
        }
        return true;
    }

    if (state_ == BossRushState::ActiveCombat) {
        const BossFrameTelemetry tel = adapter_.sample_telemetry(*boss);
        if (tel.is_paused || tel.is_loading_or_fading || tel.is_cutscene_active) {
            return true;
        }

        const int clamped_qh = std::max(0, tel.player_quarter_hearts);
        if (last_player_qh_ >= 0 && clamped_qh < last_player_qh_) {
            damage_taken_quarter_hearts_ += (last_player_qh_ - clamped_qh);
        }
        last_player_qh_ = clamped_qh;

        if (death_.update(tel)) {
            state_ = BossRushState::PlayerDead;
            emit(BossRushEvent::Type::PlayerDied);
            return true;
        }
        if (victory_.update(*boss, tel)) {
            state_ = BossRushState::BossCleared;
            emit(BossRushEvent::Type::BossCleared);
            return true;
        }
        combat_frame_countable_ = true;
    }

    return true;
}

void BossRushSession::set_paused(bool paused) {
    if (!is_active()) return;
    if (paused && (state_ == BossRushState::ActiveCombat || state_ == BossRushState::LoadingBoss)) {
        state_before_pause_ = state_;
        state_ = BossRushState::Paused;
        combat_frame_countable_ = false;
        emit(BossRushEvent::Type::PausedChanged, true);
    } else if (!paused && state_ == BossRushState::Paused) {
        state_ = state_before_pause_;
        emit(BossRushEvent::Type::PausedChanged, false);
    }
}

void BossRushSession::advance_after_clear() {
    if (state_ != BossRushState::BossCleared) return;
    if (current_index_ + 1 < playlist_.size()) {
        current_index_++;
        if (!enter_current_boss(false)) {
            last_error_ = "failed to warp to next boss: " + playlist_[current_index_].boss_id;
            abort();
        }
    } else {
        state_ = BossRushState::GauntletComplete;
        combat_frame_countable_ = false;
        sandbox_.set_ra_hardcore_suppressed(false);
        sandbox_.exit_sandbox();
        emit(BossRushEvent::Type::GauntletCompleted);
    }
}

bool BossRushSession::retry_current_boss() {
    if (!is_active()) return false;
    if (config_.mode != BossRushMode::Practice) return false;
    damage_taken_quarter_hearts_ = 0;
    last_player_qh_ = -1;
    if (!enter_current_boss(true)) {
        last_error_ = "failed to warp on retry: " +
                      (current_boss() ? current_boss()->boss_id : std::string("unknown"));
        abort();
        return false;
    }
    return true;
}

bool BossRushSession::retry_gauntlet() {
    if (playlist_.empty()) return false;
    if (!sandbox_.is_active() && !sandbox_.enter_sandbox(manifest_.game)) return false;
    sandbox_.set_ra_hardcore_suppressed(true);
    current_index_ = 0;
    damage_taken_quarter_hearts_ = 0;
    last_player_qh_ = -1;
    combat_frame_countable_ = false;
    ranked_ = (config_.order == BossOrder::Canonical) &&
              (config_.preset != DifficultyPreset::Custom);
    emit(BossRushEvent::Type::RunStarted);
    return enter_current_boss(true);
}

void BossRushSession::abort() {
    if (state_ == BossRushState::Idle || state_ == BossRushState::Aborted) return;
    state_ = BossRushState::Aborted;
    combat_frame_countable_ = false;
    sandbox_.set_ra_hardcore_suppressed(false);
    if (sandbox_.is_active()) {
        sandbox_.exit_sandbox();
    }
    emit(BossRushEvent::Type::RunAborted);
}

const BossManifestEntry* BossRushSession::current_boss() const {
    if (current_index_ >= playlist_.size()) return nullptr;
    return &playlist_[current_index_];
}

void BossRushSession::emit(BossRushEvent::Type type, bool paused) {
    if (!on_event_) return;
    BossRushEvent ev;
    ev.type = type;
    if (const BossManifestEntry* b = current_boss()) {
        ev.boss_id = b->boss_id;
    }
    ev.boss_index = static_cast<int>(current_index_);
    ev.boss_count = static_cast<int>(playlist_.size());
    ev.paused = paused;
    ev.ranked = ranked_;
    on_event_(ev);
}

}  // namespace ntr::remaster::boss_rush
