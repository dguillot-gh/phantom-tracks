// The adventure menu (frontend/src/ph_adventure.hpp, ph_adventure_art.hpp): what it reads from a made-up game's
// memory, the writes that put an item in hand, the tabs, the cursor, the taps and what each asks of the game; the
// game's own font and backgrounds read from made-up files (rom_art.hpp). With PH_TEST_ROM set to a USA ROM, also every
// piece of the menu from it.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <vector>

#include "ntr/runtime.hpp"
#include "ph_adventure.hpp"
#include "ph_adventure_art.hpp"
#include "ph_menus.hpp"
#include "ph_sea_chart.hpp"
#include "rom_art.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph::adventure;

namespace {

// A game's memory: words by address (0 elsewhere).
struct Memory {
    std::map<uint32_t, uint32_t> words;
    uint32_t peek(uint32_t a) const {
        const auto it = words.find(a & ~3u);
        return it == words.end() ? 0 : it->second;
    }
    void put8(uint32_t a, uint8_t v) {
        uint32_t& w = words[a & ~3u];
        const int sh = int(a & 3u) * 8;
        w = (w & ~(0xFFu << sh)) | uint32_t(v) << sh;
    }
    void put16(uint32_t a, uint16_t v) { put8(a, uint8_t(v)), put8(a + 1, uint8_t(v >> 8)); }
    void flag(uint32_t im, int id) { words[im + kImFlags + uint32_t(id >> 5) * 4] |= 1u << (id & 31); }
};

constexpr uint32_t kIm = 0x02100000, kPm = 0x02110000, kAf = 0x02120000, kAmmo = 0x02130000;

Memory adventure() {
    Memory m;
    m.words[kGameModeId] = 2;
    m.words[kItemManagerPtr] = kIm, m.words[kPlayerManagerPtr] = kPm, m.words[kAdventureFlagsPtr] = kAf;
    m.words[kIm + kImEquipped] = uint32_t(kBoomerang);
    m.words[kIm + kImPrevEquipped] = uint32_t(-1);
    m.words[kIm + kImSand] = 60 * 60 * 10;  // ten minutes
    m.put16(kIm + kImRupees, 345);
    m.put16(kIm + kImEquipTimer, 0);
    m.put8(kIm + kImGems + 1, 7);  // power gems
    m.put8(kIm + kImTreasure + 2, 3);
    m.put8(kIm + kImShipParts + 9 * 1 + 0, 1), m.put8(kIm + kImShipParts + 9 * 1 + 4, 1);  // two kinds of prow
    m.words[kIm + kImAmmoPtr] = kAmmo;
    m.put16(kAmmo + 2 * kBombs, 12), m.put16(kAmmo + 2 * kBow, 25);
    m.put16(kIm + kImQuiver, 1), m.put16(kIm + kImBombBag, 1);
    m.put8(kIm + kImPotions, 1), m.put8(kIm + kImPotions + 1, 3);
    for (int id : {int(kSword), int(kShield), int(kBoomerang), int(kBombs), int(kBow), int(kHourglass),
                   int(kSpiritPower), int(kChartSW), int(kCycloneSlate), int(kTreasureMap0), int(kTreasureMap0 + 5)})
        m.flag(kIm, id);
    m.put16(kPm + 0, 6 * 4), m.put16(kPm + 2, 5 * 4 + 2);
    m.words[kAf + (kFrogFlag0 + 2) / 32 * 4] |= 1u << ((kFrogFlag0 + 2) & 31);  // Bannan's frog
    return m;
}

Inventory read_of(const Memory& m) {
    return read([&](uint32_t a) { return m.peek(a); });
}

Menu::In press(uint32_t keys) {
    Menu::In in;
    in.pressed = keys;
    return in;
}

Menu::In tap(const Box& b) {
    Menu::In in;
    in.tap = true, in.tap_x = b.x + b.w / 2, in.tap_y = b.y + b.h / 2;
    return in;
}

void test_read() {
    const Memory m = adventure();
    const Inventory inv = read_of(m);
    CHECK(inv.valid);
    CHECK(inv.im == kIm);
    CHECK(inv.equipped == kBoomerang);
    CHECK(inv.rupees == 345);
    CHECK(inv.sand_frames == 36000);
    CHECK(inv.gems[0] == 0 && inv.gems[1] == 7 && inv.gems[2] == 0);
    CHECK(inv.treasure[2] == 3 && inv.treasure[0] == 0);
    CHECK(inv.ship_parts[1] == 2 && inv.ship_parts[0] == 0);
    CHECK(inv.ammo[size_t(kBombs)] == 12 && inv.ammo[size_t(kBow)] == 25);
    CHECK(inv.max_ammo(kBow) == 30 && inv.max_ammo(kBombs) == 20 && inv.max_ammo(kBombchus) == 10);
    CHECK(inv.max_ammo(kHook) == 0);
    CHECK(inv.potions[0] == 1 && inv.potions[1] == 3);
    CHECK(inv.has(kBow) && inv.has(kCycloneSlate) && !inv.has(kHammer) && !inv.has(kPhantomSword));
    CHECK(inv.treasure_maps() == 2);
    {  // a finished file: every bit of the word is set, 31 of them maps
        Inventory all;
        all.flags[3] = 0xFFFFFFFFu;
        CHECK(all.treasure_maps() == 31);
    }
    CHECK(inv.hearts == 22 && inv.max_hearts == 24);
    CHECK(inv.adventure_flag(kFrogFlag0 + 2) && !inv.adventure_flag(kFrogFlag0));

    // Not the adventure (the title, a file being chosen), or its pointers not set up: nothing.
    Memory title = m;
    title.words[kGameModeId] = 1;
    CHECK(!read_of(title).valid);
    title.words[0x027E0614] = 2;
    CHECK(read([&](uint32_t a) { return title.peek(a); }, ph::game_memory::kKorea.game_mode).valid);
    CHECK(!read_of(title).valid);
    Memory empty = m;
    empty.words[kItemManagerPtr] = 0;
    CHECK(!read_of(empty).valid);
    Memory loading = m;
    loading.put16(kPm + 0, 0);  // (no hearts yet: the file is still loading)
    CHECK(!read_of(loading).valid);
}

void test_equip() {
    Memory m = adventure();
    Inventory inv = read_of(m);
    int n = -1;
    // The bow: the boomerang kept as the one before, the bow in hand, its model loaded in two frames (the rupees beside
    // the timer as they are).
    auto w = equip_writes(inv, kBow, n);
    CHECK(n == 3);
    CHECK(w[0].address == kIm + kImPrevEquipped && w[0].value == uint32_t(kBoomerang));
    CHECK(w[1].address == kIm + kImEquipped && w[1].value == uint32_t(kBow));
    CHECK(w[2].address == kIm + kImEquipTimer && w[2].value == (345u << 16 | 2u));
    for (int i = 0; i < n; i++) m.words[w[size_t(i)].address] = w[size_t(i)].value;
    inv = read_of(m);
    CHECK(inv.equipped == kBow && inv.rupees == 345);
    // Not his, already in hand, not an item for the hand, or no game: nothing.
    equip_writes(inv, kHammer, n);
    CHECK(n == 0);
    equip_writes(inv, kBow, n);
    CHECK(n == 0);
    equip_writes(inv, kSword, n);
    CHECK(n == 0);
    equip_writes(Inventory{}, kBow, n);
    CHECK(n == 0);
}

void test_tabs_and_cursor() {
    const Inventory inv = read_of(adventure());
    Menu menu;
    CHECK(!menu.is_open());
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::None);  // (closed: nothing)
    menu.open(Tab::Items);
    CHECK(menu.is_open() && menu.tab() == Tab::Items && menu.cursor() == 0);
    // L and R go round the tabs.
    menu.step(press(ntr::KeyL), inv, false);
    CHECK(menu.tab() == Tab::Saves);
    menu.step(press(ntr::KeyR), inv, false);
    menu.step(press(ntr::KeyR), inv, false);
    CHECK(menu.tab() == Tab::Collection);
    menu.step(press(ntr::KeyL), inv, false);
    CHECK(menu.tab() == Tab::Items);
    // The D-pad in the item grid: rows of 4, 3 and the 2 potions, round at the ends.
    menu.step(press(ntr::KeyLeft), inv, false);
    CHECK(menu.cursor() == 3);
    menu.step(press(ntr::KeyRight), inv, false);
    CHECK(menu.cursor() == 0);
    menu.step(press(ntr::KeyDown), inv, false);
    CHECK(menu.cursor() == 4);
    menu.step(press(ntr::KeyDown), inv, false);
    CHECK(menu.cursor() == 7);
    menu.step(press(ntr::KeyRight), inv, false);
    CHECK(menu.cursor() == 8);
    menu.step(press(ntr::KeyDown), inv, false);
    CHECK(menu.cursor() == 1);  // (from the second potion, up top in its column)
    menu.step(press(ntr::KeyUp), inv, false);
    CHECK(menu.cursor() == 8);
    // The stick: once, then repeated while held.
    menu.set_cursor(0);
    Menu::In right;
    right.stick_x = 1.0f;
    menu.step(right, inv, false);
    CHECK(menu.cursor() == 1);
    for (int i = 0; i < 10; i++) menu.step(right, inv, false);
    CHECK(menu.cursor() == 1);  // (not yet)
    for (int i = 0; i < 8; i++) menu.step(right, inv, false);
    CHECK(menu.cursor() == 2);
    menu.step(Menu::In{}, inv, false);
    // A stick that is also read as the D-pad moves once, not twice.
    menu.set_cursor(0);
    Menu::In both = press(ntr::KeyRight);
    both.stick_x = 1.0f;
    menu.step(both, inv, false);
    both.pressed = 0;
    menu.step(both, inv, false);
    CHECK(menu.cursor() == 1);
    // Each tab keeps its own cursor.
    menu.step(press(ntr::KeyR), inv, false);
    menu.step(press(ntr::KeyR), inv, false);
    menu.step(press(ntr::KeyR), inv, false);
    CHECK(menu.tab() == Tab::SeaChart && menu.cursor() == 0);
    menu.step(press(ntr::KeyRight), inv, false);
    CHECK(menu.cursor() == 1);
    menu.step(press(ntr::KeyL), inv, false);
    menu.step(press(ntr::KeyL), inv, false);
    menu.step(press(ntr::KeyL), inv, false);
    CHECK(menu.tab() == Tab::Items && menu.cursor() == 1);
}

