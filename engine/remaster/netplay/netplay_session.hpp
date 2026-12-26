#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ds_wireless/ds_wireless_bridge.hpp"
#include "netplay_config.hpp"
#include "netplay_hud.hpp"
#include "story_coop/coop_puppet.hpp"
#include "story_coop/coop_state_sync.hpp"
#include "story_coop/puppet_renderer.hpp"
#include "transport/udp_transport.hpp"

namespace ntr::netplay {

// High-level session controller combining UdpTransport, CoopStateSync (Track A),
// CoopPuppetManager + PuppetRenderer (Track A), optional IDsWirelessBridge (Track C),
// and RetroAchievements Hardcore gating.
class NetplaySession {
public:
    using DeathLinkCallback = std::function<void(const DeathLinkEvent&)>;

    NetplaySession();

    void configure(const NetplayConfig& cfg, const RomIdentity& local_rom);
    const NetplayConfig& config() const { return config_; }

    void attach_wireless_bridge(IDsWirelessBridge* bridge);
    void set_death_link_callback(DeathLinkCallback cb) { on_death_link_ = std::move(cb); }

    bool host(uint64_t now_ms, std::string& error);
    bool join(uint64_t now_ms, std::string& error);
    void disconnect(uint64_t now_ms);

    // Per-frame tick driving transport polling, handshake, state sync, wireless pump, and puppet sampling.
    void tick(uint64_t now_ms, uint32_t local_scene_id, uint16_t local_room_id);

    bool is_connected() const;
    bool is_rom_mismatch() const { return rom_mismatch_; }
    bool ra_hardcore_allowed() const { return retro_achievements_hardcore_allowed(is_connected()); }

    // Story Co-op helpers
    CoopStateSync& state_sync() { return state_sync_; }
    const CoopStateSync& state_sync() const { return state_sync_; }
    CoopPuppetManager& puppets() { return puppets_; }
    const CoopPuppetManager& puppets() const { return puppets_; }
    PuppetRenderer& renderer() { return renderer_; }
    UdpTransport& transport() { return transport_; }
    const UdpTransport& transport() const { return transport_; }

    void broadcast_delta(const StateDeltaEvent& delta, uint64_t now_ms);
    void broadcast_local_transform(const PlayerTransformPacket& pkt, uint64_t now_ms);
    void broadcast_death_link(uint32_t scene_id, uint64_t now_ms);

    NetplayHudSnapshot hud_snapshot(uint64_t now_ms, uint32_t local_scene_id, uint16_t local_room_id) const;

private:
    void send_hello(uint64_t now_ms);
    void send_to_peers(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
                       uint8_t exclude_player_id = 0);
    void on_packet(const ReceivedPacket& pkt);

    NetplayConfig config_;
    RomIdentity local_rom_;
    UdpTransport transport_;
    CoopStateSync state_sync_;
    CoopPuppetManager puppets_;
    PuppetRenderer renderer_;
    IDsWirelessBridge* wireless_bridge_ = nullptr;
    DeathLinkCallback on_death_link_;

    uint64_t last_now_ms_ = 0;
    uint32_t local_transform_seq_ = 1;
    bool rom_mismatch_ = false;
    bool is_host_ = false;
    bool hello_pending_ = false;
    std::vector<PlayerInfo> players_;
    std::map<uint8_t, Endpoint> peer_endpoints_;  // Direct-IP host peer routing table
};

}  // namespace ntr::netplay
