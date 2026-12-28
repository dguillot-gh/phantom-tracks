// Spirit Tracks Boss Rush guest-memory adapter implementation (st_boss_rush.hpp).
#include "st_boss_rush.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace st::boss_rush {

namespace {

// Boss list matching data/boss_rush/st_bosses.json & games/st/frontend/src/st_scenes.cpp.
// NOTE: All entries have verified=false until confirmed in-game via Dev -> Flag Diff.
// No fallback defeat detection is active for unverified entries; story flag bit changes are logged
// during boss fights so the exact defeat bits can be measured.
constexpr StBossDefeatSpec kStBosses[] = {
    {"st_stagnox",        "Stagnox",          "b_forest",    -1, -1, false},
    {"st_fraaz",          "Fraaz",            "b_snow",      -1, -1, false},
    {"st_phytops",        "Phytops",          "b_water",     -1, -1, false},
    {"st_cragma",         "Cragma",           "b_flame",     -1, -1, false},
    {"st_skeldritch",     "Skeldritch",       "b_sand",      -1, -1, false},
    {"st_demon_train",    "Demon Train",      "t_eviltrain", -1, -1, false},
    {"st_malladus_final", "Cole & Malladus",  "b_last2",     -1, -1, false},
};

bool in_main_ram(uint32_t addr) { return addr >= 0x02000000u && addr < 0x02400000u; }

}  // namespace

std::span<const StBossDefeatSpec> all_bosses() { return kStBosses; }

const StBossDefeatSpec* find_boss_defeat_spec(const std::string& boss_id) {
    for (const auto& s : kStBosses) {
        if (boss_id == s.boss_id) return &s;
    }
    return nullptr;
}

void StBossStateAdapter::reset_in_game_tracker() {
    stable_course_ = -1;
    stable_course_frames_ = 0;
}

void StBossStateAdapter::reset_trackers() {
    prev_scene_ = -1;
    have_prev_ = false;
    std::memset(prev_story_, 0, sizeof(prev_story_));
    reset_in_game_tracker();
}

uint8_t StBossStateAdapter::read8(uint32_t addr) const {
    const uint32_t w = peek32_(addr & ~3u);
    return uint8_t((w >> (8u * (addr & 3u))) & 0xFFu);
}

bool StBossStateAdapter::write8(uint32_t addr, uint8_t val) const {
    if (!poke32_) return false;
    const uint32_t aligned = addr & ~3u;
    const uint32_t shift = 8u * (addr & 3u);
    const uint32_t cur = peek32_(aligned);
    const uint32_t next = (cur & ~(0xFFu << shift)) | (uint32_t(val) << shift);
    return poke32_(aligned, next);
}

int StBossStateAdapter::read_scene() const {
    const uint32_t p = peek32_(kSceneState);
    if (!in_main_ram(p)) return -1;
    return int(peek32_(p));
}

bool StBossStateAdapter::is_in_game_for_course(int current_course) {
    const bool in_adv = is_adventure_mode_ ? is_adventure_mode_() : true;
    if (!can_access_ram() || !in_adv || !in_main_ram(peek32_(kPlayerState)) || current_course < 0) {
        reset_in_game_tracker();
        return false;
    }
    if (current_course == stable_course_) {
        if (stable_course_frames_ < kMinStableInGameFrames) ++stable_course_frames_;
    } else {
        stable_course_ = current_course;
        stable_course_frames_ = 1;
    }
    return stable_course_frames_ >= kMinStableInGameFrames;
}

bool StBossStateAdapter::clear_boss_defeated_flag(const std::string& boss_id) {
    if (!can_access_ram() || !poke32_) return false;
    const auto* spec = find_boss_defeat_spec(boss_id);
    if (!spec) return false;
    if (spec->verified && spec->story_word >= 0 && spec->story_word < 32 && spec->story_bit >= 0) {
        const uint32_t adv = peek32_(kAdventure);
        if (in_main_ram(adv)) {
            const uint32_t addr = adv + 0x14u + 4u * uint32_t(spec->story_word);
            poke32_(addr, peek32_(addr) & ~(1u << uint32_t(spec->story_bit)));
        }
    }
    reset_trackers();
    return true;
}

