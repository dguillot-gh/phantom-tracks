#pragma once

#include "item_targets.hpp"

#include <cstdint>
#include <string_view>

namespace ph {

// PH item bitmask for data-driven actor/map-object targeting rules.
enum PhItemMask : uint16_t {
    kPhItemNone      = 0,
    kPhItemBoomerang = 1u << 0,
    kPhItemBow       = 1u << 1,
    kPhItemBomb      = 1u << 2,
    kPhItemHook      = 1u << 3,
    kPhItemHammer    = 1u << 4,
};

// Raw actor / map-object record read from PH RAM (via ph_prompt.cpp's list walker).
// Read-only: targeting never writes to game RAM.
struct PhWorldEntity {
    uint64_t stable_id = 0;         // Unique actor/object pointer or slot key
    uint32_t type_id = 0;           // ActorType or MapObjectType ID
    bool is_map_object = false;     // False = Actor list, True = MapObject list
    bool is_enemy = false;          // Verified via ph_prompt::is_enemy
    bool is_boss_large = false;     // Boss/large enemy without verified weak-point offset
    bool hidden = false;            // Invisible / unrevealed secret (never targeted)
    bool done = false;              // Pressed switch, opened chest, hammered post, dead actor

    // World position in PH fixed/float units.
    float world_x = 0.0f;
    float world_y = 0.0f;
    float world_z = 0.0f;

    // Projected screen position at entity's aim height (middle, not feet).
    float screen_x = 0.0f;
    float screen_y = 0.0f;
    bool on_screen = false;
    float radius_px = 12.0f;
    float level_x = 0.0f;           // The same place at the height Link shoots and throws from: the game takes a touch
    float level_y = 0.0f;           // for a point on that level, so this is where the pen goes for those
    bool at_edge = false;           // A map object off the picture, but not far: (screen_x, screen_y) is the picture's edge
};

// One row of PH's verified Section 4 table (populated from ph_prompt.cpp & decomp functions).
struct PhTargetRule {
    uint32_t type_id = 0;
    bool is_map_object = false;
    ntr::TargetKind kind = ntr::TargetKind::Unknown;
    uint16_t item_mask = kPhItemNone;
    float aim_height = 0.75f;       // Vertical offset above feet (middle of target)
    float max_range = 12.0f;        // Maximum effective horizontal range
    bool can_link_pair = false;     // True for grappling posts that chain into a rope
    bool free_aim_only = false;     // True for bosses/large enemies lacking weak-point offset
    const char* name = "";
    const char* source_fn = "";     // Function in functions.txt / decomp proving this row
    bool boss_part = false;         // A boss's part the item was seen to work on: all there is to mark in a boss's room
};

// Release support table for PH ("azee", "azep").
// Returns true only when the release has verified actor/object list addresses.
// When false, "Targets" gracefully falls back to "Item-aware".
bool ph_targets_release_supported(std::string_view release_code);

// Convert a PH equipped item ID (from ph_aim.hpp) to shared TargetItemKind.
// Shovel and Bombchu return Shovel / Bombchu (no targets).
// How far ahead of a moving target each item is aimed, as measured in the game.
ntr::TargetLead ph_item_lead(ntr::TargetItemKind item);
ntr::TargetItemKind ph_item_to_target_kind(int ph_item_id);

// Convert TargetItemKind to PhItemMask bit.
uint16_t ph_item_mask(ntr::TargetItemKind kind);

// Look up a verified rule for a PH actor/map-object type_id.
// Returns nullptr for unknown types (which are never targeted).
const PhTargetRule* ph_find_target_rule(uint32_t type_id, bool is_map_object);

// Return default horizontal reach for a PH item (in PH world units).
float ph_item_default_range(ntr::TargetItemKind item);

// Filter and populate ntr::TargetList from raw PH world entities for the active item.
// If lock_on_id != 0 (PH Lock-on active), that enemy is marked is_lock_target = true.
// boss_room: only the boss's own parts that are in the table (the rest of a boss is aimed at by the player).
void ph_build_target_list(ntr::TargetItemKind item,
                          float link_x, float link_z,
                          uint64_t lock_on_id,
                          const PhWorldEntity* entities, int entity_count,
                          ntr::TargetList& out, bool boss_room = false);

} // namespace ph
