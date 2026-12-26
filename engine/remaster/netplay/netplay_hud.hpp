#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "story_coop/coop_puppet.hpp"
#include "transport/netplay_protocol.hpp"

namespace ntr::netplay {

struct NetplayHudSnapshot {
    bool connected = false;
    bool rom_mismatch_warning = false;
    bool ra_hardcore_paused = false;
    NetplayMode mode = NetplayMode::Off;
    std::string room_code;
    uint32_t ping_ms = 0;
    uint32_t jitter_ms = 0;
    std::vector<std::string> remote_presence_lines;
};

// Formats compact HUD overlay strings for desktop and Android.
class NetplayHud {
public:
    static std::string format_status_badge(const NetplayHudSnapshot& snap);
    static std::vector<std::string> format_overlay_lines(const NetplayHudSnapshot& snap);
};

}  // namespace ntr::netplay
