#include "st_targets.hpp"

#include <algorithm>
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
    // Only what each item was seen to reach and work on in the game. Chests, rocks, eye switches, windmills, propellers and
    // what the whip holds on to are not here: Item-aware aims at them. (No range of their own: the item's.)
    { 0x54535542u, true, ntr::TargetKind::Breakable, kStItemBoomerang | kStItemBomb | kStItemWhip, 0.40f, 13.5f, false, false, "Pot",            "st_prompt.cpp:obj_verb (TSUB)" },
    { 0x53574854u, true, ntr::TargetKind::Switch,    kStItemBoomerang | kStItemBow | kStItemWhip,  0.50f,  0.0f, false, false, "Crystal switch", "map object SWHT" },
    { kStTorch,    true, ntr::TargetKind::Torch,     kStItemBoomerang,                             0.50f,  0.0f, false, false, "Torch",          "map object SKDI (the boomerang takes its fire along)", true },
    // Fraaz: a throw through a torch and on to him takes its fire, or ice, along.
    { 0x49434253u, false, ntr::TargetKind::Enemy,    kStItemBoomerang,                             1.00f,  0.0f, false, false, "Fraaz",          "actor ICBS", true },
    { 0x46524253u, false, ntr::TargetKind::Enemy,    kStItemWhirlwind,                             1.00f,  0.0f, false, false, "Stagnox",        "actor FRBS (the whirlwind blows the cloud off him)", true },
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

ntr::TargetLead st_item_lead(ntr::TargetItemKind item) {
    // An arrow goes three units in eight frames, the boomerang (drawn first) one in four, the Whirlwind's gust one in nine; a
    // bomb is in the air about as long however far it goes.
    switch (item) {
        case ntr::TargetItemKind::Bow:       return {2.0f, 2.7f};
        case ntr::TargetItemKind::Boomerang: return {12.0f, 4.0f};
        case ntr::TargetItemKind::Bomb:      return {20.0f, 0.0f};
        case ntr::TargetItemKind::Whirlwind: return {8.0f, 9.0f};
        default:                             return {};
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
                          ntr::TargetList& out, uint64_t lock_on_id, bool boss_room) {
    out.clear();
    if (!ntr::ItemTargetEngine::item_uses_targets(item) || !entities || entity_count <= 0) {
        return;
    }

    const uint16_t mask = st_item_mask(item);
    const float default_range = st_item_default_range(item);

    for (int i = 0; i < entity_count; ++i) {
        const StWorldEntity& e = entities[i];
        const float dx = e.world_x - link_x;
        const float dz = e.world_z - link_z;
        // (the boomerang goes round what it is not thrown at: an orb lit already is struck out again, a torch takes its fire)
        if (item == ntr::TargetItemKind::Boomerang && e.stable_id != 0 && !e.hidden && e.is_map_object)
            if (const StTargetRule* rule = st_find_target_rule(e.type_id, true); rule && (rule->kind == ntr::TargetKind::Switch || rule->kind == ntr::TargetKind::Torch))
                out.push_in_way(e.stable_id, dx, dz);
        const bool boomerang_object = item == ntr::TargetItemKind::Boomerang && e.is_map_object;
        if (e.stable_id == 0 || !(e.on_screen || (e.at_edge && boomerang_object)) || e.hidden || e.done) continue;

        const float dist = std::sqrt(dx * dx + dz * dz);

        ntr::TargetCandidate cand{};
        cand.id = e.stable_id;
        cand.screen_x = e.screen_x;
        cand.screen_y = e.screen_y;
        cand.world_dx = dx;
        cand.world_dz = dz;
        cand.dist = dist;
        cand.radius_px = e.radius_px;
        cand.has_aim = item == ntr::TargetItemKind::Bow || item == ntr::TargetItemKind::Boomerang || item == ntr::TargetItemKind::Bomb ||
                      item == ntr::TargetItemKind::Whirlwind;
        cand.aim_x = e.level_x, cand.aim_y = e.level_y;
        // These go to the very place the pen is at, so it has to be on the touch screen, not on a wide picture's sides.
        // (one on the move by the edge is aimed at ahead of itself, past it: then at the edge, as long as it is there itself; the
        // boomerang's reach is some pixels more)
        const float over = item == ntr::TargetItemKind::Boomerang ? 12.0f : 0.0f;
        if (!boomerang_object && (item == ntr::TargetItemKind::Boomerang || item == ntr::TargetItemKind::Bomb) && cand.screen_x >= 2.0f - over && cand.screen_x <= 253.0f + over) cand.aim_x = std::clamp(cand.aim_x, 2.0f, 253.0f);
        const float pen_x = cand.has_aim ? cand.aim_x : cand.screen_x;
        if ((item == ntr::TargetItemKind::Boomerang || item == ntr::TargetItemKind::Bomb || item == ntr::TargetItemKind::Whip) && (pen_x < 2.0f || pen_x > 253.0f) &&
            !(boomerang_object && std::fabs(pen_x - 128.0f) < 128.0f + ntr::kOffPicture)) continue;
        // (but the picture goes along with a boomerang's path: an orb a little off it is marked too, at the edge)
        cand.at_edge = boomerang_object && (!e.on_screen || pen_x < 2.0f || pen_x > 253.0f);
        cand.on_screen = true;
        cand.hidden = e.hidden;
        cand.done = e.done;
        cand.is_lock_target = lock_on_id != 0 && e.stable_id == lock_on_id;

        if (const StTargetRule* rule = st_find_target_rule(e.type_id, e.is_map_object)) {
            if ((rule->item_mask & mask) == 0) continue;
            if (rule->free_aim_only || (boss_room && !rule->boss_part)) continue;
            if (cand.at_edge && rule->kind != ntr::TargetKind::Switch && rule->kind != ntr::TargetKind::Torch) continue;
            cand.boss_part = rule->boss_part;
            const float range = (rule->max_range > 0.0f) ? std::min(rule->max_range, default_range) : default_range;
            if (dist > range) continue;

            cand.kind = rule->kind;
            cand.in_reach = true;
            cand.can_link_pair = rule->can_link_pair && (item == ntr::TargetItemKind::Whip);
            out.push(cand);
        } else if (e.is_enemy && enemy_valid_for_item(item)) {
            if (e.is_boss_large || boss_room) continue;
            if (dist > default_range) continue;

            cand.kind = ntr::TargetKind::Enemy;
            cand.in_reach = true;
            out.push(cand);
        }
        // Unknown kinds are strictly ignored (never targeted).
    }
}

} // namespace st
