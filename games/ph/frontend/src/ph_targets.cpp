#include "ph_targets.hpp"

#include <algorithm>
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
    // Only what each item was seen to reach and work on in the game. Rocks, chests, barrels, pull handles and the other
    // kind of pot (3) are not here: Item-aware aims at them. (No range of their own: the item's.)
    { 14, true, ntr::TargetKind::Breakable, kPhItemBoomerang | kPhItemBomb | kPhItemHammer,  0.35f, 13.5f, false, false, "Pot",            "ph_prompt.cpp:map_verb" },
    { 25, true, ntr::TargetKind::Post,      kPhItemHook,                                     0.65f, 12.0f, true,  false, "Grapple Post",   "ph_prompt.cpp:kPost/is_post", true },  // (Gleeok: the rope between two of his sends his balls back)
    { 16, true, ntr::TargetKind::Switch,    kPhItemBoomerang | kPhItemBow | kPhItemBomb | kPhItemHook | kPhItemHammer, 0.4f, 0.0f, false, false, "Crystal switch", "map type 16" },
    { 59, true, ntr::TargetKind::Torch,     kPhItemBoomerang,                                0.4f,  0.0f, false, false, "Torch",          "map type 59 (the boomerang takes its fire along)" },
    { 62, true, ntr::TargetKind::Switch,    kPhItemBow,                                      0.4f,  0.0f, false, false, "Wall eye",       "map type 62 (the boomerang and the hook only bounce off it)" },
    { 0x4D544748u, false, ntr::TargetKind::Enemy, kPhItemBow,                                0.5f,  0.0f, false, false, "Shooting range ghost", "actor MTGH" },
    // The bosses' parts (the game does not count them as enemies). Blaaz in three: a throw through all of them in their order
    // joins him, any other only knocks them about.
    { 0x46425331u, false, ntr::TargetKind::Enemy, kPhItemBoomerang,                          0.5f,  0.0f, false, false, "Blaaz's part",  "actor FBS1", true },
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

ntr::TargetLead ph_item_lead(ntr::TargetItemKind item) {
    // An arrow goes three units in eight frames, the boomerang (drawn first) one in four; a bomb is in the air about as long however far
    // it goes.
    switch (item) {
        case ntr::TargetItemKind::Bow:       return {2.0f, 2.7f};
        case ntr::TargetItemKind::Boomerang: return {12.0f, 4.0f};
        case ntr::TargetItemKind::Bomb:      return {20.0f, 0.0f};
        case ntr::TargetItemKind::GrappleHook: return {2.0f, 1.6f};
        default:                             return {};
    }
}

float ph_item_default_range(ntr::TargetItemKind item) {
    switch (item) {
        case ntr::TargetItemKind::Bow:         return 18.0f;
        case ntr::TargetItemKind::Boomerang:   return 13.5f;
        case ntr::TargetItemKind::GrappleHook: return 12.0f;
        case ntr::TargetItemKind::Bomb:        return 7.5f;  // Only mark if within throw reach
        case ntr::TargetItemKind::Hammer:      return 8.0f;  // Ciela takes it there: about the screen's half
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
                          ntr::TargetList& out, bool boss_room) {
    out.clear();
    if (!ntr::ItemTargetEngine::item_uses_targets(item) || !entities || entity_count <= 0) {
        return;
    }

    const uint16_t mask = ph_item_mask(item);
    const float default_range = ph_item_default_range(item);

    for (int i = 0; i < entity_count; ++i) {
        const PhWorldEntity& e = entities[i];
        const float dx = e.world_x - link_x;
        const float dz = e.world_z - link_z;
        // (the boomerang goes round what it is not thrown at: an orb lit already is struck out again, a torch takes its fire)
        if (item == ntr::TargetItemKind::Boomerang && e.stable_id != 0 && !e.hidden && e.is_map_object)
            if (const PhTargetRule* rule = ph_find_target_rule(e.type_id, true); rule && (rule->kind == ntr::TargetKind::Switch || rule->kind == ntr::TargetKind::Torch))
                out.push_in_way(e.stable_id, dx, dz);
        // (a boss in parts is struck in an order: one whose turn comes later is passed by until then. They are wider, and move)
        if (item == ntr::TargetItemKind::Boomerang && boss_room && e.stable_id != 0 && !e.hidden && !e.is_map_object)
            if (const PhTargetRule* rule = ph_find_target_rule(e.type_id, false); rule && rule->boss_part) out.push_in_way(e.stable_id, dx, dz, 0.3f);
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
        cand.has_aim = item == ntr::TargetItemKind::Bow || item == ntr::TargetItemKind::Boomerang || item == ntr::TargetItemKind::Bomb;
        cand.aim_x = e.level_x, cand.aim_y = e.level_y;
        // These go to the very place the pen is at, so it has to be on the touch screen, not on a wide picture's sides.
        // (one on the move by the edge is aimed at ahead of itself, past it: then at the edge, as long as it is there itself; the
        // boomerang's reach is some pixels more)
        const float over = item == ntr::TargetItemKind::Boomerang ? 12.0f : 0.0f;
        if (!boomerang_object && (item == ntr::TargetItemKind::Boomerang || item == ntr::TargetItemKind::Bomb) && cand.screen_x >= 2.0f - over && cand.screen_x <= 253.0f + over) cand.aim_x = std::clamp(cand.aim_x, 2.0f, 253.0f);
        const float pen_x = cand.has_aim ? cand.aim_x : cand.screen_x;
        if ((item == ntr::TargetItemKind::Boomerang || item == ntr::TargetItemKind::Bomb || item == ntr::TargetItemKind::Hammer) && (pen_x < 2.0f || pen_x > 253.0f) &&
            !(boomerang_object && std::fabs(pen_x - 128.0f) < 128.0f + ntr::kOffPicture)) continue;
        // (but the picture goes along with a boomerang's path: an orb a little off it is marked too, at the edge)
        cand.at_edge = boomerang_object && (!e.on_screen || pen_x < 2.0f || pen_x > 253.0f);
        cand.on_screen = true;
        cand.hidden = e.hidden;
        cand.done = e.done;
        cand.is_lock_target = (lock_on_id != 0 && e.stable_id == lock_on_id);

        if (const PhTargetRule* rule = ph_find_target_rule(e.type_id, e.is_map_object)) {
            if ((rule->item_mask & mask) == 0) continue;
            if (rule->free_aim_only || (boss_room && !rule->boss_part)) continue;
            if (cand.at_edge && rule->kind != ntr::TargetKind::Switch && rule->kind != ntr::TargetKind::Torch) continue;
            cand.boss_part = rule->boss_part;
            const float range = (rule->max_range > 0.0f) ? std::min(rule->max_range, default_range) : default_range;
            if (dist > range) continue;

            cand.kind = rule->kind;
            cand.in_reach = true;
            cand.can_link_pair = rule->can_link_pair && (item == ntr::TargetItemKind::GrappleHook);
            out.push(cand);
        } else if (e.is_enemy && enemy_valid_for_item(item)) {
            // Bosses / large enemies without a verified weak-point offset stay in free aim.
            if (e.is_boss_large || boss_room) continue;
            if (dist > default_range && !cand.is_lock_target) continue;

            cand.kind = ntr::TargetKind::Enemy;
            cand.in_reach = true;
            out.push(cand);
        }
        // Unknown kinds are strictly ignored (never targeted).
    }
}

} // namespace ph