ntr::remaster::boss_rush::BossLoadoutState StBossStateAdapter::read_loadout() const {
    auto out = mirror_;
    if (!can_access_ram()) return out;
    const uint32_t ps = peek32_(kPlayerState);
    if (!in_main_ram(ps)) return out;

    const uint8_t cur_h = read8(ps + kPsHealth);
    const uint8_t max_h = read8(ps + kPsHealthMax);
    if (max_h >= 4 && max_h <= 80) {
        out.max_quarter_hearts = int(max_h);
        out.current_quarter_hearts = int(cur_h);
    }
    const uint32_t im = peek32_(ps + kPsItemManager);
    if (in_main_ram(im)) {
        const uint32_t f0 = peek32_(im + kImFlags0);
        if (f0 & (1u << 0)) out.items.insert("whirlwind");
        if (f0 & (1u << 1)) out.items.insert("boomerang");
        if (f0 & (1u << 2)) out.items.insert("whip");
        if (f0 & (1u << 3)) out.items.insert("bow");
        if (f0 & (1u << 4)) out.items.insert("bombs");
        if (f0 & (1u << 5)) out.items.insert("sand_wand");
        if (f0 & (1u << 23)) out.items.insert("spirit_flute");
        out.ammo["bow"] = int(read8(im + kImArrows));
        out.ammo["bombs"] = int(read8(im + kImBombs));
    }
    const uint32_t tracks = peek32_(ps + kPsTracks);
    if (in_main_ram(tracks)) {
        out.max_train_hp = int(peek32_(tracks + kTrainHeartsMax));
        out.train_hp = int(peek32_(tracks + kTrainHearts));
    }
    return out;
}

void StBossStateAdapter::reapply_health() const {
    if (!can_access_ram() || !poke32_) return;
    const uint8_t max_h = uint8_t(std::clamp(mirror_.max_quarter_hearts, 4, 64));
    const uint8_t cur_h = uint8_t(std::clamp(mirror_.current_quarter_hearts, 1, int(max_h)));
    const uint32_t ps = peek32_(kPlayerState);
    if (in_main_ram(ps)) {
        write8(ps + kPsHealthMax, max_h);
        write8(ps + kPsHealth, cur_h);
    }
}

void StBossStateAdapter::apply_extra_damage(int extra_quarter_hearts) const {
    if (extra_quarter_hearts <= 0 || !can_access_ram() || !poke32_) return;
    const uint32_t ps = peek32_(kPlayerState);
    if (!in_main_ram(ps)) return;
    const int cur = int(read8(ps + kPsHealth));
    const int next = std::max(0, cur - extra_quarter_hearts);
    write8(ps + kPsHealth, uint8_t(next));
}

void StBossStateAdapter::write_loadout(const ntr::remaster::boss_rush::BossLoadoutState& loadout) {
    mirror_ = loadout;
    if (!can_access_ram() || !poke32_) return;

    const uint32_t ps = peek32_(kPlayerState);
    if (!in_main_ram(ps)) return;

    const uint8_t max_h = uint8_t(std::clamp(loadout.max_quarter_hearts, 4, 64));
    const uint8_t cur_h = uint8_t(std::clamp(loadout.current_quarter_hearts, 1, int(max_h)));
    write8(ps + kPsHealthMax, max_h);
    write8(ps + kPsHealth, cur_h);

    auto apply_to_im = [&](uint32_t im) {
        if (!in_main_ram(im)) return;
        uint32_t f0 = peek32_(im + kImFlags0);
        if (loadout.items.count("whirlwind")) f0 |= (1u << 0);
        if (loadout.items.count("boomerang")) f0 |= (1u << 1);
        if (loadout.items.count("whip")) f0 |= (1u << 2);
        if (loadout.items.count("bow") || loadout.items.count("bow_of_light")) {
            f0 |= (1u << 3);
            write8(im + kImArrows, 50);
        }
        if (loadout.items.count("bombs")) {
            f0 |= (1u << 4);
            write8(im + kImBombs, 30);
        }
        if (loadout.items.count("sand_wand")) f0 |= (1u << 5);
        if (loadout.items.count("spirit_flute")) f0 |= (1u << 23);
        poke32_(im + kImFlags0, f0);
        if (loadout.red_potions >= 1) write8(im + kImPotion1, 1);
        if (loadout.red_potions >= 2) write8(im + kImPotion2, 1);
    };
    apply_to_im(peek32_(ps + kPsItemManager));
    apply_to_im(peek32_(ps + kPsItemMgrAdv));

    const uint32_t tracks = peek32_(ps + kPsTracks);
    if (in_main_ram(tracks) && loadout.train_hp > 0) {
        const uint32_t max_tr = std::max<uint32_t>(4u, peek32_(tracks + kTrainHeartsMax));
        poke32_(tracks + kTrainHearts, max_tr);
    }
}

