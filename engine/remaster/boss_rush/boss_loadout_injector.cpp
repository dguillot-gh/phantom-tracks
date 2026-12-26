#include "boss_loadout_injector.hpp"

#include <algorithm>

namespace ntr::remaster::boss_rush {

int BossLoadoutInjector::default_ammo_for(const std::string& item) {
    if (item == "bombs") return 20;
    if (item == "bombchus") return 20;
    if (item == "bow" || item == "arrows") return 30;
    if (item == "phantom_sphere" || item == "phantom_hourglass") return 100;
    return 0;
}

bool BossLoadoutInjector::is_companion_token(const std::string& item) {
    return item.rfind("companion_", 0) == 0;
}

void BossLoadoutInjector::apply_companion_and_vehicle(BossLoadoutState& target, const BossManifestEntry& boss,
                                                      LoadoutApplyReport* report) {
    if (!boss.arena_reset_state.companion_state.empty() && boss.arena_reset_state.companion_state != "none") {
        target.companions.insert(boss.arena_reset_state.companion_state);
        if (report) report->companion_configured = true;
    }
    if (boss.arena_reset_state.vehicle_mode == "ship_cannon") {
        target.items.insert("ship_cannon");
        target.ship_hp = target.max_ship_hp;
        if (report) report->vehicle_configured = true;
    } else if (boss.arena_reset_state.vehicle_mode == "spirit_train_cannon") {
        target.items.insert("train_cannon");
        target.train_hp = target.max_train_hp;
        if (report) report->vehicle_configured = true;
    }
}

bool BossLoadoutInjector::has_all_required_items(const BossLoadoutState& loadout, const BossManifestEntry& boss,
                                                   std::vector<std::string>* missing_out) {
    bool all_present = true;
    for (const auto& req : boss.required_items) {
        bool present = loadout.items.count(req) > 0;
        if (!present && req == "ship_hp") present = loadout.ship_hp > 0;
        if (!present && is_companion_token(req)) {
            present = loadout.companions.count(req) > 0;
        }
        if (!present) {
            all_present = false;
            if (missing_out) missing_out->push_back(req);
        }
    }
    return all_present;
}

BossLoadoutState BossLoadoutInjector::build_loadout(const BossLoadoutState& current, const BossManifestEntry& boss,
                                                    const BossRushConfig& config, bool is_first_boss,
                                                    LoadoutApplyReport* report) {
    BossLoadoutState target = current;
    const bool keep_current_gear = (config.preset == DifficultyPreset::CurrentSaveLoadout);
    const bool supplement_required = !keep_current_gear || config.auto_supplement_required;

    // 1. Ensure required progression tools / companions / ammo.
    for (const auto& req : boss.required_items) {
        const bool already_has = target.items.count(req) > 0 ||
                                 (req == "ship_hp" && target.ship_hp > 0) ||
                                 (is_companion_token(req) && target.companions.count(req) > 0);
        if (!already_has) {
            if (supplement_required) {
                if (req == "ship_hp") {
                    target.ship_hp = target.max_ship_hp;
                } else {
                    target.items.insert(req);
                    if (is_companion_token(req)) {
                        target.companions.insert(req);
                        if (report) report->companion_configured = true;
                    }
                }
                if (report) report->injected_required.push_back(req);
            } else {
                if (report) report->missing_required.push_back(req);
                continue;  // do not refill ammo for unowned items
            }
        }
        const int ammo = default_ammo_for(req);
        if (ammo > 0) {
            target.ammo[req] = std::max(target.ammo[req], ammo);
        }
    }

    // 2. Always refill ammo for owned optional items when arena requests it.
    if (boss.arena_reset_state.refill_arena_ammo) {
        for (const auto& opt : boss.optional_items) {
            const int ammo = default_ammo_for(opt);
            if (ammo > 0 && target.items.count(opt) > 0) {
                target.ammo[opt] = std::max(target.ammo[opt], ammo);
            }
        }
        if (target.items.count("bow") > 0) {
            target.ammo["arrows"] = std::max(target.ammo["arrows"], 30);
        }
    }

    // 3. Companion and vehicle state setup.
    apply_companion_and_vehicle(target, boss, report);

    // 4. Difficulty preset hearts, potions, and damage multipliers.
    target.incoming_damage_mult = config.incoming_damage_mult;
    target.sword_damage_mult = config.sword_damage_mult;

    int target_max_hearts = boss.recommended_hearts;
    switch (config.preset) {
        case DifficultyPreset::Standard:
            target_max_hearts = std::clamp(boss.recommended_hearts, 3, 16);
            target.max_quarter_hearts = target_max_hearts * 4;
            target.current_quarter_hearts = target.max_quarter_hearts;
            target.red_potions = 1;
            target.incoming_damage_mult = 1.0f;
            target.sword_damage_mult = 1.0f;
            break;
        case DifficultyPreset::ThreeHeartHero:
            target.max_quarter_hearts = 12;  // 3 hearts locked
            target.current_quarter_hearts = 12;
            target.red_potions = 0;
            target.incoming_damage_mult = 1.0f;
            target.sword_damage_mult = 1.0f;
            break;
        case DifficultyPreset::GlassCannon:
            target.max_quarter_hearts = 4;  // visual 1 heart, locked to 1 quarter-heart (1-hit KO)
            target.current_quarter_hearts = 1;
            target.red_potions = 0;
            target.incoming_damage_mult = 4.0f;
            target.sword_damage_mult = config.sword_damage_mult > 1.0f ? config.sword_damage_mult : 1.0f;
            break;
        case DifficultyPreset::CurrentSaveLoadout:
            // Preserve player's hearts and potions from save, but never spawn at 0 HP on retry.
            if (target.max_quarter_hearts < 4) target.max_quarter_hearts = 12;
            if (target.current_quarter_hearts <= 0) {
                target.current_quarter_hearts = std::min(target.max_quarter_hearts, 12);
            }
            break;
        case DifficultyPreset::Custom: {
            const int clamped_hearts = std::clamp(config.starting_hearts, 3, 16);
            target.max_quarter_hearts = clamped_hearts * 4;
            if (is_first_boss) {
                target.current_quarter_hearts = target.max_quarter_hearts;
            } else {
                switch (config.heal_between) {
                    case HealPolicy::Full:
                        target.current_quarter_hearts = target.max_quarter_hearts;
                        break;
                    case HealPolicy::Half: {
                        const int half = std::max(4, target.max_quarter_hearts / 2);
                        target.current_quarter_hearts =
                            std::min(target.max_quarter_hearts, target.current_quarter_hearts + half);
                        break;
                    }
                    case HealPolicy::None:
                        target.current_quarter_hearts =
                            std::clamp(target.current_quarter_hearts, 1, target.max_quarter_hearts);
                        break;
                }
            }
            target.red_potions = std::clamp(config.potion_count, 0, 2);
            break;
        }
    }

    // 5. Optional boss intro cutscene skip flags.
    if (config.skip_intro_cutscenes) {
        for (const auto& flag : boss.intro_cutscene_skip_flags) {
            target.flags.insert(flag);
        }
        if (report) report->intro_flags_set = !boss.intro_cutscene_skip_flags.empty();
    }

    return target;
}

LoadoutApplyReport BossLoadoutInjector::apply(IGameStateAdapter& adapter, const BossManifestEntry& boss,
                                              const BossRushConfig& config, bool is_first_boss) {
    LoadoutApplyReport report;
    const BossLoadoutState current = adapter.read_loadout();
    const BossLoadoutState next = build_loadout(current, boss, config, is_first_boss, &report);
    adapter.write_loadout(next);

    for (const auto& flag : boss.intro_cutscene_skip_flags) {
        adapter.set_flag(flag, config.skip_intro_cutscenes);
    }
    return report;
}

}  // namespace ntr::remaster::boss_rush
