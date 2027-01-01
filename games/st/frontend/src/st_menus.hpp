// Spirit Tracks's touch-screen menu bars, for the touch menus' selector (menu_select.hpp).
//
// Spirit Tracks draws its bars on a background, not with sprites, so a bar cannot be told by its picture in OAM as
// Phantom Hourglass's are. The game's own bar object is read instead: overlay 10 (ov010) has one for the land bar and
// one for the train's, at fixed places, each with a list of its buttons. A button holds its id, the box the game
// itself hit-tests a touch against, and whether it is there and can be used (an item not found yet, and the Map
// greyed in the Tower of Spirits, are not). So the boxes are the game's for either hand - the left-handed bar is not the
// right-handed one mirrored: its icons keep their order.
//
// Read from the USA release running (land and train, right- and left-handed). The other releases have ov010
// elsewhere, and nothing here is checked on them: usable() is false there, and the pointer and the mouse play their
// bars as before.
//   land:  one panel of two rows. Above: two potions, Whirlwind, Boomerang, Whip, Bow, Bombs, Sand Rod, Spirit
//          Flute. Below: Save, Collection, Map, Rail Map, the close arrow. The Menu button, on top, closes it too.
//   train: Save, Collection, Map, Rail Map, the close arrow, and the Menu button. (Route is not on the bar.)
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "menu_select.hpp"
#include "touch_seq.hpp"

