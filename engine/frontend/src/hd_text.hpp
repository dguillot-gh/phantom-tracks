// HD dialogue text: the glyphs the game's text hooks record (<game>_text.cpp), drawn by the presenter
// (gl_present.cpp) in a TrueType font at the window's resolution.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

struct stbtt_fontinfo;

namespace ntr {

// The HD font's letter for a game's character: the games write a straight apostrophe, which their own font draws curly.
constexpr uint16_t hd_letter(uint16_t codepoint) { return codepoint == u'\'' ? uint16_t{0x2019} : codepoint; }

// One glyph queued for HD rendering on a DS screen (coordinates in DS pixels, 256x192).
struct HdGlyph {
    uint16_t codepoint = 0;  // UTF-16 code unit (BMP)
    float ds_x = 0.0f;       // DS screen X of the glyph slot (left bearing applied)
    float ds_y = 0.0f;       // DS screen Y of the glyph cell top
    float cell_h = 16.0f;    // NFTR cell height (DS pixels)
    float baseline = 14.0f;  // NFTR baseline offset from cell top (DS pixels)
    float slot_w = 8.0f;     // DS glyph visual width (DS pixels)
    float char_w = 8.0f;     // DS character advance width (DS pixels)
    float ds_left = 0.0f;    // the DS font's left bearing in ds_x (ds_x - ds_left: the pen), for hd_layout.hpp
    bool after_kept = false; // the first letter after a symbol the DS draws itself: its line goes on from its DS place
    uint32_t argb = 0xFFFFFFFFu;
    // The whole text box on the DS screen (its canvas: x0, y0, x1, y1): its letters follow a widescreen HUD move only
    // when all of it is inside the moved piece (a choice bubble beside the train lever stays whole).
    float box_x0 = 0.0f, box_y0 = 0.0f, box_x1 = 0.0f, box_y1 = 0.0f;
    // The DS drew this letter itself (HD text off when it was written), recorded only so Top text on touch can show
    // it as a subtitle: never lettered over the screen it is already in.
    bool ds_drawn = false;
    // Drawn thicker: a title card's name (its font comes in one weight).
    bool bold = false;
    // The rows of the screen (DS pixels) it is drawn in: less than all where a sprite covers it (hd_cover.hpp).
    float clip_y0 = -1000.0f, clip_y1 = 1000.0f;
};

// A text canvas shown on a DS screen (DS pixels, x1/y1 past it), whether or not any letters are in it yet:
// the games record the canvas before they look at its glyphs, so a speech bubble is known from the frame it
// is drawn, not from its first letters.
struct TextBox {
    float x0, y0, x1, y1;
};

// A dialogue box on a DS screen (DS pixels, x1/y1 past it), grown from its text canvas to the white speech
// bubble round it (the canvas is the words' own area; the bubble's rim and tail are sprites just outside it).
struct DialogueBox {
    float x0, y0, x1, y1;
    bool operator==(const DialogueBox&) const = default;
};

// The dialogue boxes among `canvases`: one per text canvas wide and tall enough to be a message (a map label, a
// menu word or a choice is smaller, and is left alone), grown to its bubble and kept to the screen. Top text on
// touch shows these words as subtitles, so the screen they came from is drawn without the box (single_draw.hpp);
// with the setting off nothing here is used, and the box keeps its DS or HD letters as ever.
inline std::vector<DialogueBox> dialogue_boxes(const std::vector<TextBox>& canvases) {
    std::vector<DialogueBox> out;
    for (const TextBox& g : canvases) {
        if (g.x1 - g.x0 < 112.0f || g.y1 - g.y0 < 32.0f) continue;
        const DialogueBox b{std::max(0.0f, g.x0 - 24.0f), std::max(0.0f, g.y0 - 20.0f),
                            std::min(256.0f, g.x1 + 24.0f), std::min(192.0f, g.y1 + 20.0f)};
        if (std::find(out.begin(), out.end(), b) == out.end()) out.push_back(b);
    }
    return out;
}

// What a talk covers on its screen: the speech bubble's own sprites where they are known (`bubble`: their place, null for
// none), else the boxes round its canvases. (Those are guessed larger than the bubble: a part of the map beside it
// would lose its sprites too.)
inline std::vector<DialogueBox> covered_boxes(const std::vector<TextBox>& canvases, const TextBox* bubble) {
    std::vector<DialogueBox> out = dialogue_boxes(canvases);
    if (!bubble || bubble->x1 <= bubble->x0) return out;
    out.erase(std::remove_if(out.begin(), out.end(), [&](const DialogueBox& b) {
        return b.x0 < bubble->x1 && b.x1 > bubble->x0 && b.y0 < bubble->y1 && b.y1 > bubble->y0;
    }), out.end());
    out.push_back({bubble->x0, bubble->y0, bubble->x1, bubble->y1});
    return out;
}

namespace game {

// Implemented by the game, at the end of <game>_text.cpp.
// The glyphs shown on `layer` this frame (0 top screen, 1 bottom screen), the DS-drawn ones Top text on touch
// recorded included (HdGlyph::ds_drawn).
void hd_text_draw_list(int layer, std::vector<HdGlyph>& out);
// The text canvases shown on `layer` this frame, empty ones included (dialogue_boxes).
void text_boxes(int layer, std::vector<TextBox>& out);
// The top screen's speech bubble as it is on the screen (obj_rect.hpp, speech_bubble), its text canvas there or not:
// false when none. Looked for while HD text or Top text on touch is on.
bool top_speech_bubble(TextBox& out);
// The embedded HD dialogue font (RocknRoll One), set up (nullptr if that failed).
const stbtt_fontinfo* hd_font_info();
// The menu's font (Inter Bold): the in-game menu and the screens' labels.
const stbtt_fontinfo* ui_font_info();

}  // namespace game

}  // namespace ntr
