// Unit tests for Spirit Tracks's Adventure Menu Showcase / Collection panel (games/st/frontend/src/st_showcase.hpp).
#include "st_showcase.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "ntr/runtime.hpp"

namespace {

int g_checks = 0;

void check(bool cond, const char* msg, int line) {
    ++g_checks;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, msg);
        std::exit(1);
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

struct FakeRam {
    std::unordered_map<uint32_t, uint32_t> words;

    void wr32(uint32_t addr, uint32_t val) { words[addr & ~3u] = val; }
    void wr16(uint32_t addr, uint16_t val) {
        const uint32_t base = addr & ~3u;
        const uint32_t shift = (addr & 2u) * 8u;
        uint32_t w = rd32(base);
        w = (w & ~(0xFFFFu << shift)) | (uint32_t(val) << shift);
        words[base] = w;
    }
    void wr8(uint32_t addr, uint8_t val) {
        const uint32_t base = addr & ~3u;
        const uint32_t shift = (addr & 3u) * 8u;
        uint32_t w = rd32(base);
        w = (w & ~(0xFFu << shift)) | (uint32_t(val) << shift);
        words[base] = w;
    }
    uint32_t rd32(uint32_t addr) const {
        const auto it = words.find(addr & ~3u);
        return it == words.end() ? 0u : it->second;
    }
};

void test_read_invalid_when_uninitialized() {
    FakeRam ram;
    const auto inv = st::showcase::read([&](uint32_t a) { return ram.rd32(a); }, 0x020B6200u);
    CHECK(!inv.valid);
    CHECK(inv.im == 0);
}

void test_counts() {
    using namespace st::showcase;
    FakeRam ram;
    constexpr uint32_t kPs = 0x02100000u, kIm = 0x02101000u;
    const auto peek = [&](uint32_t a) { return ram.rd32(a); };
    CHECK(!read_counts(peek).any());
    ram.wr32(kPlayerStatePtr, kPs);
    ram.wr32(kPs + kPsItemManager, kIm);
    ram.wr8(kPs + kPsHealthMax, 28);
    ram.wr8(kIm + kImTears, 2);
    ram.wr8(kIm + kImKeys, 1);
    CHECK(!read_counts(peek).any());  // (not on land)
    ram.wr32(kPs + kPsLand, 0x02105000u);
    const Counts c = read_counts(peek);
    CHECK(c.tears == 2 && c.keys == 1 && c.heart_rows == 1);
    ram.wr8(kPs + kPsHealthMax, 4 * 8);  // (a row holds eight hearts)
    CHECK(read_counts(peek).heart_rows == 1);
    ram.wr8(kPs + kPsHealthMax, 4 * 9);
    CHECK(read_counts(peek).heart_rows == 2);
    ram.wr8(kPs + kPsHealthMax, 64);
    CHECK(read_counts(peek).heart_rows == 2);
}

void test_read_valid_gameplay() {
    using namespace st::showcase;
    FakeRam ram;

    constexpr uint32_t kPs = 0x02100000u;
    constexpr uint32_t kIm = 0x02101000u;
    constexpr uint32_t kTr = 0x02102000u;
    constexpr uint32_t kAdv = 0x02103000u;
    constexpr uint32_t kMiscPtr = 0x020B6200u;
    constexpr uint32_t kMisc = 0x02104000u;

    ram.wr32(kPlayerStatePtr, kPs);
    ram.wr8(kPs + kPsHealth, 20);      // 5 full hearts
    ram.wr8(kPs + kPsHealthMax, 28);   // 7 full hearts
    ram.wr32(kPs + kPsItemManager, kIm);
    ram.wr32(kPs + kPsTracks, kTr);
    ram.wr32(kPs + kPsTrain, 0x02105000u);
    ram.wr32(kPs + kPsLand, 0u);

    ram.wr32(kIm + kImEquipped, kBow);
    ram.wr32(kIm + kImFlags0, (1u << kWhirlwind) | (1u << kBoomerang) | (1u << kBow));
    ram.wr32(kIm + kImFlags1, 0x00000005u);
    ram.wr16(kIm + kImRupees, 420);
    ram.wr8(kIm + kImTears, 2);
    ram.wr8(kIm + kImKeys, 3);
    ram.wr8(kIm + kImArrows, 18);
    ram.wr8(kIm + kImBombs, 7);
    ram.wr8(kIm + kImPotion1, 1);
    ram.wr8(kIm + kImPotion2, 2);

    ram.wr32(kTr + kTrackMain, 0b1011u);
    ram.wr32(kTr + kTrackFlags0, 0b0101u);

    ram.wr32(kAdventurePtr, kAdv);
    ram.wr32(kAdv + 0x14u, 0x0000000Fu);

    ram.wr32(kMiscPtr, kMisc);
    for (uint32_t i = 0; i < uint32_t(kMiscList); i++) ram.wr8(kMisc + kMiscLetters + i, i < 3 ? uint8_t(i) : 0xFF);
    for (uint32_t i = 0; i < uint32_t(kMiscList); i++) ram.wr8(kMisc + kMiscStamps + i, 0xFF);
    ram.wr8(kMisc + kMiscStamps + 0, 1), ram.wr8(kMisc + kMiscStamps + 4, 0), ram.wr8(kMisc + kMiscStamps + 19, 19);
    ram.wr32(kMisc + 0x84, 0b1u), ram.wr32(kMisc + 0x88, 0xFFFFFu);  // (letters read, check marks: not counted)
    ram.wr16(kMisc + kMiscSongs, (1u << 0) | (1u << 2) | (1u << 4) | (1u << 7));     // bit 7 outside 5-song mask

    const Inventory inv = read([&](uint32_t a) { return ram.rd32(a); }, kMiscPtr);
    CHECK(inv.valid);
    CHECK(inv.im == kIm);
    CHECK(inv.hearts == 20);
    CHECK(inv.max_hearts == 28);
    CHECK(inv.on_train);
    CHECK(!inv.on_land);
    CHECK(inv.equipped == kBow);
    CHECK(inv.has_item(kWhirlwind));
    CHECK(inv.has_item(kBoomerang));
    CHECK(!inv.has_item(kWhip));
    CHECK(inv.has_item(kBow));
    CHECK(!inv.has_item(kSandWand));
    CHECK(inv.rupees == 420);
    CHECK(inv.tears == 2);
    CHECK(inv.small_keys == 3);
    CHECK(inv.arrows == 18);
    CHECK(inv.bombs == 7);
    CHECK(inv.potions[0] == 1 && inv.potions[1] == 2);
    CHECK(inv.have_tracks && inv.track_bits() == 5);
    CHECK(inv.have_story && inv.story[0] == 0xFu);
    CHECK(inv.have_misc);
    CHECK(inv.letter_count() == 3);
    CHECK(inv.stamp_count() == 3);
    CHECK(inv.song_count() == 3);
    CHECK(inv.has_song(0) && !inv.has_song(1) && inv.has_song(2) && !inv.has_song(3) && inv.has_song(4));
    CHECK(!inv.has_song(5));
    CHECK(!inv.treasures_verified);
    CHECK(inv.heart_containers() == 4);  // (seven hearts, three of them from the start)
    CHECK(inv.force_gem_count() == 0);
    CHECK(!inv.have_rabbits && inv.rabbit_count() == 0);  // (no save manager given)
    CHECK(!inv.train_parts_verified);
}

// What the game writes as Link gets each thing the Collection tab counts: its own count goes up by one, no other does.
struct Game {
    static constexpr uint32_t kPs = 0x02100000u, kIm = 0x02101000u, kAdv = 0x02103000u, kMisc = 0x02104000u;
    static constexpr uint32_t kSave = 0x02106000u, kMiscPtr = 0x020D8690u, kSavePtr = 0x020B6288u;
    FakeRam ram;
    Game() {  // a new game
        using namespace st::showcase;
        ram.wr32(kPlayerStatePtr, kPs), ram.wr32(kPs + kPsItemManager, kIm), ram.wr32(kAdventurePtr, kAdv);
        ram.wr32(kMiscPtr, kMisc), ram.wr32(kSavePtr, kSave);
        ram.wr8(kPs + kPsHealth, 12), ram.wr8(kPs + kPsHealthMax, 12);
        for (uint32_t i = 0; i < 40; i++) ram.wr8(kMisc + kMiscLetters + i, 0xFF);
    }
    void bit(uint32_t words, int n) { ram.wr32(words + uint32_t(n >> 5) * 4, ram.rd32(words + uint32_t(n >> 5) * 4) | 1u << (n & 31)); }
    void heart() {  // (func_ov000_0208a2f8)
        const uint32_t max = (ram.rd32(kPs) >> 8) & 0xFF;
        ram.wr8(kPs + st::showcase::kPsHealthMax, uint8_t(std::min(max + 4, 64u)));
    }
    void rabbit(int n) { bit(kSave + 0xB98, n); }                // (func_ov026_0211f374)
    void flag(int n) { bit(kAdv + 0x14, n); }                    // (func_ov110_02184a20)
    void stamp(int page, int which) { ram.wr8(kMisc + 0x68 + uint32_t(page), uint8_t(which)); }   // (func_ov024_020d6494)
    void letter(int slot, int which) { ram.wr8(kMisc + 0x54 + uint32_t(slot), uint8_t(which)); }  // (func_ov024_020d6404)
    std::array<int, 5> counts() const {
        const auto inv = st::showcase::read([&](uint32_t a) { return ram.rd32(a); }, kMiscPtr, kSavePtr);
        CHECK(inv.valid && inv.have_rabbits && inv.have_misc);
        return {inv.heart_containers(), inv.rabbit_count(), inv.stamp_count(), inv.force_gem_count(), inv.letter_count()};
    }
};

void test_getting_items() {
    using namespace st::showcase;
    using Counts5 = std::array<int, 5>;
    Game g;
    CHECK((g.counts() == Counts5{0, 0, 0, 0, 0}));
    // One of each, in turn.
    g.heart();
    CHECK((g.counts() == Counts5{1, 0, 0, 0, 0}));
    g.rabbit(17);
    CHECK((g.counts() == Counts5{1, 1, 0, 0, 0}));
    g.stamp(6, 0);  // (stamp 0, the Tower of Spirits', on any page)
    CHECK((g.counts() == Counts5{1, 1, 1, 0, 0}));
    g.flag(0x68);
    CHECK((g.counts() == Counts5{1, 1, 1, 1, 0}));
    g.letter(0, 0);
    CHECK((g.counts() == Counts5{1, 1, 1, 1, 1}));
    // The same one again counts once.
    g.rabbit(17), g.flag(0x68), g.stamp(6, 0);
    CHECK((g.counts() == Counts5{1, 1, 1, 1, 1}));
    // Flags beside the gems', the story's gem among them, and rabbit bits past the last do not count.
    for (const int f : {0x67, 0x7C, 0xA6}) g.flag(f);
    g.rabbit(50), g.rabbit(63);
    CHECK((g.counts() == Counts5{1, 1, 1, 1, 1}));
    // Damage takes no container away.
    g.ram.wr8(Game::kPs + kPsHealth, 1);
    CHECK(g.counts()[0] == 1);
    // All of them, one by one, up to each total and no further.
    Game all;
    for (int i = 0; i < kTotalHeartContainers; i++) all.heart(), CHECK(all.counts()[0] == i + 1);
    all.heart();
    for (int i = 0; i < kTotalRabbits; i++) all.rabbit(i), CHECK(all.counts()[1] == i + 1);
    for (int i = 0; i < kTotalStamps; i++) all.stamp(i, kTotalStamps - 1 - i), CHECK(all.counts()[2] == i + 1);
    for (int i = 0; i < kTotalForceGems; i++) all.flag(0x68 + i), CHECK(all.counts()[3] == i + 1);
    CHECK((all.counts() == Counts5{kTotalHeartContainers, kTotalRabbits, kTotalStamps, kTotalForceGems, 0}));
}

void test_equip_writes() {
    using namespace st::showcase;
    Inventory inv;
    inv.valid = true;
    inv.im = 0x02101000u;
    inv.equipped = kBow;
    inv.item_flags[0] = (1u << kWhirlwind) | (1u << kBow);

    int count = 0;
    auto w = equip_writes(inv, kBoomerang, count);  // not owned
    CHECK(count == 0);

    w = equip_writes(inv, kBow, count);  // already equipped
    CHECK(count == 0);

    w = equip_writes(inv, kWhirlwind, count);  // owned, different
    CHECK(count == 1);
    CHECK(w[0].address == inv.im + kImEquipped);
    CHECK(w[0].value == uint32_t(kWhirlwind));

    inv.valid = false;
    w = equip_writes(inv, kWhirlwind, count);
    CHECK(count == 0);
}

// The HUD's picture of the item just equipped: noted and asked for, only where that HUD is up.
void test_icon_writes() {
    using namespace st::showcase;
    constexpr uint32_t kCountersPtr = 0x020D8678, kVtable = 0x021162FC, kCounters = 0x02200000, kItems = 0x02210000;
    std::unordered_map<uint32_t, uint32_t> mem = {
        {kCountersPtr, kCounters}, {kCounters + kUiItems, kItems}, {kItems, kVtable}, {kItems + kUiItemLoad, 0xAABB0100u}};
    const auto peek = [&](uint32_t a) { return mem.count(a) ? mem[a] : 0u; };
    int n = -1;
    auto w = icon_writes(peek, kWhip, kCountersPtr, kVtable, n);
    CHECK(n == 2);
    CHECK(w[0].address == kItems + 0x190 && w[0].value == uint32_t(kWhip));
    CHECK(w[1].address == kItems + 0x194 && w[1].value == 0xAABB0101u);  // (the bytes beside the flag as they were)

    icon_writes(peek, -1, kCountersPtr, kVtable, n);  // no item
    CHECK(n == 0);
    mem[kItems] = 0x02116000;  // something else there now
    icon_writes(peek, kWhip, kCountersPtr, kVtable, n);
    CHECK(n == 0);
    mem[kCounters + kUiItems] = 0;  // the train's HUD has none
    icon_writes(peek, kWhip, kCountersPtr, kVtable, n);
    CHECK(n == 0);
    mem[kCountersPtr] = 0;  // no HUD
    icon_writes(peek, kWhip, kCountersPtr, kVtable, n);
    CHECK(n == 0);
}

void test_layout_and_fit() {
    using namespace st::showcase;
    const Fit f1280 = fit(1280, 720);
    CHECK(f1280.scale == 2.0f && f1280.x == 0 && f1280.y == 0);
    CHECK(f1280.to_canvas_x(200) == 100 && f1280.to_canvas_y(100) == 50);

    const Fit f1920 = fit(1920, 1080);
    CHECK(f1920.scale == 3.0f && f1920.x == 0 && f1920.y == 0);

    const Fit fsmall = fit(640, 360);
    CHECK(fsmall.scale == 1.0f && fsmall.x == 0 && fsmall.y == 0);

    for (int t = 0; t < int(Tab::Count); t++) {
        const Box b = tab_box(t);
        CHECK(b.w > 0 && b.h > 0 && b.x >= 0 && b.x + b.w <= kCanvasW);
    }
    for (int s = 0; s < kSlots; s++) {
        const Box b = slot_box(s);
        CHECK(b.w == 40 && b.h == 40);
        CHECK(b.contains(b.x + 20, b.y + 20));
    }
    for (int i = 0; i < kCollectionRows; i++) {
        const Box b = list_box(i);
        CHECK(b.w > 0 && b.h > 0 && b.x >= 0 && b.x + b.w <= kCanvasW);
        CHECK(b.contains(b.x + 10, b.y + 10));
        CHECK(i == 0 || list_box(i - 1).y + list_box(i - 1).h < b.y);  // (no row over another)
    }
    CHECK(song_box(0).y == list_box(kSongRow).y && song_box(-1).w == 0 && song_box(kTotalSongs).w == 0);
}

void test_menu_navigation_and_actions() {
    using namespace st::showcase;
    Inventory inv;
    inv.valid = true;
    inv.im = 0x02101000u;
    inv.equipped = kWhirlwind;
    inv.item_flags[0] = (1u << kWhirlwind) | (1u << kBow);

    Menu m;
    m.open(Tab::Collection);
    CHECK(m.is_open() && m.tab() == Tab::Collection);

    // L switches Collection -> Items.
    Menu::In in;
    in.pressed = ntr::KeyL;
    auto out = m.step(in, inv);
    CHECK(out.action == Action::None && m.tab() == Tab::Items);

    // Move Down from slot 0 (Whirlwind) -> slot 3 (Bow), then A equips Bow.
    in.pressed = ntr::KeyDown;
    m.step(in, inv);
    CHECK(m.cursor() == 3);
    in.pressed = ntr::KeyA;
    out = m.step(in, inv);
    CHECK(out.action == Action::Equip && out.item == kBow);

    // Tap Rail Map tab, verify A opens Rail Map (the Menu bar's button, on land and on the train).
    in = {};
    in.tap = true;
    const Box rail_tab = tab_box(int(Tab::RailMap));
    in.tap_x = rail_tab.x + 10;
    in.tap_y = rail_tab.y + 10;
    m.step(in, inv);
    CHECK(m.tab() == Tab::RailMap);

    in = {};
    in.pressed = ntr::KeyA;
    out = m.step(in, inv);
    CHECK(out.action == Action::OpenRailMap);

    // The Save tab: Save, and Quit under it (Down and A, or a tap); opened again, back on Save.
    m.open(Tab::Saves);
    CHECK(m.step(in, inv).action == Action::OpenSave);
    Menu::In move;
    move.pressed = ntr::KeyDown;
    m.step(move, inv);
    CHECK(m.cursor() == 1 && m.step(in, inv).action == Action::AskQuit);
    // No way round: Down again and again stays on Quit, Up on Save; and so with the stick held.
    for (int i = 0; i < 3; i++) {
        m.step(move, inv);
        CHECK(m.cursor() == 1);
    }
    move.pressed = ntr::KeyUp;
    for (int i = 0; i < 3; i++) {
        m.step(move, inv);
        CHECK(m.cursor() == 0);
    }
    move = {};
    move.stick_y = 1.0f;
    for (int i = 0; i < 90; i++) {
        m.step(move, inv);
        CHECK(m.cursor() == 1);
    }
    m.open(Tab::Saves);
    CHECK(m.cursor() == 0);
    in = {};
    in.tap = true;
    in.tap_x = button_box(Tab::Saves, 1).x + 5;
    in.tap_y = button_box(Tab::Saves, 1).y + 5;
    CHECK(m.step(in, inv).action == Action::AskQuit);

    // Tap back arrow closes menu.
    in = {};
    in.tap = true;
    const Box back = back_box();
    in.tap_x = back.x + 5;
    in.tap_y = back.y + 5;
    out = m.step(in, inv);
    CHECK(out.action == Action::Close);

    // B or Android back closes menu.
    in = {};
    in.back = true;
    out = m.step(in, inv);
    CHECK(out.action == Action::Close);
}

void test_collection_song_selection() {
    using namespace st::showcase;
    Inventory inv;
    inv.valid = true;
    inv.have_misc = true;
    inv.songs = (1u << 0) | (1u << 2);  // Awakening, Birds learned

    Menu m;
    m.open(Tab::Collection);
    CHECK(m.cursor() == kFluteRow);

    // Down from the flute: pressing A on learned song 0 plays Awakening.
    Menu::In in;
    in.pressed = ntr::KeyDown;
    m.step(in, inv);
    CHECK(m.cursor() == kSongRow);
    in.pressed = ntr::KeyA;
    auto out = m.step(in, inv);
    CHECK(out.action == Action::PlaySong && out.song == 0);

    // Down moves to song 1 (Healing, unlearned): A does nothing.
    in.pressed = ntr::KeyDown;
    m.step(in, inv);
    CHECK(m.cursor() == kSongRow + 1);
    in.pressed = ntr::KeyA;
    out = m.step(in, inv);
    CHECK(out.action == Action::None && out.song == -1);

    // Up four times goes round: Awakening, the flute, the game's own Collection, Discovery.
    in.pressed = ntr::KeyUp;
    m.step(in, inv);
    m.step(in, inv);
    CHECK(m.cursor() == kFluteRow);
    m.step(in, inv);
    CHECK(m.cursor() == kGameRow);
    in.pressed = ntr::KeyA;
    CHECK(m.step(in, inv).action == Action::OpenCollection);
    in.pressed = ntr::KeyUp;
    m.step(in, inv);
    CHECK(m.cursor() == kSongRow + 4);

    // Tap once selects song 2 (Birds), tap again plays it.
    in = {};
    in.tap = true;
    const Box birds = song_box(2);
    in.tap_x = birds.x + 10;
    in.tap_y = birds.y + 10;
    out = m.step(in, inv);
    CHECK(m.cursor() == kSongRow + 2 && out.action == Action::None);
    out = m.step(in, inv);
    CHECK(out.action == Action::PlaySong && out.song == 2);
}

// The Spirit Flute taken out with nothing played: from the moment Link has it, with no song learned (a song stone).
void test_flute_row() {
    using namespace st::showcase;
    Inventory inv;
    inv.valid = true, inv.have_misc = true;
    Menu m;
    m.open(Tab::Collection);
    Menu::In a, tap;
    a.pressed = ntr::KeyA;
    tap.tap = true, tap.tap_x = list_box(kFluteRow).x + 10, tap.tap_y = list_box(kFluteRow).y + 10;
    CHECK(!inv.has_flute() && m.step(a, inv).action == Action::None);  // (not his yet)

    inv.item_flags[0] = 0x008B0000u;  // (a save with the sword, the shield and the flute, no item and no song)
    CHECK(inv.has_flute() && inv.song_count() == 0);
    const auto out = m.step(a, inv);
    CHECK(out.action == Action::TakeFlute && out.song == -1);
    m.set_cursor(kSongRow);
    CHECK(m.step(a, inv).action == Action::None);
    CHECK(m.step(tap, inv).action == Action::None && m.cursor() == kFluteRow);  // (the first tap chooses it)
    CHECK(m.step(tap, inv).action == Action::TakeFlute);

    // The train's bar has no flute: neither it nor a song there.
    inv.songs = 1, inv.on_train = true;
    CHECK(m.step(a, inv).action == Action::None);
    m.set_cursor(kSongRow);
    CHECK(m.step(a, inv).action == Action::None);
    m.set_cursor(kGameRow);
    CHECK(m.step(a, inv).action == Action::OpenCollection);  // (its bar has that one)
    m.set_cursor(kSongRow);
    inv.on_train = false;
    CHECK(m.step(a, inv).action == Action::PlaySong);
    inv.item_flags[0] = 0;
    CHECK(inv.has_flute());  // (a song learned: on it)
}

void test_pending_song_queue() {
    using namespace st::showcase;
    PendingSong p;
    CHECK(!p.pending());

    // Queue song 3 (Light) with short timeout; holds while flute is inactive.
    p.queue(3, 3);
    CHECK(p.pending() && p.song() == 3);
    CHECK(p.poll(false) == -1 && p.pending());
    CHECK(p.poll(true) == 3 && !p.pending());
    CHECK(p.poll(true) == -1);

    // Timeout drops the song if the flute never opens.
    p.queue(1, 2);
    CHECK(p.poll(false) == -1 && p.pending());
    CHECK(p.poll(false) == -1 && !p.pending());

    // Invalid song index cancels immediately.
    p.queue(4, 10);
    p.queue(kTotalSongs, 10);
    CHECK(!p.pending());
}

void test_potion_drinking() {
    using namespace st::showcase;
    Inventory inv;
    inv.valid = true;
    inv.im = 0x02100100u;
    inv.hearts = 8;
    inv.max_hearts = 24;
    inv.potions = {1, 0};  // slot 0: Red Potion, slot 1: empty

    Menu m;
    m.open(Tab::Items);
    m.set_cursor(kItemCount);
    Menu::In in;
    in.pressed = ntr::KeyA;
    auto out = m.step(in, inv);
    CHECK(out.action == Action::DrinkPotion && out.potion_slot == 0);
    m.set_cursor(kItemCount + 1);
    out = m.step(in, inv);
    CHECK(out.action == Action::None);

    // (the train's bar has no potions)
    m.set_cursor(kItemCount);
    inv.on_train = true;
    out = m.step(in, inv);
    CHECK(out.action == Action::None);
}

}  // namespace

int main() {
    test_read_invalid_when_uninitialized();
    test_counts();
    test_read_valid_gameplay();
    test_getting_items();
    test_equip_writes();
    test_icon_writes();
    test_layout_and_fit();
    test_menu_navigation_and_actions();
    test_collection_song_selection();
    test_flute_row();
    test_pending_song_queue();
    test_potion_drinking();
    std::printf("test_st_showcase: %d checks passed\n", g_checks);
    return 0;
}
