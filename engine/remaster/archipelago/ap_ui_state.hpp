// Shared Desktop + Android UI state model for the Archipelago menu panel,
// live connection status pill, toast queue, and scrollable multiworld log/chat overlay.
#pragma once

#include "ap_session.hpp"

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace ntr::ap {

struct APToastItem {
    std::string text;
    double expires_at_sec = 0.0;
};

struct APUiState {
    // Connection form fields (defaults to OFF).
    bool enabled = false;
    std::string server_address = "archipelago.gg:38281";
    std::string slot_name;
    std::string password;
    bool death_link = false;

    // Overlay visibility & input buffer.
    bool log_overlay_open = false;
    std::string chat_input;

    // Live presentation state synced from APSession.
    APState connection_state = APState::Disconnected;
    std::string status_pill = "Disconnected";
    bool ra_hardcore_blocked = false;
    size_t pending_items = 0;
    int32_t last_received_index = 0;
    bool goal_sent = false;

    std::deque<APToastItem> active_toasts;
    std::deque<APPrintMessage> log_entries;
    static constexpr size_t kMaxUiToasts = 4;
    static constexpr size_t kMaxUiLogEntries = 200;
    static constexpr double kDefaultToastDurationSec = 4.5;

    // Syncs read-only status fields from the active session.
    void sync_from_session(const APSession& session);

    // Pushes a HUD toast notification with an expiration timestamp.
    void push_toast(const std::string& text, double now_sec,
                    double duration_sec = kDefaultToastDurationSec);

    // Removes expired HUD toasts.
    void prune_toasts(double now_sec);

    // Appends a multiworld log/chat line.
    void append_log(const APPrintMessage& msg);

    // Submits chat_input (including commands like "!hint", "!release") through APSession.
    bool submit_chat(APSession& session);

    // Toggles connection based on current form fields.
    void toggle_connect(APSession& session,
                        const std::string& sidecar_dir,
                        const std::string& datapackage_dir);
};

}  // namespace ntr::ap
