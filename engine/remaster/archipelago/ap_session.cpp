#include "ap_session.hpp"

#include "ap_json.hpp"
#include "ap_save_binding.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ntr::ap {

namespace fs = std::filesystem;

namespace {

std::string sanitize_key(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "default" : out;
}

bool write_file_atomic(const fs::path& path, const std::string& content) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs.good()) return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace

APSession::APSession(APClient& client, APWorldMap& world_map, IGameStateAdapter* adapter)
    : client_(client), world_map_(world_map), adapter_(adapter) {
    if (adapter_) {
        adapter_->register_check_intercept(
            [this](const RandoLocationId& id) { on_local_check_completed(id); });
    }
}

void APSession::set_adapter(IGameStateAdapter* adapter) {
    adapter_ = adapter;
    if (adapter_) {
        adapter_->register_check_intercept(
            [this](const RandoLocationId& id) { on_local_check_completed(id); });
    }
}

void APSession::set_toast_callback(ToastCallback cb) {
    toast_cb_ = std::move(cb);
}

void APSession::set_print_callback(std::function<void(const APPrintMessage&)> cb) {
    print_cb_ = std::move(cb);
}

void APSession::start(const APSessionConfig& config) {
    config_ = config;
    if (config_.client.game_name.empty()) {
        config_.client.game_name = world_map_.ap_game_name();
    }
    datapackage_cache_.set_cache_dir(config_.datapackage_dir);
    death_link_enabled_ = config_.death_link_enabled || config_.client.death_link;
    config_.client.death_link = death_link_enabled_;

    active_ = true;
    suppress_next_local_death_ = false;
    last_stage_sent_.clear();
    warned_unknown_items_.clear();
    pending_items_.clear();
    deferred_unknown_items_.clear();
    slot_data_ = {};
    sidecar_ = {};
    sidecar_.slot_name = config_.client.slot_name;
    world_map_.reset_progressive_tiers();

    client_.reset_last_received_index(0);
    client_.connect(config_.client);
    push_toast("Archipelago: connecting to " + config_.client.server_address);
}

void APSession::stop() {
    if (active_) {
        save_sidecar();
    }
    active_ = false;
    client_.disconnect();
    push_toast("Archipelago: disconnected");
}

void APSession::tick() {
    if (!active_) return;

    // 1. Drain inbound protocol events without blocking the emulation loop.
    auto events = client_.poll();
    for (const auto& ev : events) {
        handle_event(ev);
    }

    // 2. Deliver at most one buffered item per frame when the game state is safe.
    deliver_one_pending_item();

    if (!adapter_) return;

    // 3. Outbound DeathLink detection (skip echo caused by remote DeathLink).
    if (adapter_->consume_local_death_event()) {
        if (suppress_next_local_death_) {
            suppress_next_local_death_ = false;
        } else if (death_link_enabled_ && client_.is_connected()) {
            const std::string source = config_.client.slot_name.empty()
                                           ? "Player"
                                           : config_.client.slot_name;
            client_.send_death_link(source, source + " ran out of hearts");
            push_toast("DeathLink sent!");
        }
    }

    // 4. Victory detection -> automatic StatusUpdate(CLIENT_GOAL).
    if (!sidecar_.goal_sent && client_.is_connected() && adapter_->is_goal_completed()) {
        sidecar_.goal_sent = true;
        client_.send_status_update(APClientStatus::Goal);
        save_sidecar();
        push_toast("Goal completed! Sent CLIENT_GOAL to Archipelago.");
    }

    // 5. PopTracker auto-tracking stage sync.
    if (client_.is_connected()) {
        sync_poptracker_stage();
    }
}

