// Implementation of Spirit Tracks HUD state adapter (Phase 4).
// Zero hardcoded hex offsets: reads exclusively through ARM9 recomp symbol callbacks.
#include "st_hud_adapter.hpp"

namespace st::hud {

ntr::remaster::GameHudState poll_st_hud_state(const StHudSymbols& symbols) {
    ntr::remaster::GameHudState state{};
    if (symbols.read_hp) state.hp = symbols.read_hp();
    if (symbols.read_max_hp) state.max_hp = symbols.read_max_hp();
    if (symbols.read_rupees) state.rupees = symbols.read_rupees();
    if (symbols.read_equipped_item_id) state.equipped_item_id = symbols.read_equipped_item_id();
    if (symbols.read_context) state.context = symbols.read_context();

    // Instant, flicker-free fallback: any non-gameplay/blocking state forces suppress_ds_hud = false.
    state.suppress_ds_hud = state.context.in_active_gameplay &&
                            !state.context.blocks_hud_suppression();
    return state;
}

}  // namespace st::hud
