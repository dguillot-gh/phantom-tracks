// The adventure menu's logic (ph_adventure.hpp).
#include "ph_adventure.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "ntr/runtime.hpp"

namespace ph::adventure {

namespace {
bool in_main_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
}  // namespace

const char* frog_place(int frog) {
    static const char* const kPlaces[kFrogs] = {"Mercay Island", "Molida Island", "Bannan Island",
                                                "Dee Ess Island", "Isle of Frost", "Northeastern Sea"};
    return frog >= 0 && frog < kFrogs ? kPlaces[frog] : "";
}

// (31 maps: the word's last bit is not one, and a finished file has it set)
int Inventory::treasure_maps() const { return std::popcount(flags[3] & 0x7FFFFFFFu); }

int Inventory::max_ammo(int item) const {
    static const int kArrows[3] = {20, 30, 50}, kBombsMax[3] = {10, 20, 30};
    switch (item) {
        case kBow: return kArrows[std::clamp(quiver, 0, 2)];
        case kBombs: return kBombsMax[std::clamp(bomb_bag, 0, 2)];
        case kBombchus: return kBombsMax[std::clamp(chu_bag, 0, 2)];
        default: return 0;
    }
}

Inventory read(const std::function<uint32_t(uint32_t)>& peek32, uint32_t game_mode) {
    Inventory inv;
    const auto u8 = [&](uint32_t a) { return int(peek32(a & ~3u) >> ((a & 3u) * 8) & 0xFFu); };
    const auto s8 = [&](uint32_t a) { return int(int8_t(u8(a))); };
    const auto u16 = [&](uint32_t a) { return int(peek32(a & ~3u) >> ((a & 2u) * 8) & 0xFFFFu); };
    if (!game_mode || peek32(game_mode) != 2u) return inv;
    const uint32_t im = peek32(kItemManagerPtr), pm = peek32(kPlayerManagerPtr), af = peek32(kAdventureFlagsPtr);
    if (!in_main_ram(im) || !in_main_ram(pm)) return inv;
    inv.im = im;
    inv.equipped = int(int32_t(peek32(im + kImEquipped)));
    inv.sand_frames = peek32(im + kImSand);
    inv.fairy = int(int32_t(peek32(im + kImFairy)));
    inv.rupees = u16(im + kImRupees);
    for (int i = 0; i < 3; i++) inv.gems[size_t(i)] = u8(im + kImGems + uint32_t(i));
    for (int p = 0; p < 8; p++) {
        int kinds = 0;
        for (int t = 0; t < 9; t++) kinds += s8(im + kImShipParts + uint32_t(p * 9 + t)) > 0;
        inv.ship_parts[size_t(p)] = kinds;
    }
    for (int i = 0; i < 8; i++) inv.treasure[size_t(i)] = std::max(0, s8(im + kImTreasure + uint32_t(i)));
    if (const uint32_t ammo = peek32(im + kImAmmoPtr); in_main_ram(ammo))
        for (int i = 0; i < 11; i++) inv.ammo[size_t(i)] = u16(ammo + uint32_t(i * 2));
    inv.quiver = u16(im + kImQuiver), inv.bomb_bag = u16(im + kImBombBag), inv.chu_bag = u16(im + kImChuBag);
    for (int i = 0; i < 2; i++) inv.potions[size_t(i)] = u8(im + kImPotions + uint32_t(i));
    for (int i = 0; i < 4; i++) inv.flags[size_t(i)] = peek32(im + kImFlags + uint32_t(i * 4));
    inv.max_hearts = u16(pm + 0), inv.hearts = u16(pm + 2);
    // (those are the hearts he came into the room with: Link's own are his actor's, PlayerLinkBase::GetHealth)
    if (const uint32_t link = peek32(kPlayerLinkPtr); in_main_ram(link))
        if (const int h = u16(link + kLinkHealth); h > 0 && h <= inv.max_hearts) inv.hearts = h;
    if (in_main_ram(af))
        for (int i = 0; i < 16; i++) inv.adventure[size_t(i)] = peek32(af + uint32_t(i * 4));
    // (right after a file loads the game's state is not there yet: Link has at least three hearts)
    inv.valid = inv.max_hearts >= 12 && inv.max_hearts <= 80;
    return inv;
}

std::array<Write, 3> equip_writes(const Inventory& inv, int item, int& count) {
    std::array<Write, 3> w{};
    count = 0;
    if (!inv.valid || !inv.im || std::find(kItemSlots.begin(), kItemSlots.end(), item) == kItemSlots.end() ||
        !inv.has(item))
        return w;
    if (item == inv.equipped) return w;  // (already in hand)
    // SetEquippedItem: mPrevEquippedItem = mEquippedItem; mEquippedItem = item; mEquipLoadTimer = 2 (a u16 beside the
    // rupees, which stay as they are).
    w[size_t(count++)] = {inv.im + kImPrevEquipped, uint32_t(inv.equipped)};
    w[size_t(count++)] = {inv.im + kImEquipped, uint32_t(item)};
    w[size_t(count++)] = {inv.im + kImEquipTimer, uint32_t(inv.rupees) << 16 | 2u};
    return w;
}

const char* potion_name(int potion_kind) {
    switch (potion_kind) {
        case 1: return "Red Potion";
        case 2: return "Purple Potion";
        case 3: return "Yellow Potion";
        default: return "";
    }
}

const char* tab_name(Tab t) {
    switch (t) {
        case Tab::Items: return "Items";
        case Tab::Collection: return "Collection";
        case Tab::Map: return "Map";
        case Tab::SeaChart: return "Sea Chart";
        case Tab::Travel: return "Fast Travel";
        case Tab::Saves: return "Save";
        default: return "";
    }
}

const char* item_name(int item) {
    switch (item) {
        case kBow: return "Bow";
        case kBoomerang: return "Boomerang";
        case kBombs: return "Bombs";
        case kBombchus: return "Bombchus";
        case kHook: return "Grappling Hook";
        case kHammer: return "Hammer";
        case kShovel: return "Shovel";
        default: return "";
    }
}

const char* item_text(int item) {
    switch (item) {
        case kBow: return "Shoot arrows at faraway\ntargets and switches.";
        case kBoomerang: return "Draw its path, and it\nflies there and back.";
        case kBombs: return "Blast open cracked walls\nand stun what comes close.";
        case kBombchus: return "Draw a path along the\nground for it to follow.";
        case kHook: return "Grab posts and targets,\nor stretch a rope between.";
        case kHammer: return "Fly it to its target and\nstrike from on high.";
        case kShovel: return "Dig up what is buried\nin soft ground.";
        default: return "";
    }
}

// ---- layout (canvas pixels) --------------------------------------------------------------------------------------------
Box tab_box(int tab) { return {66 + tab * 85, 4, 83, 28}; }
Box slot_box(int slot) {
    int cx, cy;
    if (slot < 7) cx = 66 + (slot % 4) * 54, cy = 106 + (slot / 4) * 54;
    else cx = 66 + (slot - 7) * 54, cy = 232;
    return {cx - 20, cy - 20, 40, 40};
}
Box button_box(Tab tab, int i) {
    switch (tab) {
        case Tab::Collection: return {56, 326, 196, 24};
        case Tab::Map: return {416, 268, 180, 24};
        case Tab::SeaChart: return {344 + (i & 1) * 132, i < 2 ? 276 : 246, 124, 24};
        case Tab::Saves: return {230, 200 + i * 40, 180, 28};
        default: return {};
    }
}
Box back_box() { return {16, 322, 28, 32}; }
int buttons_on(Tab tab) {
    switch (tab) {
        case Tab::Collection:
        case Tab::Map: return 1;
        case Tab::Saves: return 2;
        case Tab::SeaChart: return 4;
        default: return 0;
    }
}
bool button_shown(Tab tab, int i, const Inventory& inv, bool at_sea) {
    if (i < 0 || i >= buttons_on(tab)) return false;
    if (tab != Tab::SeaChart || i < 2) return true;
    return at_sea && inv.has(i == 2 ? kSalvageArm : kFishingRod);
}

BarSpot bar_spot(Action a, bool at_sea) {
    switch (a) {
        case Action::OpenCollection: return {at_sea ? 84 : 120, 178};
        case Action::OpenMap: return {at_sea ? 122 : 208, 178};  // (at sea: the Sea Chart)
        case Action::OpenChart: return {at_sea ? 122 : 164, 178};
        case Action::OpenSlate: return {161, 178};
        case Action::Salvage: return {199, 178};
        case Action::Fish: return {236, 178};
        default: return {};
    }
}

Fit fit(int w, int h) {
    Fit f;
    const float fits = std::min(float(w) / float(kCanvasW), float(h) / float(kCanvasH));
    f.scale = fits >= 2.0f ? std::floor(fits) : std::max(0.5f, fits);
    // (rounded, not cut: where the compiler fuses the multiply and subtract, as Apple's arm64 clang does, 768 - 360 x 1.6
    // comes out a hair under 192, and cutting it gave 95 for 96)
    f.x = int(std::lround((float(w) - float(kCanvasW) * f.scale) / 2));
    f.y = int(std::lround((float(h) - float(kCanvasH) * f.scale) / 2));
    return f;
}

// ---- input -------------------------------------------------------------------------------------------------------------
void Menu::open(Tab tab) {
    open_ = true;
    tab_ = tab;
    repeat_ = 0, held_dir_ = 0;
    cursor_[size_t(Tab::Saves)] = 0;  // (never left on Quit)
}

void Menu::set_travel(ntr::travel::View v) {
    travel_ = std::move(v);
    int& c = cursor_[size_t(Tab::Travel)];
    if (travel_.marked >= 0 || c >= int(travel_.places.size()) || !ntr::travel::usable(travel_, c)) c = ntr::travel::first_row(travel_);
}

void Menu::move(int dir, const Inventory& inv, bool at_sea) {
    int& c = cursor_[size_t(tab_)];
    if (tab_ == Tab::Items) {
        // rows: 0-3, 4-6, potions 7-8
        const auto row_of = [](int s) { return s < 4 ? 0 : s < 7 ? 1 : 2; };
        static const int kStart[3] = {0, 4, 7}, kLen[3] = {4, 3, 2};
        const int r = row_of(c), col = c - kStart[r];
        if (dir == 3) c = kStart[r] + (col + kLen[r] - 1) % kLen[r];
        else if (dir == 4) c = kStart[r] + (col + 1) % kLen[r];
        else if (dir == 1 || dir == 2) {
            const int nr = (r + (dir == 1 ? 2 : 1)) % 3;
            c = kStart[nr] + std::min(col, kLen[nr] - 1);
        }
    } else if (tab_ == Tab::Travel) {
        c = ntr::travel::move(travel_, c, dir);
    } else if (tab_ == Tab::SeaChart) {  // (two rows of two: Salvage and Fish over the Chart and the Slate)
        const int across = c ^ 1, over = c ^ 2;
        if (const int to = dir <= 2 ? over : across; button_shown(tab_, to, inv, at_sea)) c = to;
        else if (dir <= 2 && button_shown(tab_, over ^ 1, inv, at_sea)) c = over ^ 1;  // (the one there is)
    } else if (const int n = buttons_on(tab_); n > 1) {
        if (tab_ == Tab::Saves) {  // (one under the other, no way round: held, it stays at the end)
            c = dir == 1 || dir == 3 ? 0 : n - 1;
        } else if (dir == 3) c = (c + n - 1) % n;
        else if (dir == 4) c = (c + 1) % n;
    }
}

Menu::Out Menu::step(const In& in, const Inventory& inv, bool at_sea) {
    Out out;
    if (!open_) return out;
    const int tabs = int(Tab::Count);
    if (int& c = cursor_[size_t(Tab::SeaChart)]; !button_shown(Tab::SeaChart, c, inv, at_sea)) c = 0;  // (left on Fish at sea, now on land)
    const auto act = [&]() {
        const int c = cursor();
        switch (tab_) {
            case Tab::Items:
                if (c < 7 && inv.has(kItemSlots[size_t(c)])) {
                    out.action = Action::Equip, out.item = kItemSlots[size_t(c)];
                } else if (c >= 7 && c < kSlots && !at_sea && inv.potions[size_t(c - 7)] > 0) {
                    out.action = Action::DrinkPotion, out.potion_slot = c - 7;
                }
                break;
            case Tab::Collection: out.action = Action::OpenCollection; break;
            case Tab::Map: out.action = Action::OpenMap; break;
            case Tab::SeaChart:
                if (c == 0) out.action = Action::OpenChart;
                else if (c == 1 && at_sea && inv.has(kCycloneSlate)) out.action = Action::OpenSlate;
                else if (c >= 2 && button_shown(tab_, c, inv, at_sea)) out.action = c == 2 ? Action::Salvage : Action::Fish;
                break;
            case Tab::Travel:
                if (ntr::travel::usable(travel_, c)) out.action = Action::Travel, out.destination = travel_.places[size_t(c)].id;
                break;
            case Tab::Saves: out.action = c == 1 ? Action::AskQuit : Action::OpenSave; break;
            default: break;
        }
    };
    if (in.back || (in.pressed & (ntr::KeyB | ntr::KeyStart | ntr::KeySelect))) {
        out.action = Action::Close;
        return out;
    }
    if (in.pressed & ntr::KeyL) tab_ = Tab((int(tab_) + tabs - 1) % tabs), repeat_ = 0;
    if (in.pressed & ntr::KeyR) tab_ = Tab((int(tab_) + 1) % tabs), repeat_ = 0;
    // The D-pad, or the stick (held: repeats). A stick read as the D-pad too moves once.
    int sdir = 0;
    if (std::hypot(in.stick_x, in.stick_y) > 0.5f)
        sdir = std::abs(in.stick_x) > std::abs(in.stick_y) ? (in.stick_x < 0 ? 3 : 4) : (in.stick_y < 0 ? 1 : 2);
    int dir = 0;
    if (in.pressed & ntr::KeyUp) dir = 1;
    else if (in.pressed & ntr::KeyDown) dir = 2;
    else if (in.pressed & ntr::KeyLeft) dir = 3;
    else if (in.pressed & ntr::KeyRight) dir = 4;
    if (dir) {
        move(dir, inv, at_sea);
        held_dir_ = sdir, repeat_ = 18;
    } else if (!sdir) {
        held_dir_ = 0, repeat_ = 0;
    } else if (sdir != held_dir_) {
        held_dir_ = sdir, repeat_ = 18;
        move(sdir, inv, at_sea);
    } else if (--repeat_ <= 0) {
        repeat_ = 6;
        move(sdir, inv, at_sea);
    }
    if (in.pressed & ntr::KeyA) act();
    if (in.tap) {
        if (back_box().contains(in.tap_x, in.tap_y)) {
            out.action = Action::Close;
            return out;
        }
        for (int t = 0; t < tabs; t++)
            if (tab_box(t).contains(in.tap_x, in.tap_y)) tab_ = Tab(t);
        if (tab_ == Tab::Items) {
            for (int s = 0; s < kSlots; s++)
                if (slot_box(s).contains(in.tap_x, in.tap_y)) {
                    const bool again = cursor() == s;
                    set_cursor(s);
                    if (again) act();  // (a second tap on the chosen item puts it in hand)
                }
        }
        if (tab_ == Tab::Travel) {
            if (const int r = ntr::travel::row_at(travel_, in.tap_x, in.tap_y); r >= 0) {
                const bool again = cursor() == r;
                set_cursor(r);
                if (again) act();  // (a second tap on the chosen place goes there)
            }
        }
        for (int b = 0; b < buttons_on(tab_); b++)
            if (button_shown(tab_, b, inv, at_sea) && button_box(tab_, b).contains(in.tap_x, in.tap_y)) {
                set_cursor(b);
                act();
            }
    }
    return out;
}

}  // namespace ph::adventure