void APSession::on_local_check_completed(const RandoLocationId& location_id) {
    if (!active_) return;
    const MappedLocation* loc = world_map_.find_location_by_rando_id(location_id);
    if (!loc) return;
    if (sidecar_.sent_locations.count(loc->ap_id) > 0) return;

    sidecar_.sent_locations.insert(loc->ap_id);
    client_.send_location_checks({loc->ap_id});
    if (loc->is_goal && !sidecar_.goal_sent) {
        sidecar_.goal_sent = true;
        client_.send_status_update(APClientStatus::Goal);
    }
    sync_poptracker_checked_locations();
    save_sidecar();
}

void APSession::send_chat(const std::string& text) {
    if (!active_ || text.empty()) return;
    client_.send_say(text);
}

void APSession::set_death_link_enabled(bool enabled) {
    death_link_enabled_ = enabled;
    config_.death_link_enabled = enabled;
    config_.client.death_link = enabled;
}

APSaveState APSession::export_save_state() const {
    APSaveState snap = sidecar_;
    snap.progressive_tiers = world_map_.progressive_tiers();
    return snap;
}

void APSession::import_save_state(const APSaveState& state) {
    sidecar_ = state;
    world_map_.set_progressive_tiers(sidecar_.progressive_tiers);
    pending_items_.clear();
    warned_unknown_items_.clear();
    client_.reset_last_received_index(sidecar_.last_received_index);
    if (active_ && client_.is_connected()) {
        client_.send_sync();
    }
}

std::vector<uint8_t> APSession::export_save_blob() const {
    ApSaveStateBlob blob{};
    blob.seed_hash = compute_ap_seed_hash(sidecar_.seed_name, sidecar_.slot_name);
    blob.received_index = static_cast<uint32_t>(std::max<int32_t>(0, sidecar_.last_received_index));
    blob.checked_locations.assign(sidecar_.sent_locations.begin(), sidecar_.sent_locations.end());
    std::sort(blob.checked_locations.begin(), blob.checked_locations.end());
    for (const auto& item : pending_items_) {
        PendingApItem p{};
        p.item_id = item.item.item_id;
        p.location_id = item.item.location_id;
        p.sender_player = item.item.player_id;
        p.flags = static_cast<int32_t>(item.item.flags);
        p.receive_index = static_cast<uint32_t>(std::max<int32_t>(0, item.index));
        blob.pending_items.push_back(p);
    }
    for (const auto& item : deferred_unknown_items_) {
        PendingApItem p{};
        p.item_id = item.item.item_id;
        p.location_id = item.item.location_id;
        p.sender_player = item.item.player_id;
        p.flags = static_cast<int32_t>(item.item.flags);
        p.receive_index = static_cast<uint32_t>(std::max<int32_t>(0, item.index));
        blob.deferred_unknown_items.push_back(p);
    }
    return serialize_ap_save_state(blob);
}

bool APSession::import_save_blob(const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) {
        reset_for_new_save();
        return true;
    }
    ApSaveStateBlob blob{};
    if (!deserialize_ap_save_state(bytes, blob)) {
        return false;
    }
    sidecar_.last_received_index = static_cast<int32_t>(blob.received_index);
    sidecar_.sent_locations.clear();
    for (int64_t loc : blob.checked_locations) {
        sidecar_.sent_locations.insert(loc);
    }
    pending_items_.clear();
    for (const auto& p : blob.pending_items) {
        APReceivedItem r{};
        r.index = static_cast<int32_t>(p.receive_index);
        r.item.item_id = p.item_id;
        r.item.location_id = p.location_id;
        r.item.player_id = p.sender_player;
        r.item.flags = static_cast<uint32_t>(p.flags);
        pending_items_.push_back(r);
    }
    // Re-evaluate deferred unknowns on load so a future version with mappings delivers them.
    deferred_unknown_items_.clear();
    for (const auto& p : blob.deferred_unknown_items) {
        APReceivedItem r{};
        r.index = static_cast<int32_t>(p.receive_index);
        r.item.item_id = p.item_id;
        r.item.location_id = p.location_id;
        r.item.player_id = p.sender_player;
        r.item.flags = static_cast<uint32_t>(p.flags);
        if (world_map_.find_item_by_ap_id(p.item_id) != nullptr) {
            pending_items_.push_back(r);
        } else {
            deferred_unknown_items_.push_back(r);
        }
    }
    warned_unknown_items_.clear();
    client_.reset_last_received_index(sidecar_.last_received_index);
    if (active_ && client_.is_connected()) {
        client_.send_sync();
    }
    return true;
}

