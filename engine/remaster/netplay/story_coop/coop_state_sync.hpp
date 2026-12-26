#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ntr::netplay {

// Co-op rules synchronized across the lobby.
// Shared Hearts / DeathLink defaults to OFF per spec.
struct CoopRules {
    bool shared_keys = true;
    bool shared_inventory = true;
    bool shared_wallet = true;   // true: Shared wallet, false: Individual wallet
    bool sync_boss_hp = true;    // Host-authoritative boss HP reconciliation
    bool death_link = false;     // Shared Hearts / DeathLink (default OFF)

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, CoopRules& out);
};

struct BossState {
    uint32_t boss_id = 0;
    uint32_t scene_id = 0;
    int32_t hp = 0;
    int32_t max_hp = 0;
    bool defeated = false;
};

struct SceneObjectKey {
    uint32_t scene_id = 0;
    uint16_t room_id = 0;
    uint16_t object_id = 0;

    bool operator<(const SceneObjectKey& o) const {
        if (scene_id != o.scene_id) return scene_id < o.scene_id;
        if (room_id != o.room_id) return room_id < o.room_id;
        return object_id < o.object_id;
    }
    bool operator==(const SceneObjectKey& o) const {
        return scene_id == o.scene_id && room_id == o.room_id && object_id == o.object_id;
    }
};

// Complete synchronized state for Story Co-op (Track A).
struct CoopWorldState {
    // Progression & Inventory bitmasks
    uint64_t items_mask = 0;         // Tools, upgrades, bottles, boomerangs, bows, etc.
    uint32_t swords_mask = 0;        // Swords & sword upgrades
    uint32_t shields_mask = 0;       // Shields
    uint64_t maps_mask = 0;          // Sea charts (PH) / Rail maps (ST)
    uint64_t vehicle_parts_mask = 0; // Ship parts (PH) / Train parts (ST)
    std::array<uint64_t, 4> story_flags{}; // General story & dungeon progression flags

    // Economy & Dungeon Keys
    uint32_t shared_rupees = 0;
    std::map<uint32_t, uint16_t> small_keys; // dungeon_id -> count
    std::set<uint32_t> boss_keys;            // dungeon_id

    // Scene Events
    std::set<SceneObjectKey> opened_chests;
    std::set<SceneObjectKey> pressed_switches;
    std::set<SceneObjectKey> unlocked_doors;

    // Boss HP state (host-authoritative)
    std::map<uint32_t, BossState> bosses;
};

enum class DeltaOp : uint8_t {
    OrItems = 1,
    OrSwords = 2,
    OrShields = 3,
    OrMaps = 4,
    OrVehicleParts = 5,
    OrStoryFlagWord = 6,
    SetSharedRupees = 7,
    SetSmallKeys = 8,
    UnlockBossKey = 9,
    OpenChest = 10,
    PressSwitch = 11,
    UnlockDoor = 12,
    BossHpDelta = 13,
    BossHpSet = 14,
};

struct StateDeltaEvent {
    DeltaOp op = DeltaOp::OrItems;
    uint32_t a = 0;
    uint32_t b = 0;
    uint64_t value = 0;

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, StateDeltaEvent& out);
};

struct DeathLinkEvent {
    uint8_t victim_player_id = 0;
    std::string victim_name;
    uint32_t scene_id = 0;

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, DeathLinkEvent& out);
};

// Manages Story Co-op state convergence over the reliable ordered channel.
class CoopStateSync {
public:
    explicit CoopStateSync(bool is_host = false);

    void set_host(bool is_host) { is_host_ = is_host; }
    bool is_host() const { return is_host_; }
    void set_rules(const CoopRules& rules) { rules_ = rules; }
    const CoopRules& rules() const { return rules_; }
    const CoopWorldState& state() const { return state_; }

    // Apply a local or remote delta respecting CoopRules and host-authoritative boss HP.
    // Returns true if state changed and (if from_local) the delta should be broadcast.
    bool apply_delta(const StateDeltaEvent& delta, bool from_local, StateDeltaEvent* out_authoritative = nullptr);

    // Local convenience mutators returning the generated delta (if allowed by rules).
    bool mark_item_obtained(uint64_t bit, StateDeltaEvent& out_delta);
    bool mark_sword_obtained(uint32_t bit, StateDeltaEvent& out_delta);
    bool mark_shield_obtained(uint32_t bit, StateDeltaEvent& out_delta);
    bool mark_map_obtained(uint64_t bit, StateDeltaEvent& out_delta);
    bool mark_vehicle_part_obtained(uint64_t bit, StateDeltaEvent& out_delta);
    bool set_story_flag(uint32_t word_index, uint64_t bit, StateDeltaEvent& out_delta);
    bool add_rupees(int32_t delta, StateDeltaEvent& out_delta);
    bool set_small_keys(uint32_t dungeon_id, uint16_t count, StateDeltaEvent& out_delta);
    bool unlock_boss_key(uint32_t dungeon_id, StateDeltaEvent& out_delta);
    bool open_chest(uint32_t scene_id, uint16_t room_id, uint16_t chest_id, StateDeltaEvent& out_delta);
    bool press_switch(uint32_t scene_id, uint16_t room_id, uint16_t switch_id, StateDeltaEvent& out_delta);
    bool unlock_door(uint32_t scene_id, uint16_t room_id, uint16_t door_id, StateDeltaEvent& out_delta);
    bool register_boss(uint32_t boss_id, uint32_t scene_id, int32_t max_hp);
    bool damage_boss(uint32_t boss_id, int32_t damage, StateDeltaEvent& out_delta);

    // Full snapshot serialization for late-joining players.
    void encode_snapshot(std::vector<uint8_t>& out) const;
    bool decode_snapshot(const uint8_t* data, size_t size);

    void clear();

private:
    bool is_host_ = false;
    CoopRules rules_;
    CoopWorldState state_;
};

}  // namespace ntr::netplay
