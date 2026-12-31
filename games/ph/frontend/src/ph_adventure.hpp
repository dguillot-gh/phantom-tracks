// The adventure menu (the Adventure menu setting): Phantom Hourglass's own menu pieces (read from the player's ROM:
// ph_adventure_art.hpp) put together as one screen with tabs - Items, Collection, Map, Sea Chart, Fast Travel, Saves - opened in
// place of the game's touch-screen Menu bar: Start (the game's Menu button), Select (its Collection), or a tap on the
// bar's Collection button. The game waits while it is open (Host::on_frame). Its Map, Sea Chart and Saves tabs hand
// over to the game's own screens, which are drawn on (the map's notes, the ship's route) or save (the game's save):
// the menu closes and taps the game's Menu bar for them (touch_seq.hpp).
//
// This file: what the menu shows (read from the game's memory) and what a press, the stick or a tap does. Plain logic,
// no SDL or OpenGL (tests/test_adventure.cpp). Layout in "canvas" pixels: a 640 x 360 picture in DS pixels, drawn at a
// whole number of times its size in the middle of the window.
#pragma once

#include "ph_game_memory.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "fast_travel.hpp"

namespace ph::adventure {

// ---- the game's memory (USA and Europe alike: these are DTCM pointers) ------------------------------------------------
constexpr uint32_t kItemManagerPtr = 0x027E0FB4;    // gItemManager
constexpr uint32_t kPlayerManagerPtr = 0x027E0FBC;  // gPlayerManager
constexpr uint32_t kPlayerLinkPtr = 0x027E0F90;     // gPlayerLink
constexpr uint32_t kLinkHealth = 0x0A;              // ... his hearts now, in quarters
constexpr uint32_t kAdventureFlagsPtr = 0x027E0F74; // gAdventureFlags
constexpr uint32_t kGameModeId = game_memory::kUsa.game_mode;        // Game::mModeId (2: Adventure)

// ItemManager fields (zeldaret/ph include/Item/ItemManager.hpp)
constexpr uint32_t kImEquipped = 0x00, kImPrevEquipped = 0x04, kImSand = 0x0C, kImFairy = 0x10, kImEquipTimer = 0x20,
                   kImRupees = 0x22, kImGems = 0x24, kImShipParts = 0x48, kImTreasure = 0x90, kImAmmoPtr = 0xB0,
                   kImQuiver = 0xB4, kImBombBag = 0xB6, kImChuBag = 0xB8, kImPotions = 0xBC, kImFlags = 0x128;

// Item flags (ItemFlag: word id >> 5, bit id & 31)
enum Item : int {
    kSword = 0x00, kShield = 0x01, kBoomerang = 0x02, kShovel = 0x03, kBombs = 0x04, kBow = 0x05, kHook = 0x06,
    kBombchus = 0x07, kHammer = 0x08,
    kSpiritCourage = 0x14, kSpiritPower = 0x15, kSpiritWisdom = 0x16,
    kCourageLv1 = 0x17, kPowerLv1 = 0x18, kWisdomLv1 = 0x19, kCourageLv2 = 0x1A, kPowerLv2 = 0x1B, kWisdomLv2 = 0x1C,
    kHourglass = 0x20, kChartSW = 0x21, kChartNW = 0x22, kChartSE = 0x23, kChartNE = 0x24, kPhantomSword = 0x25,
    kSunKey = 0x26, kFishingRod = 0x28, kCannon = 0x29, kKingsKey = 0x2A, kGhostKey = 0x2B, kSalvageArm = 0x2C,
    kCycloneSlate = 0x2E,
    kTreasureMap0 = 0x60,  // ... 0x7E: the 31 treasure maps (word 3)
};
// The golden frogs' symbols, once the cannon has hit each (AdventureFlag FrogGlyph_*, likely: zeldaret/ph).
constexpr int kFrogFlag0 = 0x137, kFrogs = 6;
const char* frog_place(int frog);  // "Mercay Island" ...

// The Sea Chart tab's four charts as they lie on the page (top left, top right, bottom left, bottom right). `sea` is the
// game's own number of that sea (Map2D/sea/map00..03.bin: 0 southwest, 1 northwest, 2 southeast, 3 northeast).
struct SeaQuarter {
    const char* name;
    int chart;  // Item
    int sea;
};
constexpr std::array<SeaQuarter, 4> kSeaPage = {
    {{"NW", kChartNW, 1}, {"NE", kChartNE, 3}, {"SW", kChartSW, 0}, {"SE", kChartSE, 2}}};

// What the menu shows: a copy of the game's state, read once a frame while it is open.
struct Inventory {
    bool valid = false;
    uint32_t im = 0;  // the ItemManager's address (for the writes)
    int equipped = -1, rupees = 0, fairy = -1;
    uint32_t sand_frames = 0;
    std::array<uint32_t, 4> flags{};
    std::array<int, 11> ammo{};
    int quiver = 0, bomb_bag = 0, chu_bag = 0;  // upgrade levels 0..2
    std::array<int, 2> potions{};               // 0 none, 1 red, 2 purple, 3 yellow
    std::array<int, 3> gems{};                  // courage, power, wisdom
    std::array<int, 8> treasure{};
    std::array<int, 8> ship_parts{};            // of each part, how many kinds found (of 9)
    int hearts = 0, max_hearts = 0;             // quarter hearts
    std::array<uint32_t, 16> adventure{};       // AdventureFlags
    bool has(int item) const { return item >= 0 && item < 128 && (flags[size_t(item >> 5)] >> (item & 31) & 1u); }
    bool adventure_flag(int f) const { return f >= 0 && f < 512 && (adventure[size_t(f >> 5)] >> (f & 31) & 1u); }
    int treasure_maps() const;
    int max_ammo(int item) const;  // the bag's size now (0: not an ammo item)
};
// Reads it with `peek32` (Runtime::peek32). Not valid outside the adventure (the title, file select) or while the
// game's pointers are not set up.
Inventory read(const std::function<uint32_t(uint32_t)>& peek32, uint32_t game_mode = kGameModeId);

// The writes that put `item` in Link's hand, as ItemManager::SetEquippedItem does (the previous item kept, the item's
// model loaded in two frames): address, word. Empty if the item is not his or not an item for the hand.
struct Write {
    uint32_t address, value;
};
std::array<Write, 3> equip_writes(const Inventory& inv, int item, int& count);
const char* potion_name(int potion_kind);

// ---- the menu -----------------------------------------------------------------------------------------------------------
enum class Tab : int { Items, Collection, Map, SeaChart, Travel, Saves, Count };
const char* tab_name(Tab t);

// The Items tab's slots, in order: the field items, then the two potions.
constexpr std::array<int, 7> kItemSlots = {kBow, kBoomerang, kBombs, kBombchus, kHook, kHammer, kShovel};
constexpr int kSlots = 9;
const char* item_name(int item);
const char* item_text(int item);  // a line or two about it ("\n" between lines)

// What the menu asks of the game: nothing, its close, an item in hand, or one of the game's own screens.
enum class Action : int { None, Close, Equip, DrinkPotion, OpenCollection, OpenMap, OpenChart, OpenSlate, Salvage, Fish, OpenSave, AskQuit, Travel };

// Canvas geometry (640 x 360 DS pixels): shared by the drawing and the taps.
struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
constexpr int kCanvasW = 640, kCanvasH = 360;
Box tab_box(int tab);
Box slot_box(int slot);         // Items: slot's gold frame
// A tab's buttons. Collection: 0 the game's own (where a spirit is chosen); Map: 0 open; Sea Chart: 0 chart, 1 slate, and at
// sea 2 salvage, 3 fish (button_shown); Saves: 0 save, 1 quit.
Box button_box(Tab tab, int i);
Box back_box();                  // the red back arrow, bottom left
int buttons_on(Tab tab);         // how many buttons the tab has
// Salvage and Fish are there as on the game's own bar: at sea, once the ship has the arm and Link the rod.
bool button_shown(Tab tab, int i, const Inventory& inv, bool at_sea);
// Where the game's own Menu bar has the button for `a` (DS pixels, ph_menus.hpp; the same left-handed); x -1: none.
struct BarSpot {
    int x = -1, y = 0;
};
BarSpot bar_spot(Action a, bool at_sea);

// The window and the canvas: the canvas `scale` times its size, its top left at (x, y) window pixels. A whole number
// of times from 2x up (the game's pixels sharp); below that, as large as fits (a small window).
struct Fit {
    float scale = 1;
    int x = 0, y = 0;
    int to_canvas_x(int wx) const { return int(float(wx - x) / scale); }
    int to_canvas_y(int wy) const { return int(float(wy - y) / scale); }
};
Fit fit(int window_w, int window_h);

class Menu {
public:
    struct In {
        uint32_t pressed = 0;  // DS buttons pressed this frame (ntr::Key bits)
        uint32_t held = 0;
        float stick_x = 0, stick_y = 0;  // the left stick, -1..1 (y down)
        bool tap = false;                // a click or a finger down at (tap_x, tap_y), canvas pixels
        int tap_x = 0, tap_y = 0;
        bool back = false;               // the phone's back button
    };
    struct Out {
        Action action = Action::None;
        int item = -1;         // Equip: which
        int potion_slot = -1;  // DrinkPotion: 0 or 1
        int destination = -1;  // Travel: where (FastTravelDestination::id)
    };

    void open(Tab tab);
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    Tab tab() const { return tab_; }
    int cursor() const { return cursor_[size_t(tab_)]; }
    void set_cursor(int c) { cursor_[size_t(tab_)] = c; }
    // The Fast Travel tab's places (fast_travel.hpp), given as the menu opens.
    void set_travel(ntr::travel::View v);
    const ntr::travel::View& travel() const { return travel_; }

    // One frame of input. `inv`: what is there to pick (an item not found cannot be equipped).
    Out step(const In& in, const Inventory& inv, bool at_sea);

private:
    bool open_ = false;
    Tab tab_ = Tab::Items;
    std::array<int, size_t(Tab::Count)> cursor_{};
    int repeat_ = 0, held_dir_ = 0;
    ntr::travel::View travel_;
    void move(int dir, const Inventory& inv, bool at_sea);
};

}  // namespace ph::adventure