void test_actions() {
    const Inventory inv = read_of(adventure());
    Menu menu;
    menu.open(Tab::Items);
    // A on an item that is his: in hand; on one not found: nothing; on a filled potion: DrinkPotion.
    menu.set_cursor(0);  // bow
    Menu::Out o = menu.step(press(ntr::KeyA), inv, false);
    CHECK(o.action == Action::Equip && o.item == kBow);
    menu.set_cursor(5);  // hammer
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::None);
    menu.set_cursor(7);  // filled potion
    o = menu.step(press(ntr::KeyA), inv, false);
    CHECK(o.action == Action::DrinkPotion && o.potion_slot == 0);
    // B, Start, Select and the phone's Back close it.
    for (uint32_t k : {uint32_t(ntr::KeyB), uint32_t(ntr::KeyStart), uint32_t(ntr::KeySelect)})
        CHECK(menu.step(press(k), inv, false).action == Action::Close);
    Menu::In back;
    back.back = true;
    CHECK(menu.step(back, inv, false).action == Action::Close);
    // The game's screens: the map, the chart; the Slate only at sea and only once he has it; the save.
    menu.open(Tab::Map);
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::OpenMap);
    menu.open(Tab::SeaChart);
    menu.set_cursor(0);
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::OpenChart);
    menu.set_cursor(1);
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::None);       // (on land)
    CHECK(menu.step(press(ntr::KeyA), inv, true).action == Action::OpenSlate);   // (at sea)
    Inventory no_slate = inv;
    no_slate.flags[size_t(kCycloneSlate >> 5)] &= ~(1u << (kCycloneSlate & 31));
    CHECK(menu.step(press(ntr::KeyA), no_slate, true).action == Action::None);
    menu.open(Tab::Saves);
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::OpenSave);
    // Quit is under Save: Down and A, or a tap; opened again, the menu is back on Save.
    menu.step(press(ntr::KeyDown), inv, false);
    CHECK(menu.cursor() == 1 && menu.step(press(ntr::KeyA), inv, false).action == Action::AskQuit);
    menu.step(press(ntr::KeyUp), inv, false);
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::OpenSave);
    // No way round: Down again and again stays on Quit, Up on Save.
    for (int i = 0; i < 3; i++) {
        menu.step(press(ntr::KeyDown), inv, false);
        CHECK(menu.cursor() == 1);
    }
    for (int i = 0; i < 3; i++) {
        menu.step(press(ntr::KeyUp), inv, false);
        CHECK(menu.cursor() == 0);
    }
    // The stick held down: Quit, and it stays there.
    Menu::In held;
    held.stick_y = 1.0f;
    for (int i = 0; i < 90; i++) {
        menu.step(held, inv, false);
        CHECK(menu.cursor() == 1);
    }
    CHECK(menu.step(tap(button_box(Tab::Saves, 1)), inv, false).action == Action::AskQuit);
    menu.open(Tab::Saves);
    CHECK(menu.cursor() == 0);
    menu.open(Tab::Collection);
    CHECK(menu.step(press(ntr::KeyA), inv, false).action == Action::OpenCollection);  // (the game's own: the spirits)
    CHECK(menu.step(tap(button_box(Tab::Collection, 0)), inv, false).action == Action::OpenCollection);
}

