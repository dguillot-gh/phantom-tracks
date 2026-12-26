#include "coop_puppet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ntr::netplay {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr uint64_t kMaxExtrapolationMs = 120;
constexpr uint64_t kStaleTimeoutMs = 3000;
constexpr size_t kMaxSamplesPerTrack = 16;

float lerp(float a, float b, float t) { return a + (b - a) * t; }

float lerp_angle(float a, float b, float t) {
    float diff = std::fmod(b - a + kPi, 2.0f * kPi);
    if (diff < 0.0f) diff += 2.0f * kPi;
    diff -= kPi;
    return a + diff * t;
}

std::string default_scene_label(uint32_t scene_id, uint16_t room_id) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "Scene %u Rm %u", scene_id, static_cast<unsigned>(room_id));
    return std::string(buf);
}
}  // namespace

void PlayerTransformPacket::encode(std::vector<uint8_t>& out) const {
    ByteWriter w(out);
    w.write_u8(player_id);
    w.write_u32(scene_id);
    w.write_u16(room_id);
    w.write_f32(x);
    w.write_f32(y);
    w.write_f32(z);
    w.write_f32(yaw);
    w.write_u16(anim_state);
    w.write_u16(held_item);
    w.write_u8(static_cast<uint8_t>(tunic_color));
    w.write_u8(hp);
    w.write_u32(seq);
    w.write_u64(timestamp_ms);
}

bool PlayerTransformPacket::decode(const uint8_t* data, size_t size, PlayerTransformPacket& out) {
    if (!data || size < kEncodedSize) return false;
    ByteReader r(data, size);
    uint8_t tunic_raw = 0;
    if (!r.read_u8(out.player_id)) return false;
    if (!r.read_u32(out.scene_id)) return false;
    if (!r.read_u16(out.room_id)) return false;
    if (!r.read_f32(out.x)) return false;
    if (!r.read_f32(out.y)) return false;
    if (!r.read_f32(out.z)) return false;
    if (!r.read_f32(out.yaw)) return false;
    if (!r.read_u16(out.anim_state)) return false;
    if (!r.read_u16(out.held_item)) return false;
    if (!r.read_u8(tunic_raw)) return false;
    if (!r.read_u8(out.hp)) return false;
    if (!r.read_u32(out.seq)) return false;
    if (!r.read_u64(out.timestamp_ms)) return false;
    out.tunic_color = static_cast<TunicColor>(tunic_raw);
    return true;
}

CoopPuppetManager::CoopPuppetManager(uint32_t send_rate_hz, uint32_t interp_delay_ms) {
    set_send_rate_hz(send_rate_hz);
    set_interp_delay_ms(interp_delay_ms);
}

void CoopPuppetManager::set_send_rate_hz(uint32_t hz) {
    send_rate_hz_ = std::clamp<uint32_t>(hz, 20u, 30u);
    send_interval_ms_ = 1000u / send_rate_hz_;
}

void CoopPuppetManager::set_interp_delay_ms(uint32_t delay_ms) {
    interp_delay_ms_ = std::clamp<uint32_t>(delay_ms, 50u, 100u);
}

void CoopPuppetManager::set_player_name(uint8_t player_id, const std::string& name) {
    tracks_[player_id].nickname = name;
}

void CoopPuppetManager::remove_player(uint8_t player_id) { tracks_.erase(player_id); }

bool CoopPuppetManager::should_send(uint64_t now_ms) const {
    return (last_send_ms_ == 0) || (now_ms >= last_send_ms_ + send_interval_ms_);
}

void CoopPuppetManager::mark_sent(uint64_t now_ms) { last_send_ms_ = now_ms; }

void CoopPuppetManager::push_remote(const PlayerTransformPacket& pkt, uint64_t recv_ms) {
    auto& track = tracks_[pkt.player_id];
    if (pkt.seq != 0 && pkt.seq < track.last_seq) {
        return;  // Drop stale packet
    }
    track.last_seq = pkt.seq;
    track.samples.push_back(TimedSample{pkt, recv_ms});
    while (track.samples.size() > kMaxSamplesPerTrack) {
        track.samples.pop_front();
    }
}

std::string CoopPuppetManager::format_presence(uint8_t id, const RemoteTrack& track, uint32_t scene_id,
                                               uint16_t room_id) const {
    const std::string name = track.nickname.empty() ? ("Player" + std::to_string(id)) : track.nickname;
    const std::string where = scene_name_fn_ ? scene_name_fn_(scene_id, room_id) : default_scene_label(scene_id, room_id);
    return name + ": " + where;
}

