// Boss Rush Mode session controller stacked on IGameStateAdapter and ISandboxSession.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "boss_detectors.hpp"
#include "boss_loadout_injector.hpp"
#include "boss_rush_types.hpp"

namespace ntr::remaster::boss_rush {

struct BossRushEvent {
    enum class Type : uint8_t {
        RunStarted,
        BossLoadStarted,
        BossCombatStarted,
        BossCleared,
        PlayerDied,
        GauntletCompleted,
        RunAborted,
        PausedChanged,
    };
    Type type = Type::RunStarted;
    std::string boss_id;
    int boss_index = 0;
    int boss_count = 0;
    bool paused = false;
    bool ranked = true;
};

using BossRushEventCallback = std::function<void(const BossRushEvent&)>;

class BossRushSession {
public:
    BossRushSession(IGameStateAdapter& adapter, ISandboxSession& sandbox);

    // Starts a Gauntlet or Practice session strictly inside SandboxSession.
    bool start(const BossManifest& manifest, const BossRushConfig& config, std::string& error_out);

    // Advances one native game tick. Returns true while a session is active.
    bool tick();

    // Pause / resume handling (IGT pauses while paused).
    void set_paused(bool paused);
    bool is_paused() const { return state_ == BossRushState::Paused; }

    // Death / retry lifecycle.
    bool retry_current_boss(bool mark_unranked);
    bool retry_gauntlet();
    void advance_after_clear();
    void abort();

    void set_event_callback(BossRushEventCallback cb) { on_event_ = std::move(cb); }

    void set_hud_overlay_visible(bool visible) { config_.show_hud_overlay = visible; }

    BossRushState state() const { return state_; }
    const BossRushConfig& config() const { return config_; }
    const std::vector<BossManifestEntry>& playlist() const { return playlist_; }
    size_t current_index() const { return current_index_; }
    const BossManifestEntry* current_boss() const;
    int damage_taken_quarter_hearts() const { return damage_taken_quarter_hearts_; }
    bool is_ranked() const { return ranked_; }
    bool is_combat_frame_countable() const { return combat_frame_countable_; }
    const std::string& last_error() const { return last_error_; }
    bool is_active() const {
        return state_ != BossRushState::Idle && state_ != BossRushState::Aborted &&
               state_ != BossRushState::GauntletComplete;
    }

    // Utility to build canonical or deterministically shuffled boss playlist.
    static std::vector<BossManifestEntry> build_playlist(const BossManifest& manifest, const BossRushConfig& config);

private:
    bool enter_current_boss(bool is_first_boss);
    void emit(BossRushEvent::Type type, bool paused = false);

    IGameStateAdapter& adapter_;
    ISandboxSession& sandbox_;
    BossManifest manifest_;
    BossRushConfig config_;
    std::vector<BossManifestEntry> playlist_;
    size_t current_index_ = 0;
    BossRushState state_ = BossRushState::Idle;
    BossRushState state_before_pause_ = BossRushState::Idle;
    VictoryDetector victory_;
    DeathDetector death_;
    int last_player_qh_ = -1;
    int damage_taken_quarter_hearts_ = 0;
    bool ranked_ = true;
    bool combat_frame_countable_ = false;
    std::string last_error_;
    BossRushEventCallback on_event_;
};

}  // namespace ntr::remaster::boss_rush