// Salvage and Fish, on the game's bar at sea: there once the ship has the arm and Link the rod, and only there.
void test_sea_buttons() {
    Inventory inv = read_of(adventure());
    const auto own = [&](int item, bool on) {
        uint32_t& w = inv.flags[size_t(item >> 5)];
        w = on ? w | 1u << (item & 31) : w & ~(1u << (item & 31));
    };
    own(kSalvageArm, false), own(kFishingRod, false);
    Menu menu;
    menu.open(Tab::SeaChart);
    menu.set_cursor(0);
    // Neither: the cursor cannot get there, a tap does nothing.
    menu.step(press(ntr::KeyUp), inv, true);
    CHECK(menu.cursor() == 0);
    CHECK(menu.step(tap(button_box(Tab::SeaChart, 2)), inv, true).action == Action::None && menu.cursor() == 0);
    // The rod alone: up from either button is Fish, and nothing beside it.
    own(kFishingRod, true);
    menu.step(press(ntr::KeyUp), inv, true);
    CHECK(menu.cursor() == 3);
    menu.step(press(ntr::KeyLeft), inv, true);
    CHECK(menu.cursor() == 3);
    CHECK(menu.step(press(ntr::KeyA), inv, true).action == Action::Fish);
    // Both.
    own(kSalvageArm, true);
    menu.step(press(ntr::KeyLeft), inv, true);
    CHECK(menu.cursor() == 2 && menu.step(press(ntr::KeyA), inv, true).action == Action::Salvage);
    menu.step(press(ntr::KeyDown), inv, true);
    CHECK(menu.cursor() == 0);
    menu.step(press(ntr::KeyUp), inv, true);
    CHECK(menu.cursor() == 2);
    CHECK(menu.step(tap(button_box(Tab::SeaChart, 2)), inv, true).action == Action::Salvage);
    CHECK(menu.step(tap(button_box(Tab::SeaChart, 3)), inv, true).action == Action::Fish);
    // On land: not there, and the cursor left on one is back on the chart.
    CHECK(menu.cursor() == 3 && menu.step(press(ntr::KeyA), inv, false).action == Action::OpenChart);
    CHECK(menu.step(tap(button_box(Tab::SeaChart, 3)), inv, false).action == Action::None);
    // Each is tapped inside the game's own button for it.
    const auto on = [](const ntr::MenuPanel& bar, int button, Action a, bool at_sea) {
        const BarSpot s = bar_spot(a, at_sea);
        const ntr::ChoiceBox& b = bar.buttons[size_t(button)].box;
        return float(s.x) > b.x0 && float(s.x) < b.x1 && float(s.y) > b.y0 && float(s.y) < b.y1;
    };
    const ntr::MenuPanel land = ph::menus::land_menu(), boat = ph::menus::boat_menu();
    CHECK(on(land, 2, Action::OpenCollection, false) && on(land, 3, Action::OpenChart, false) && on(land, 4, Action::OpenMap, false));
    CHECK(on(boat, 2, Action::OpenCollection, true) && on(boat, 3, Action::OpenChart, true) && on(boat, 3, Action::OpenMap, true));
    CHECK(on(boat, 4, Action::OpenSlate, true) && on(boat, 5, Action::Salvage, true) && on(boat, 6, Action::Fish, true));
    CHECK(bar_spot(Action::Close, true).x < 0 && bar_spot(Action::OpenSave, false).x < 0);
}

