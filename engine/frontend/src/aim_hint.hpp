// One small line at the bottom of the picture while a boomerang is aimed at several targets (Item aiming: Targets,
// item_targets.hpp), or any item with the one button (one_button.hpp): which button adds one, takes the last off and throws. With the "Ship and train hints" setting, as the
// other names of the player's buttons. The words and the place are plain logic (engine/tests/test_item_targets.cpp).
#pragma once

#include <algorithm>
#include <string>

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

inline std::string aim_hint_text(AimHint hint, const AimHintKeys& k, bool toggle = false) {
    std::string line;
    const auto add = [&line](const std::string& key, const std::string& word) {
        if (key.empty()) return;
        if (!line.empty()) line += "    ";
        line += key + " " + word;
    };
    if (hint == AimHint::None) return line;
    const bool one = hint != AimHint::Chain, chain = hint == AimHint::Chain || hint == AimHint::OneChain;
    add(k.pick, chain ? tr("add", "añadir") : hint == AimHint::OneMark ? tr("next target", "otro objetivo") : tr("aim", "apuntar"));
    add(k.back, chain ? tr("take off", "quitar") : tr("back", "atrás"));
    const bool press = one && toggle;
    add(one ? k.item : k.use, chain ? press ? tr("throw", "lanzar") : tr("let go: throw", "soltar: lanzar")
                              : press ? tr("use", "usar") : tr("let go: use", "soltar: usar"));
    return line;
}

// Where the line goes, `w` by `h` window pixels: at the bottom of the picture in the middle, beside the minimap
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

// (`Gl`: GlPresenter; a template only so that the logic above needs no OpenGL.)
template <class Gl>
void draw_aim_hint(Gl& gl, const Rect& picture, const std::string& text, const Rect& keep_off) {
    if (text.empty()) return;
    const float base = std::min(picture.h, picture.w * 0.75f);  // (a phone held upright)
    float h = base * 0.052f, cap = h * 0.42f, tw = gl.label(0, 0, cap, text, 0, 0, 0, 0, 1, false);
    if (tw <= 0) return;  // (no HD font)
    if (const float most = picture.w * 0.92f - h; tw > most) h *= most / tw, cap *= most / tw, tw = most;
    const Rect r = aim_hint_rect(picture, tw + h, h, keep_off);
    if (r.w <= 0) return;
    gl.round_box(r, h * 0.3f, 0xB81B1D24u);
    gl.label(r.x + h / 2, r.y + (h - cap) / 2, cap, text, 0xFFF6F1E4u, 0, 0, 0, 0.92f);
}

}  // namespace ntr
