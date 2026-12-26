#pragma once

#include <cstdint>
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
    NetplaySession();

    void configure(const NetplayConfig& cfg, const RomIdentity& local_rom);
    const NetplayConfig& config() const { return config_; }

    void attach_wireless_bridge(IDsWirelessBridge* bridge);

    bool host(uint64_t now_ms, std::string& error);
    bool join(uint64_t now_ms, std::string& error);
    void disconnect(uint64_t now_ms);

    // Per-frame tick driving transport polling, handshake, state sync, and puppet sampling.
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
    const UdpTransport& transport() const { return transport_; }

    void broadcast_delta(const StateDeltaEvent& delta, uint64_t now_ms);
    void broadcast_local_transform(const PlayerTransformPacket& pkt, uint64_t now_ms);
    void broadcast_death_link(uint32_t scene_id, uint64_t now_ms);

    NetplayHudSnapshot hud_snapshot(uint64_t now_ms, uint32_t local_scene_id, uint16_t local_room_id) const;

private:
    void on_packet(const ReceivedPacket& pkt);

    NetplayConfig config_;
    RomIdentity local_rom_;
    UdpTransport transport_;
    CoopStateSync state_sync_;
    CoopPuppetManager puppets_;
    PuppetRenderer renderer_;
    IDsWirelessBridge* wireless_bridge_ = nullptr;

    uint64_t last_now_ms_ = 0;
    uint32_t local_transform_seq_ = 1;
    bool rom_mismatch_ = false;
    bool is_host_ = false;
    std::vector<PlayerInfo> players_;
};

}  // namespace ntr::netplay
