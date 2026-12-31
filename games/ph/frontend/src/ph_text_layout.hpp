#pragma once

#include "layout.hpp"
#include "hd_text.hpp"
#include "ph_hook_addresses.hpp"

#include <string_view>

namespace ph {

// The same top prompt spans the keyboard and confirmation. Mirroring it
// covers Space or the question. The glyph recorder omits spaces.
inline bool name_entry(const std::vector<ntr::HdGlyph>& top) {
    constexpr std::u16string_view instruction = u"플레이어의이름을결정해주십시오";
    return std::search(top.begin(), top.end(), instruction.begin(), instruction.end(),
                       [](const auto& g, char16_t c) { return g.codepoint == c; }) != top.end();
}

// Korean NFTR uses the same punctuation at full and half width.
constexpr uint16_t korean_text_code(uint16_t code) {
    if (code == 0x4E00) return 0xFF5E;  // wave
    if (code == 0x30FB || code == 0xFF65) return 0x00B7;
    return code;
}

struct TextView {
    ntr::Layout layout;
    bool hd_text, subtitles, original_only;
};

// Drawing and touch mapping use the same decision. The saved menu settings stay intact.
// needs_original also covers a missing glyph in an otherwise usable font.
constexpr TextView text_view(ntr::Layout layout, bool hd, bool subtitles, bool needs_original) {
    if (needs_original && (hd || subtitles)) return {ntr::Layout::Both, false, false, true};
    return {layout, hd, subtitles, false};
}

// Offset, in a text object, of the byte naming its 2D engine (0 is A, else B). AZEK's object has two more bytes before
// it: its text_obj_init (0203e0e8) writes the byte at +0x52 and the engine's getter (020330d8) reads it there.
constexpr uint32_t text_engine_field(const hook_addresses::Addresses* release) {
    return release == &hook_addresses::kKorea ? 0x52u : 0x50u;
}

}  // namespace ph