void APSession::reset_for_new_save() {
    sidecar_.last_received_index = 0;
    sidecar_.sent_locations.clear();
    sidecar_.progressive_tiers.clear();
    sidecar_.goal_sent = false;
    pending_items_.clear();
    deferred_unknown_items_.clear();
    warned_unknown_items_.clear();
    world_map_.reset_progressive_tiers();
    client_.reset_last_received_index(0);
}

bool APSession::has_pending_index(int32_t index) const {
    for (const auto& item : pending_items_) {
        if (item.index == index) return true;
    }
    return false;
}

void APSession::handle_event(const APClientEvent& ev) {
    switch (ev.kind) {
        case APEventKind::RoomInfoReceived: {
            room_checksums_ = ev.room_info.datapackage_checksums;
            if (!ev.room_info.seed_name.empty()) {
                const bool seed_changed = !sidecar_.seed_name.empty() &&
                                          sidecar_.seed_name != ev.room_info.seed_name;
                if (seed_changed) {
                    sidecar_ = {};
                    pending_items_.clear();
                    warned_unknown_items_.clear();
                    world_map_.reset_progressive_tiers();
                }
                load_sidecar(ev.room_info.seed_name, config_.client.slot_name);
                client_.reset_last_received_index(sidecar_.last_received_index);
            }
            // Request DataPackage only for games missing from the local cache.
            std::vector<std::string> missing_games;
            for (const auto& [game, checksum] : room_checksums_) {
                if (!datapackage_cache_.has_game(game, checksum)) {
                    missing_games.push_back(game);
                }
            }
            if (!missing_games.empty()) {
                client_.request_data_package(missing_games);
            }
            break;
        }
        case APEventKind::Connected: {
            slot_data_ = ev.slot_data;
            // Player's DeathLink choice always wins; do not override from slot_data.
            if (!slot_data_.seed_name.empty()) {
                load_sidecar(slot_data_.seed_name, slot_data_.slot_name);
                client_.reset_last_received_index(sidecar_.last_received_index);
            }
            client_.send_status_update(APClientStatus::Playing);
            // Re-send any checked locations in case of reconnect.
            if (!sidecar_.sent_locations.empty()) {
                std::vector<int64_t> ids(sidecar_.sent_locations.begin(),
                                         sidecar_.sent_locations.end());
                client_.send_location_checks(ids);
            }
            sync_poptracker_checked_locations();
            push_toast("Archipelago: connected as " + slot_data_.slot_name);
            break;
        }
        case APEventKind::ConnectionRefused: {
            std::string reason = "Connection refused";
            if (!ev.refuse_reasons.empty()) {
                reason += ": " + ev.refuse_reasons.front();
            }
            push_toast(reason);
            break;
        }
        case APEventKind::ReceivedItems: {
            for (const auto& item : ev.received_items) {
                if (item.index < sidecar_.last_received_index) continue;
                if (has_pending_index(item.index)) continue;
                pending_items_.push_back(item);
            }
            std::sort(pending_items_.begin(), pending_items_.end(),
                      [](const APReceivedItem& a, const APReceivedItem& b) {
                          return a.index < b.index;
                      });
            break;
        }
        case APEventKind::PrintMessage: {
            push_log(ev.print_message);
            break;
        }
        case APEventKind::DeathLinkReceived: {
            if (!death_link_enabled_) break;
            if (ev.death_link.source == config_.client.slot_name) break;
            std::string msg = "DeathLink from " + ev.death_link.source;
            if (!ev.death_link.cause.empty()) msg += ": " + ev.death_link.cause;
            push_toast(msg);
            if (adapter_) {
                suppress_next_local_death_ = true;
                adapter_->trigger_remote_death(ev.death_link.source, ev.death_link.cause);
            }
            break;
        }
        case APEventKind::DataPackageReceived: {
            datapackage_cache_.ingest_datapackage_json(ev.datapackage_json, room_checksums_);
            break;
        }
        case APEventKind::Error: {
            push_toast("Archipelago error: " + ev.message);
            break;
        }
        case APEventKind::StateChanged:
        case APEventKind::DataStorageRetrieved:
            break;
    }
}