void test_taps() {
    const Inventory inv = read_of(adventure());
    Menu menu;
    menu.open(Tab::Items);
    // A tab's pill.
    menu.step(tap(tab_box(int(Tab::Collection))), inv, false);
    CHECK(menu.tab() == Tab::Collection);
    menu.step(tap(tab_box(int(Tab::Items))), inv, false);
    // A slot: chosen; again: in hand.
    menu.set_cursor(0);
    CHECK(menu.step(tap(slot_box(2)), inv, false).action == Action::None && menu.cursor() == 2);
    const Menu::Out o = menu.step(tap(slot_box(2)), inv, false);
    CHECK(o.action == Action::Equip && o.item == kBombs);
    // A tab's button.
    menu.open(Tab::Saves);
    CHECK(menu.step(tap(button_box(Tab::Saves, 0)), inv, false).action == Action::OpenSave);
    menu.open(Tab::SeaChart);
    CHECK(menu.step(tap(button_box(Tab::SeaChart, 1)), inv, true).action == Action::OpenSlate);
    // The red back arrow.
    CHECK(menu.step(tap(back_box()), inv, false).action == Action::Close);
    // Nothing there.
    Menu::In nowhere;
    nowhere.tap = true, nowhere.tap_x = 630, nowhere.tap_y = 200;
    CHECK(menu.step(nowhere, inv, false).action == Action::None);
}

