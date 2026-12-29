#include "st_targets.hpp"

#include <cmath>

namespace st {

namespace {

// Verified ST release support table.
// Helium: set supported = true only for releases whose actor/object list addresses
// are verified in games/st/frontend/config/<release>/functions.txt.
struct ReleaseSupport {
    std::string_view code;
    bool supported;
};

constexpr ReleaseSupport kStReleases[] = {
    {"bkie",  true},  // US Spirit Tracks (primary address table in st_prompt.cpp)
    {"bkip",  true},  // EU Spirit Tracks rev 0 (verify in st_prompt.cpp; set false if unverified)
    {"bkip1", true},  // EU Spirit Tracks rev 1 (verify in st_prompt.cpp; set false if unverified)
};

// Data-driven ST actor/map-object rule table.
// IMPORTANT: Never guess numeric Actor/MapObject type IDs.
// Helium populates exact verified IDs from st_prompt.cpp and zeldaret/st functions.
constexpr StTargetRule kStRules[] = {
    // Verified FourCC map-object IDs from games/st/frontend/src/st_prompt.cpp (obj_verb).
    // Whip posts, whip handles, windmills, switches, torches, and cracked walls are not yet verified here
    // and are listed under "Needs measuring".
    { 0x54524553u, true, ntr::TargetKind::Chest,     kStItemWhip,                                 0.50f, 10.5f, false, false, "Treasure Chest", "st_prompt.cpp:obj_verb (TRES)" },
    { 0x54524C53u, true, ntr::TargetKind::Chest,     kStItemWhip,                                 0.50f, 10.5f, false, false, "Treasure Chest", "st_prompt.cpp:obj_verb (TRLS)" },
    { 0x53544E45u, true, ntr::TargetKind::Breakable, kStItemBomb,                                 0.40f,  7.5f, false, false, "Rock",           "st_prompt.cpp:obj_verb (STNE)" },
    { 0x54535542u, true, ntr::TargetKind::Breakable, kStItemBoomerang | kStItemBomb | kStItemWhip, 0.40f, 13.5f, false, false, "Pot",            "st_prompt.cpp:obj_verb (TSUB)" },
    {0xFFFFFFFFu, false, ntr::TargetKind::Unknown, kStItemNone, 0.0f, 0.0f, false, false, "sentinel", ""},
};

bool enemy_valid_for_item(ntr::TargetItemKind item) {
    switch (item) {
        case ntr::TargetItemKind::Boomerang:
        case ntr::TargetItemKind::Bow:
        case ntr::TargetItemKind::Bomb:
        case ntr::TargetItemKind::Whip:
        case ntr::TargetItemKind::Whirlwind:
            return true;
        default:
            return false;
    }
}

} // namespace

bool st_targets_release_supported(std::string_view release_code) {
    for (const auto& r : kStReleases) {
        if (r.code == release_code) return r.supported;
    }
    return false;
}

ntr::TargetItemKind st_item_to_target_kind(int st_item_id) {
    switch (st_item_id) {
        case 0:  return ntr::TargetItemKind::Whirlwind;  // st::aim::kWhirlwind
        case 1:  return ntr::TargetItemKind::Boomerang;  // st::aim::kBoomerang
        case 2:  return ntr::TargetItemKind::Whip;       // st::aim::kWhip
        case 3:  return ntr::TargetItemKind::Bow;        // st::aim::kBow
        case 4:  return ntr::TargetItemKind::Bomb;       // st::aim::kBombs
        case 5:  return ntr::TargetItemKind::Sand;       // st::aim::kSandRod
        default: return ntr::TargetItemKind::None;
    }
}

uint16_t st_item_mask(ntr::TargetItemKind kind) {
    switch (kind) {
        case ntr::TargetItemKind::Boomerang: return kStItemBoomerang;
        case ntr::TargetItemKind::Bow:       return kStItemBow;
        case ntr::TargetItemKind::Bomb:      return kStItemBomb;
        case ntr::TargetItemKind::Whip:      return kStItemWhip;
        case ntr::TargetItemKind::Whirlwind: return kStItemWhirlwind;
        default:                             return kStItemNone;
    }
}

float st_item_default_range(ntr::TargetItemKind item) {
    switch (item) {
        case ntr::TargetItemKind::Bow:       return 18.0f;
        case ntr::TargetItemKind::Boomerang: return 13.5f;
        case ntr::TargetItemKind::Whirlwind: return 11.5f;
        case ntr::TargetItemKind::Whip:      return 10.5f;
        case ntr::TargetItemKind::Bomb:      return 7.5f;
        default:                             return 0.0f;
    }
}

const StTargetRule* st_find_target_rule(uint32_t type_id, bool is_map_object) {
    for (const auto& rule : kStRules) {
        if (rule.kind == ntr::TargetKind::Unknown) continue;
        if (rule.type_id == type_id && rule.is_map_object == is_map_object) {
            return &rule;
        }
    }
    return nullptr;
}

void st_build_target_list(ntr::TargetItemKind item,
                          float link_x, float link_z,
                          const StWorldEntity* entities, int entity_count,
                          ntr::TargetList& out) {
    out.clear();
    if (!ntr::ItemTargetEngine::item_uses_targets(item) || !entities || entity_count <= 0) {
        return;
    }

    const uint16_t mask = st_item_mask(item);
    const float default_range = st_item_default_range(item);

    for (int i = 0; i < entity_count; ++i) {
        const StWorldEntity& e = entities[i];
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

        if (const StTargetRule* rule = st_find_target_rule(e.type_id, e.is_map_object)) {
            if ((rule->item_mask & mask) == 0) continue;
            if (rule->free_aim_only) continue;
            const float range = (rule->max_range > 0.0f) ? rule->max_range : default_range;
            if (dist > range) continue;

            cand.kind = rule->kind;
            cand.in_reach = true;
            cand.can_link_pair = rule->can_link_pair && (item == ntr::TargetItemKind::Whip);
            out.push(cand);
        } else if (e.is_enemy && enemy_valid_for_item(item)) {
            if (e.is_boss_large) continue;
            if (dist > default_range) continue;

            cand.kind = ntr::TargetKind::Enemy;
            cand.in_reach = true;
            out.push(cand);
        }
        // Unknown kinds are strictly ignored (never targeted).
    }
}

} // namespace st
