#include "netplay_hud.hpp"

#include <cstdio>

namespace ntr::netplay {

std::string NetplayHud::format_status_badge(const NetplayHudSnapshot& snap) {
    if (!snap.connected) return {};
    const char* mode_name = (snap.mode == NetplayMode::DsBattle) ? "Battle" : "Co-op";
    char buf[96];
    if (!snap.room_code.empty()) {
        std::snprintf(buf, sizeof(buf), "[%s %s | %u ms (+/-%u)]", mode_name, snap.room_code.c_str(),
                      snap.ping_ms, snap.jitter_ms);
    } else {
        std::snprintf(buf, sizeof(buf), "[%s | %u ms (+/-%u)]", mode_name, snap.ping_ms, snap.jitter_ms);
    }
    return std::string(buf);
}

std::vector<std::string> NetplayHud::format_overlay_lines(const NetplayHudSnapshot& snap) {
    std::vector<std::string> lines;
    if (!snap.connected) return lines;
    lines.push_back(format_status_badge(snap));
    if (snap.ra_hardcore_paused) {
        lines.emplace_back("RA Hardcore paused during multiplayer");
    }
    if (snap.rom_mismatch_warning) {
        lines.emplace_back("Warning: ROM region/hash mismatch");
    }
    for (const auto& p : snap.remote_presence_lines) {
        lines.push_back(p);
    }
    return lines;
}

}  // namespace ntr::netplay