void test_layout() {
    // The canvas a whole number of times its size, in the middle; never smaller than 1x.
    Fit f = fit(1920, 1080);
    CHECK(f.scale == 3 && f.x == 0 && f.y == 0);
    f = fit(2400, 1080);
    CHECK(f.scale == 3 && f.x == 240 && f.y == 0);
    f = fit(1280, 800);
    CHECK(f.scale == 2 && f.x == 0 && f.y == 40);
    f = fit(1024, 768);  // (below 2x: as large as fits)
    CHECK(f.scale == 1.6f && f.x == 0 && f.y == 96);
    CHECK(f.to_canvas_x(512) == 320 && f.to_canvas_y(96 + 288) == 180);
    f = fit(500, 300);
    CHECK(f.scale < 1.0f && f.x >= 0);
    // Every box on the canvas, none of the tabs or slots over another.
    for (int t = 0; t < int(Tab::Count); t++) {
        const Box b = tab_box(t);
        CHECK(b.x >= 0 && b.x + b.w <= kCanvasW && b.y >= 0);
        if (t) CHECK(tab_box(t - 1).x + tab_box(t - 1).w <= b.x);
    }
    for (int a = 0; a < kSlots; a++)
        for (int b = a + 1; b < kSlots; b++) {
            const Box p = slot_box(a), q = slot_box(b);
            CHECK(p.x + p.w <= q.x || q.x + q.w <= p.x || p.y + p.h <= q.y || q.y + q.h <= p.y);
        }
    CHECK(buttons_on(Tab::Items) == 0 && buttons_on(Tab::SeaChart) == 4 && buttons_on(Tab::Collection) == 1);
    for (int a = 0; a < 4; a++)
        for (int b = a + 1; b < 4; b++) {
            const Box p = button_box(Tab::SeaChart, a), q = button_box(Tab::SeaChart, b);
            CHECK(p.x + p.w <= q.x || q.x + q.w <= p.x || p.y + p.h <= q.y || q.y + q.h <= p.y);
        }
}

// ---- rom_art: a made-up font and background ------------------------------------------------------------------------
void put16(std::vector<uint8_t>& d, size_t at, uint16_t v) { d[at] = uint8_t(v), d[at + 1] = uint8_t(v >> 8); }
void put32(std::vector<uint8_t>& d, size_t at, uint32_t v) {
    for (int i = 0; i < 4; i++) d[at + size_t(i)] = uint8_t(v >> (i * 8));
}

