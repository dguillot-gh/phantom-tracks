// Spirit Tracks's Adventure Menu Showcase / Collection panel: modeled after PH's Adventure Menu
// (games/ph/frontend/src/ph_adventure.hpp) rather than the separate floating Showcase overlay from #266.
//
// Plain logic and verified memory reads (no SDL, no OpenGL, no ROM art committed):
// - 640 x 360 DS-pixel canvas geometry matching PH's Adventure Menu tabs & parchment/wood chrome:
//   Items | Collection | Map | Rail Map | Fast Travel | Save.
// - Reads ST's verified state from st_hooks.hpp / st_dev.cpp:
//   hearts, rupees, tears of light, small keys, ammo, potions, equipped item, item flags,
//   spirit track flags, letters, stamps (20), heart containers (13), rabbits (50), Force Gems (20) and Spirit Flute
//   songs (5).
// - Fields whose exact ItemManager offsets are not yet verified in ST (treasures, train parts) are represented cleanly with explicit `verified` flags so they drop in once
//   confirmed via dev flag diff without breaking layout or tests.
#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "fast_travel.hpp"

namespace st::showcase {

// ---- verified ST memory addresses (st_hooks.hpp, st_dev.cpp, zeldaret/st) ----------------------------------------------
constexpr uint32_t kPlayerStatePtr = 0x027E0CE0;  // +0x00 health, +0x01 max, +0x28 ItemManager*, +0x34 tracks, +0x38 train, +0x40 land
constexpr uint32_t kAdventurePtr = 0x027E09B8;    // +0x14 story/adventure flags (u32[32])

// PlayerState offsets
constexpr uint32_t kPsHealth = 0x00;
constexpr uint32_t kPsHealthMax = 0x01;
constexpr uint32_t kPsItemManager = 0x28;
constexpr uint32_t kPsTracks = 0x34;
constexpr uint32_t kPsTrain = 0x38;
constexpr uint32_t kPsLand = 0x40;

// ItemManager / Inventory offsets (st_dev.cpp)
constexpr uint32_t kImEquipped = 0x00;  // 0 Whirlwind, 1 Boomerang, 2 Whip, 3 Bow, 4 Bombs, 5 Sand Wand
constexpr uint32_t kImFlags0 = 0x08;
constexpr uint32_t kImFlags1 = 0x0C;
constexpr uint32_t kImRupees = 0x10;    // u16
constexpr uint32_t kImTears = 0x16;     // u8
constexpr uint32_t kImKeys = 0x17;      // u8
constexpr uint32_t kImArrows = 0x1A;    // u8
constexpr uint32_t kImBombs = 0x1B;     // u8
constexpr uint32_t kImPotion1 = 0x1C;   // u8
constexpr uint32_t kImPotion2 = 0x1D;   // u8

// TrackState offsets (*(kPlayerState + 0x34))
constexpr uint32_t kTrainHeartsMax = 0x24;  // the train's hearts, u32: 4 to 8 by its cars
constexpr uint32_t kTrainHearts = 0x28;
constexpr uint32_t kTrackMain = 0x30;
constexpr uint32_t kTrackFlags0 = 0x38;

// MiscAdvManager offsets (addresses().misc_adv_manager; passed into read())
// (lists of kMiscList bytes, -1: none there yet. What the game counts, func_ov024_020d6398 and func_ov024_020d6468. The
// bits at +0x84 and +0x88 are something else: the letters read, and the stamp book's check marks.)
constexpr uint32_t kMiscLetters = 0x54;      // the letters received, in the order they came
constexpr uint32_t kMiscStamps = 0x68;       // the stamp on each page of the book
constexpr int kMiscList = 20;
constexpr uint32_t kMiscSongs = 0x8C;        // u16 bitmask

// The rabbits caught: *gSaveManager (addresses().save_manager) + 0xB98, a bit each (func_ov026_0211f374 sets it).
constexpr uint32_t kSaveRabbits = 0xB98;

// The Force Gems given: 20 adventure flags in a row, one for each person helped (func_ov110_02185d94: the flag an item
// sets). The gem of the story, which comes from Anjean, has a flag elsewhere and is not one of them.
constexpr int kGemFlagsWord = 3;
constexpr uint32_t kGemFlags = 0x0FFFFF00u;  // flags 0x68 to 0x7B

// Totals for progress counters on the Collection showcase panel.
constexpr int kStartHearts = 3;            // what Link begins with; the most is 16 (func_ov000_0208a2f8: 0x40 quarters)
constexpr int kTotalHeartContainers = 13;
constexpr int kTotalRabbits = 50;          // (func_ov069_02158ff4: rabbits 0 to 0x31, ten to a realm)
constexpr int kTotalStamps = 20;
constexpr int kTotalSongs = 5;
constexpr int kTotalTreasures = 16;
constexpr int kTotalTrainParts = 28;
constexpr int kTotalForceGems = 20;

// ST field items (ItemManager +0x00 equipped IDs; bit indices in mFlags match until live ROM verification overrides them).
enum Item : int {
    kWhirlwind = 0,
    kBoomerang = 1,
    kWhip = 2,
    kBow = 3,
    kBombs = 4,
    kSandWand = 5,
    kItemCount = 6,
};
// The Spirit Flute is no item for the hand: owned by this bit of the flags' first word, taken out by the Menu bar.
constexpr int kFluteFlag = 23;
constexpr int kFluteSlot = 0x100;  // its id on the quick wheel (quick_wheel.hpp)

constexpr std::array<int, kItemCount> kItemSlots = {
    kWhirlwind, kBoomerang, kWhip, kBow, kBombs, kSandWand,
};
constexpr int kSlots = kItemCount + 2;  // 6 field items + 2 potion slots

const char* item_name(int item);
const char* item_text(int item);
const char* song_name(int song);

// The row under the hearts in the Single layout: the Tears of Light and small keys Link has, which the DS shows on the
// map screen (LinkFarore's ST-PC-Recomp, assist_st.c st_counters). Read from the item manager; nothing off the land.
struct Counts {
    int tears = 0, keys = 0;
    int heart_rows = 1;
    bool any() const { return tears > 0 || keys > 0; }
};
Counts read_counts(const std::function<uint32_t(uint32_t)>& peek32);

// Snapshot of Spirit Tracks's inventory & showcase state, read once per frame while open.
struct Inventory {
    bool valid = false;
    uint32_t im = 0;  // ItemManager address (for equip writes)

