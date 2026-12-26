// Pre-run configuration menu and Practice Mode boss picker model.
// Shared across PC (menu_model) and Android (MenuRows / GameMenu).
#pragma once

#include <string>
#include <vector>

#include "boss_rush_types.hpp"

namespace ntr::remaster::boss_rush {

struct BossRushMenuRow {
    std::string key;
    std::string label;
    std::string value_text;
    bool enabled = true;
};

class BossRushMenuState {
public:
    BossRushMenuState();

    void set_game_manifest(const BossManifest& manifest);
    void cycle_mode(int dir);
    void cycle_preset(int dir);
    void cycle_practice_boss(int dir);
    void adjust_starting_hearts(int delta);
    void cycle_damage_mult(int dir);
    void toggle_glass_cannon_sword_boost();
    void cycle_heal_policy(int dir);
    void adjust_potion_count(int delta);
    void toggle_skip_intros();
    void cycle_order();
    void toggle_auto_supplement();
    void toggle_hud_overlay();

    BossRushConfig build_config() const;
    std::vector<BossRushMenuRow> rows() const;

    const BossRushConfig& config() const { return config_; }
    size_t practice_boss_index() const { return practice_index_; }

private:
    BossRushConfig config_;
    std::vector<BossManifestEntry> bosses_;
    size_t practice_index_ = 0;
};

}  // namespace ntr::remaster::boss_rush