void APSession::deliver_one_pending_item() {
    if (pending_items_.empty()) return;
    // Never consume or mark items received without a connected game adapter.
    if (!adapter_) return;
    if (!adapter_->is_safe_to_grant_item()) return;

    while (!pending_items_.empty()) {
        const APReceivedItem& peek = pending_items_.front();
        if (peek.index < sidecar_.last_received_index) {
            pending_items_.pop_front();
            continue;
        }
        // If there is a gap before the next queued item, ask the server to Sync.
        if (peek.index > sidecar_.last_received_index) {
            client_.send_sync();
            return;
        }

        const MappedItem* mapped = world_map_.find_item_by_ap_id(peek.item.item_id);
        if (!mapped) {
            // Set unmapped item aside in deferred_unknown_items_, log once per unique id,
            // and continue immediately so subsequent known items are never blocked.
            APReceivedItem deferred = std::move(pending_items_.front());
            pending_items_.pop_front();
            deferred_unknown_items_.push_back(deferred);
            sidecar_.last_received_index = deferred.index + 1;
            client_.set_last_received_index(sidecar_.last_received_index);
            if (warned_unknown_items_.insert(deferred.item.item_id).second) {
                push_toast("Archipelago: unknown item id " +
                           std::to_string(deferred.item.item_id) +
                           " set aside for a later version");
            }
            save_sidecar();
            continue;
        }

        int32_t candidate_tier = 1;
        if (mapped->kind == "progressive") {
            const int32_t cur = world_map_.current_progressive_tier(mapped->rando_id);
            candidate_tier = std::min(cur + 1, std::max(1, mapped->max_tier));
        }

        if (!adapter_->grant_item(mapped->rando_id, candidate_tier)) {
            // Game was not ready; keep item at front and DO NOT advance progressive tier or index.
            return;
        }

        // Only advance progressive tier AFTER grant_item() succeeds.
        if (mapped->kind == "progressive") {
            world_map_.advance_progressive_tier(mapped->rando_id);
            sidecar_.progressive_tiers = world_map_.progressive_tiers();
        }

        APReceivedItem delivered = std::move(pending_items_.front());
        pending_items_.pop_front();

        sidecar_.last_received_index = delivered.index + 1;
        client_.set_last_received_index(sidecar_.last_received_index);
        save_sidecar();

        std::string display_name = mapped->name;
        if (display_name.empty()) {
            display_name = datapackage_cache_.item_name(config_.client.game_name, delivered.item.item_id);
        }
        if (display_name.empty()) {
            display_name = "Item #" + std::to_string(delivered.item.item_id);
        }
        const std::string sender = delivered.sender_name.empty() ? "Multiworld" : delivered.sender_name;
        push_toast("Received " + display_name + " from " + sender);
        return;
    }
}

void APSession::push_toast(const std::string& msg) {
    last_toast_ = msg;
    if (toast_cb_) toast_cb_(msg);
}

void APSession::push_log(const APPrintMessage& msg) {
    message_log_.push_back(msg);
    while (message_log_.size() > kMaxLogEntries) {
        message_log_.pop_front();
    }
    if (print_cb_) print_cb_(msg);
}

