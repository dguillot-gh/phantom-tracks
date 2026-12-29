// Session coordinator wiring APClient, APWorldMap, APDataPackageCache, and the
// runtime game-state adapter with safe item delivery, save-embedded & sidecar persistence,
// DeathLink, PopTracker data storage updates, goal detection, and RetroAchievements gating.
#pragma once

#include "ap_bridge_ifaces.hpp"
#include "ap_client.hpp"
#include "ap_datapackage_cache.hpp"
#include "ap_world_map.hpp"

#include <cstdint>
#include <deque>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace ntr::ap {

struct APSessionConfig {
    APConfig client;
    std::string sidecar_dir;     // Directory for seed/slot-scoped sidecar state files
    std::string datapackage_dir; // Directory for checksum-keyed DataPackage cache
    bool death_link_enabled = false;
};

struct APSidecarState {
    std::string seed_name;
    std::string slot_name;
    int32_t last_received_index = 0;
    std::set<int64_t> sent_locations;
    std::unordered_map<std::string, int32_t> progressive_tiers;
    bool goal_sent = false;
};

// Snapshot stored alongside the game's save file / save state so loading an older save
// or save state never loses items received after that point.
using APSaveState = APSidecarState;

class APSession {
public:
    APSession(APClient& client, APWorldMap& world_map, IGameStateAdapter* adapter = nullptr);

    void set_adapter(IGameStateAdapter* adapter);
    void set_toast_callback(ToastCallback cb);
    void set_print_callback(std::function<void(const APPrintMessage&)> cb);

    // Starts an Archipelago session (default OFF until explicitly started).
    void start(const APSessionConfig& config);

    // Stops the active session and flushes sidecar state to disk.
    void stop();

    bool is_active() const { return active_; }
    bool is_connected() const { return client_.is_connected(); }
    APState state() const { return client_.state(); }

    // RetroAchievements Hardcore mode MUST be disabled whenever an AP session is active.
    bool is_ra_hardcore_blocked() const { return active_; }

    // Call once per emulation frame tick (non-blocking).
    void tick();

    // Invoked by CheckInterceptCallback when the player completes a randomized check.
    void on_local_check_completed(const RandoLocationId& location_id);

    // Sends a chat message or command (e.g. "!hint", "!release") to the AP server.
    void send_chat(const std::string& text);

    // Toggles DeathLink for the active session config (player's choice always wins).
    void set_death_link_enabled(bool enabled);
    bool death_link_enabled() const { return death_link_enabled_; }

    // Save / save-state integration so item index & progressive tiers travel with the save.
    APSaveState export_save_state() const;
    void import_save_state(const APSaveState& state);

    // Versioned binary ("APSV") save-binding helpers (includes deferred_unknown_items & CRC32).
    std::vector<uint8_t> export_save_blob() const;
    bool import_save_blob(const std::vector<uint8_t>& bytes);
    void reset_for_new_save();

    // Introspection helpers for UI and tests.
    int32_t last_received_index() const { return sidecar_.last_received_index; }
    size_t pending_item_count() const { return pending_items_.size(); }
    size_t deferred_unknown_count() const { return deferred_unknown_items_.size(); }
    bool goal_sent() const { return sidecar_.goal_sent; }
    const APSlotData& slot_data() const { return slot_data_; }
    const APSidecarState& sidecar_state() const { return sidecar_; }
    const std::deque<APPrintMessage>& message_log() const { return message_log_; }
    const std::string& last_toast() const { return last_toast_; }

    // Sidecar persistence helpers (public for direct unit testing).
    static std::string sidecar_file_path(const std::string& dir,
                                         const std::string& seed_name,
                                         const std::string& slot_name);
    bool load_sidecar(const std::string& seed_name, const std::string& slot_name);
    bool save_sidecar() const;

private:
    void handle_event(const APClientEvent& ev);
    void deliver_one_pending_item();
    bool has_pending_index(int32_t index) const;
    void push_toast(const std::string& msg);
    void push_log(const APPrintMessage& msg);
    void sync_poptracker_stage();
    void sync_poptracker_checked_locations();

    APClient& client_;
    APWorldMap& world_map_;
    APDataPackageCache datapackage_cache_;
    IGameStateAdapter* adapter_ = nullptr;
    ToastCallback toast_cb_;
    std::function<void(const APPrintMessage&)> print_cb_;

    APSessionConfig config_;
    bool active_ = false;
    bool death_link_enabled_ = false;
    bool suppress_next_local_death_ = false;
    std::string last_stage_sent_;
    std::string last_toast_;
    std::set<int64_t> warned_unknown_items_;

    APSlotData slot_data_;
    APSidecarState sidecar_;
    std::deque<APReceivedItem> pending_items_;
    std::vector<APReceivedItem> deferred_unknown_items_;
    std::deque<APPrintMessage> message_log_;
    std::unordered_map<std::string, std::string> room_checksums_;

    static constexpr size_t kMaxLogEntries = 200;
};

}  // namespace ntr::ap
