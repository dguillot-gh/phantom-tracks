#pragma once

#include <cstdint>
#include <string>

#include "transport/netplay_protocol.hpp"

namespace ntr::netplay {

enum class ConnectMethod : uint8_t {
    RoomCode = 0,
    DirectIp = 1,
};

// Connection and lobby configuration (default OFF).
// Nothing listens or connects until host() or join() is explicitly called.
struct NetplayConfig {
    bool enabled = false;  // Default OFF
    NetplayMode mode = NetplayMode::Off;
    ConnectMethod method = ConnectMethod::RoomCode;

    // Connectivity settings (IPv4 literals or DNS hostnames)
    std::string relay_host = "127.0.0.1";
    uint16_t relay_port = 24800;
    std::string room_code;
    std::string direct_host = "127.0.0.1";
    uint16_t direct_port = 24801;

    // Identity
    std::string nickname = "Link";
    TunicColor tunic_color = TunicColor::Green;

    // Connection idle timeout (milliseconds)
    uint64_t timeout_ms = 10000;
    uint64_t ping_interval_ms = 1000;
};

}  // namespace ntr::netplay
