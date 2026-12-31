// Shared helpers for IGameStateAdapter item identifiers.
#include "game_state_adapter.hpp"

#include <utility>

namespace ntr::remaster::hooks {
namespace {

struct ItemNameEntry {
    ItemId id;
    const char* name;
};

constexpr ItemNameEntry kItemNames[] = {
    {ItemId::None, "none"},
    {ItemId::ProgressiveSword, "progressive_sword"},
    {ItemId::ProgressiveShield, "progressive_shield"},
    {ItemId::Boomerang, "boomerang"},
    {ItemId::Bombs, "bombs"},
    {ItemId::Bow, "bow"},
    {ItemId::Shovel, "shovel"},
    {ItemId::GrapplingHook, "grappling_hook"},
    {ItemId::Hammer, "hammer"},
    {ItemId::Bombchus, "bombchus"},
    {ItemId::Whirlwind, "whirlwind"},
    {ItemId::Whip, "whip"},
    {ItemId::SandWand, "sand_wand"},
    {ItemId::SpiritFlute, "spirit_flute"},
    {ItemId::PhantomHourglass, "phantom_hourglass"},
    {ItemId::SunKey, "sun_key"},
    {ItemId::GhostKey, "ghost_key"},
    {ItemId::KingsKey, "kings_key"},
    {ItemId::Crimsonine, "crimsonine"},
    {ItemId::Azurine, "azurine"},
    {ItemId::Aquanine, "aquanine"},
    {ItemId::SeaChartSW, "sea_chart_sw"},
    {ItemId::SeaChartNW, "sea_chart_nw"},
    {ItemId::SeaChartSE, "sea_chart_se"},
    {ItemId::SeaChartNE, "sea_chart_ne"},
    {ItemId::Cannon, "cannon"},
    {ItemId::SalvageArm, "salvage_arm"},
    {ItemId::FishingRod, "fishing_rod"},
    {ItemId::CycloneSlate, "cyclone_slate"},
    {ItemId::RailMapForest, "rail_map_forest"},
    {ItemId::RailMapSnow, "rail_map_snow"},
    {ItemId::RailMapOcean, "rail_map_ocean"},
    {ItemId::RailMapFire, "rail_map_fire"},
    {ItemId::RailMapSand, "rail_map_sand"},
    {ItemId::TrainCannon, "train_cannon"},
    {ItemId::FreightCar, "freight_car"},
    {ItemId::CompassOfLight, "compass_of_light"},
    {ItemId::BowOfLight, "bow_of_light"},
    {ItemId::LokomoSword, "lokomo_sword"},
    {ItemId::SmallKey, "small_key"},
    {ItemId::BossKey, "boss_key"},
    {ItemId::HeartContainer, "heart_container"},
    {ItemId::ForceGem, "force_gem"},
    {ItemId::TearOfLight, "tear_of_light"},
    {ItemId::PowerGem, "power_gem"},
    {ItemId::WisdomGem, "wisdom_gem"},
    {ItemId::CourageGem, "courage_gem"},
    {ItemId::Stamp, "stamp"},
    {ItemId::GoldenFrog, "golden_frog"},
    {ItemId::ShipPart, "ship_part"},
    {ItemId::TrainPart, "train_part"},
    {ItemId::QuiverUpgrade, "quiver_upgrade"},
    {ItemId::BombBagUpgrade, "bomb_bag_upgrade"},
    {ItemId::BombchuBagUpgrade, "bombchu_bag_upgrade"},
    {ItemId::RupeeGreen, "rupee_green"},
    {ItemId::RupeeBlue, "rupee_blue"},
    {ItemId::RupeeRed, "rupee_red"},
    {ItemId::RupeeBigGreen, "rupee_big_green"},
    {ItemId::RupeeBigRed, "rupee_big_red"},
    {ItemId::RupeeGold, "rupee_gold"},
    {ItemId::RedPotion, "red_potion"},
    {ItemId::PurplePotion, "purple_potion"},
    {ItemId::Treasure, "treasure"},
    {ItemId::SandOfHours, "sand_of_hours"},
};

}  // namespace

const char* item_id_name(ItemId id) {
    for (const auto& entry : kItemNames) {
        if (entry.id == id) return entry.name;
    }
    return "none";
}

ItemId item_id_from_name(const std::string& name) {
    for (const auto& entry : kItemNames) {
        if (name == entry.name) return entry.id;
    }
    return ItemId::None;
}

}  // namespace ntr::remaster::hooks
