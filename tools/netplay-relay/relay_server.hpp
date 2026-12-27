#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "transport/udp_transport.hpp"

namespace ntr::netplay {

struct RelayLimits {
    size_t max_total_rooms = 256;
    size_t max_rooms_per_ip = 4;
    uint32_t max_requests_per_sec = 60;
};

// Lightweight, dependency-minimal room-code UDP relay server core.
// - CSPRNG room codes
// - Stateless address-proof cookie challenge before creating or joining a room
// - Strict membership verification on RelayForward
// - Idempotent room creation by (endpoint, request_id) so slow relays never change the code
// - Per-IP and total room caps plus per-IP rate limiting
// - Per-tick receive cap so floods cannot stall the server
class RelayServer {
public:
    RelayServer();

    void set_limits(const RelayLimits& limits) { limits_ = limits; }
    const RelayLimits& limits() const { return limits_; }

    bool start(const std::string& bind_ip, uint16_t port, std::string& error);
    void stop();
    bool is_running() const { return transport_.is_open(); }
    uint16_t port() const { return transport_.local_port(); }

    size_t poll(uint64_t now_ms);
    size_t room_count() const { return rooms_.size(); }
    uint32_t rejected_non_members() const { return rejected_non_members_; }
    uint32_t rate_limited_count() const { return rate_limited_count_; }

    // Expire idle rooms older than timeout_ms (default 5 minutes).
    void prune_expired(uint64_t now_ms, uint64_t timeout_ms = 300000);

private:
    struct Room {
        std::string code;
        std::string owner_ip;
        std::string creator_request_key;
        std::vector<Endpoint> members;
        uint64_t last_activity_ms = 0;
    };

    struct RateWindow {
        uint64_t window_start_ms = 0;
        uint32_t count = 0;
    };

    uint64_t compute_cookie(const Endpoint& ep, uint64_t bucket) const;
    bool verify_cookie(const Endpoint& ep, uint64_t cookie, uint64_t now_ms) const;
    bool allow_request(const std::string& ip, uint64_t now_ms);
    size_t rooms_for_ip(const std::string& ip) const;

    void handle_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms);
    void send_control(const Endpoint& to, PacketType type, const uint8_t* payload, size_t len);

    UdpTransport transport_;
    RelayLimits limits_;
    std::array<uint8_t, 32> cookie_secret_{};
    std::unordered_map<std::string, Room> rooms_;
    std::unordered_map<std::string, std::string> request_to_room_;  // "ip:port#req_id" -> room_code
    std::unordered_map<std::string, RateWindow> rate_windows_;
    uint32_t rejected_non_members_ = 0;
    uint32_t rate_limited_count_ = 0;
};

}  // namespace ntr::netplay