    int equipped = -1;
    int hearts = 0;      // quarter hearts
    int max_hearts = 0;  // quarter hearts
    int rupees = 0;
    int tears = 0;
    int small_keys = 0;
    int arrows = 0;
    int bombs = 0;
    std::array<int, 2> potions{};
    std::array<uint32_t, 2> item_flags{};

    bool on_train = false;
    bool on_land = false;

    bool have_tracks = false;
    std::array<uint32_t, 4> track_flags{};

    bool have_misc = false;
    int letters = 0;  // received, read or not
    int stamps = 0;
    uint16_t songs = 0;

    bool have_story = false;
    std::array<uint32_t, 32> story{};

    bool have_rabbits = false;
    std::array<uint32_t, 2> rabbits{};

    // Pending exact ST offsets (populated once verified via dev flag diff).
    bool treasures_verified = false;
    int treasures_found = 0;
    bool train_parts_verified = false;
    int train_parts_found = 0;

    bool has_item(int item) const;
    bool has_song(int song) const;
    bool has_flute() const;
    int stamp_count() const;
    int heart_containers() const;  // found, of kTotalHeartContainers
    int rabbit_count() const;
    int force_gem_count() const;
    int song_count() const;
    int letter_count() const;
    int track_bits() const;
};

// Reads the panel snapshot using `peek32` (Runtime::peek32).
// `misc_adv_mgr_ptr` is st::addresses().misc_adv_manager (0 skips MiscAdvManager reads), `save_mgr_ptr` its
// save_manager (0: no rabbits).
Inventory read(const std::function<uint32_t(uint32_t)>& peek32, uint32_t misc_adv_mgr_ptr = 0, uint32_t save_mgr_ptr = 0);

// Memory write to equip a field item (matches ST ItemManager +0x00).
struct Write {
    uint32_t address = 0;
    uint32_t value = 0;
};
std::array<Write, 1> equip_writes(const Inventory& inv, int item, int& count);
const char* potion_name(int potion_kind);

// The HUD keeps the item's big picture (the orange one while the item is out) of its own, loaded when the game itself
// changes the item: UICounter_Items::func_ov031_0210f7e4 notes the item at +0x190 and sets +0x194, and its next update
// loads the picture. The same two writes, for an item just equipped. `ui_counters` and `items_vtable` are
// st::addresses()'s; nothing to write (count 0) where that HUD is not up (the train, a scene changing: it loads the
// picture itself when it is made).
constexpr uint32_t kUiItems = 0x44;                               // UICounterManager::mpItems
constexpr uint32_t kUiItemPicture = 0x190, kUiItemLoad = 0x194;  // (+0x195 is another flag, kept)
std::array<Write, 2> icon_writes(const std::function<uint32_t(uint32_t)>& peek32, int item, uint32_t ui_counters,
                                 uint32_t items_vtable, int& count);

// ---- tabbed panel layout & input (640 x 360 canvas, matching PH Adventure Menu) ----------------------------------------
enum class Tab : int { Items, Collection, Map, RailMap, Travel, Saves, Count };
const char* tab_name(Tab t);

enum class Action : int { None, Close, Equip, DrinkPotion, TakeFlute, PlaySong, OpenCollection, OpenMap, OpenRailMap, OpenSave, AskQuit, Travel };

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

constexpr int kCanvasW = 640;
constexpr int kCanvasH = 360;

Box tab_box(int tab);
Box slot_box(int slot);         // Items tab: 6 field items (3 + 3) + 2 potion slots
// The Collection tab's list: the Spirit Flute itself (taken out, nothing played: a song stone or a Lokomo wants it so),
// then its 5 songs (0..4 matching st::actions::Flute::start_song), then the game's own Collection (its letters, stamps and
// treasures are looked at there). On the train there is no flute.
constexpr int kFluteRow = 0, kSongRow = 1, kGameRow = kSongRow + kTotalSongs, kCollectionRows = kGameRow + 1;
Box list_box(int row);
inline Box song_box(int song) { return song < 0 || song >= kTotalSongs ? Box{} : list_box(kSongRow + song); }
Box button_box(Tab tab, int i); // Map: 0 open; Rail Map: 0 open; Saves: 0 save, 1 quit
Box back_box();                 // red back arrow, bottom left
int buttons_on(Tab tab);

// Scales the 640 x 360 canvas into a window (integer scale from 2x up; fits smaller windows cleanly).
struct Fit {
    float scale = 1.0f;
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
        float stick_x = 0.0f, stick_y = 0.0f;  // left stick -1..1 (y down)
        bool tap = false;                      // click/tap in canvas coordinates
        int tap_x = 0, tap_y = 0;
        bool back = false;                     // Android back button
    };
    struct Out {
        Action action = Action::None;
        int item = -1;         // Equip: which ST item
        int song = -1;         // PlaySong: 0..4 matching st::actions::Flute::start_song
        int potion_slot = -1;  // DrinkPotion: 0 or 1
        int destination = -1;  // Travel: where (FastTravelDestination::id)
    };