bool CoopPuppetManager::sample_player(uint8_t player_id, uint64_t render_time_ms, uint32_t local_scene_id,
                                      uint16_t local_room_id, InterpolatedPuppet& out) const {
    auto it = tracks_.find(player_id);
    if (it == tracks_.end() || it->second.samples.empty()) return false;
    const RemoteTrack& track = it->second;

    const uint64_t target_ms = (render_time_ms > interp_delay_ms_) ? (render_time_ms - interp_delay_ms_) : 0;
    const TimedSample& latest = track.samples.back();

    out.player_id = player_id;
    out.nickname = track.nickname.empty() ? ("Player" + std::to_string(player_id)) : track.nickname;
    out.stale = (render_time_ms > latest.recv_ms) && ((render_time_ms - latest.recv_ms) > kStaleTimeoutMs);

    // Find bracketing samples [a, b] around target_ms.
    if (track.samples.size() == 1 || target_ms <= track.samples.front().recv_ms) {
        const auto& p = track.samples.front().pkt;
        out.scene_id = p.scene_id;
        out.room_id = p.room_id;
        out.x = p.x;
        out.y = p.y;
        out.z = p.z;
        out.yaw = p.yaw;
        out.anim_state = p.anim_state;
        out.held_item = p.held_item;
        out.tunic_color = p.tunic_color;
        out.hp = p.hp;
    } else if (target_ms >= latest.recv_ms) {
        // Gentle bounded extrapolation from the last two samples.
        const auto& a = track.samples[track.samples.size() - 2];
        const auto& b = latest;
        const uint64_t dt = (b.recv_ms > a.recv_ms) ? (b.recv_ms - a.recv_ms) : 0;
        const uint64_t ahead = std::min<uint64_t>(target_ms - b.recv_ms, kMaxExtrapolationMs);
        const bool same_room = (a.pkt.scene_id == b.pkt.scene_id) && (a.pkt.room_id == b.pkt.room_id);
        out.scene_id = b.pkt.scene_id;
        out.room_id = b.pkt.room_id;
        if (same_room && dt > 0 && dt <= 250) {
            const float ext = static_cast<float>(ahead) / static_cast<float>(dt);
            out.x = b.pkt.x + (b.pkt.x - a.pkt.x) * ext;
            out.y = b.pkt.y + (b.pkt.y - a.pkt.y) * ext;
            out.z = b.pkt.z + (b.pkt.z - a.pkt.z) * ext;
            out.yaw = b.pkt.yaw;
        } else {
            out.x = b.pkt.x;
            out.y = b.pkt.y;
            out.z = b.pkt.z;
            out.yaw = b.pkt.yaw;
        }
        out.anim_state = b.pkt.anim_state;
        out.held_item = b.pkt.held_item;
        out.tunic_color = b.pkt.tunic_color;
        out.hp = b.pkt.hp;
    } else {
        size_t idx = 0;
        while (idx + 1 < track.samples.size() && track.samples[idx + 1].recv_ms < target_ms) {
            ++idx;
        }
        const auto& a = track.samples[idx];
        const auto& b = track.samples[idx + 1];
        const bool same_room = (a.pkt.scene_id == b.pkt.scene_id) && (a.pkt.room_id == b.pkt.room_id);
        out.scene_id = b.pkt.scene_id;
        out.room_id = b.pkt.room_id;
        if (!same_room || b.recv_ms <= a.recv_ms) {
            out.x = b.pkt.x;
            out.y = b.pkt.y;
            out.z = b.pkt.z;
            out.yaw = b.pkt.yaw;
        } else {
            const float t = static_cast<float>(target_ms - a.recv_ms) / static_cast<float>(b.recv_ms - a.recv_ms);
            out.x = lerp(a.pkt.x, b.pkt.x, t);
            out.y = lerp(a.pkt.y, b.pkt.y, t);
            out.z = lerp(a.pkt.z, b.pkt.z, t);
            out.yaw = lerp_angle(a.pkt.yaw, b.pkt.yaw, t);
        }
        out.anim_state = b.pkt.anim_state;
        out.held_item = b.pkt.held_item;
        out.tunic_color = b.pkt.tunic_color;
        out.hp = b.pkt.hp;
    }

    out.visible_in_scene = !out.stale && (out.scene_id == local_scene_id) && (out.room_id == local_room_id);
    out.presence_label = format_presence(player_id, track, out.scene_id, out.room_id);
    return true;
}

std::vector<InterpolatedPuppet> CoopPuppetManager::sample_all(uint64_t render_time_ms, uint32_t local_scene_id,
                                                              uint16_t local_room_id) const {
    std::vector<InterpolatedPuppet> out;
    out.reserve(tracks_.size());
    for (const auto& [id, track] : tracks_) {
        (void)track;
        InterpolatedPuppet puppet;
        if (sample_player(id, render_time_ms, local_scene_id, local_room_id, puppet)) {
            out.push_back(std::move(puppet));
        }
    }
    return out;
}

void CoopPuppetManager::clear() { tracks_.clear(); }

}  // namespace ntr::netplay
