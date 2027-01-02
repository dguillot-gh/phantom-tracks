// What the hints say of calling Phantom Zelda and of telling her to stay, by the controls in use, and when the one for
// stay shows. Plain data, no SDL (tests/test_st_zelda.cpp).
#pragma once

#include <string>

#include "tr.hpp"
#include "st_zelda.hpp"

namespace st::zelda {

// The controls as the player has them. `pad`: a controller's names, else the keyboard's.
struct HintControls {
    bool pad = false;
    bool lt = false;                  // her key is LT, not the D-pad's Up
    bool down = false, up = false;    // D-pad Down / Up have no other job
    bool g = false, shift = false;    // ...nor have G and the left Shift
    std::string key;                  // her key's name ("LT")
    std::string down_icon, up_icon;   // "": the words
    std::string g_name, shift_name;
};
struct OrderHint {
    std::string key, word;  // "LT", "+ Down: call"; both "" where there is no such order
};

// "LT + Down: call", "G call", or the key held where the D-pad cannot.
inline OrderHint call_hint(const HintControls& c) {
    if (!c.pad) return c.g ? OrderHint{c.g_name, ntr::tr("call", "llamar")} : OrderHint{};
    if (!c.lt || !c.down) return {c.key, ntr::tr("hold: call", "mantén: llamar")};
    return {c.key, "+ " + (c.down_icon.empty() ? std::string(ntr::tr("Down", "Abajo")) : c.down_icon) + ntr::tr(": call", ": llamar")};
}
// "LT + Up: stay", "Shift + G: stay".
inline OrderHint stay_hint(const HintControls& c) {
    const std::string stay = ntr::tr(": stay", ": quedarse");
    if (!c.pad) return c.g && c.shift ? OrderHint{c.shift_name, "+ " + c.g_name + stay} : OrderHint{};
    if (!c.lt || !c.up) return {};
    return {c.key, "+ " + (c.up_icon.empty() ? std::string(ntr::tr("Up", "Arriba")) : c.up_icon) + stay};
}

// Whether the hint for stay may show: the stick is Link's, the view too, and the game does not offer its "Call" (`call`),
// whose hint shows then. `can`: she follows him and would take the order (PhantomAdapter::can_stay).
constexpr bool stay_hint_shows(const Out& o, bool call, bool can) {
    return can && !call && o.active && !o.aboard && !o.viewed && (o.steering == 0 || o.steering == 2);
}
constexpr float kStayAbove = 14;  // how far above the hint of her key its middle is

}  // namespace st::zelda
