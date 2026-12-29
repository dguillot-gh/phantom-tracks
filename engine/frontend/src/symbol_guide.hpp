// What the buttons do on a page drawn on, along the top of the touch screen: the same bar in both games.
#pragma once

#include <algorithm>
#include <string>

#include "button_icons.hpp"
#include "symbol_draw.hpp"
#include "tr.hpp"

namespace ntr {

// Localise a symbol's display name (digits stay as-is).
inline std::string symbol_display_name(const char* raw) {
    const std::string n = raw ? raw : "";
    if (!ui_spanish()) return n;
    if (n == "hourglass") return "reloj de arena";
    if (n == "Triforce") return "Trifuerza";
    if (n == "crest") return "emblema";
    if (n == "symbol") return "símbolo";
    return n;
}

// A symbol offered: "A: draw the Triforce", or with several "D-pad: < 5 >   A: draw it".
inline std::string symbol_guide(const SymbolDrawer::Out& o, const std::string& act, const std::string& back) {
    if (!o.offered) return {};
    const std::string name = symbol_display_name(o.offered->name);
    std::string g;
    if (ui_spanish()) {
        if (o.more) g = "Cruceta: < " + name + " >   " + act + ": dibujar";
        else {
            const std::string art = (o.offered->name && std::string(o.offered->name) == "Triforce") ? "la " : "el ";
            g = act + ": dibujar " + art + name;
        }
        if (!back.empty()) g += "   " + back + ": volver";
    } else {
        g = o.more ? "D-pad: < " + name + " >   " + act + ": draw it" : act + ": draw the " + name;
        if (!back.empty()) g += "   " + back + ": back";
    }
    return g;
}

// "2 of 5 clues found" (clue_memory.hpp, ClueNote).
inline std::string clue_note(int found, int total) {
    const std::string n = std::to_string(found), all = std::to_string(total);
    if (total == 1) return tr("Clue not found yet", "Pista aún no encontrada");
    return ui_spanish() ? n + " de " + all + " pistas encontradas" : n + " of " + all + " clues found";
}

// (readable on a handheld, and no wider than the touch screen; `low`: along its bottom instead, under what is drawn on)
template <class Gl, class Rect>
void draw_guide(Gl& gl, const Rect& bottom, float ui, const std::string& guide, bool low = false) {
    if (guide.empty()) return;
    const float size = std::min(std::max(9 * ui, bottom.h * 0.027f), (bottom.w - 12 * ui) / icons::cells(guide));
    const float bw = size * icons::cells(guide) + 12 * ui, bh = size + 8 * ui;
    const float x = bottom.x + (bottom.w - bw) / 2, y = low ? bottom.y + bottom.h - bh - 2 * ui : bottom.y + 4 * ui;
    gl.fill({x, y, bw, bh}, 0xC0000000u);
    gl.text(x + 6 * ui, y + 4 * ui, size, guide, 0xFFFFFFFFu);
}

}  // namespace ntr
