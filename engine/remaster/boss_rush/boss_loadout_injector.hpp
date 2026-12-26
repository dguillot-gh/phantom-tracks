// Guarantees required tools, ammo, companion states, and difficulty rules before warping into a boss arena.
#pragma once

#include <string>
#include <vector>

#include "boss_rush_types.hpp"

namespace ntr::remaster::boss_rush {

struct LoadoutApplyReport {
    std::vector<std::string> injected_required;
    std::vector<std::string> missing_required;  // non-empty only if CurrentSaveLoadout disables auto-supplement
    bool companion_configured = false;
    bool vehicle_configured = false;
    bool intro_flags_set = false;
};

class BossLoadoutInjector {
public:
    // Computes the target loadout for entering `boss` under `config`.
    // When `is_first_boss` is false, `heal_between` controls HP recovery between gauntlet fights.
    static BossLoadoutState build_loadout(const BossLoadoutState& current, const BossManifestEntry& boss,
                                          const BossRushConfig& config, bool is_first_boss,
                                          LoadoutApplyReport* report = nullptr);

    // Applies the computed loadout and optional intro-skip flags through `adapter`.
    static LoadoutApplyReport apply(IGameStateAdapter& adapter, const BossManifestEntry& boss,
                                    const BossRushConfig& config, bool is_first_boss);

    // Returns true if `loadout` contains every item in `boss.required_items`.
    static bool has_all_required_items(const BossLoadoutState& loadout, const BossManifestEntry& boss,
                                       std::vector<std::string>* missing_out = nullptr);

private:
    static int default_ammo_for(const std::string& item);
    static bool is_companion_token(const std::string& item);
    static void apply_companion_and_vehicle(BossLoadoutState& target, const BossManifestEntry& boss,
                                            LoadoutApplyReport* report);
};

}  // namespace ntr::remaster::boss_rush
