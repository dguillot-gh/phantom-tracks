// Whose a click or a finger is while the port's own full-window panels are up (the Adventure menu, its Save question).
// The in-game menu (F1) can be opened over them and is drawn on top: it, and the minimap's edit mode reached from it,
// has the pointer first. The panel behind has it again once that is closed.
#pragma once

namespace ntr {

constexpr bool panel_takes_tap(bool adventure_open, bool save_question, bool menu_open) {
    return (adventure_open || save_question) && !menu_open;
}

}  // namespace ntr
