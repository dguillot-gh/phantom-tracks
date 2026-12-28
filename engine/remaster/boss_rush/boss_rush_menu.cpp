#include "boss_rush_menu.hpp"

#include <algorithm>
#include <cstdio>

namespace ntr::remaster::boss_rush {

namespace {

int wrap_index(int cur, int delta, int count) {
    if (count <= 0) return 0;
    int next = (cur + delta) % count;
    if (next < 0) next += count;
    return next;
}

std::string format_mult(float v) {
    char buf[16];
    if (v == 1.5f) {
        std::snprintf(buf, sizeof(buf), "1.5x");
    } else {
        std::snprintf(buf, sizeof(buf), "%.0fx", v);
    }
    return buf;
}

}  // namespace

BossRushMenuState::BossRushMenuState()
    : config_(BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Standard)) {}

void BossRushMenuState::set_game_manifest(const BossManifest& manifest) {
    bosses_ = manifest.bosses;
    practice_index_ = 0;
    if (config_.mode != BossRushMode::Practice) {
        config_.mode = (manifest.game == BossGame::SpiritTracks) ? BossRushMode::FullStGauntlet
                                                                 : BossRushMode::FullPhGauntlet;
    }
    if (!bosses_.empty()) {
        config_.practice_boss_id = bosses_[0].boss_id;
    } else {
        config_.practice_boss_id.clear();
    }
}

void BossRushMenuState::cycle_mode(int dir) {
    if (!bosses_.empty()) {
        const BossRushMode gauntlet_mode =
            (bosses_[0].game == BossGame::SpiritTracks) ? BossRushMode::FullStGauntlet : BossRushMode::FullPhGauntlet;
        if (dir != 0) {
            config_.mode = (config_.mode == BossRushMode::Practice) ? gauntlet_mode : BossRushMode::Practice;
        }
    } else {
        const int cur = static_cast<int>(config_.mode);
        config_.mode = static_cast<BossRushMode>(wrap_index(cur, dir, 3));
    }
    if (config_.mode == BossRushMode::Practice && !bosses_.empty()) {
        config_.practice_boss_id = bosses_[practice_index_].boss_id;
    }
}

void BossRushMenuState::cycle_preset(int dir) {
    const int cur = static_cast<int>(config_.preset);
    const auto next = static_cast<DifficultyPreset>(wrap_index(cur, dir, 5));
    const std::string saved_practice = config_.practice_boss_id;
    const bool saved_hud = config_.show_hud_overlay;
    const bool saved_skip_intros = config_.skip_intro_cutscenes;
    const BossOrder saved_order = config_.order;
    const uint32_t saved_seed = config_.shuffle_seed;
    config_ = BossRushConfig::for_preset(config_.mode, next);
    config_.practice_boss_id = saved_practice;
    config_.show_hud_overlay = saved_hud;
    config_.skip_intro_cutscenes = saved_skip_intros;
    config_.order = saved_order;
    config_.shuffle_seed = saved_seed;
}

void BossRushMenuState::cycle_practice_boss(int dir) {
    if (bosses_.empty()) return;
    practice_index_ = static_cast<size_t>(wrap_index(static_cast<int>(practice_index_), dir, static_cast<int>(bosses_.size())));
    config_.practice_boss_id = bosses_[practice_index_].boss_id;
}

void BossRushMenuState::adjust_starting_hearts(int delta) {
    config_.preset = DifficultyPreset::Custom;
    config_.starting_hearts = std::clamp(config_.starting_hearts + delta, 3, 16);
}

void BossRushMenuState::cycle_damage_mult(int dir) {
    config_.preset = DifficultyPreset::Custom;
    constexpr float kMults[] = {1.0f, 2.0f, 4.0f};
    int idx = 0;
    if (config_.incoming_damage_mult >= 4.0f) idx = 2;
    else if (config_.incoming_damage_mult >= 2.0f) idx = 1;
    config_.incoming_damage_mult = kMults[wrap_index(idx, dir, 3)];
}

void BossRushMenuState::toggle_glass_cannon_sword_boost() {
    config_.sword_damage_mult = (config_.sword_damage_mult > 1.0f) ? 1.0f : 1.5f;
}

void BossRushMenuState::cycle_heal_policy(int dir) {
    config_.preset = DifficultyPreset::Custom;
    const int cur = static_cast<int>(config_.heal_between);
    config_.heal_between = static_cast<HealPolicy>(wrap_index(cur, dir, 3));
}

void BossRushMenuState::adjust_potion_count(int delta) {
    config_.preset = DifficultyPreset::Custom;
    config_.potion_count = std::clamp(config_.potion_count + delta, 0, 2);
}

void BossRushMenuState::toggle_skip_intros() {
    config_.skip_intro_cutscenes = !config_.skip_intro_cutscenes;
}

void BossRushMenuState::cycle_order() {
    config_.order = (config_.order == BossOrder::Canonical) ? BossOrder::Shuffled : BossOrder::Canonical;
}

void BossRushMenuState::toggle_auto_supplement() {
    config_.auto_supplement_required = !config_.auto_supplement_required;
}

void BossRushMenuState::toggle_hud_overlay() {
    config_.show_hud_overlay = !config_.show_hud_overlay;
}

BossRushConfig BossRushMenuState::build_config() const {
    BossRushConfig out = config_;
    if (out.mode == BossRushMode::Practice && out.practice_boss_id.empty() && !bosses_.empty()) {
        out.practice_boss_id = bosses_[0].boss_id;
    }
    return out;
}

std::vector<BossRushMenuRow> BossRushMenuState::rows() const {
    std::vector<BossRushMenuRow> out;
    out.push_back({"boss_rush.mode", "Mode", boss_rush_mode_name(config_.mode), true});
    if (config_.mode == BossRushMode::Practice) {
        std::string bname = bosses_.empty() ? "(none)" : bosses_[practice_index_].name;
        out.push_back({"boss_rush.practice_boss", "Boss", bname, !bosses_.empty()});
    }
    out.push_back({"boss_rush.preset", "Difficulty", difficulty_preset_name(config_.preset), true});

    if (config_.preset == DifficultyPreset::GlassCannon) {
        out.push_back({"boss_rush.sword_boost", "1.5x Sword Damage",
                       config_.sword_damage_mult > 1.0f ? "On" : "Off", true});
    }
    if (config_.preset == DifficultyPreset::CurrentSaveLoadout) {
        out.push_back({"boss_rush.auto_supplement", "Auto-Add Missing Tools",
                       config_.auto_supplement_required ? "On" : "Off", true});
    }
    if (config_.preset == DifficultyPreset::Custom) {
        out.push_back({"boss_rush.hearts", "Starting Hearts", std::to_string(config_.starting_hearts), true});
        out.push_back({"boss_rush.damage_mult", "Damage Taken", format_mult(config_.incoming_damage_mult), true});
        out.push_back({"boss_rush.heal_between", "Heal Between Bosses", heal_policy_name(config_.heal_between), true});
        out.push_back({"boss_rush.potions", "Potions", std::to_string(config_.potion_count), true});
    }

    out.push_back({"boss_rush.skip_intros", "Skip Boss Intros", config_.skip_intro_cutscenes ? "On" : "Off", true});
    out.push_back({"boss_rush.order", "Boss Order", boss_order_name(config_.order),
                   config_.mode != BossRushMode::Practice});
    out.push_back({"boss_rush.hud", "Split Timer HUD", config_.show_hud_overlay ? "On" : "Off", true});
    out.push_back({"boss_rush.start", "Start Boss Rush", "Play", true});
    return out;
}

}  // namespace ntr::remaster::boss_rush
