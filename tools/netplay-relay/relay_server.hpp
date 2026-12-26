#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "transport/udp_transport.hpp"

namespace ntr::netplay {

// Lightweight, dependency-minimal room-code UDP relay server core.
// Supports 6-character room-code lobbies for NAT traversal across desktop and Android.
class RelayServer {
public:
    RelayServer();

    bool start(const std::string& bind_ip, uint16_t port, std::string& error);
    void stop();
    bool is_running() const { return transport_.is_open(); }
    uint16_t port() const { return transport_.local_port(); }

    size_t poll(uint64_t now_ms);
    size_t room_count() const { return rooms_.size(); }

    // Expire idle rooms older than timeout_ms (default 5 minutes).
    void prune_expired(uint64_t now_ms, uint64_t timeout_ms = 300000);

private:
    struct Room {
        std::string code;
        std::vector<Endpoint> members;
        uint64_t last_activity_ms = 0;
    };

    void handle_datagram(const std::vector<uint8_t>& raw, const Endpoint& from, uint64_t now_ms);
    void send_control(const Endpoint& to, PacketType type, const uint8_t* payload, size_t len);

    UdpTransport transport_;
    std::unordered_map<std::string, Room> rooms_;
    uint64_t seed_counter_ = 1;
};

}  // namespace ntr::netplay
