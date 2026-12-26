#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "netplay_protocol.hpp"

namespace ntr::netplay {

struct Endpoint {
    std::string ip;
    uint16_t port = 0;

    bool valid() const { return !ip.empty() && port != 0; }
    bool operator==(const Endpoint& other) const { return ip == other.ip && port == other.port; }
    std::string to_string() const { return ip + ":" + std::to_string(port); }
};

enum class ConnectionState : uint8_t {
    Disconnected = 0,
    Connecting = 1,
    Hosting = 2,
    Connected = 3,
    Reconnecting = 4,
};

struct TransportStats {
    uint32_t ping_ms = 0;
    uint32_t jitter_ms = 0;
    uint64_t bytes_sent = 0;
    uint64_t bytes_received = 0;
    uint32_t packets_sent = 0;
    uint32_t packets_received = 0;
    uint32_t retransmits = 0;
    uint32_t duplicates_dropped = 0;
};

struct ReceivedPacket {
    PacketHeader header;
    std::vector<uint8_t> payload;
    Endpoint from;
};

// Portable non-blocking UDP transport with:
// - ReliableOrdered channel (per-peer sequence + ACK + retransmit + dedup + reorder)
// - UnreliableSequenced channel (per-peer sequence drops stale out-of-order datagrams)
// - Direct IP:Port and Room-Code Relay client routing
// Compiles cleanly on Windows (Winsock2, 32/64-bit), Linux (POSIX), and Android arm64 (Bionic POSIX).
class UdpTransport {
public:
    using PacketCallback = std::function<void(const ReceivedPacket&)>;

    UdpTransport();
    ~UdpTransport();

    UdpTransport(const UdpTransport&) = delete;
    UdpTransport& operator=(const UdpTransport&) = delete;

    // Bind a local UDP port (0 = ephemeral port chosen by OS).
    bool bind_socket(const std::string& local_ip, uint16_t port, std::string& error);
    void close();

    bool is_open() const { return sock_valid_; }
    uint16_t local_port() const { return local_port_; }

    // Configure direct peer or host mode.
    bool host_direct(uint16_t port, std::string& error);
    bool connect_direct(const std::string& host_ip, uint16_t port, std::string& error);

    // Configure relay mode with a 6-character room code.
    bool host_via_relay(const std::string& relay_ip, uint16_t relay_port, uint64_t now_ms, std::string& error);
    bool join_via_relay(const std::string& relay_ip, uint16_t relay_port, const std::string& room_code,
                        uint64_t now_ms, std::string& error);

    void set_local_player_id(uint8_t id) { local_player_id_ = id; }
    uint8_t local_player_id() const { return local_player_id_; }
    void set_room_code(const std::string& code) { room_code_ = normalize_room_code(code); }
    const std::string& room_code() const { return room_code_; }
    ConnectionState state() const { return state_; }
    void set_state(ConnectionState st) { state_ = st; }
    bool using_relay() const { return using_relay_; }
    const Endpoint& peer_endpoint() const { return remote_ep_; }
    const TransportStats& stats() const { return stats_; }

    void set_packet_callback(PacketCallback cb) { on_packet_ = std::move(cb); }

    // Send a packet over the requested channel.
    bool send(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
              const Endpoint* target_override = nullptr);

    // Send a graceful disconnect notification and close the session.
    void disconnect(uint64_t now_ms);

    // Drive incoming packet dispatch, ACK retransmits, ping/pong RTT sampling, and relay heartbeats.
    // Returns number of decoded packets dispatched this tick.
    size_t poll(uint64_t now_ms);

    // Raw datagram send/receive helpers (also reused by tools/netplay-relay).
    bool send_raw(const Endpoint& to, const uint8_t* data, size_t len);
    bool recv_raw(std::vector<uint8_t>& out, Endpoint& from);

    // Attempt reconnect to the last configured endpoint/relay after timeout.
    bool attempt_reconnect(uint64_t now_ms);

private:
    struct PendingReliable {
        uint32_t seq = 0;
        PacketType type = PacketType::Ping;
        std::vector<uint8_t> wire_bytes;
        Endpoint target;
        uint64_t last_sent_ms = 0;
        uint32_t retries = 0;
    };

    struct PeerSeqState {
        uint32_t last_reliable_recv_seq = 0;
        uint32_t last_unreliable_recv_seq = 0;
        std::map<uint32_t, ReceivedPacket> reorder_buffer;
    };

    struct PeerTxState {
        uint32_t next_reliable_seq = 1;
        uint32_t next_unreliable_seq = 1;
    };

    void send_ack(const Endpoint& to, uint32_t seq, uint64_t now_ms);
    void clear_pending_by_type(PacketType type);
    void update_rtt(uint32_t sample_ms);
    void dispatch_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms);

    uint64_t sock_ = 0;
    bool sock_valid_ = false;
    uint16_t local_port_ = 0;
    uint8_t local_player_id_ = 0;

    ConnectionState state_ = ConnectionState::Disconnected;
    bool using_relay_ = false;
    Endpoint remote_ep_;
    Endpoint relay_ep_;
    std::string room_code_;

    std::unordered_map<std::string, PeerTxState> peer_tx_seqs_;
    std::map<std::pair<std::string, uint32_t>, PendingReliable> pending_acks_;
    std::unordered_map<std::string, PeerSeqState> peer_seqs_;

    uint64_t last_ping_sent_ms_ = 0;
    uint64_t last_heartbeat_ms_ = 0;
    uint64_t last_recv_ms_ = 0;
    uint32_t smoothed_rtt_ms_ = 0;
    uint32_t rtt_dev_ms_ = 0;

    TransportStats stats_;
    PacketCallback on_packet_;
};

}  // namespace ntr::netplay
