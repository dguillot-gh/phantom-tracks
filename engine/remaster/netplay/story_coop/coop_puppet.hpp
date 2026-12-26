#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "../transport/netplay_protocol.hpp"

namespace ntr::netplay {

// Compact 20-30 Hz remote puppet transform packet sent over UnreliableSequenced channel.
struct PlayerTransformPacket {
    uint8_t player_id = 0;
    uint32_t scene_id = 0;
    uint16_t room_id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
    uint16_t anim_state = 0;
    uint16_t held_item = 0;
    TunicColor tunic_color = TunicColor::Green;
    uint8_t hp = 0;
    uint32_t seq = 0;
    uint64_t timestamp_ms = 0;

    static constexpr size_t kEncodedSize = 1 + 4 + 2 + 12 + 4 + 2 + 2 + 1 + 1 + 4 + 8;

    void encode(std::vector<uint8_t>& out) const;
    static bool decode(const uint8_t* data, size_t size, PlayerTransformPacket& out);
};

struct InterpolatedPuppet {
    uint8_t player_id = 0;
    std::string nickname;
    uint32_t scene_id = 0;
    uint16_t room_id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
    uint16_t anim_state = 0;
    uint16_t held_item = 0;
    TunicColor tunic_color = TunicColor::Green;
    uint8_t hp = 0;
    bool visible_in_scene = false;
    bool stale = false;
    std::string presence_label;  // e.g. "Player2: Temple of Fire B1"
};

// Manages 20-30 Hz outgoing transform pacing and client-side interpolation/extrapolation
// with a configurable 50-100 ms jitter buffer for smooth 30 FPS and 60 FPS gx_interp rendering.
class CoopPuppetManager {
public:
    explicit CoopPuppetManager(uint32_t send_rate_hz = 25, uint32_t interp_delay_ms = 75);

    void set_send_rate_hz(uint32_t hz);
    uint32_t send_rate_hz() const { return send_rate_hz_; }
    void set_interp_delay_ms(uint32_t delay_ms);
    uint32_t interp_delay_ms() const { return interp_delay_ms_; }

    // Register or update player nickname / tunic color for presence display.
    void set_player_name(uint8_t player_id, const std::string& name);
    void remove_player(uint8_t player_id);

    // Optional scene/room name resolver for off-room HUD presence indicators.
    using SceneNameFn = std::string (*)(uint32_t scene_id, uint16_t room_id);
    void set_scene_name_resolver(SceneNameFn fn) { scene_name_fn_ = fn; }

    // Returns true if enough time has elapsed to transmit a local transform packet (20-30 Hz).
    bool should_send(uint64_t now_ms) const;
    void mark_sent(uint64_t now_ms);

    // Feed an incoming remote transform packet into that player's jitter buffer.
    void push_remote(const PlayerTransformPacket& pkt, uint64_t recv_ms);

    // Sample all remote puppets at `render_time_ms` relative to the local `(scene_id, room_id)`.
    std::vector<InterpolatedPuppet> sample_all(uint64_t render_time_ms, uint32_t local_scene_id,
                                               uint16_t local_room_id) const;

    // Sample a single player's interpolated puppet state.
    bool sample_player(uint8_t player_id, uint64_t render_time_ms, uint32_t local_scene_id,
                       uint16_t local_room_id, InterpolatedPuppet& out) const;

    void clear();

private:
    struct TimedSample {
        PlayerTransformPacket pkt;
        uint64_t recv_ms = 0;
    };

    struct RemoteTrack {
        std::string nickname;
        std::deque<TimedSample> samples;
        uint32_t last_seq = 0;
    };

    std::string format_presence(uint8_t id, const RemoteTrack& track, uint32_t scene_id, uint16_t room_id) const;

    uint32_t send_rate_hz_ = 25;
    uint32_t send_interval_ms_ = 40;
    uint32_t interp_delay_ms_ = 75;
    uint64_t last_send_ms_ = 0;
    SceneNameFn scene_name_fn_ = nullptr;
    std::map<uint8_t, RemoteTrack> tracks_;
};

}  // namespace ntr::netplay
