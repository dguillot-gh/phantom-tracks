#include "coop_state_sync.hpp"

#include <algorithm>
#include <cstring>

#include "../transport/netplay_protocol.hpp"

namespace ntr::netplay {

void CoopRules::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    uint8_t flags = 0;
    if (shared_keys) flags |= 1u << 0;
    if (shared_inventory) flags |= 1u << 1;
    if (shared_wallet) flags |= 1u << 2;
    if (sync_boss_hp) flags |= 1u << 3;
    if (death_link) flags |= 1u << 4;
    w.write_u8(flags);
}

bool CoopRules::decode(const uint8_t* data, size_t size, CoopRules& out) {
    ByteReader r(data, size);
    uint8_t flags = 0;
    if (!r.read_u8(flags)) return false;
    out.shared_keys = (flags & (1u << 0)) != 0;
    out.shared_inventory = (flags & (1u << 1)) != 0;
    out.shared_wallet = (flags & (1u << 2)) != 0;
    out.sync_boss_hp = (flags & (1u << 3)) != 0;
    out.death_link = (flags & (1u << 4)) != 0;
    return true;
}

void StateDeltaEvent::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    w.write_u8(static_cast<uint8_t>(op));
    w.write_u32(a);
    w.write_u32(b);
    w.write_u64(value);
}

bool StateDeltaEvent::decode(const uint8_t* data, size_t size, StateDeltaEvent& out) {
    ByteReader r(data, size);
    uint8_t op_raw = 0;
    if (!r.read_u8(op_raw)) return false;
    if (!r.read_u32(out.a)) return false;
    if (!r.read_u32(out.b)) return false;
    if (!r.read_u64(out.value)) return false;
    out.op = static_cast<DeltaOp>(op_raw);
    return true;
}

void DeathLinkEvent::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    w.write_u8(victim_player_id);
    w.write_string(victim_name, kMaxNicknameLength);
    w.write_u32(scene_id);
}

bool DeathLinkEvent::decode(const uint8_t* data, size_t size, DeathLinkEvent& out) {
    ByteReader r(data, size);
    if (!r.read_u8(out.victim_player_id)) return false;
    if (!r.read_string(out.victim_name, kMaxNicknameLength)) return false;
    if (!r.read_u32(out.scene_id)) return false;
    return true;
}

CoopStateSync::CoopStateSync(bool is_host) : is_host_(is_host) {}

