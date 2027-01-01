#include "ph_boss_rush.hpp"

#include <algorithm>
#include <cstring>

namespace ph::boss_rush {

namespace {

constexpr BossDefeatSpec kAllPhBosses[] = {
    {"ph_blaaz",             "Blaaz",             kStageBlaaz,      3,  0x20u, -1, -1},
    {"ph_cyclok",            "Cyclok",            kStageCyclok,     3,  0x40u, -1, -1},
    {"ph_crayk",             "Crayk",             kStageCrayk,      3,  0x80u, -1, -1},
    {"ph_cubus_sisters",     "Cubus Sisters",     kStageCubus,     47,  0x08u,  1, 11},
    {"ph_dongorongo",        "Dongorongo",        kStageDongorongo,31,  0x04u, -1, -1},
    {"ph_gleeok",            "Gleeok",            kStageGleeok,    31,  0x08u, -1, -1},
    {"ph_eox",               "Eox",               kStageEox,       31,  0x10u, -1, -1},
    {"ph_bellum_phase1",     "Bellum Phase 1",    kStageBellum1,   -1,  0x00u, -1, -1},
    {"ph_bellum_ghost_ship", "Bellum Ghost Ship", kStageBellum2,   -1,  0x00u, -1, -1},
    {"ph_bellumbeck",        "Bellumbeck",        kStageBellum3,   -1,  0x00u, -1, -1},
};

constexpr BossDefeatSpec kFootBosses[] = {
    {"ph_blaaz",         "Blaaz",         kStageBlaaz,      3,  0x20u, -1, -1},
    {"ph_cyclok",        "Cyclok",        kStageCyclok,     3,  0x40u, -1, -1},
    {"ph_crayk",         "Crayk",         kStageCrayk,      3,  0x80u, -1, -1},
    {"ph_gleeok",        "Gleeok",        kStageGleeok,    31,  0x08u, -1, -1},
    {"ph_dongorongo",    "Dongorongo",    kStageDongorongo,31,  0x04u, -1, -1},
    {"ph_eox",           "Eox",           kStageEox,       31,  0x10u, -1, -1},
    {"ph_cubus_sisters", "Cubus Sisters", kStageCubus,     47,  0x08u,  1, 11},
};

bool in_main_ram(uint32_t addr) { return addr >= 0x02000000u && addr < 0x02400000u; }

int stage_for_boss_id(const std::string& boss_id) {
    if (const auto* spec = find_boss_defeat_spec(boss_id)) return spec->course;
    if (boss_id == "ph_bellum_phase1") return kStageBellum1;
    if (boss_id == "ph_bellum_ghost_ship") return kStageBellum2;
    if (boss_id == "ph_bellumbeck") return kStageBellum3;
    return -1;
}

}  // namespace

std::span<const BossDefeatSpec> foot_bosses() { return kFootBosses; }
std::span<const BossDefeatSpec> all_ph_bosses() { return kAllPhBosses; }

const BossDefeatSpec* find_boss_defeat_spec(const std::string& boss_id) {
    for (const auto& s : kAllPhBosses) {
        if (boss_id == s.boss_id) return &s;
    }
    return nullptr;
}

std::span<const int> after_win_flags(const std::string& boss_id) {
    static constexpr int kBlaaz[] = {195}, kCyclok[] = {196}, kCrayk[] = {197}, kCubus[] = {53}, kGleeok[] = {125},
                         kDongorongo[] = {126, 235, 236, 237, 286, 287};
    if (boss_id == "ph_blaaz") return kBlaaz;
    if (boss_id == "ph_cyclok") return kCyclok;
    if (boss_id == "ph_crayk") return kCrayk;
    if (boss_id == "ph_cubus_sisters") return kCubus;
    if (boss_id == "ph_gleeok") return kGleeok;
    if (boss_id == "ph_dongorongo") return kDongorongo;
    return {};
}

void PhBossStateAdapter::reset_in_game_tracker() {
    stable_course_ = -1;
    stable_course_frames_ = 0;
}

void PhBossStateAdapter::reset_trackers() {
    prev_stage_ = -1;
    have_prev_ = false;
    ship_seen_ = false;
    std::memset(prev_adv_, 0, sizeof(prev_adv_));
    std::memset(prev_item_flags_, 0, sizeof(prev_item_flags_));
    reset_in_game_tracker();
}

uint8_t PhBossStateAdapter::read8(uint32_t addr) const {
    const uint32_t w = peek32_(addr & ~3u);
    return uint8_t((w >> (8u * (addr & 3u))) & 0xFFu);
}

bool PhBossStateAdapter::write8(uint32_t addr, uint8_t val) const {
    if (!poke32_) return false;
    const uint32_t aligned = addr & ~3u;
    const uint32_t shift = 8u * (addr & 3u);
    const uint32_t cur = peek32_(aligned);
    return poke32_(aligned, (cur & ~(0xFFu << shift)) | (uint32_t(val) << shift));
}

uint16_t PhBossStateAdapter::read16(uint32_t addr) const {
    addr &= ~1u;
    const uint32_t w = peek32_(addr & ~3u);
    return uint16_t((w >> (8u * (addr & 3u))) & 0xFFFFu);
}

bool PhBossStateAdapter::write16(uint32_t addr, uint16_t val) const {
    if (!poke32_) return false;
    addr &= ~1u;
    const uint32_t aligned = addr & ~3u;
    const uint32_t shift = 8u * (addr & 3u);
    const uint32_t cur = peek32_(aligned);
    const uint32_t next = (cur & ~(0xFFFFu << shift)) | (uint32_t(val) << shift);
    return poke32_(aligned, next);
}

int PhBossStateAdapter::read_stage() const {
    const uint32_t mm = peek32_(kPtrMapManager);
    if (!in_main_ram(mm)) return -1;
    const uint32_t course = peek32_(mm);
    if (!in_main_ram(course)) return -1;
    return int(peek32_(course));
}

bool PhBossStateAdapter::read_adv_bit(uint32_t adv_ptr, uint32_t byte_idx, uint8_t mask) const {
    return (read8(adv_ptr + byte_idx) & mask) != 0;
}

bool PhBossStateAdapter::write_adv_bit(uint32_t adv_ptr, uint32_t byte_idx, uint8_t mask, bool value) const {
    if (!poke32_) return false;
    const uint32_t aligned = (adv_ptr + byte_idx) & ~3u;
    const uint32_t shift = 8u * ((adv_ptr + byte_idx) & 3u);
    const uint32_t cur = peek32_(aligned);
    const uint32_t next = value ? (cur | (uint32_t(mask) << shift))
                                : (cur & ~(uint32_t(mask) << shift));
    return poke32_(aligned, next);
}

bool PhBossStateAdapter::is_in_game_for_course(int current_course) {
    if (!can_access_ram() || peek32_(kGameModeId) != 2u || !in_main_ram(peek32_(kPtrPlayerManager))) {
        reset_in_game_tracker();
        return false;
    }
    if (current_course < 0 || current_course > 70 || (current_course >= 52 && current_course <= 55)) {
        reset_in_game_tracker();
        return false;
    }
    if (current_course == stable_course_) {
        if (stable_course_frames_ < kMinStableInGameFrames) {
            ++stable_course_frames_;
        }
    } else {
        stable_course_ = current_course;
        stable_course_frames_ = 1;
    }
    return stable_course_frames_ >= kMinStableInGameFrames;
}

bool PhBossStateAdapter::clear_boss_defeated_flag(const std::string& boss_id) {
    if (!can_access_ram() || !poke32_) return false;
    const auto* spec = find_boss_defeat_spec(boss_id);
    if (!spec) return false;
    bool ok = true;
    if (spec->adv_byte >= 0 && spec->adv_mask != 0) {
        const uint32_t adv_ptr = peek32_(kPtrAdvFlags);
        if (!in_main_ram(adv_ptr)) return false;
        ok = write_adv_bit(adv_ptr, uint32_t(spec->adv_byte), spec->adv_mask, false) && ok;
        for (const int f : after_win_flags(boss_id)) {
            ok = write_adv_bit(adv_ptr, uint32_t(f) >> 3, uint8_t(1u << (f & 7)), false) && ok;
        }
    }
    if (spec->item_word >= 0 && spec->item_bit >= 0) {
        const uint32_t im_ptr = peek32_(kPtrItemManager);
        if (!in_main_ram(im_ptr)) return false;
        ok = clear_item_bit(im_ptr, spec->item_word, spec->item_bit) && ok;
    }
    ok = poke32_(kCourseProgress + uint32_t(spec->course) * kCourseProgressSize, 0u) && ok;
    if (spec->course >= kFirstBossCourse && spec->course <= kLastBossCourse) {
        const uint32_t map = kBossMapProgress + uint32_t(spec->course - kFirstBossCourse) * kMapProgressSize;
        for (uint32_t at = 0; at < kMapProgressSize; at += 4u) ok = poke32_(map + at, 0u) && ok;
    }
    reset_trackers();
    return ok;
}

bool PhBossStateAdapter::read_item_bit(uint32_t im_ptr, int word, int bit) const {
    return (peek32_(im_ptr + kImItemFlags + uint32_t(word) * 4u) & (1u << bit)) != 0;
}

void PhBossStateAdapter::set_item_bit(uint32_t im_ptr, int word, int bit) const {
    if (!poke32_) return;
    const uint32_t addr = im_ptr + kImItemFlags + uint32_t(word) * 4u;
    poke32_(addr, peek32_(addr) | (1u << bit));
}

// An item without ammo of its own (boomerang, shovel, hook, hammer): the game counts one of it once it is Link's
// (ItemManager::Load), and with none it stays in his hand, its icon crossed out.
void PhBossStateAdapter::give_tool(uint32_t im_ptr, int item) const {
    set_item_bit(im_ptr, 0, item);
    const uint32_t ammo = peek32_(im_ptr + kImAmmoPtr);
    if (in_main_ram(ammo) && read16(ammo + 2u * uint32_t(item)) == 0) write16(ammo + 2u * uint32_t(item), 1u);
}

bool PhBossStateAdapter::clear_item_bit(uint32_t im_ptr, int word, int bit) const {
    if (!poke32_) return false;
    const uint32_t addr = im_ptr + kImItemFlags + uint32_t(word) * 4u;
    return poke32_(addr, peek32_(addr) & ~(1u << bit));
}

ntr::remaster::boss_rush::BossLoadoutState PhBossStateAdapter::read_loadout() const {
    auto out = mirror_;
    if (!can_access_ram()) return out;

    const uint32_t pm = peek32_(kPtrPlayerManager);
    if (in_main_ram(pm)) {
        const uint16_t max_h = read16(pm + kPmMaxHealth);
        const uint16_t cur_h = read16(pm + kPmHealth);
        if (max_h >= 4 && max_h <= 80) {
            out.max_quarter_hearts = int(max_h);
            out.current_quarter_hearts = int(cur_h);
        }
        out.ship_hp = int(int16_t(read16(pm + kPmShipHealth)));
        out.max_ship_hp = out.ship_hp > 0 ? out.ship_hp : 0;
    }
    const uint32_t im = peek32_(kPtrItemManager);
    if (in_main_ram(im)) {
        if (read_item_bit(im, 0, 0)) out.items.insert("sword");
        if (read_item_bit(im, 0, 2)) out.items.insert("boomerang");
        if (read_item_bit(im, 0, 3)) out.items.insert("shovel");
        if (read_item_bit(im, 0, 4)) out.items.insert("bombs");
        if (read_item_bit(im, 0, 5)) out.items.insert("bow");
        if (read_item_bit(im, 0, 6)) out.items.insert("grappling_hook");
        if (read_item_bit(im, 0, 7)) out.items.insert("bombchus");
        if (read_item_bit(im, 0, 8)) out.items.insert("hammer");
        if (read_item_bit(im, 1, 0)) out.items.insert("phantom_hourglass");
        if (read_item_bit(im, 1, 5)) out.items.insert("phantom_sword");
        if (read_item_bit(im, 1, 9)) out.items.insert("ship_cannon");
        const uint32_t ammo_ptr = peek32_(im + kImAmmoPtr);
        if (in_main_ram(ammo_ptr)) {
            if (read_item_bit(im, 0, 4)) out.ammo["bombs"] = int(read16(ammo_ptr + 2u * kAmmoBombs));
            if (read_item_bit(im, 0, 5)) out.ammo["bow"] = int(read16(ammo_ptr + 2u * kAmmoBow));
            if (read_item_bit(im, 0, 7)) out.ammo["bombchus"] = int(read16(ammo_ptr + 2u * kAmmoBombchus));
        }
        int potions = 0;
        if (read8(im + kImPotions) != 0) ++potions;
        if (read8(im + kImPotions + 1u) != 0) ++potions;
        out.red_potions = potions;
    }
    return out;
}

void PhBossStateAdapter::reapply_health() const {
    if (!can_access_ram() || !poke32_) return;
    const uint16_t max_h = uint16_t(std::clamp(mirror_.max_quarter_hearts, 4, 64));
    const uint16_t cur_h = uint16_t(std::clamp(mirror_.current_quarter_hearts, 1, int(max_h)));
    const uint32_t pm = peek32_(kPtrPlayerManager);
    if (in_main_ram(pm)) {
        write16(pm + kPmMaxHealth, max_h);
        write16(pm + kPmHealth, cur_h);
    }
    const uint32_t link = peek32_(kPtrPlayerLink);
    if (in_main_ram(link) && read_stage() != kStageBellum2) {  // (at sea it is the ship: not Link's hearts)
        write16(link + kLinkHealth, cur_h);
    }
}

void PhBossStateAdapter::write_loadout(const ntr::remaster::boss_rush::BossLoadoutState& loadout) {
    mirror_ = loadout;
    if (!can_access_ram() || !poke32_) return;

    const uint32_t pm = peek32_(kPtrPlayerManager);
    const uint16_t max_h = uint16_t(std::clamp(loadout.max_quarter_hearts, 4, 64));
    const uint16_t cur_h = uint16_t(std::clamp(loadout.current_quarter_hearts, 1, int(max_h)));
    if (in_main_ram(pm)) {
        write16(pm + kPmMaxHealth, max_h);
        write16(pm + kPmHealth, cur_h);
        // The ship starts whole, with the hearts it has: sunk in the sea fight, the game keeps 0 for it, and the next
        // try would be over at once. (Not at sea: there the ship itself has them.)
        const uint16_t ship_max = read16(pm + kPmShipMaxHealth);
        if (ship_max > 0 && read_stage() != kStageBellum2) write16(pm + kPmShipHealth, ship_max);
    }
    const uint32_t link = peek32_(kPtrPlayerLink);
    if (in_main_ram(link) && read_stage() != kStageBellum2) {  // (at sea it is the ship: not Link's hearts)
        write16(link + kLinkHealth, cur_h);
    }

    const uint32_t im = peek32_(kPtrItemManager);
    if (in_main_ram(im)) {
        const uint32_t ammo_ptr = peek32_(im + kImAmmoPtr);
        const bool have_ammo_ptr = in_main_ram(ammo_ptr);
        if (loadout.items.count("sword")) give_tool(im, 0);
        if (loadout.items.count("boomerang")) give_tool(im, 2);
        if (loadout.items.count("shovel")) give_tool(im, 3);
        if (loadout.items.count("bombs")) {
            set_item_bit(im, 0, 4);
            write16(im + kImBombBagSize, kFullBagSize);
            if (have_ammo_ptr) write16(ammo_ptr + 2u * kAmmoBombs, kFullBombs);
        }
        if (loadout.items.count("bow")) {
            set_item_bit(im, 0, 5);
            write16(im + kImQuiverSize, kFullBagSize);
            if (have_ammo_ptr) write16(ammo_ptr + 2u * kAmmoBow, kFullArrows);
        }
        if (loadout.items.count("grappling_hook")) give_tool(im, 6);
        if (loadout.items.count("bombchus")) {
            set_item_bit(im, 0, 7);
            write16(im + kImBombchuBagSize, kFullBagSize);
            if (have_ammo_ptr) write16(ammo_ptr + 2u * kAmmoBombchus, kFullBombchus);
        }
        if (loadout.items.count("hammer")) give_tool(im, 8);
        // A file from before the first item has nothing in Link's hand: the first he has now, as
        // ItemManager::SetEquippedItem does it.
        if (peek32_(im + kImEquipped) == 0xFFFFFFFFu) {
            for (const int item : {2, 5, 4, 7, 6, 8, 3}) {
                if (!read_item_bit(im, 0, item)) continue;
                poke32_(im + kImEquipped, uint32_t(item));
                write16(im + kImEquipTimer, 2u);
                break;
            }
        }
        if (loadout.items.count("phantom_hourglass")) {
            set_item_bit(im, 1, 0);
            poke32_(im + kImHourglassFrames, kMaxHourglassFrames);
        }
        if (loadout.items.count("phantom_sword")) set_item_bit(im, 1, 5);
        if (loadout.items.count("ship_cannon")) {
            set_item_bit(im, 1, 9);
            // All that the game does when Link is given it (ItemManager::GiveItem), or from a save before that the ship
            // sails without one and cannot shoot: the story's flag, a cannon to fit, and that one fitted.
            const uint32_t adv_ptr = peek32_(kPtrAdvFlags);
            if (in_main_ram(adv_ptr)) write_adv_bit(adv_ptr, uint32_t(kFlagCannon) >> 3, uint8_t(1u << (kFlagCannon & 7)), true);
            bool has_one = false;
            for (uint32_t kind = 0; kind < 9u; ++kind) has_one |= int8_t(read8(im + kImShipCannons + kind)) > 0;
            if (!has_one) write8(im + kImShipCannons, 1u);
            if (int32_t(peek32_(im + kImFittedCannon)) < 0) poke32_(im + kImFittedCannon, 0u);
        }
        write8(im + kImPotions, loadout.red_potions >= 1 ? 1u : 0u);
        write8(im + kImPotions + 1u, loadout.red_potions >= 2 ? 1u : 0u);
    }
}

void PhBossStateAdapter::set_flag(const std::string& flag_key, bool value) {
    if (value) mirror_.flags.insert(flag_key);
    else mirror_.flags.erase(flag_key);
}

bool PhBossStateAdapter::get_flag(const std::string& flag_key) const {
    return mirror_.flags.count(flag_key) > 0;
}

ntr::remaster::boss_rush::BossFrameTelemetry PhBossStateAdapter::sample_telemetry(
    const ntr::remaster::boss_rush::BossManifestEntry& boss) const {
    ntr::remaster::boss_rush::BossFrameTelemetry tel;
    tel.is_paused = host_paused_;
    tel.is_cutscene_active = in_cutscene_cb_ ? in_cutscene_cb_() : false;
    tel.player_can_move = can_move_cb_ ? can_move_cb_() : true;
    tel.player_quarter_hearts = mirror_.current_quarter_hearts;
    tel.vehicle_hp = mirror_.ship_hp;
    tel.is_vehicle_battle = (boss.arena_reset_state.vehicle_mode != "foot");

    if (!can_access_ram()) return tel;

    const uint32_t mode = peek32_(kGameModeId);
    const uint32_t pm = peek32_(kPtrPlayerManager);
    const uint32_t adv_ptr = peek32_(kPtrAdvFlags);
    const uint32_t im_ptr = peek32_(kPtrItemManager);
    const int stage = read_stage();

    if (mode != 2u || !in_main_ram(pm) || !in_main_ram(adv_ptr) || stage < 0) {
        tel.is_loading_or_fading = true;
        return tel;
    }

    tel.player_quarter_hearts = int(read16(pm + kPmHealth));
    tel.vehicle_hp = int(int16_t(read16(pm + kPmShipHealth)));
    if (stage == kStageBellum2) {
        // PlayerManager keeps the ship's hearts as they were before the fight; the ship itself has the live ones.
        // 0 counts only once the ship has had some (it is still being set up when the fight loads).
        const uint32_t ship = peek32_(kPtrPlayerLink);
        const int live = in_main_ram(ship) ? int(int16_t(read16(ship + kLinkHealth))) : 0;
        if (live > 0) ship_seen_ = true;
        if (live > 0 || ship_seen_) tel.vehicle_hp = std::max(0, live);
    } else {
        ship_seen_ = false;  // (tried again by way of another stop: a new ship)
    }

    const int target_stage = stage_for_boss_id(boss.boss_id);
    tel.in_boss_arena = (target_stage >= 0 && stage == target_stage);
    tel.boss_entity_present = tel.in_boss_arena;

    // Read AdventureFlags (52 bytes) and ItemFlags (4 words) for defeat detection.
    uint8_t adv[52]{};
    for (uint32_t i = 0; i < 52; i += 4) {
        const uint32_t w = peek32_(adv_ptr + i);
        adv[i + 0] = uint8_t(w & 0xFFu);
        adv[i + 1] = uint8_t((w >> 8) & 0xFFu);
        adv[i + 2] = uint8_t((w >> 16) & 0xFFu);
        adv[i + 3] = uint8_t((w >> 24) & 0xFFu);
    }
    uint32_t item_flags[4]{};
    if (in_main_ram(im_ptr)) {
        for (uint32_t i = 0; i < 4; ++i) {
            item_flags[i] = peek32_(im_ptr + kImItemFlags + i * 4u);
        }
    }

    const auto adv_rose = [&](int byte_idx, uint8_t mask) {
        return have_prev_ && (prev_adv_[byte_idx] & mask) == 0 && (adv[byte_idx] & mask) != 0;
    };
    const auto item_rose = [&](int word, int bit) {
        const uint32_t m = 1u << bit;
        return have_prev_ && (prev_item_flags_[word] & m) == 0 && (item_flags[word] & m) != 0;
    };

    bool defeated = false;
    const auto* spec = find_boss_defeat_spec(boss.boss_id);
    const bool has_flag = spec && ((spec->adv_byte >= 0 && spec->adv_mask != 0) ||
                                   (spec->item_word >= 0 && spec->item_bit >= 0));
    if (has_flag) {
        if (spec->adv_byte >= 0 && spec->adv_mask != 0) {
            defeated = defeated || adv_rose(spec->adv_byte, spec->adv_mask);
        }
        if (spec->item_word >= 0 && spec->item_bit >= 0) {
            defeated = defeated || item_rose(spec->item_word, spec->item_bit);
        }
    } else if (boss.boss_id == "ph_bellum_phase1") {
        defeated = have_prev_ && prev_stage_ == kStageBellum1 && stage == kStageBellum2;
    } else if (boss.boss_id == "ph_bellum_ghost_ship") {
        defeated = have_prev_ && prev_stage_ == kStageBellum2 && stage == kStageBellum3;
    } else if (boss.boss_id == "ph_bellumbeck") {
        defeated = have_prev_ && prev_stage_ == kStageBellum3 && stage == kStageCredits;
    }

    if (defeated) {
        tel.in_boss_arena = true;
        tel.boss_entity_present = true;
        tel.boss_hp = 0;
        tel.death_flag_set = true;
        tel.heart_container_spawned = true;
        tel.phase_transition_triggered = true;
        tel.boss_phase = boss.victory_condition.target_phase;
    }

    std::memcpy(prev_adv_, adv, sizeof(prev_adv_));
    std::memcpy(prev_item_flags_, item_flags, sizeof(prev_item_flags_));
    prev_stage_ = stage;
    have_prev_ = true;
    return tel;
}

void PhBossStateAdapter::apply_arena_reset(const ntr::remaster::boss_rush::ArenaResetState& reset) {
    reset_trackers();
    if (!can_access_ram() || !poke32_) return;
    if (reset.refill_arena_ammo) {
        const uint32_t im = peek32_(kPtrItemManager);
        if (in_main_ram(im) && read_item_bit(im, 1, 0)) {
            poke32_(im + kImHourglassFrames, kMaxHourglassFrames);
        }
    }
}

}  // namespace ph::boss_rush
