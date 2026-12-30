// A purchase the shopkeeper turned down ("you can't hold any more", not enough Rupees): the shop's manager is in
// state 2 with no ware held up, and the game takes only the button at the bottom middle of the touch screen (the one
// that is Leave while the player chooses): it puts the ware back and the talk goes on. A tap anywhere else, the message
// box included, does nothing, so A turning the page (the choice selector's) left the player stuck there with a
// controller. While the page is up, the shop selector (shop_select.hpp) is offered that one button, and A taps it.
// From LinkFarore's ST-PC-Recomp (3c9ab82, runtime/src/assist.c shop_page_btn; GPL-2.0-or-later).
// Header only (tests/test_shop.cpp).
//
// The manager (ov031, the shops; the decomp's UnkStruct_ov031_02183e80): a pointer to it in overlay 31's bss,
// data_ov031_02183e80 - USA 0x02183DE0, Europe 0x02183E80, Korea 0x021853E0 (zeldaret/ph: GetInstance loads it, relocs.txt has the same
// three loads in both releases, and the Korean code has them too). Its first word (mUnk_000) is its state: 0 outside, 1 choosing, 2 a purchase turned
// down, 4 leaving. MsgProc can't tell that page from "anything else?" (state 1), where the same button leaves the shop.
// Overlay 31 is loaded only in a shop: read it only while the shop's wares are seen (ph_pad_hooks.hpp shop_wares).
#pragma once

#include "ph_release.hpp"

#include <cstdint>
#include <vector>

namespace ph::shop {

constexpr uint32_t kManagerUsa = 0x02183DE0u, kManagerEur = 0x02183E80u, kManagerKorea = 0x021853E0u;
constexpr uint32_t kRefused = 2;

inline uint32_t manager_address(Release release) {
    if (release == Release::Usa) return kManagerUsa;
    if (release == Release::Europe) return kManagerEur;
    if (release == Release::Korea) return kManagerKorea;
    return 0;
}

// The shop's page after a refused purchase is up: the manager (`manager`: the word at manager_address) in RAM and in
// state 2. `peek32` reads the game's RAM.
template <class Peek>
bool refused(uint32_t manager, Peek&& peek32) {
    if (manager < 0x02000000u || manager >= 0x02400000u) return false;
    return peek32(manager) == kRefused;
}

template <class Peek>
bool refused_for(Release release, Peek&& peek32) {
    const uint32_t addr = manager_address(release);
    return addr && refused(peek32(addr), peek32);
}

// A button's box on the touch screen (DS pixels, x1 y1 past it).
struct Button {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};

// Which of the shop's 2D buttons goes on from a refused purchase: the one along the bottom (its box down to y 168 or
// lower, at least 10 high) whose middle is between x 80 and 176 - Quit alone in the middle (the reference's shop_btn
// with nothing picked). -1: none on screen (then nothing changes: A is the choice selector's, as before).
inline int continue_button(const std::vector<Button>& buttons) {
    int b = -1;
    for (size_t i = 0; i < buttons.size(); i++) {
        const Button& k = buttons[i];
        if (k.x1 <= k.x0 || k.y1 < 168 || k.y1 - k.y0 < 10) continue;
        const int cx = (k.x0 + k.x1 - 1) / 2;
        if (cx > 80 && cx < 176) b = int(i);
    }
    return b;
}

}  // namespace ph::shop
