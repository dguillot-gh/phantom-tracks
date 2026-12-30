// Drawing for Spirit Tracks's Adventure Menu Showcase / Collection panel (st_showcase.hpp).
//
// The 640 x 360 DS-pixel canvas, laid out as Phantom Hourglass's Adventure Menu (ph_adventure_draw.cpp), drawn with
// Spirit Tracks's own pictures from the player's ROM (st_showcase_art.hpp): the Collection screen's cloth and
// gold-rimmed panels, the list's parchment, the land screen's items. The same on PC OpenGL and Android OpenGL ES.
#pragma once

#include <string>
#include <vector>

#include "layout.hpp"
#include "menu_keys.hpp"
#include "quick_wheel.hpp"
#include "st_showcase.hpp"
#include "st_showcase_art.hpp"

namespace ntr {
class GlPresenter;
}

namespace st::showcase {

struct Scene {
    bool on_train = false;
    std::string place;
};

// Draws the open panel centered over a window of size `w` x `h` pixels: with the game's own pictures from the ROM
// (st_showcase_art.hpp, uploading the atlas the first time), or in plain shapes when the ROM has none.
void draw(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const Menu& menu, const Inventory& inv,
          const Scene& scene, int w, int h, const ntr::MenuKeys& keys = {});

// The Tears of Light and small keys in a row under the hearts (Single layout): `picture` the touch screen's, `px` by `py` a DS
// pixel of it.
void draw_counts(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const Counts& counts, const ntr::Rect& picture,
                 float px, float py, float alpha);

// The quick wheel (quick_wheel.hpp) over the window, with the same pictures: the items in a ring in the game's own
// slots, its selection corners round the chosen one, whose name is in the middle.
void draw_wheel(ntr::GlPresenter& gl, const Art& art, bool& uploaded, const ntr::QuickWheel& wheel,
                const std::vector<ntr::QuickWheelSlot>& slots, int w, int h,
                const ntr::MenuKeys& keys = {});

}  // namespace st::showcase