void test_font() {
    // NFTR: header 16, FINF 0x1C, CGLP (2 letters 4x2, 2 bpp), CWDH, CMAP (kind 0: 'A'-'B').
    std::vector<uint8_t> d(0x100, 0);
    std::copy_n("RTFN", 4, d.begin());
    put16(d, 12, 16);
    const size_t finf = 16, cglp = finf + 0x1C, cwdh = cglp + 16 + 4, cmap = cwdh + 16 + 8;
    std::copy_n("FNIF", 4, d.begin() + finf);
    put32(d, finf + 4, 0x1C);
    d[finf + 9] = 2;
    put32(d, finf + 0x10, uint32_t(cglp + 8)), put32(d, finf + 0x14, uint32_t(cwdh + 8)), put32(d, finf + 0x18, uint32_t(cmap + 8));
    std::copy_n("PLGC", 4, d.begin() + cglp);
    put32(d, cglp + 4, 16 + 4);
    d[cglp + 8] = 4, d[cglp + 9] = 2, put16(d, cglp + 10, 2), d[cglp + 14] = 2;
    d[cglp + 16] = 0b11011000, d[cglp + 17] = 0;  // letter 0: row 0 = 3,1,2,0
    d[cglp + 18] = 0, d[cglp + 19] = 0b00000011;  // letter 1: last pixel 3
    std::copy_n("HDWC", 4, d.begin() + cwdh);
    put32(d, cwdh + 4, 16 + 8);
    put16(d, cwdh + 8, 0), put16(d, cwdh + 10, 1);
    d[cwdh + 16] = 0, d[cwdh + 17] = 3, d[cwdh + 18] = 4;
    d[cwdh + 19] = 1, d[cwdh + 20] = 2, d[cwdh + 21] = 3;
    std::copy_n("PAMC", 4, d.begin() + cmap);
    put32(d, cmap + 4, 24);
    put16(d, cmap + 8, 'A'), put16(d, cmap + 10, 'B'), put32(d, cmap + 12, 0), put16(d, cmap + 20, 0);
    const ntr::rom_art::RomFont f = ntr::rom_art::font(d);
    CHECK(f.ok() && f.cell_w == 4 && f.cell_h == 2 && f.glyphs.size() == 2);
    const auto* a = f.find('A');
    const auto* b = f.find('B');
    CHECK(a && b && !f.find('C'));
    if (a && b) {
        CHECK(a->px[0] == 3 && a->px[1] == 1 && a->px[2] == 2 && a->px[3] == 0);
        CHECK(b->px[7] == 3 && b->px[0] == 0);
        CHECK(a->advance == 4 && b->left == 1 && b->advance == 3);
    }
    CHECK(f.width("AB") == 4 + 1 + 3);
}

