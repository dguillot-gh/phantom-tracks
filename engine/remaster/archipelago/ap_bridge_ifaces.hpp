// Forward-compatible runtime hook interfaces matching PR 1's engine/remaster/hooks/
// and engine/remaster/rando/ boundary. Zero melonDS or emulator headers included here.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace ntr::ap {

using RandoLocationId = std::string;
using RandoItemId = std::string;

// Callback invoked when the player completes an in-game check (chest/boss/reward).
using CheckInterceptCallback = std::function<void(const RandoLocationId& location_id)>;

// Callback invoked to show an in-game HUD toast notification.
using ToastCallback = std::function<void(const std::string& message)>;

// Runtime adapter abstraction implemented by Phantom Hourglass and Spirit Tracks.
// When PR 1 merges, its IGameStateAdapter satisfies this contract directly without
// duplicating RAM hooks.
class IGameStateAdapter {
public:
    virtual ~IGameStateAdapter() = default;

    // Registers a callback invoked when a randomized check is triggered in-game.
    virtual void register_check_intercept(CheckInterceptCallback cb) = 0;

    // Returns true only when it is safe to grant an item (not in title screen,
    // loading transition, or active cutscene).
    virtual bool is_safe_to_grant_item() const = 0;

    // Grants a randomized item (with 1-based progressive tier if applicable).
    // Returns true if the item was applied cleanly.
    virtual bool grant_item(const RandoItemId& item_id, int32_t progressive_tier) = 0;

    // Returns true if the player has died since the last call (used for outbound DeathLink).
    virtual bool consume_local_death_event() = 0;

    // Triggers a local player death (used for inbound DeathLink).
    virtual void trigger_remote_death(const std::string& source, const std::string& cause) = 0;

    // Returns true when the victory flag (Bellumbeck / Malladus defeated) is set.
    virtual bool is_goal_completed() const = 0;

    // Returns the current stage/region identifier for PopTracker auto-tracking.
    virtual std::string current_stage_id() const = 0;
};

}  // namespace ntr::ap
