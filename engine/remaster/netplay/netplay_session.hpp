#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "netplay_config.hpp"
#include "transport/udp_transport.hpp"

namespace ntr::netplay {

// Authenticated session layer over UdpTransport (direct IP:Port or room-code relay).
// Enforces:
// - Per-peer CSPRNG session tokens and instance nonces (strangers cannot inject or disconnect)
// - Per-message-type sender rules (HostOnly / ClientOnly / Either)
// - Large late-joiner state snapshots (> 1400 bytes via transport fragmentation)
// - Keepalive pings, idle timeouts, slot reclamation on leave/timeout, and rejection reasons
class NetplaySession {
public:
    using MessageCallback =
        std::function<void(uint8_t sender_id, PacketType type, const std::vector<uint8_t>& payload)>;
    using SnapshotProvider = std::function<std::vector<uint8_t>()>;
    using SnapshotCallback = std::function<void(const std::vector<uint8_t>& snapshot)>;

    NetplaySession();

    void configure(const NetplayConfig& cfg, const RomIdentity& local_rom);
    const NetplayConfig& config() const { return config_; }

    // Per-message-type sender authorization rules (Fault 4).
    void set_message_policy(PacketType type, SenderPolicy policy);
    SenderPolicy message_policy(PacketType type) const;
    bool is_sender_allowed(PacketType type, bool sender_is_host) const;

    void set_message_callback(MessageCallback cb) { on_message_ = std::move(cb); }
    void set_snapshot_provider(SnapshotProvider fn) { snapshot_provider_ = std::move(fn); }
    void set_snapshot_callback(SnapshotCallback cb) { on_snapshot_ = std::move(cb); }

    bool host(uint64_t now_ms, std::string& error);
    bool join(uint64_t now_ms, std::string& error);
    void disconnect(uint64_t now_ms);

    // Per-frame tick driving transport polling, deferred relay Hello, keepalives, and timeouts.
    void tick(uint64_t now_ms);

    // True when hosting (and relay room is ready if using relay) or when client received Welcome(accepted).
    bool is_connected() const;
    bool is_host() const { return is_host_; }
    bool is_rom_mismatch() const { return rom_mismatch_; }
    const std::string& last_error() const { return last_error_; }
    size_t connected_peer_count() const { return peers_.size(); }
    uint32_t rejected_unauthenticated() const { return rejected_unauthenticated_; }
    uint32_t rejected_policy() const { return rejected_policy_; }

    UdpTransport& transport() { return transport_; }
    const UdpTransport& transport() const { return transport_; }

    // Send an authenticated message to all connected peers (host) or to the host (client).
    // Respects SenderPolicy for the local role.
    bool send_message(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms);

private:
    struct PeerRecord {
        PlayerInfo info;
        Endpoint endpoint;
        uint32_t nonce = 0;
        uint64_t token = 0;
        uint64_t last_recv_ms = 0;
        uint64_t last_ping_ms = 0;
    };

    uint8_t allocate_player_id() const;
    void remove_peer(uint8_t player_id);
    void send_hello(uint64_t now_ms);
    void send_to_peer(const PeerRecord& peer, PacketType type, Channel channel, const uint8_t* payload, size_t len,
                      uint64_t now_ms);
    void broadcast_from_host(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
                             uint8_t exclude_player_id = 0);
    void on_packet(const ReceivedPacket& pkt);
    void on_peer_failed(const Endpoint& ep, uint32_t target_nonce);

    NetplayConfig config_;
    RomIdentity local_rom_;
    UdpTransport transport_;

    std::map<PacketType, SenderPolicy> policies_;
    MessageCallback on_message_;
    SnapshotProvider snapshot_provider_;
    SnapshotCallback on_snapshot_;

    uint64_t last_now_ms_ = 0;
    bool rom_mismatch_ = false;
    bool is_host_ = false;
    bool hello_pending_ = false;
    bool client_authenticated_ = false;
    std::string last_error_;

    // Client-side host identity
    Endpoint host_endpoint_;
    uint32_t host_nonce_ = 0;
    uint64_t local_token_ = 0;
    uint64_t last_host_recv_ms_ = 0;
    uint64_t last_host_ping_ms_ = 0;

    // Host-side connected clients keyed by assigned player_id (2..kMaxPlayers)
    std::map<uint8_t, PeerRecord> peers_;

    uint32_t rejected_unauthenticated_ = 0;
    uint32_t rejected_policy_ = 0;
};

}  // namespace ntr::netplay