void test_screen() {
    // A NARC-less set: palette, tiles (4 bpp, 2 tiles), a 512x256 screen in two 256x256 blocks, so tile 1 at the
    // second block's top left is at x 256.
    ntr::rom_art::NarcFile clr{"x.nclr", std::vector<uint8_t>(0x18 + 8 + 32, 0)};
    std::copy_n("RLCN", 4, clr.data.begin());
    put16(clr.data, 12, 0x10);
    std::copy_n("TTLP", 4, clr.data.begin() + 0x10);
    put32(clr.data, 0x10 + 16, 32), put32(clr.data, 0x10 + 20, 0x10);
    put16(clr.data, 0x10 + 8 + 0x10 + 2, 0x001F);  // colour 1: red
    ntr::rom_art::NarcFile cgr{"x.ncgr", std::vector<uint8_t>(0x10 + 0x20 + 64, 0)};
    std::copy_n("RGCN", 4, cgr.data.begin());
    put16(cgr.data, 12, 0x10);
    std::copy_n("RAHC", 4, cgr.data.begin() + 0x10);
    put32(cgr.data, 0x10 + 12, 3), put32(cgr.data, 0x10 + 24, 64), put32(cgr.data, 0x10 + 28, 0x18);
    const size_t tiles = 0x10 + 8 + 0x18;
    cgr.data[tiles + 32] = 0x01;  // tile 1: its first pixel colour 1
    const size_t entries = 64 * 32;
    ntr::rom_art::NarcFile scr{"x.nscr", std::vector<uint8_t>(0x10 + 20 + entries * 2, 0)};
    std::copy_n("RCSN", 4, scr.data.begin());
    put16(scr.data, 12, 0x10);
    std::copy_n("NRCS", 4, scr.data.begin() + 0x10);
    put16(scr.data, 0x10 + 8, 512), put16(scr.data, 0x10 + 10, 256), put32(scr.data, 0x10 + 16, uint32_t(entries * 2));
    put16(scr.data, 0x10 + 20 + 1024 * 2, 1);  // the second block's first entry: tile 1
    const ntr::RomPicture p = ntr::rom_art::screen({clr, cgr, scr});
    CHECK(p.w == 512 && p.h == 256);
    if (p.w == 512) {
        CHECK(p.argb[256] == 0xFFFF0000u);
        CHECK(p.argb[0] == 0 && p.argb[32 * 8] != p.argb[0]);
        const ntr::RomPicture c = ntr::rom_art::crop(p, 250, 0, 10, 4);
        CHECK(c.w == 10 && c.h == 4 && c.argb[6] == 0xFFFF0000u);
    }
}

// The Sea Chart tab: each corner shows its own sea, known by an island on it, and asks for that sea's chart.
void test_sea_page() {
    struct Corner { const char *name, *island; int chart; };
    const Corner corners[4] = {{"NW", "Isle of Gust", kChartNW}, {"NE", "Isle of the Dead", kChartNE},
                               {"SW", "Mercay Island", kChartSW}, {"SE", "Goron Island", kChartSE}};
    for (size_t q = 0; q < 4; q++) {
        CHECK(std::string(kSeaPage[q].name) == corners[q].name);
        CHECK(kSeaPage[q].chart == corners[q].chart);
        int sea = -1;
        for (const ph::seachart::Harbour& h : ph::seachart::harbours())
            if (std::string(h.name) == corners[q].island) sea = h.sea;
        CHECK(sea >= 0 && kSeaPage[q].sea == sea);
    }
}

// With a USA ROM (PH_TEST_ROM): every piece of the menu is in it.
void test_rom() {
    const char* path = std::getenv("PH_TEST_ROM");
    if (!path || !*path) {
        std::printf("adventure: PH_TEST_ROM not set, the ROM's pieces not checked\n");
        return;
    }
    std::ifstream f(path, std::ios::binary);
    const std::vector<uint8_t> rom((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    Art art;
    art.build(rom);
    CHECK(art.ok());
    CHECK(art.missing() == 0);
    CHECK(art.width() == 1024 && art.height() > 0 && art.height() <= 1024);
    CHECK(art.glyph(0, 'A') && art.text_width("Items") > 20);
}

void test_potion_drinking() {
    Inventory inv = read_of(adventure());
    inv.potions = {1, 0};  // slot 0: Red Potion, slot 1: empty
    inv.hearts = 8;
    inv.max_hearts = 24;
    CHECK(std::string(potion_name(1)) == "Red Potion");
    CHECK(std::string(potion_name(0)).empty());

    Menu menu;
    menu.open(Tab::Items);
    menu.set_cursor(7);
    auto out = menu.step(press(ntr::KeyA), inv, false);
    CHECK(out.action == Action::DrinkPotion && out.potion_slot == 0);
    menu.set_cursor(8);
    out = menu.step(press(ntr::KeyA), inv, false);
    CHECK(out.action == Action::None);

    // (no Items bar at sea)
    menu.set_cursor(7);
    out = menu.step(press(ntr::KeyA), inv, true);
    CHECK(out.action == Action::None);
}

}  // namespace

int main() {
    test_read();
    test_equip();
    test_tabs_and_cursor();
    test_actions();
    test_sea_buttons();
    test_taps();
    test_layout();
    test_sea_page();
    test_font();
    test_screen();
    test_rom();
    test_potion_drinking();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("adventure: all checks passed\n");
    return 0;
}