bool CoopStateSync::apply_delta(const StateDeltaEvent& d, bool from_local, StateDeltaEvent* out_authoritative) {
    (void)from_local;
    switch (d.op) {
        case DeltaOp::OrItems: {
            if (!rules_.shared_inventory) return false;
            const uint64_t next = state_.items_mask | d.value;
            if (next == state_.items_mask) return false;
            state_.items_mask = next;
            return true;
        }
        case DeltaOp::OrSwords: {
            if (!rules_.shared_inventory) return false;
            const uint32_t next = state_.swords_mask | static_cast<uint32_t>(d.value);
            if (next == state_.swords_mask) return false;
            state_.swords_mask = next;
            return true;
        }
        case DeltaOp::OrShields: {
            if (!rules_.shared_inventory) return false;
            const uint32_t next = state_.shields_mask | static_cast<uint32_t>(d.value);
            if (next == state_.shields_mask) return false;
            state_.shields_mask = next;
            return true;
        }
        case DeltaOp::OrMaps: {
            if (!rules_.shared_inventory) return false;
            const uint64_t next = state_.maps_mask | d.value;
            if (next == state_.maps_mask) return false;
            state_.maps_mask = next;
            return true;
        }
        case DeltaOp::OrVehicleParts: {
            if (!rules_.shared_inventory) return false;
            const uint64_t next = state_.vehicle_parts_mask | d.value;
            if (next == state_.vehicle_parts_mask) return false;
            state_.vehicle_parts_mask = next;
            return true;
        }
        case DeltaOp::OrStoryFlagWord: {
            if (d.a >= state_.story_flags.size()) return false;
            const uint64_t next = state_.story_flags[d.a] | d.value;
            if (next == state_.story_flags[d.a]) return false;
            state_.story_flags[d.a] = next;
            return true;
        }
        case DeltaOp::SetSharedRupees: {
            if (!rules_.shared_wallet) return false;
            const uint32_t val = std::min<uint32_t>(static_cast<uint32_t>(d.value), 9999u);
            if (state_.shared_rupees == val) return false;
            state_.shared_rupees = val;
            return true;
        }
        case DeltaOp::SetSmallKeys: {
            if (!rules_.shared_keys) return false;
            const uint16_t count = static_cast<uint16_t>(d.value);
            auto it = state_.small_keys.find(d.a);
            if (it != state_.small_keys.end() && it->second == count) return false;
            state_.small_keys[d.a] = count;
            return true;
        }
        case DeltaOp::UnlockBossKey: {
            if (!rules_.shared_keys) return false;
            return state_.boss_keys.insert(d.a).second;
        }
        case DeltaOp::OpenChest: {
            SceneObjectKey k{d.a, static_cast<uint16_t>(d.b & 0xFFFFu), static_cast<uint16_t>((d.b >> 16) & 0xFFFFu)};
            return state_.opened_chests.insert(k).second;
        }
        case DeltaOp::PressSwitch: {
            SceneObjectKey k{d.a, static_cast<uint16_t>(d.b & 0xFFFFu), static_cast<uint16_t>((d.b >> 16) & 0xFFFFu)};
            return state_.pressed_switches.insert(k).second;
        }
        case DeltaOp::UnlockDoor: {
            SceneObjectKey k{d.a, static_cast<uint16_t>(d.b & 0xFFFFu), static_cast<uint16_t>((d.b >> 16) & 0xFFFFu)};
            return state_.unlocked_doors.insert(k).second;
        }
        case DeltaOp::BossHpDelta: {
            if (!rules_.sync_boss_hp) return false;
            auto& boss = state_.bosses[d.a];
            boss.boss_id = d.a;
            const int32_t dmg = static_cast<int32_t>(d.value);
            if (is_host_) {
                if (boss.defeated) return false;
                boss.hp = std::max(0, boss.hp - dmg);
                if (boss.hp == 0 && boss.max_hp > 0) boss.defeated = true;
                if (out_authoritative) {
                    out_authoritative->op = DeltaOp::BossHpSet;
                    out_authoritative->a = d.a;
                    out_authoritative->b = static_cast<uint32_t>(boss.max_hp);
                    out_authoritative->value = static_cast<uint64_t>(static_cast<uint32_t>(boss.hp));
                }
                return true;
            }
            // Non-host predicts locally until host BossHpSet reconciles.
            boss.hp = std::max(0, boss.hp - dmg);
            return true;
        }
        case DeltaOp::BossHpSet: {
            if (!rules_.sync_boss_hp) return false;
            auto& boss = state_.bosses[d.a];
            boss.boss_id = d.a;
            if (d.b > 0) boss.max_hp = static_cast<int32_t>(d.b);
            const int32_t auth_hp = std::max(0, static_cast<int32_t>(d.value));
            const bool changed = (boss.hp != auth_hp) || (auth_hp == 0 && !boss.defeated);
            boss.hp = auth_hp;
            if (auth_hp == 0 && boss.max_hp > 0) boss.defeated = true;
            return changed;
        }
    }
    return false;
}