void APSession::sync_poptracker_stage() {
    if (!adapter_) return;
    const auto& keys = world_map_.poptracker_keys();
    if (keys.current_stage_key.empty()) return;
    const std::string stage = adapter_->current_stage_id();
    if (stage.empty() || stage == last_stage_sent_) return;
    last_stage_sent_ = stage;
    client_.send_data_storage_set(keys.current_stage_key, json_quote_string(stage));
}

void APSession::sync_poptracker_checked_locations() {
    const auto& keys = world_map_.poptracker_keys();
    if (keys.checked_locations_key.empty()) return;
    JsonValue arr = JsonValue::make_array();
    for (int64_t id : sidecar_.sent_locations) {
        arr.arr_val.push_back(JsonValue::make_int(id));
    }
    client_.send_data_storage_set(keys.checked_locations_key, json_stringify(arr));
}

std::string APSession::sidecar_file_path(const std::string& dir,
                                         const std::string& seed_name,
                                         const std::string& slot_name) {
    if (dir.empty()) return {};
    fs::path p(dir);
    p /= "ap_" + sanitize_key(seed_name) + "_" + sanitize_key(slot_name) + ".json";
    return p.string();
}

bool APSession::load_sidecar(const std::string& seed_name, const std::string& slot_name) {
    sidecar_.seed_name = seed_name;
    sidecar_.slot_name = slot_name;
    if (config_.sidecar_dir.empty()) return false;

    const std::string path = sidecar_file_path(config_.sidecar_dir, seed_name, slot_name);
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();

    JsonValue root;
    if (!json_parse(oss.str(), root) || !root.is_object()) return false;

    if (const auto* idx = root.find("last_received_index")) {
        sidecar_.last_received_index = static_cast<int32_t>(idx->as_int(0));
    }
    if (const auto* gs = root.find("goal_sent")) {
        sidecar_.goal_sent = gs->as_bool(false);
    }
    if (const auto* locs = root.find("sent_locations"); locs && locs->is_array()) {
        for (const auto& v : locs->arr_val) {
            if (v.is_int()) sidecar_.sent_locations.insert(v.as_int());
        }
    }
    if (const auto* tiers = root.find("progressive_tiers"); tiers && tiers->is_object()) {
        sidecar_.progressive_tiers.clear();
        for (const auto& [k, v] : tiers->obj_val) {
            if (v.is_int()) {
                sidecar_.progressive_tiers[k] = static_cast<int32_t>(v.as_int(0));
            }
        }
        world_map_.set_progressive_tiers(sidecar_.progressive_tiers);
    }
    return true;
}

bool APSession::save_sidecar() const {
    if (config_.sidecar_dir.empty() || sidecar_.seed_name.empty()) return false;
    const std::string path = sidecar_file_path(config_.sidecar_dir,
                                               sidecar_.seed_name,
                                               sidecar_.slot_name);
    JsonValue obj = JsonValue::make_object();
    obj["seed_name"] = JsonValue::make_string(sidecar_.seed_name);
    obj["slot_name"] = JsonValue::make_string(sidecar_.slot_name);
    obj["last_received_index"] = JsonValue::make_int(sidecar_.last_received_index);
    obj["goal_sent"] = JsonValue::make_bool(sidecar_.goal_sent);
    JsonValue arr = JsonValue::make_array();
    for (int64_t id : sidecar_.sent_locations) {
        arr.arr_val.push_back(JsonValue::make_int(id));
    }
    obj["sent_locations"] = std::move(arr);
    JsonValue tiers = JsonValue::make_object();
    for (const auto& [k, v] : sidecar_.progressive_tiers) {
        tiers[k] = JsonValue::make_int(v);
    }
    obj["progressive_tiers"] = std::move(tiers);
    return write_file_atomic(path, json_stringify(obj));
}

}  // namespace ntr::ap
