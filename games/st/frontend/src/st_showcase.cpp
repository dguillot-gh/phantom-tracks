// Spirit Tracks's Adventure Menu Showcase / Collection panel logic (st_showcase.hpp).
#include "st_showcase.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "ntr/runtime.hpp"

namespace st::showcase {

namespace {
bool in_main_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
}  // namespace

const char* item_name(int item) {
    switch (item) {
        case kWhirlwind: return "Whirlwind";
        case kBoomerang: return "Boomerang";
        case kWhip: return "Whip";
        case kBow: return "Bow";
        case kBombs: return "Bombs";
        case kSandWand: return "Sand Wand";
        default: return "";
    }
}

const char* item_text(int item) {
    switch (item) {
        case kWhirlwind: return "Blow gusts to push foes\nand clear mist or leaves.";
        case kBoomerang: return "Draw its path, and it\nflies there and back.";
        case kWhip: return "Latch onto posts, grab\nitems, or disarm enemies.";
        case kBow: return "Shoot arrows at faraway\ntargets and switches.";
        case kBombs: return "Blast open cracked walls\nand stun nearby foes.";
        case kSandWand: return "Raise pillars of sand to\ncross gaps and block hits.";
        default: return "";
    }
}

const char* song_name(int song) {
    static const char* const kSongs[kTotalSongs] = {
        "Song of Awakening",
        "Song of Healing",
        "Song of Birds",
        "Song of Light",
        "Song of Discovery",
    };
    return (song >= 0 && song < kTotalSongs) ? kSongs[song] : "";
}

bool Inventory::has_item(int item) const {
    if (item < 0 || item >= kItemCount) return false;
    return ((item_flags[0] >> uint32_t(item)) & 1u) != 0u;
}

bool Inventory::has_song(int song) const {
    if (!have_misc || song < 0 || song >= kTotalSongs) return false;
    return ((uint32_t(songs) >> uint32_t(song)) & 1u) != 0u;
}

// (a song learned says it as well: they are learned on it)
bool Inventory::has_flute() const { return ((item_flags[0] >> uint32_t(kFluteFlag)) & 1u) != 0u || song_count() > 0; }

int Inventory::stamp_count() const { return stamps; }

int Inventory::heart_containers() const { return std::clamp(max_hearts / 4 - kStartHearts, 0, kTotalHeartContainers); }

int Inventory::rabbit_count() const {
    constexpr uint32_t kRest = (1u << (kTotalRabbits - 32)) - 1u;
    return std::popcount(rabbits[0]) + std::popcount(rabbits[1] & kRest);
}

int Inventory::force_gem_count() const { return std::popcount(story[size_t(kGemFlagsWord)] & kGemFlags); }

int Inventory::song_count() const {
    constexpr uint32_t kMask = (1u << kTotalSongs) - 1u;
    return std::popcount(uint32_t(songs) & kMask);
}

int Inventory::letter_count() const { return letters; }

int Inventory::track_bits() const {
    int total = 0;
    for (uint32_t w : track_flags) total += std::popcount(w);
    return total;
}

Counts read_counts(const std::function<uint32_t(uint32_t)>& peek32) {
    Counts c;
    const auto rd8 = [&](uint32_t a) { return int((peek32(a & ~3u) >> ((a & 3u) * 8)) & 0xFFu); };
    const uint32_t ps = peek32(kPlayerStatePtr);
    if (!in_main_ram(ps) || peek32(ps + kPsLand) == 0) return c;
    const uint32_t im = peek32(ps + kPsItemManager);
    if (!in_main_ram(im)) return c;
    c.tears = std::min(rd8(im + kImTears), 3), c.keys = std::min(rd8(im + kImKeys), 8);
    c.heart_rows = rd8(ps + kPsHealthMax) > 4 * 8 ? 2 : 1;  // (quarters; eight hearts to a row)
    return c;
}

Inventory read(const std::function<uint32_t(uint32_t)>& peek32, uint32_t misc_adv_mgr_ptr, uint32_t save_mgr_ptr) {
    Inventory inv;
    const auto rd8 = [&](uint32_t a) { return int((peek32(a & ~3u) >> ((a & 3u) * 8)) & 0xFFu); };
    const auto rd16 = [&](uint32_t a) { return int((peek32(a & ~3u) >> ((a & 2u) * 8)) & 0xFFFFu); };

    const uint32_t ps = peek32(kPlayerStatePtr);
    if (!in_main_ram(ps)) return inv;

    inv.hearts = rd8(ps + kPsHealth);
    inv.max_hearts = rd8(ps + kPsHealthMax);
    inv.on_train = peek32(ps + kPsTrain) != 0;
    inv.on_land = peek32(ps + kPsLand) != 0;

    if (const uint32_t im = peek32(ps + kPsItemManager); in_main_ram(im)) {
        inv.im = im;
        inv.equipped = int(int32_t(peek32(im + kImEquipped)));
        inv.item_flags = {peek32(im + kImFlags0), peek32(im + kImFlags1)};
        inv.rupees = rd16(im + kImRupees);
        inv.tears = rd8(im + kImTears);
        inv.small_keys = rd8(im + kImKeys);
        inv.arrows = rd8(im + kImArrows);
        inv.bombs = rd8(im + kImBombs);
        inv.potions = {rd8(im + kImPotion1), rd8(im + kImPotion2)};
    }

    if (const uint32_t tr = peek32(ps + kPsTracks); in_main_ram(tr)) {
        inv.have_tracks = true;
        inv.track_flags = {
            peek32(tr + kTrackMain),
            peek32(tr + kTrackFlags0),
            peek32(tr + kTrackFlags0 + 4),
            peek32(tr + kTrackFlags0 + 8),
        };
    }

    if (const uint32_t adv = peek32(kAdventurePtr); in_main_ram(adv)) {
        inv.have_story = true;
        for (size_t i = 0; i < inv.story.size(); i++) inv.story[i] = peek32(adv + 0x14u + 4u * uint32_t(i));
    }

    if (misc_adv_mgr_ptr != 0) {
        if (const uint32_t misc = peek32(misc_adv_mgr_ptr); in_main_ram(misc)) {
            inv.have_misc = true;
            for (uint32_t i = 0; i < uint32_t(kMiscList); i++) {
                inv.letters += rd8(misc + kMiscLetters + i) < 0x80;
                inv.stamps += rd8(misc + kMiscStamps + i) < 0x80;
            }
            inv.songs = uint16_t(rd16(misc + kMiscSongs));
        }
    }

    if (save_mgr_ptr != 0) {
        if (const uint32_t save = peek32(save_mgr_ptr); in_main_ram(save)) {
            inv.have_rabbits = true;
            inv.rabbits = {peek32(save + kSaveRabbits), peek32(save + kSaveRabbits + 4)};
        }
    }

    // Valid once Link's state and ItemManager are live (at least 3 full hearts = 12 quarters).
    inv.valid = inv.im != 0 && inv.max_hearts >= 12 && inv.max_hearts <= 80;
    return inv;
}

std::array<Write, 1> equip_writes(const Inventory& inv, int item, int& count) {
    std::array<Write, 1> w{};
    count = 0;
    if (!inv.valid || !inv.im || !inv.has_item(item)) return w;
    if (item == inv.equipped) return w;
    w[0] = {inv.im + kImEquipped, uint32_t(item)};
    count = 1;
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

std::array<Write, 2> icon_writes(const std::function<uint32_t(uint32_t)>& peek32, int item, uint32_t ui_counters,
                                 uint32_t items_vtable, int& count) {
    std::array<Write, 2> w{};
    count = 0;
    if (item < 0 || item >= kItemCount || !ui_counters) return w;
    const uint32_t counters = peek32(ui_counters);
    if (!in_main_ram(counters)) return w;
    const uint32_t items = peek32(counters + kUiItems);
    if (!in_main_ram(items) || peek32(items) != items_vtable) return w;
    w[0] = {items + kUiItemPicture, uint32_t(item)};
    w[1] = {items + kUiItemLoad, (peek32(items + kUiItemLoad) & ~0xFFu) | 1u};
    count = 2;
    return w;
}

const char* tab_name(Tab t) {
    switch (t) {
        case Tab::Items: return "Items";
        case Tab::Collection: return "Collection";
        case Tab::Map: return "Map";
        case Tab::RailMap: return "Rail Map";
        case Tab::Travel: return "Fast Travel";
        case Tab::Saves: return "Save";
        default: return "";
    }
}

// ---- layout (640 x 360 canvas pixels, matching PH Adventure Menu) ------------------------------------------------------
Box tab_box(int tab) { return {66 + tab * 85, 4, 83, 28}; }

Box slot_box(int slot) {
    int cx, cy;
    if (slot < 6) {
        // Two rows of 3 field items (Whirlwind, Boomerang, Whip / Bow, Bombs, Sand Wand).
        cx = 76 + (slot % 3) * 60;
        cy = 106 + (slot / 3) * 56;
    } else {
        // Two potion slots underneath.
        cx = 76 + (slot - 6) * 60;
        cy = 232;
    }
    return {cx - 20, cy - 20, 40, 40};
}

Box list_box(int row) {
    if (row < 0 || row >= kCollectionRows) return {};
    // Right-hand list on the Collection tab (matches PH Collection panel layout).
    return {356, 84 + row * 25, 224, 23};
}

Box button_box(Tab tab, int i) {
    switch (tab) {
        case Tab::Map: return {230, 266, 180, 28};
        case Tab::RailMap: return {230, 266, 180, 28};
        case Tab::Saves: return {230, 212 + i * 38, 180, 28};
        default: return {};
    }
}

Box back_box() { return {16, 322, 28, 32}; }

int buttons_on(Tab tab) {
    switch (tab) {
        case Tab::Map:
        case Tab::RailMap: return 1;
        case Tab::Saves: return 2;
        default: return 0;
    }
}

Fit fit(int w, int h) {
    Fit f;
    const float fits = std::min(float(w) / float(kCanvasW), float(h) / float(kCanvasH));
    f.scale = fits >= 2.0f ? std::floor(fits) : std::max(0.5f, fits);
    f.x = int((float(w) - float(kCanvasW) * f.scale) / 2.0f);
    f.y = int((float(h) - float(kCanvasH) * f.scale) / 2.0f);
    return f;
}

// ---- input -------------------------------------------------------------------------------------------------------------
void Menu::open(Tab tab) {
    open_ = true;
    tab_ = tab;
    repeat_ = 0;
    held_dir_ = 0;
    cursor_[size_t(Tab::Saves)] = 0;  // (never left on Quit)
}

void Menu::set_travel(ntr::travel::View v) {
    travel_ = std::move(v);
    int& c = cursor_[size_t(Tab::Travel)];
    if (c >= int(travel_.places.size()) || !ntr::travel::usable(travel_, c)) c = ntr::travel::first_row(travel_);
}

void Menu::move(int dir) {
    int& c = cursor_[size_t(tab_)];
    if (tab_ == Tab::Items) {
        // rows: 0-2, 3-5, potions 6-7
        const auto row_of = [](int s) { return s < 3 ? 0 : s < 6 ? 1 : 2; };
        static const int kStart[3] = {0, 3, 6};
        static const int kLen[3] = {3, 3, 2};
        const int r = row_of(c);
        const int col = c - kStart[r];
        if (dir == 3) c = kStart[r] + (col + kLen[r] - 1) % kLen[r];
        else if (dir == 4) c = kStart[r] + (col + 1) % kLen[r];
        else if (dir == 1 || dir == 2) {
            const int nr = (r + (dir == 1 ? 2 : 1)) % 3;
            c = kStart[nr] + std::min(col, kLen[nr] - 1);
        }
    } else if (tab_ == Tab::Collection) {
        if (dir == 1) c = (c + kCollectionRows - 1) % kCollectionRows;
        else if (dir == 2) c = (c + 1) % kCollectionRows;
    } else if (tab_ == Tab::Travel) {
        c = ntr::travel::move(travel_, c, dir);
    } else if (const int n = buttons_on(tab_); n > 1) {
        if (tab_ == Tab::Saves) {  // (one under the other, no way round: held, it stays at the end)
            c = dir == 1 || dir == 3 ? 0 : n - 1;
        } else if (dir == 3) c = (c + n - 1) % n;
        else if (dir == 4) c = (c + 1) % n;
    }
}

Menu::Out Menu::step(const In& in, const Inventory& inv) {
    Out out;
    if (!open_) return out;

    const int tabs = int(Tab::Count);
    const auto act = [&]() {
        const int c = cursor();
        switch (tab_) {
            case Tab::Items:
                if (c < kItemCount && inv.has_item(kItemSlots[size_t(c)])) {
                    out.action = Action::Equip;
                    out.item = kItemSlots[size_t(c)];
                } else if (c >= kItemCount && c < kSlots && !inv.on_train && inv.potions[size_t(c - kItemCount)] > 0) {
                    out.action = Action::DrinkPotion;
                    out.potion_slot = c - kItemCount;
                }
                break;
            case Tab::Collection:
                if (c == kGameRow) out.action = Action::OpenCollection;
                else if (inv.on_train) break;  // (its bar has no flute)
                else if (c == kFluteRow) {
                    if (inv.has_flute()) out.action = Action::TakeFlute;
                } else if (inv.has_song(c - kSongRow)) {
                    out.action = Action::PlaySong;
                    out.song = c - kSongRow;
                }
                break;
            case Tab::Map: out.action = Action::OpenMap; break;
            case Tab::RailMap: out.action = Action::OpenRailMap; break;
            case Tab::Travel:
                if (ntr::travel::usable(travel_, c)) {
                    out.action = Action::Travel;
                    out.destination = travel_.places[size_t(c)].id;
                }
                break;
            case Tab::Saves: out.action = c == 1 ? Action::AskQuit : Action::OpenSave; break;
            default: break;
        }
    };

    if (in.back || (in.pressed & (ntr::KeyB | ntr::KeyStart | ntr::KeySelect))) {
        out.action = Action::Close;
        return out;
    }
    if (in.pressed & ntr::KeyL) {
        tab_ = Tab((int(tab_) + tabs - 1) % tabs);
        repeat_ = 0;
    }
    if (in.pressed & ntr::KeyR) {
        tab_ = Tab((int(tab_) + 1) % tabs);
        repeat_ = 0;
    }

    int sdir = 0;
    if (std::hypot(in.stick_x, in.stick_y) > 0.5f) {
        sdir = std::abs(in.stick_x) > std::abs(in.stick_y) ? (in.stick_x < 0 ? 3 : 4) : (in.stick_y < 0 ? 1 : 2);
    }
    int dir = 0;
    if (in.pressed & ntr::KeyUp) dir = 1;
    else if (in.pressed & ntr::KeyDown) dir = 2;
    else if (in.pressed & ntr::KeyLeft) dir = 3;
    else if (in.pressed & ntr::KeyRight) dir = 4;

    if (dir) {
        move(dir);
        held_dir_ = sdir;
        repeat_ = 18;
    } else if (!sdir) {
        held_dir_ = 0;
        repeat_ = 0;
    } else if (sdir != held_dir_) {
        held_dir_ = sdir;
        repeat_ = 18;
        move(sdir);
    } else if (--repeat_ <= 0) {
        repeat_ = 6;
        move(sdir);
    }

    if (in.pressed & ntr::KeyA) act();

    if (in.tap) {
        if (back_box().contains(in.tap_x, in.tap_y)) {
            out.action = Action::Close;
            return out;
        }
        for (int t = 0; t < tabs; t++) {
            if (tab_box(t).contains(in.tap_x, in.tap_y)) tab_ = Tab(t);
        }
        if (tab_ == Tab::Items) {
            for (int s = 0; s < kSlots; s++) {
                if (slot_box(s).contains(in.tap_x, in.tap_y)) {
                    const bool again = cursor() == s;
                    set_cursor(s);
                    if (again) act();
                }
            }
        } else if (tab_ == Tab::Collection) {
            for (int s = 0; s < kCollectionRows; s++) {
                if (list_box(s).contains(in.tap_x, in.tap_y)) {
                    const bool again = cursor() == s;
                    set_cursor(s);
                    if (again) act();  // (second tap on the selected row: the flute out, its song, the game's screen)
                }
            }
        }
        if (tab_ == Tab::Travel) {
            if (const int r = ntr::travel::row_at(travel_, in.tap_x, in.tap_y); r >= 0) {
                const bool again = cursor() == r;
                set_cursor(r);
                if (again) act();  // (a second tap on the chosen place goes there)
            }
        }
        for (int b = 0; b < buttons_on(tab_); b++) {
            if (button_box(tab_, b).contains(in.tap_x, in.tap_y)) {
                set_cursor(b);
                act();
            }
        }
    }
    return out;
}

void PendingSong::queue(int song, int max_wait_frames) {
    if (song < 0 || song >= kTotalSongs || max_wait_frames <= 0) {
        cancel();
        return;
    }
    song_ = song;
    wait_frames_ = max_wait_frames;
}

void PendingSong::cancel() {
    song_ = -1;
    wait_frames_ = 0;
}

int PendingSong::poll(bool flute_active) {
    if (song_ < 0) return -1;
    if (flute_active) {
        const int s = song_;
        cancel();
        return s;
    }
    if (--wait_frames_ <= 0) cancel();
    return -1;
}

}  // namespace st::showcase
