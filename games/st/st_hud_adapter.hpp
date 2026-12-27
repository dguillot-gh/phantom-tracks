// Spirit Tracks HUD state adapter (Phase 4).
// Polls HP, max HP, rupees, equipped item ID, and active-gameplay gate from ARM9 recomp
// symbols supplied through StHudSymbols (NO hardcoded hex offsets).
#pragma once

#include <cstdint>
#include <functional>

#include "hud_state.hpp"

namespace st::hud {

struct StHudSymbols {
    std::function<int32_t()> read_hp;
    std::function<int32_t()> read_max_hp;
    std::function<int32_t()> read_rupees;
    std::function<uint32_t()> read_equipped_item_id;
    std::function<ntr::remaster::GameplayContext()> read_context;
};

// Polls current ST HUD state and applies safe gating:
// `suppress_ds_hud` is strictly false during title screens, pause/inventory menus,
// rail map, touch puzzles, dialogue, and cutscenes.
ntr::remaster::GameHudState poll_st_hud_state(const StHudSymbols& symbols);

}  // namespace st::hud