bool CoopStateSync::mark_item_obtained(uint64_t bit, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::OrItems, 0, 0, bit};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::mark_sword_obtained(uint32_t bit, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::OrSwords, 0, 0, bit};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::mark_shield_obtained(uint32_t bit, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::OrShields, 0, 0, bit};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::mark_map_obtained(uint64_t bit, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::OrMaps, 0, 0, bit};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::mark_vehicle_part_obtained(uint64_t bit, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::OrVehicleParts, 0, 0, bit};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::set_story_flag(uint32_t word_index, uint64_t bit, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::OrStoryFlagWord, word_index, 0, bit};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::add_rupees(int32_t delta, StateDeltaEvent& out_delta) {
    const int64_t next = std::clamp<int64_t>(static_cast<int64_t>(state_.shared_rupees) + delta, 0, 9999);
    out_delta = {DeltaOp::SetSharedRupees, 0, 0, static_cast<uint64_t>(next)};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::set_small_keys(uint32_t dungeon_id, uint16_t count, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::SetSmallKeys, dungeon_id, 0, count};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::unlock_boss_key(uint32_t dungeon_id, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::UnlockBossKey, dungeon_id, 0, 1};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::open_chest(uint32_t scene_id, uint16_t room_id, uint16_t chest_id, StateDeltaEvent& out_delta) {
    const uint32_t packed = static_cast<uint32_t>(room_id) | (static_cast<uint32_t>(chest_id) << 16);
    out_delta = {DeltaOp::OpenChest, scene_id, packed, 1};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::press_switch(uint32_t scene_id, uint16_t room_id, uint16_t switch_id, StateDeltaEvent& out_delta) {
    const uint32_t packed = static_cast<uint32_t>(room_id) | (static_cast<uint32_t>(switch_id) << 16);
    out_delta = {DeltaOp::PressSwitch, scene_id, packed, 1};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::unlock_door(uint32_t scene_id, uint16_t room_id, uint16_t door_id, StateDeltaEvent& out_delta) {
    const uint32_t packed = static_cast<uint32_t>(room_id) | (static_cast<uint32_t>(door_id) << 16);
    out_delta = {DeltaOp::UnlockDoor, scene_id, packed, 1};
    return apply_delta(out_delta, true);
}

bool CoopStateSync::register_boss(uint32_t boss_id, uint32_t scene_id, int32_t max_hp) {
    auto& b = state_.bosses[boss_id];
    b.boss_id = boss_id;
    b.scene_id = scene_id;
    b.max_hp = max_hp;
    if (b.hp == 0 && !b.defeated) b.hp = max_hp;
    return true;
}

bool CoopStateSync::damage_boss(uint32_t boss_id, int32_t damage, StateDeltaEvent& out_delta) {
    out_delta = {DeltaOp::BossHpDelta, boss_id, 0, static_cast<uint64_t>(std::max(0, damage))};
    return apply_delta(out_delta, true);
}

void CoopStateSync::encode_snapshot(std::vector<uint8_t>& out) const {
    out.clear();
    ByteWriter w(out);
    w.write_u64(state_.items_mask);
    w.write_u32(state_.swords_mask);
    w.write_u32(state_.shields_mask);
    w.write_u64(state_.maps_mask);
    w.write_u64(state_.vehicle_parts_mask);
    for (uint64_t fw : state_.story_flags) w.write_u64(fw);
    w.write_u32(state_.shared_rupees);

    w.write_u16(static_cast<uint16_t>(state_.small_keys.size()));
    for (const auto& [d, c] : state_.small_keys) {
        w.write_u32(d);
        w.write_u16(c);
    }

    w.write_u16(static_cast<uint16_t>(state_.boss_keys.size()));
    for (uint32_t d : state_.boss_keys) w.write_u32(d);

    auto write_objs = [&](const std::set<SceneObjectKey>& s) {
        w.write_u16(static_cast<uint16_t>(s.size()));
        for (const auto& k : s) {
            w.write_u32(k.scene_id);
            w.write_u16(k.room_id);
            w.write_u16(k.object_id);
        }
    };
    write_objs(state_.opened_chests);
    write_objs(state_.pressed_switches);
    write_objs(state_.unlocked_doors);

    w.write_u16(static_cast<uint16_t>(state_.bosses.size()));
    for (const auto& [id, b] : state_.bosses) {
        w.write_u32(id);
        w.write_u32(b.scene_id);
        w.write_u32(static_cast<uint32_t>(b.hp));
        w.write_u32(static_cast<uint32_t>(b.max_hp));
        w.write_u8(b.defeated ? 1 : 0);
    }
}

bool CoopStateSync::decode_snapshot(const uint8_t* data, size_t size) {
    ByteReader r(data, size);
    CoopWorldState next;
    if (!r.read_u64(next.items_mask)) return false;
    if (!r.read_u32(next.swords_mask)) return false;
    if (!r.read_u32(next.shields_mask)) return false;
    if (!r.read_u64(next.maps_mask)) return false;
    if (!r.read_u64(next.vehicle_parts_mask)) return false;
    for (uint64_t& fw : next.story_flags) {
        if (!r.read_u64(fw)) return false;
    }
    if (!r.read_u32(next.shared_rupees)) return false;

    uint16_t n = 0;
    if (!r.read_u16(n)) return false;
    for (uint16_t i = 0; i < n; ++i) {
        uint32_t d = 0;
        uint16_t c = 0;
        if (!r.read_u32(d) || !r.read_u16(c)) return false;
        next.small_keys[d] = c;
    }

    if (!r.read_u16(n)) return false;
    for (uint16_t i = 0; i < n; ++i) {
        uint32_t d = 0;
        if (!r.read_u32(d)) return false;
        next.boss_keys.insert(d);
    }

    auto read_objs = [&](std::set<SceneObjectKey>& s) {
        uint16_t cnt = 0;
        if (!r.read_u16(cnt)) return false;
        for (uint16_t i = 0; i < cnt; ++i) {
            SceneObjectKey k;
            if (!r.read_u32(k.scene_id) || !r.read_u16(k.room_id) || !r.read_u16(k.object_id)) return false;
            s.insert(k);
        }
        return true;
    };
    if (!read_objs(next.opened_chests)) return false;
    if (!read_objs(next.pressed_switches)) return false;
    if (!read_objs(next.unlocked_doors)) return false;

    if (!r.read_u16(n)) return false;
    for (uint16_t i = 0; i < n; ++i) {
        BossState b;
        uint32_t hp_u = 0, max_u = 0;
        uint8_t def = 0;
        if (!r.read_u32(b.boss_id) || !r.read_u32(b.scene_id) || !r.read_u32(hp_u) || !r.read_u32(max_u) ||
            !r.read_u8(def)) {
            return false;
        }
        b.hp = static_cast<int32_t>(hp_u);
        b.max_hp = static_cast<int32_t>(max_u);
        b.defeated = def != 0;
        next.bosses[b.boss_id] = b;
    }

    state_ = std::move(next);
    return true;
}

void CoopStateSync::clear() { state_ = CoopWorldState{}; }

}  // namespace ntr::netplay
