#include "ap_ui_state.hpp"

namespace ntr::ap {

void APUiState::sync_from_session(const APSession& session) {
    connection_state = session.state();
    status_pill = ap_state_label(connection_state);
    ra_hardcore_blocked = session.is_ra_hardcore_blocked();
    pending_items = session.pending_item_count();
    last_received_index = session.last_received_index();
    goal_sent = session.goal_sent();
    death_link = session.death_link_enabled();
}

void APUiState::push_toast(const std::string& text, double now_sec, double duration_sec) {
    if (text.empty()) return;
    active_toasts.push_back(APToastItem{text, now_sec + duration_sec});
    while (active_toasts.size() > kMaxUiToasts) {
        active_toasts.pop_front();
    }
}

void APUiState::prune_toasts(double now_sec) {
    while (!active_toasts.empty() && active_toasts.front().expires_at_sec <= now_sec) {
        active_toasts.pop_front();
    }
}

void APUiState::append_log(const APPrintMessage& msg) {
    log_entries.push_back(msg);
    while (log_entries.size() > kMaxUiLogEntries) {
        log_entries.pop_front();
    }
}

bool APUiState::submit_chat(APSession& session) {
    if (chat_input.empty() || !session.is_active()) return false;
    session.send_chat(chat_input);
    chat_input.clear();
    return true;
}

void APUiState::toggle_connect(APSession& session,
                               const std::string& sidecar_dir,
                               const std::string& datapackage_dir) {
    if (session.is_active()) {
        session.stop();
        enabled = false;
        sync_from_session(session);
        return;
    }

    APSessionConfig cfg;
    cfg.client.server_address = server_address.empty() ? "archipelago.gg:38281" : server_address;
    cfg.client.slot_name = slot_name;
    cfg.client.password = password;
    cfg.client.death_link = death_link;
    cfg.client.use_tls = cfg.client.server_address.rfind("ws://", 0) != 0;
    cfg.death_link_enabled = death_link;
    cfg.sidecar_dir = sidecar_dir;
    cfg.datapackage_dir = datapackage_dir;

    enabled = true;
    session.start(cfg);
    sync_from_session(session);
}

}  // namespace ntr::ap
