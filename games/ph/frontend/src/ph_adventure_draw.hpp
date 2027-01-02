// The adventure menu's drawing (ph_adventure.hpp): the ROM's pieces (ph_adventure_art.hpp) put together over the
// game, the canvas a whole number of times its size in the middle of the window (both PC and the phone: the game
// thread draws).
#pragma once

#include <string>
#include <vector>

#include "menu_keys.hpp"
#include "quick_wheel.hpp"
#include "ph_adventure.hpp"
#include "ph_adventure_art.hpp"
#include "ph_sand_glass.hpp"
#include "ph_sand_timer.hpp"
#include "layout.hpp"

namespace ntr {
class GlPresenter;
}

namespace ph::adventure {

// What the drawing needs besides the menu and the inventory.
struct Scene {
    bool at_sea = false;
    std::string place;  // where Link is ("Mercay Island")
};

// Draws the open menu over the window (w x h pixels), uploading the atlas the first time. `keys`: its buttons' names.
void draw(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const Menu& menu, const Inventory& inv,
          const Scene& scene, int w, int h, const ntr::MenuKeys& keys = {});

// The quick wheel (quick_wheel.hpp) over the window, with the same pictures: the items in a ring in the game's own
// slots, its selection corners round the chosen one, whose name is in the middle.
void draw_wheel(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const ntr::QuickWheel& wheel,
                const std::vector<ntr::QuickWheelSlot>& slots, int w, int h,
                const ntr::MenuKeys& keys = {});

// The temple's hourglass and time at the top centre of `picture` (the Single layout's), `px` a DS pixel of it.
// `hd`: "HD text and menus" is on, so with our own drawings of them (ph_timer_art.hpp). `sand`: how its sand is now
// (ph_sand_glass.hpp), at the game's frame `frame`; null: the game's picture of the four.
void draw_timer(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const sand_timer::Timer& timer, const ntr::Rect& picture,
                float px, float alpha, bool hd, const SandMotion::Look* sand, uint64_t frame);
// Where draw_timer draws it, the turning hourglass included.
inline ntr::Rect timer_rect(const ntr::Rect& picture, float px) {
    constexpr float kWide = 24.0f + 4 * 13.0f + 7.0f, kGlassOut = 4.5f;  // (draw_timer's spacing)
    return {picture.x + (picture.w - kWide * px) / 2 - kGlassOut * px, picture.y, (kWide + kGlassOut) * px, 32.0f * px};
}

}  // namespace ph::adventure