namespace st::menus {

// The ids of the bars' buttons (zeldaret/st include/Unknown/Common.hpp BTN_ID_*; each seen in the running game's lists).
enum BtnId : int {
    kCloseBottom = 0x2F,
    kWhirlwind = 0x30,  // the items: in the order of the game's ItemFlag (st_aim.hpp)
    kBoomerang = 0x31,
    kWhip = 0x32,
    kBow = 0x33,
    kBombs = 0x34,
    kSandRod = 0x35,
    kPotion1 = 0x36,
    kPotion2 = 0x37,
    kSave = 0x38,
    kMap = 0x39,
    kCollection = 0x3A,
    kRailMap = 0x3B,
    kFlute = 0x3C,
    kCloseTop = 0x3D,  // the Menu button, while the bar is open
};

// Where ov010 has its two bars, and the vtable each holds at + 0 while it exists (the USA release).
struct Bars {
    uint32_t land = 0x020B929C, land_vtable = 0x020B8D70;
    uint32_t train = 0x020B8E6C, train_vtable = 0x020B8D30;
};
inline bool usable(const std::string& game_code, int revision) { return game_code == "BKIE" && revision == 0; }

constexpr int kUiRabbit = 17;  // catching a rabbit from the train: it hops about a field, a tap throws the net
// The screens with a back arrow at the bottom left: the map (2; the rail map while driving too), the Collection with its
// letters and treasure (5), the stamp book (12) and the train's parts (13), and the shops' pages: Alfonzo's train cars
// (14), Linebeck's cars to buy (19) and treasure to sell (20). B taps it at once there, even just after a
// conversation, when the pointer still waits for the stick; and opened from the train they are not driving.
constexpr bool ui_shop_page(int ui) { return ui == 14 || ui == 19 || ui == 20; }
constexpr bool ui_collection(int ui) { return ui == 5 || ui == 12 || ui == 13 || ui_shop_page(ui); }  // (all but the maps)
constexpr bool ui_back_arrow(int ui) { return ui == 2 || ui_collection(ui); }
// A shop page's question - Quit or Buy, Later or Yes, how many to sell - has no arrow: B is its purple button, the left of
// the two (the first, 64x32 piece of it; the green one is the same picture in another palette). False: none is up.
inline bool shop_page_exit(int ui, const std::vector<ntr::ObjRect>& objs, int& x, int& y) {
    const int tile = ui == 20 ? 0x56 : 0x00, purple = ui == 20 ? 6 : 14;
    for (const ntr::ObjRect& o : objs) {
        if (o.affine || o.w() != 64 || o.h() != 32 || o.palette != purple || (o.a2 & 0x3FF) != tile) continue;
        x = std::clamp(int(o.x0) + 44, 0, 255), y = std::clamp(int(o.y0) + 16, 0, 191);
        return true;
    }
    return false;
}
// Game Over, its two plates and the questions after them, on foot and with the train destroyed: no conversation, though
// the plates' words read as one on the train, and the train is not driven under it.
constexpr int kUiGameOver = 4;
// The game is taken up by its own words, a conversation's or Game Over's: no Adventure menu, quick wheel or fast travel.
constexpr bool words_up(bool dialogue, int ui) { return dialogue || ui == kUiGameOver; }
// The train is destroyed, its hearts gone (`now` of `most`): it burns for some seconds before Game Over's own screen is up,
// and nothing of the player's works any more.
constexpr bool train_destroyed(uint32_t now, uint32_t most) { return now == 0 && most > 0 && most <= 64; }
// The name of the place just entered ("Forest Realm"), across the top of the touch screen for 3 seconds: as wide as a
// message's box, but one line high and always there ((16,26)-(240,50), measured). Nobody talks, and the train drives on.
constexpr bool place_banner(float x0, float y0, float x1, float y1) {
    return x0 <= 20 && x1 >= 236 && y0 >= 22 && y0 <= 30 && y1 > y0 && y1 - y0 <= 26;
}
// A name across the top of the touch screen, one line high: a place's (above) or a boss's as he comes in ("Fraaz, Master of
// Icy Fire"). It goes by itself: no message to close, whoever has the controller. (A message's box is two lines high.)
constexpr bool name_plate(float x0, float y0, float x1, float y1) {
    return x1 - x0 >= 160 && y0 >= 16 && y1 <= 64 && y1 > y0 && y1 - y0 <= 26;
}
constexpr int kUiMenuBar = 6;  // the touch-screen UI (st::ui_mode) while a bar is open and at rest (-1: it slides)

// A bar is on its way in: no UI is shown, and the next one is the bar (+ 8 of the UI's state; `state` is where the
// game keeps the pointer to it, st::mode_addresses().ui).
template <typename Peek>
bool opening(const Peek& peek32, uint32_t state, int ui) {
    return ui == -1 && int(peek32(peek32(state) + 8)) == kUiMenuBar;
}

// The two panels, to tell them apart: their buttons are the game's, read each frame.
inline const ntr::MenuPanel& land_panel() {
    static const ntr::MenuPanel p = [] { ntr::MenuPanel q; q.name = "Menu"; return q; }();
    return p;
}
inline const ntr::MenuPanel& train_panel() {
    static const ntr::MenuPanel p = [] { ntr::MenuPanel q; q.name = "Train menu"; return q; }();
    return p;
}

// The bar open now, its buttons in `out` (each target's id its BtnId): false, and nothing in `out`, if none is, or if
// the memory does not read as one (never a guess). `ui`: st::ui_mode; `equipped`: the item in hand (ItemFlag, -1
// none), where the highlight starts; without one, on Save. The Menu button is left out: B and the close arrow do the
// same, and the mouse still clicks it.
template <typename Peek>
bool read_bar(const Peek& peek32, int ui, int equipped, ntr::MenuMatch& out, const Bars& bars = {}) {
    out = {};
    if (ui != kUiMenuBar) return false;
    // (a bar that is not the open one is not there: its memory is whatever was left in it)
    const bool land = peek32(bars.land) == bars.land_vtable, train = peek32(bars.train) == bars.train_vtable;
    if (land == train) return false;
    const uint32_t end = (land ? bars.land : bars.train) + 0x10;  // the list's own node: it goes round to it
    const auto in_ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && (a & 3u) == 0; };
    constexpr int kMost = 32;  // (17 at most)
    ntr::MenuMatch m;
    uint32_t node = peek32(end);
    for (int i = 0; node != end; i++) {
        if (i >= kMost || !in_ram(node)) return false;
        const uint32_t b = node - 4;  // a button: its list node is at + 4
        const int id = int(peek32(b + 0x10));
        const uint32_t at = peek32(b + 0x18), size = peek32(b + 0x1C), flags = peek32(b + 0x28);
        node = peek32(node);
        const bool enabled = flags >> 16 & 0xFF, visible = flags >> 24 & 0xFF;
        if (!enabled || !visible || id < kCloseBottom || id >= kCloseTop) continue;
        const float x = float(int16_t(at)), y = float(int16_t(at >> 16));
        const float w = float(int16_t(size)), h = float(int16_t(size >> 16));
        if (w <= 0 || h <= 0 || x + w <= 0 || x >= 256 || y + h <= 0 || y >= 192) return false;
        if (id == kCloseBottom) m.back = int(m.targets.size());
        m.targets.push_back({id, {x, y, x + w, y + h}});
    }
    if (m.targets.empty()) return false;
    const auto find = [&](int id) {
        for (size_t i = 0; i < m.targets.size(); i++)
            if (m.targets[i].id == id) return int(i);
        return -1;
    };
    int first = land && equipped >= 0 && equipped <= kSandRod - kWhirlwind ? find(kWhirlwind + equipped) : -1;
    if (first < 0) first = find(kSave);
    m.initial = std::max(0, first);
    m.panel = land ? &land_panel() : &train_panel();
    out = m;
    return true;
}

