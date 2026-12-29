#include "ph_targets.hpp"

#include <cmath>
#include <cstddef>

namespace ph {

namespace {

// Verified PH release support table.
// Helium: flip a release's supported flag to true once its actor/object list addresses
// are verified in games/ph/frontend/config/<release>/functions.txt.
struct ReleaseSupport {
    std::string_view code;
    bool supported;
};

constexpr ReleaseSupport kPhReleases[] = {
    {"azee", true},  // US Phantom Hourglass (primary address table in ph_prompt.cpp)
    {"azep", true},  // EU Phantom Hourglass (verify offsets against ph_prompt.cpp; set false if unverified)
};

// Placeholder-free, data-driven PH object/actor rule table.
// IMPORTANT: Never guess numeric ActorType / MapObjectType IDs.
// Helium wires the exact verified numeric IDs from ph_prompt.cpp and zeldaret/ph
// actor/map-object hit-handler functions into this table.
// Living enemies verified via ph_prompt::is_enemy are handled directly in ph_build_target_list
// (unless flagged is_boss_large without a verified weak-point offset).
constexpr PhTargetRule kPhRules[] = {
    // Verified map-object types from games/ph/frontend/src/ph_prompt.cpp (map_verb, kPost, kPullHandle, wide_chest, kObjectTap).
    {  2, true, ntr::TargetKind::Breakable, kPhItemBomb,                                     0.35f,  7.5f, false, false, "Rock",           "ph_prompt.cpp:map_verb" },
    {  3, true, ntr::TargetKind::Breakable, kPhItemBoomerang | kPhItemBomb | kPhItemHammer,  0.35f, 13.5f, false, false, "Pot",            "ph_prompt.cpp:map_verb" },
    {  6, true, ntr::TargetKind::Torch,     kPhItemBoomerang,                                0.70f, 13.5f, false, false, "Torch",          "ph_prompt.cpp:map_verb" },
    { 10, true, ntr::TargetKind::Chest,     kPhItemHook,                                     0.50f, 12.0f, false, false, "Treasure Chest", "ph_prompt.cpp:map_verb" },
    { 14, true, ntr::TargetKind::Breakable, kPhItemBoomerang | kPhItemBomb | kPhItemHammer,  0.35f, 13.5f, false, false, "Pot",            "ph_prompt.cpp:map_verb" },
    { 25, true, ntr::TargetKind::Post,      kPhItemHook | kPhItemHammer,                     0.65f, 12.0f, true,  false, "Grapple Post",   "ph_prompt.cpp:kPost/is_post" },
    { 53, true, ntr::TargetKind::Breakable, kPhItemBoomerang | kPhItemBomb | kPhItemHammer,  0.35f, 13.5f, false, false, "Barrel",         "ph_prompt.cpp:map_verb" },
    { 71, true, ntr::TargetKind::Pullable,  kPhItemHook,                                     0.55f, 12.0f, false, false, "Pull Handle",    "ph_prompt.cpp:kPullHandle" },
    { 90, true, ntr::TargetKind::Chest,     kPhItemHook,                                     0.70f, 12.0f, false, false, "Big Chest",      "ph_prompt.cpp:wide_chest" },
    { 91, true, ntr::TargetKind::Chest,     kPhItemHook,                                     0.70f, 12.0f, false, false, "Boss Chest",     "ph_prompt.cpp:wide_chest" },
    {144, true, ntr::TargetKind::Post,      kPhItemHook,                                     0.65f, 12.0f, true,  false, "Boss Post",      "ph_prompt.cpp:kPost" },
    {0xFFFFFFFFu, false, ntr::TargetKind::Unknown, kPhItemNone, 0.0f, 0.0f, false, false, "sentinel", ""},
};

bool enemy_valid_for_item(ntr::TargetItemKind item) {
    switch (item) {
        case ntr::TargetItemKind::Boomerang:
        case ntr::TargetItemKind::Bow:
        case ntr::TargetItemKind::Bomb:
        case ntr::TargetItemKind::GrappleHook:
        case ntr::TargetItemKind::Hammer:
            return true;
        default:
            return false;
    }
}

} // namespace

bool ph_targets_release_supported(std::string_view release_code) {
    for (const auto& r : kPhReleases) {
        if (r.code == release_code) return r.supported;
    }
    return false;
}

ntr::TargetItemKind ph_item_to_target_kind(int ph_item_id) {
    switch (ph_item_id) {
        case 2:  return ntr::TargetItemKind::Boomerang;    // ph::aim::kBoomerang
        case 3:  return ntr::TargetItemKind::Shovel;       // ph::aim::kShovel
        case 4:  return ntr::TargetItemKind::Bomb;         // ph::aim::kBombBag
        case 5:  return ntr::TargetItemKind::Bow;          // ph::aim::kBow
        case 6:  return ntr::TargetItemKind::GrappleHook;  // ph::aim::kGrapplingHook
        case 7:  return ntr::TargetItemKind::Bombchu;      // ph::aim::kBombchuBag
        case 8:  return ntr::TargetItemKind::Hammer;       // ph::aim::kHammer
        default: return ntr::TargetItemKind::None;
    }
}

uint16_t ph_item_mask(ntr::TargetItemKind kind) {
    switch (kind) {
        case ntr::TargetItemKind::Boomerang:   return kPhItemBoomerang;
        case ntr::TargetItemKind::Bow:         return kPhItemBow;
        case ntr::TargetItemKind::Bomb:        return kPhItemBomb;
        case ntr::TargetItemKind::GrappleHook: return kPhItemHook;
        case ntr::TargetItemKind::Hammer:      return kPhItemHammer;
        default:                               return kPhItemNone;
    }
}

float ph_item_default_range(ntr::TargetItemKind item) {
    switch (item) {
        case ntr::TargetItemKind::Bow:         return 18.0f;
        case ntr::TargetItemKind::Boomerang:   return 13.5f;
        case ntr::TargetItemKind::GrappleHook: return 12.0f;
        case ntr::TargetItemKind::Bomb:        return 7.5f;  // Only mark if within throw reach
        case ntr::TargetItemKind::Hammer:      return 3.5f;  // Melee strike reach
        default:                               return 0.0f;
    }
}

const PhTargetRule* ph_find_target_rule(uint32_t type_id, bool is_map_object) {
    for (const auto& rule : kPhRules) {
        if (rule.kind == ntr::TargetKind::Unknown) continue;
        if (rule.type_id == type_id && rule.is_map_object == is_map_object) {
            return &rule;
        }
    }
    return nullptr;
}

void ph_build_target_list(ntr::TargetItemKind item,
                          float link_x, float link_z,
                          uint64_t lock_on_id,
                          const PhWorldEntity* entities, int entity_count,
                          ntr::TargetList& out) {
    out.clear();
    if (!ntr::ItemTargetEngine::item_uses_targets(item) || !entities || entity_count <= 0) {
        return;
    }

    const uint16_t mask = ph_item_mask(item);
    const float default_range = ph_item_default_range(item);

    for (int i = 0; i < entity_count; ++i) {
        const PhWorldEntity& e = entities[i];
        if (e.stable_id == 0 || !e.on_screen || e.hidden || e.done) continue;

        const float dx = e.world_x - link_x;
        const float dz = e.world_z - link_z;
        const float dist = std::sqrt(dx * dx + dz * dz);

        ntr::TargetCandidate cand{};
        cand.id = e.stable_id;
        cand.screen_x = e.screen_x;
        cand.screen_y = e.screen_y;
        cand.world_dx = dx;
        cand.world_dz = dz;
        cand.dist = dist;
        cand.radius_px = e.radius_px;
        cand.on_screen = e.on_screen;
        cand.hidden = e.hidden;
        cand.done = e.done;
        cand.is_lock_target = (lock_on_id != 0 && e.stable_id == lock_on_id);

        if (const PhTargetRule* rule = ph_find_target_rule(e.type_id, e.is_map_object)) {
            if ((rule->item_mask & mask) == 0) continue;
            if (rule->free_aim_only) continue;
            const float range = (rule->max_range > 0.0f) ? rule->max_range : default_range;
            if (dist > range) continue;

            cand.kind = rule->kind;
            cand.in_reach = true;
            cand.can_link_pair = rule->can_link_pair && (item == ntr::TargetItemKind::GrappleHook);
            out.push(cand);
        } else if (e.is_enemy && enemy_valid_for_item(item)) {
            // Bosses / large enemies without a verified weak-point offset stay in free aim.
            if (e.is_boss_large) continue;
            if (dist > default_range && !cand.is_lock_target) continue;

            cand.kind = ntr::TargetKind::Enemy;
            cand.in_reach = true;
            out.push(cand);
        }
        // Unknown kinds are strictly ignored (never targeted).
    }
}

} // namespace ph