    void open(Tab tab = Tab::Collection);
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    Tab tab() const { return tab_; }
    int cursor() const { return cursor_[size_t(tab_)]; }
    void set_cursor(int c) { cursor_[size_t(tab_)] = c; }
    // The Fast Travel tab's places (fast_travel.hpp), given as the menu opens.
    void set_travel(ntr::travel::View v);
    const ntr::travel::View& travel() const { return travel_; }

    Out step(const In& in, const Inventory& inv);

private:
    bool open_ = false;
    Tab tab_ = Tab::Collection;
    std::array<int, size_t(Tab::Count)> cursor_{};
    int repeat_ = 0;
    int held_dir_ = 0;
    ntr::travel::View travel_;
    void move(int dir);
};

// Holds a song selected from the Showcase panel until the Spirit Flute becomes active,
// firing it exactly once (or cancelling if it never opens within max_wait_frames).
class PendingSong {
public:
    static constexpr int kDefaultWaitFrames = 300;  // ~5 s at 60 fps

    void queue(int song, int max_wait_frames = kDefaultWaitFrames);
    void cancel();
    bool pending() const { return song_ >= 0; }
    int song() const { return song_; }
    // Call once per frame. Returns song index (0..4) when flute_active becomes true, else -1.
    int poll(bool flute_active);

private:
    int song_ = -1;
    int wait_frames_ = 0;
};

}  // namespace st::showcase