// The Menu button while no bar is open, in the bottom corner on the hand's side (DS pixels; the same on land and on the
// train, st::left_handed()): where the stylus taps it, and whether a touch is on it.
inline ntr::TouchPoint menu_button(bool left) { return {true, left ? 28 : 227, 181}; }
inline bool on_menu_button(int x, int y, bool left) { return y >= 170 && (left ? x < 55 : x >= 201); }

// It is shown: its wood frame and green oval, in places where an open bar has other colours. `at`: the touch screen's
// picture at a DS pixel, 0xRRGGBB. (The left one is not the right one mirrored.)
template <typename At>
bool menu_button_shown(const At& at, bool left) {
    struct P {
        int x, y;
    };
    static constexpr P kFrame[2][6] = {{{204, 174}, {204, 181}, {204, 188}, {208, 174}, {250, 174}, {250, 181}},
                                       {{4, 176}, {4, 182}, {4, 188}, {10, 174}, {50, 180}, {50, 184}}};
    static constexpr P kOval[2][5] = {{{216, 174}, {220, 174}, {208, 181}, {216, 188}, {220, 188}},
                                      {{9, 181}, {9, 184}, {45, 183}, {22, 176}, {20, 190}}};
    const auto near = [&](P p, int r, int g, int b) {
        const uint32_t c = at(p.x, p.y);
        return std::abs(int(c >> 16 & 255) - r) < 28 && std::abs(int(c >> 8 & 255) - g) < 28 && std::abs(int(c & 255) - b) < 28;
    };
    int frame = 0, oval = 0;
    for (const P& p : kFrame[left]) frame += int(near(p, 112, 48, 24) || near(p, 120, 72, 40));
    for (const P& p : kOval[left]) oval += int(near(p, 144, 224, 0) || near(p, 120, 200, 0) || near(p, 176, 232, 0));
    return frame >= 5 && oval >= 4;
}

inline const ntr::MenuTarget* find_button(const ntr::MenuMatch& bar, int id) {
    for (const ntr::MenuTarget& t : bar.targets)
        if (t.id == id) return &t;
    return nullptr;
}
// A touch on the open land bar's Collection (as drawn: a little wider than the box the game tests).
inline bool on_collection(const ntr::MenuMatch& bar, int x, int y) {
    const ntr::MenuTarget* t = bar.panel == &land_panel() ? find_button(bar, kCollection) : nullptr;
    const float px = float(x), py = float(y);
    return t && px >= t->box.x0 - 8 && px < t->box.x1 + 8 && py >= t->box.y0 - 3 && py < t->box.y1 + 3;
}

// A button of the bar pressed for the player (the Adventure menu's Save, Map, Rail Map and songs): the Menu button
// first unless the bar is up already, then, once the bar is open and at rest, the button where the game has it. The
// sequence stays busy all the while, so nothing else touches the screen; cancelled, or with no bar in time, the press
// is dropped.
class BarPress {
public:
    static constexpr int kRest = 6;       // frames the bar is at rest before the tap
    static constexpr int kPatience = 120;  // frames the bar has to come in
    static constexpr int kLift = 6;        // frames up after it: a finger or the mouse still down is no part of the tap

    void ask(ntr::TouchSeq& seq, int id, bool bar_up, bool left) {
        seq.cancel();
        seq.wait(6);
        if (!bar_up) seq.tap(menu_button(left).x, menu_button(left).y, 3);
        seq.wait(kPatience);
        id_ = id, rest_ = 0;
        active_ = true;
    }
    bool pending() const { return id_ >= 0; }
    // The sequence is this press's, to the end of its tap: not a driving gesture, which an open bar or map ends.
    bool active() const { return active_; }

    enum class Did { Nothing, Tapped, NoButton, NoBar };
    // Once a frame, with the bar read that frame. NoButton: the bar is open without it (greyed, or not found yet).
    Did step(ntr::TouchSeq& seq, const ntr::MenuMatch& bar) {
        if (!seq.busy()) active_ = false;
        if (id_ < 0) return Did::Nothing;
        if (!seq.busy()) return id_ = -1, Did::NoBar;
        if (!bar.panel) return rest_ = 0, Did::Nothing;
        if (++rest_ < kRest) return Did::Nothing;
        const ntr::MenuTarget* t = find_button(bar, id_);
        id_ = -1;
        seq.cancel();
        if (!t) return active_ = false, Did::NoButton;
        seq.tap(int(t->box.cx()), int(t->box.cy()), 3);
        seq.wait(kLift);
        return Did::Tapped;
    }

private:
    int id_ = -1, rest_ = 0;
    bool active_ = false;
};

}  // namespace st::menus
