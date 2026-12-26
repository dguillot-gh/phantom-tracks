#pragma once

#include <cstdint>
#include <string>

#include "story_coop/coop_state_sync.hpp"
#include "transport/netplay_protocol.hpp"

namespace ntr::netplay {

enum class ConnectMethod : uint8_t {
    RoomCode = 0,
    DirectIp = 1,
};

// Online Multiplayer configuration (default OFF).
// RetroAchievements Hardcore mode is automatically disabled while connected.
struct NetplayConfig {
    bool enabled = false;  // Default OFF
    NetplayMode mode = NetplayMode::StoryCoop;
    ConnectMethod method = ConnectMethod::RoomCode;

    // Connectivity settings
    std::string relay_host = "127.0.0.1";
    uint16_t relay_port = 24800;
    std::string room_code;
    std::string direct_host = "127.0.0.1";
    uint16_t direct_port = 24801;

    // Identity
    std::string nickname = "Link";
    TunicColor tunic_color = TunicColor::Green;

    // Story Co-op rules (DeathLink defaults OFF)
    CoopRules coop_rules;
};

// Safety gate: RetroAchievements Hardcore mode MUST be disabled while in any active multiplayer session.
inline bool retro_achievements_hardcore_allowed(bool netplay_connected) {
    return !netplay_connected;
}

}  // namespace ntr::netplay
