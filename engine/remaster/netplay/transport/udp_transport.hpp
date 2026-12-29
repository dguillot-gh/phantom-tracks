#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "netplay_protocol.hpp"

namespace ntr::netplay {

inline constexpr size_t kMaxPacketsPerPoll = 128;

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
// - ReliableOrdered channel (per-peer sequence + ACK + retransmit + dedup + reorder + fragmentation)
// - UnreliableSequenced channel (per-peer sequence drops stale out-of-order datagrams)
// - Direct IP:Port (with hostname resolution) and Room-Code Relay client routing (with cookie proof)
// Compiles cleanly on Windows (Winsock2, 32/64-bit), Linux (POSIX), and Android arm64 (Bionic POSIX).
class UdpTransport {
public:
    using PacketCallback = std::function<void(const ReceivedPacket&)>;
    using PeerFailedCallback = std::function<void(const Endpoint& ep, uint32_t target_nonce)>;

    UdpTransport();
    ~UdpTransport();

    UdpTransport(const UdpTransport&) = delete;
    UdpTransport& operator=(const UdpTransport&) = delete;

    // Resolve an IPv4 literal or DNS hostname (e.g. "localhost") to a dotted IPv4 string.
    static bool resolve_ipv4(const std::string& host, std::string& out_ip, std::string& error);

    // Bind a local UDP port (0 = ephemeral port chosen by OS).
    bool bind_socket(const std::string& local_ip, uint16_t port, std::string& error);
    void close();

    bool is_open() const { return sock_valid_; }
    uint16_t local_port() const { return local_port_; }
    uint32_t local_nonce() const { return local_nonce_; }

    // Configure direct peer or host mode.
    bool host_direct(uint16_t port, std::string& error);
    bool connect_direct(const std::string& host_or_ip, uint16_t port, std::string& error);

    // Configure relay mode with a 6-character room code and address-proof challenge handshake.
    bool host_via_relay(const std::string& relay_host, uint16_t relay_port, uint64_t now_ms, std::string& error);
    bool join_via_relay(const std::string& relay_host, uint16_t relay_port, const std::string& room_code,
                        uint64_t now_ms, std::string& error);

    void set_local_player_id(uint8_t id) { local_player_id_ = id; }
    uint8_t local_player_id() const { return local_player_id_; }
    void set_room_code(const std::string& code) { room_code_ = normalize_room_code(code); }
    const std::string& room_code() const { return room_code_; }
    ConnectionState state() const { return state_; }
    void set_state(ConnectionState st) { state_ = st; }
    bool using_relay() const { return using_relay_; }
    const Endpoint& peer_endpoint() const { return remote_ep_; }
    const Endpoint& relay_endpoint() const { return relay_ep_; }
    const TransportStats& stats() const { return stats_; }
    const std::string& last_relay_error() const { return last_relay_error_; }

    void set_packet_callback(PacketCallback cb) { on_packet_ = std::move(cb); }
    void set_peer_failed_callback(PeerFailedCallback cb) { on_peer_failed_ = std::move(cb); }

    // Clear per-peer sequence/fragment/pending state (e.g. when a peer leaves or times out).
    void forget_peer(const Endpoint& ep, uint32_t peer_nonce);

    // Promote TX sequence counter from target_nonce=0 (pre-Welcome Hello) to the learned peer_nonce.
    void promote_peer_tx_nonce(const Endpoint& ep, uint32_t new_target_nonce);

    // Send a packet over the requested channel.
    // ReliableOrdered payloads larger than kMaxFragmentPayload are automatically fragmented.
    bool send(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
              const Endpoint* target_override = nullptr, uint32_t target_nonce = 0, uint64_t session_token = 0);

    // Send a graceful disconnect notification and close the session.
    void disconnect(uint64_t now_ms, uint32_t target_nonce = 0, uint64_t session_token = 0);

