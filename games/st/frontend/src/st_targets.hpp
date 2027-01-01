#pragma once

#include "item_targets.hpp"

#include <cstdint>
#include <string_view>

namespace st {

// ST item bitmask for data-driven actor/map-object targeting rules.
constexpr uint32_t kStTorch = 0x534B4449u;  // SKDI

enum StItemMask : uint16_t {
    kStItemNone      = 0,
    kStItemBoomerang = 1u << 0,
    kStItemBow       = 1u << 1,
    kStItemBomb      = 1u << 2,
    kStItemWhip      = 1u << 3,
    kStItemWhirlwind = 1u << 4,
};

// Raw actor / map-object record read from ST RAM (via st_prompt.cpp's list walker).
// Read-only: targeting never writes to game RAM.
struct StWorldEntity {
    uint64_t stable_id = 0;         // Unique actor/object pointer or slot key
    uint32_t type_id = 0;           // Actor or MapObject type ID
    bool is_map_object = false;     // False = Actor list, True = MapObject list
    bool is_enemy = false;          // Verified via st_prompt::strikeable
    bool is_boss_large = false;     // Boss/large enemy without verified weak-point offset
    bool hidden = false;            // Invisible / unrevealed secret (never targeted)
    bool done = false;              // Pressed switch, opened chest, pulled prop, dead actor

    // World position in ST units.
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

// One row of ST's verified Section 4 table (populated from st_prompt.cpp & decomp functions).
struct StTargetRule {
    uint32_t type_id = 0;
    bool is_map_object = false;
    ntr::TargetKind kind = ntr::TargetKind::Unknown;
    uint16_t item_mask = kStItemNone;
    float aim_height = 0.75f;
    float max_range = 12.0f;
    bool can_link_pair = false;     // True for whip posts supporting two-point chain/swing
    bool free_aim_only = false;     // True for bosses/large enemies lacking weak-point offset
    const char* name = "";
    const char* source_fn = "";
    bool boss_part = false;         // What its item was seen to work on in a boss's room: all there is to mark there
};

// How far ahead of a moving target each item is aimed, as measured in the game.
ntr::TargetLead st_item_lead(ntr::TargetItemKind item);

// Release support table for ST ("bkie", "bkip", "bkip1").
// When false, "Targets" gracefully falls back to "Item-aware".
bool st_targets_release_supported(std::string_view release_code);

// Convert an ST equipped item ID (from st_aim.hpp) to shared TargetItemKind.
ntr::TargetItemKind st_item_to_target_kind(int st_item_id);

// Convert TargetItemKind to StItemMask bit.
uint16_t st_item_mask(ntr::TargetItemKind kind);

// Look up a verified rule for an ST actor/map-object type_id.
// Returns nullptr for unknown types (which are never targeted).
const StTargetRule* st_find_target_rule(uint32_t type_id, bool is_map_object);

// Return default horizontal reach for an ST item.
float st_item_default_range(ntr::TargetItemKind item);

// Filter and populate ntr::TargetList from raw ST world entities for the active item. `lock_on_id`: the enemy Lock-on is on
// (st_lock.hpp), the first mark; 0: none.
void st_build_target_list(ntr::TargetItemKind item,
                          float link_x, float link_z,
                          const StWorldEntity* entities, int entity_count,
                          ntr::TargetList& out, uint64_t lock_on_id = 0, bool boss_room = false);

} // namespace st
