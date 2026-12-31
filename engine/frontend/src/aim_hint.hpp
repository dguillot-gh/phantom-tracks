// A row of key hints at the bottom of the picture while a boomerang is aimed at several targets (Item aiming: Targets,
// item_targets.hpp), or any item with the one button (one_button.hpp): which button adds one, takes the last off and throws. With the "Ship and train hints" setting, as the
// other names of the player's buttons. The words and the place are plain logic (engine/tests/test_item_targets.cpp).
#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "layout.hpp"
#include "tr.hpp"

namespace ntr {

// The controls as the player has them (their icons with Button icons), "" for one not known: its part is left out.
struct AimHintKeys {
    std::string pick, use, back, item;  // the aim stick or the direction keys; RT or A; B; the one button (DS R)
    bool operator==(const AimHintKeys&) const = default;
};

// Chain: a boomerang's targets being chosen. One button's: Mark, a target marked; Free, aimed by hand.
enum class AimHint { None, Chain, OneChain, OneMark, OneFree };

// One control and what it does, drawn as one key hint (single_draw.hpp's draw_aim_hint).
struct AimHintPart {
    std::string key, word;
};

inline std::vector<AimHintPart> aim_hint_parts(AimHint hint, const AimHintKeys& k, bool toggle = false) {
    std::vector<AimHintPart> parts;
    const auto add = [&parts](const std::string& key, const std::string& word) {
        if (!key.empty()) parts.push_back({key, word});
    };
    if (hint == AimHint::None) return parts;
    const bool one = hint != AimHint::Chain, chain = hint == AimHint::Chain || hint == AimHint::OneChain;
    add(k.pick, chain ? tr("Add", "Añadir") : hint == AimHint::OneMark ? tr("Next target", "Otro objetivo") : tr("Aim", "Apuntar"));
    add(k.back, chain ? tr("Take off", "Quitar") : tr("Back", "Atrás"));
    const bool press = one && toggle;
    add(one ? k.item : k.use, chain ? press ? tr("Throw", "Lanzar") : tr("Let go: Throw", "Soltar: Lanzar")
                              : press ? tr("Use", "Usar") : tr("Let go: Use", "Soltar: Usar"));
    return parts;
}

// Where the row goes, `w` by `h` window pixels: at the bottom of the picture in the middle, beside the minimap
// (`keep_off`, empty for none) when that is in the way. An empty place: no room, no line.
inline Rect aim_hint_rect(const Rect& picture, float w, float h, const Rect& keep_off) {
    const float gap = h * 0.4f;
    Rect r{picture.x + (picture.w - w) / 2, picture.y + picture.h - h - gap, w, h};
    const auto hits = [&](const Rect& a) {
        return keep_off.w > 0 && keep_off.h > 0 && a.x < keep_off.x + keep_off.w + gap && keep_off.x - gap < a.x + a.w &&
               a.y < keep_off.y + keep_off.h + gap && keep_off.y - gap < a.y + a.h;
    };
    if (hits(r)) {
        const bool map_left = keep_off.x + keep_off.w / 2 < picture.x + picture.w / 2;
        r.x = map_left ? keep_off.x + keep_off.w + gap : keep_off.x - gap - w;
    }
    if (r.x < picture.x || r.x + r.w > picture.x + picture.w || hits(r)) return {};
    return r;
}

}  // namespace ntr