    // Drive incoming packet dispatch (capped at kMaxPacketsPerPoll), ACK retransmits,
    // ping/pong RTT sampling, and relay heartbeats.
    size_t poll(uint64_t now_ms);

    // Raw datagram send/receive helpers (also reused by tools/netplay-relay).
    bool send_raw(const Endpoint& to, const uint8_t* data, size_t len);
    bool recv_raw(std::vector<uint8_t>& out, Endpoint& from);

    // Deterministic packet-loss hook for testing retransmission (0 = disabled).
    void set_drop_next_tx_packets(uint32_t count) { drop_next_tx_packets_ = count; }

    // Override retransmit interval / max retries (primarily for fast unit tests).
    void set_retransmit_policy(uint64_t interval_ms, uint32_t max_retries) {
        retransmit_interval_ms_ = interval_ms;
        max_retries_ = max_retries;
    }

private:
    using PendingKey = std::tuple<std::string, uint32_t, uint32_t>;  // (endpoint, target_nonce, seq)

    struct PendingReliable {
        uint32_t seq = 0;
        PacketType type = PacketType::Ping;
        uint32_t target_nonce = 0;
        std::vector<uint8_t> wire_bytes;
        Endpoint target;
        uint64_t last_sent_ms = 0;
        uint32_t retries = 0;
    };

    struct FragmentAssembly {
        PacketType orig_type = PacketType::Ping;
        uint16_t frag_count = 0;
        uint16_t received_count = 0;
        size_t total_bytes = 0;
        std::vector<std::vector<uint8_t>> parts;
    };

    struct PeerSeqState {
        uint32_t last_reliable_recv_seq = 0;
        uint32_t last_unreliable_recv_seq = 0;
        std::map<uint32_t, ReceivedPacket> reorder_buffer;
        std::map<uint32_t, FragmentAssembly> assemblies;
    };

    struct PeerTxState {
        uint32_t next_reliable_seq = 1;
        uint32_t next_unreliable_seq = 1;
    };

    bool send_single(PacketType type, Channel channel, const uint8_t* payload, size_t len, uint64_t now_ms,
                     const Endpoint& target, uint32_t target_nonce, uint64_t session_token);
    void send_ack(const Endpoint& to, uint32_t target_nonce, uint32_t seq, uint64_t session_token);
    void send_relay_create(uint64_t now_ms, uint64_t cookie);
    void send_relay_join(uint64_t now_ms, uint64_t cookie);
    void clear_pending_by_type(PacketType type);
    void update_rtt(uint32_t sample_ms);
    void deliver_or_reassemble(const ReceivedPacket& pkt, PeerSeqState& seq_state);
    void dispatch_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms);

    uint64_t sock_ = 0;
    bool sock_valid_ = false;
    uint16_t local_port_ = 0;
    uint8_t local_player_id_ = 0;
    uint32_t local_nonce_ = 0;
    uint32_t next_frag_msg_id_ = 1;

    ConnectionState state_ = ConnectionState::Disconnected;
    bool using_relay_ = false;
    bool relay_hosting_ = false;
    Endpoint remote_ep_;
    Endpoint relay_ep_;
    std::string room_code_;
    std::string last_relay_error_;
    uint64_t create_request_id_ = 0;
    uint64_t relay_cookie_ = 0;

    std::unordered_map<std::string, PeerTxState> peer_tx_seqs_;
    std::map<PendingKey, PendingReliable> pending_acks_;
    std::unordered_map<std::string, PeerSeqState> peer_seqs_;

    uint64_t last_heartbeat_ms_ = 0;
    uint64_t retransmit_interval_ms_ = 120;
    uint32_t max_retries_ = 12;
    uint32_t drop_next_tx_packets_ = 0;
    uint32_t smoothed_rtt_ms_ = 0;
    uint32_t rtt_dev_ms_ = 0;

    TransportStats stats_;
    PacketCallback on_packet_;
    PeerFailedCallback on_peer_failed_;
};

}  // namespace ntr::netplay