void StBossStateAdapter::set_flag(const std::string& flag_key, bool value) {
    if (value) mirror_.flags.insert(flag_key);
    else mirror_.flags.erase(flag_key);
}

bool StBossStateAdapter::get_flag(const std::string& flag_key) const {
    return mirror_.flags.count(flag_key) > 0;
}

ntr::remaster::boss_rush::BossFrameTelemetry StBossStateAdapter::sample_telemetry(
    const ntr::remaster::boss_rush::BossManifestEntry& boss) const {
    ntr::remaster::boss_rush::BossFrameTelemetry tel;
    tel.is_paused = host_paused_;
    tel.player_quarter_hearts = mirror_.current_quarter_hearts;
    tel.vehicle_hp = mirror_.train_hp;
    tel.is_vehicle_battle = (boss.arena_reset_state.vehicle_mode != "foot");

    if (!can_access_ram()) return tel;

    const bool in_adv = is_adventure_mode_ ? is_adventure_mode_() : true;
    const uint32_t ps = peek32_(kPlayerState);
    const int scene = read_scene();
    if (!in_adv || !in_main_ram(ps) || scene < 0) {
        tel.is_loading_or_fading = true;
        return tel;
    }

    tel.player_quarter_hearts = int(read8(ps + kPsHealth));
    const uint32_t tracks = peek32_(ps + kPsTracks);
    if (in_main_ram(tracks)) {
        tel.vehicle_hp = int(peek32_(tracks + kTrainHearts));
    }

    const int target_scene = resolve_scene_ ? resolve_scene_(boss.warp_request.scene) : -1;
    tel.in_boss_arena = (target_scene >= 0 && scene == target_scene);
    tel.boss_entity_present = tel.in_boss_arena;

    const uint32_t adv = peek32_(kAdventure);
    uint32_t story[32]{};
    if (in_main_ram(adv)) {
        for (uint32_t i = 0; i < 32; ++i) story[i] = peek32_(adv + 0x14u + 4u * i);
        if (have_prev_ && tel.in_boss_arena) {
            for (uint32_t w = 0; w < 32; ++w) {
                const uint32_t rose = (~prev_story_[w]) & story[w];
                if (rose == 0) continue;
                for (uint32_t bit = 0; bit < 32; ++bit) {
                    if ((rose & (1u << bit)) == 0) continue;
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "boss_rush: st story word %u bit %u set", w, bit);
                    if (log_cb_) {
                        log_cb_(buf);
                    } else {
                        std::fprintf(stderr, "%s
", buf);
                    }
                }
            }
        }
    }

    bool defeated = false;
    if (const auto* spec = find_boss_defeat_spec(boss.boss_id)) {
        if (spec->verified && spec->story_word >= 0 && spec->story_word < 32 && spec->story_bit >= 0) {
            const uint32_t m = 1u << uint32_t(spec->story_bit);
            defeated = have_prev_ && (prev_story_[spec->story_word] & m) == 0 && (story[spec->story_word] & m) != 0;
        }
    }

    if (defeated) {
        tel.in_boss_arena = true;
        tel.boss_entity_present = true;
        tel.boss_hp = 0;
        tel.death_flag_set = true;
        tel.heart_container_spawned = true;
        tel.phase_transition_triggered = true;
    }

    std::memcpy(prev_story_, story, sizeof(prev_story_));
    prev_scene_ = scene;
    have_prev_ = true;
    return tel;
}

void StBossStateAdapter::apply_arena_reset(const ntr::remaster::boss_rush::ArenaResetState&) {
    reset_trackers();
}

}  // namespace st::boss_rush
