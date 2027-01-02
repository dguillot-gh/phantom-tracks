// Draws the ship's and the train's button names (vehicle_hints.hpp).
#pragma once

#include "button_icons.hpp"
#include "gl_present.hpp"
#include "notice.hpp"
#include "single_draw.hpp"
#include "vehicle_hints.hpp"

namespace ntr {

// The name alone in the key hints' box (single_draw.hpp's pill, no word; that pill itself with a `word`): its width;
// `draw` false: only that.
inline float vehicle_hint_pill(GlPresenter& gl, float x, float y, float h, const std::string& key, bool draw = true, const std::string* word = nullptr) {
    if (word) return hint_pill(gl, x, y, h, key, *word, 0.92f, draw);
    const bool icon = icons::starts_with_icon(key);
    const float pad = h * 0.16f, cap = icon ? h * 0.76f / icons::kTimesCapital : h * 0.42f;
    const float kw = gl.label(0, 0, cap, key, 0, 0, 0, 0, 1, false);
    if (kw <= 0) return 0;  // (no HD font)
    const float side = icon ? pad : h * 0.3f, w = std::max(h, kw + 2 * side);
    if (!draw) return w;
    const notice::Look& look = notice::hint_look();
    notice::plate(gl, x, y, w, h, look, 0.92f);
    gl.label(x + (w - kw) / 2, y + (h - cap) / 2, cap, key, look.ink, 0, 0, 0, 0.92f);
    return w;
}

// All of them on the touch screen shown in `screen`; one that would lie on any of `keep_off` (the minimap, the cannon's
// sight) is left out.
inline void draw_vehicle_hints(GlPresenter& gl, const VehicleHintSpots& spots, const Rect& screen, int extra, const HudMove* moves,
                               int moves_count, const Rect* keep_off, int keep_off_count) {
    const float h = kVehicleHintHeight * screen.h / 192.0f;
    for (int i = 0; i < spots.count; i++) {
        const std::string& key = *spots.at[i].key;
        const float w = vehicle_hint_pill(gl, 0, 0, h, key, false, spots.at[i].word);
        if (w <= 0) return;
        const Rect r = vehicle_hint_rect(spots.at[i], w, screen, extra, moves, moves_count);
        bool clear = true;
        for (int k = 0; k < keep_off_count; k++) clear = clear && !vehicle_hint_hits(r, keep_off[k]);
        if (clear) vehicle_hint_pill(gl, r.x, r.y, h, key, true, spots.at[i].word);
    }
}

}  // namespace ntr
