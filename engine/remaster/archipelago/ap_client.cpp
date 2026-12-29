#include "ap_client.hpp"

#include "ap_json.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <sstream>

namespace ntr::ap {

namespace {

double unix_timestamp_now() {
    using namespace std::chrono;
    return duration<double>(system_clock::now().time_since_epoch()).count();
}

std::string make_packet_array(const JsonValue& pkt) {
    return json_stringify(JsonValue::make_array({pkt}));
}

std::string flatten_print_json(const JsonValue& pkt) {
    const JsonValue* data = pkt.find("data");
    if (!data || !data->is_array()) return {};
    std::string out;
    for (const auto& part : data->arr_val) {
        if (!part.is_object()) continue;
        const JsonValue* text = part.find("text");
        if (text && text->is_string()) {
            out += text->as_string();
        }
    }
    return out;
}

}  // namespace

APClient::APClient(TransportFactory factory)
    : transport_factory_(factory ? std::move(factory) : create_default_ws_transport) {}

APClient::~APClient() {
    disconnect();
}

void APClient::connect(const APConfig& config) {
    disconnect();
    {
        std::lock_guard<std::mutex> lk(data_mu_);
        active_config_ = config;
        local_slot_ = -1;
        local_team_ = 0;
        seed_name_.clear();
        player_aliases_.clear();
    }
    {
        std::lock_guard<std::mutex> lk(out_mu_);
        outbound_queue_.clear();
    }
    // Always reset index on a fresh connect so a second seed never skips its first items.
    last_received_index_.store(0);
    stop_requested_.store(false);
    set_state(APState::Connecting, "Connecting to " + config.server_address);
    worker_ = std::thread(&APClient::worker_loop, this, config);
}

void APClient::disconnect() {
    stop_requested_.store(true);
    out_cv_.notify_all();

    std::shared_ptr<IWebSocketTransport> active;
    {
        std::lock_guard<std::mutex> lk(transport_mu_);
        active = transport_;
    }
    if (active) {
        active->close(1000, "Client disconnect");
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    {
        std::lock_guard<std::mutex> lk(transport_mu_);
        transport_.reset();
    }
    if (state_.load() != APState::Disconnected) {
        set_state(APState::Disconnected, "Disconnected");
    }
}

std::vector<APClientEvent> APClient::poll() {
    std::vector<APClientEvent> drained;
    std::lock_guard<std::mutex> lk(in_mu_);
    drained.reserve(inbound_events_.size());
    while (!inbound_events_.empty()) {
        drained.push_back(std::move(inbound_events_.front()));
        inbound_events_.pop_front();
    }
    return drained;
}

void APClient::send_location_checks(const std::vector<int64_t>& location_ids) {
    if (location_ids.empty()) return;
    JsonValue arr = JsonValue::make_array();
    for (int64_t id : location_ids) {
        arr.arr_val.push_back(JsonValue::make_int(id));
    }
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("LocationChecks");
    pkt["locations"] = std::move(arr);
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::send_say(const std::string& text) {
    if (text.empty()) return;
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("Say");
    pkt["text"] = JsonValue::make_string(text);
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::send_death_link(const std::string& source, const std::string& cause) {
    JsonValue data = JsonValue::make_object();
    data["time"] = JsonValue::make_double(unix_timestamp_now());
    data["source"] = JsonValue::make_string(source);
    if (!cause.empty()) {
        data["cause"] = JsonValue::make_string(cause);
    }
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("Bounce");
    pkt["tags"] = JsonValue::make_array({JsonValue::make_string("DeathLink")});
    pkt["data"] = std::move(data);
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::send_status_update(APClientStatus status) {
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("StatusUpdate");
    pkt["status"] = JsonValue::make_int(static_cast<int64_t>(status));
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::send_sync() {
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("Sync");
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::request_data_package(const std::vector<std::string>& games) {
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("GetDataPackage");
    if (!games.empty()) {
        JsonValue arr = JsonValue::make_array();
        for (const auto& g : games) arr.arr_val.push_back(JsonValue::make_string(g));
        pkt["games"] = std::move(arr);
    }
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::send_data_storage_get(const std::vector<std::string>& keys) {
    if (keys.empty()) return;
    JsonValue arr = JsonValue::make_array();
    for (const auto& k : keys) arr.arr_val.push_back(JsonValue::make_string(k));
    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("Get");
    pkt["keys"] = std::move(arr);
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::send_data_storage_set(const std::string& key, const std::string& json_value) {
    JsonValue parsed;
    if (!json_parse(json_value, parsed)) {
        parsed = JsonValue::make_string(json_value);
    }
    JsonValue op = JsonValue::make_object();
    op["operation"] = JsonValue::make_string("replace");
    op["value"] = std::move(parsed);

    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("Set");
    pkt["key"] = JsonValue::make_string(key);
    pkt["default"] = JsonValue::make_null();
    pkt["want_reply"] = JsonValue::make_bool(false);
    pkt["operations"] = JsonValue::make_array({std::move(op)});
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::set_last_received_index(int32_t index) {
    int32_t cur = last_received_index_.load();
    while (index > cur && !last_received_index_.compare_exchange_weak(cur, index)) {
    }
}

void APClient::reset_last_received_index(int32_t index) {
    last_received_index_.store(std::max<int32_t>(0, index));
}

std::string APClient::player_name(int32_t slot) const {
    std::lock_guard<std::mutex> lk(data_mu_);
    auto it = player_aliases_.find(slot);
    if (it != player_aliases_.end()) return it->second;
    return "Player " + std::to_string(slot);
}

int32_t APClient::local_slot() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return local_slot_;
}

std::string APClient::seed_name() const {
    std::lock_guard<std::mutex> lk(data_mu_);
    return seed_name_;
}

void APClient::handle_server_json_for_test(const std::string& raw_json) {
    handle_server_json(raw_json);
}

void APClient::enqueue_outbound(std::string json_text) {
    {
        std::lock_guard<std::mutex> lk(out_mu_);
        outbound_queue_.push_back(std::move(json_text));
    }
    out_cv_.notify_one();
}

void APClient::push_event(APClientEvent ev) {
    std::lock_guard<std::mutex> lk(in_mu_);
    inbound_events_.push_back(std::move(ev));
}

void APClient::set_state(APState s, const std::string& msg) {
    state_.store(s);
    APClientEvent ev;
    ev.kind = APEventKind::StateChanged;
    ev.state = s;
    ev.message = msg;
    push_event(std::move(ev));
}

void APClient::send_connect_packet(const APConfig& config) {
    JsonValue version = JsonValue::make_object();
    version["major"] = JsonValue::make_int(0);
    version["minor"] = JsonValue::make_int(5);
    version["build"] = JsonValue::make_int(1);
    version["class"] = JsonValue::make_string("Version");

    JsonValue tags = JsonValue::make_array();
    for (const auto& t : config.tags) tags.arr_val.push_back(JsonValue::make_string(t));
    if (config.death_link &&
        std::find(config.tags.begin(), config.tags.end(), "DeathLink") == config.tags.end()) {
        tags.arr_val.push_back(JsonValue::make_string("DeathLink"));
    }

    JsonValue pkt = JsonValue::make_object();
    pkt["cmd"] = JsonValue::make_string("Connect");
    pkt["password"] = JsonValue::make_string(config.password);
    pkt["game"] = JsonValue::make_string(config.game_name);
    pkt["name"] = JsonValue::make_string(config.slot_name);
    pkt["uuid"] = JsonValue::make_string(config.client_uuid);
    pkt["version"] = std::move(version);
    pkt["items_handling"] = JsonValue::make_int(config.items_handling);
    pkt["tags"] = std::move(tags);
    pkt["slot_data"] = JsonValue::make_bool(true);

    set_state(APState::Handshaking, "Sending Connect for slot " + config.slot_name);
    enqueue_outbound(make_packet_array(pkt));
}

void APClient::worker_loop(APConfig config) {
    WsEndpoint endpoint;
    if (!parse_ws_endpoint(config.server_address, config.use_tls, endpoint)) {
        set_state(APState::Error, "Invalid server address: " + config.server_address);
        return;
    }

    int backoff_ms = std::max(250, config.initial_reconnect_delay_ms);
    const int max_backoff_ms = std::max(backoff_ms, config.max_reconnect_delay_ms);

    while (!stop_requested_.load()) {
        std::shared_ptr<IWebSocketTransport> t(transport_factory_());
        if (!t) {
            set_state(APState::Error, "Failed to create WebSocket transport");
            return;
        }
        {
            std::lock_guard<std::mutex> lk(transport_mu_);
            if (stop_requested_.load()) break;
            transport_ = t;
        }

        std::string ca_path = config.ca_bundle_path.empty() ? detect_system_ca_bundle()
                                                            : config.ca_bundle_path;
        if (!ca_path.empty()) {
            t->set_ca_bundle_path(ca_path);
        }
        t->set_callbacks(
            [this](const std::string& msg) { handle_server_json(msg); },
            [this](int /*code*/, const std::string& reason) {
                if (!stop_requested_.load()) {
                    set_state(APState::Reconnecting, "Disconnected: " + reason);
                }
            },
            [this](const std::string& err) {
                if (!stop_requested_.load()) {
                    APClientEvent ev;
                    ev.kind = APEventKind::Error;
                    ev.message = err;
                    push_event(std::move(ev));
                }
            });

        std::string err;
        if (!t->connect(endpoint, err)) {
            if (stop_requested_.load()) break;
            set_state(APState::Reconnecting, "Connect failed (" + err + "), retrying...");
            std::unique_lock<std::mutex> lk(out_mu_);
            out_cv_.wait_for(lk, std::chrono::milliseconds(backoff_ms),
                             [this] { return stop_requested_.load(); });
            backoff_ms = std::min(backoff_ms * 2, max_backoff_ms);
            continue;
        }

        backoff_ms = std::max(250, config.initial_reconnect_delay_ms);
        set_state(APState::WaitingForRoomInfo, "Connected socket, waiting for RoomInfo");

        while (!stop_requested_.load() && t->is_open()) {
            // Drain ALL queued outbound messages immediately (never stall waiting for server).
            std::deque<std::string> batch;
            {
                std::lock_guard<std::mutex> lk(out_mu_);
                batch.swap(outbound_queue_);
            }
            bool send_ok = true;
            for (const auto& msg : batch) {
                std::string send_err;
                if (!t->send_text(msg, send_err)) {
                    set_state(APState::Reconnecting, "Send failed: " + send_err);
                    send_ok = false;
                    break;
                }
            }
            if (!send_ok) break;
            if (!t->poll_receive(20)) {
                break;
            }
        }

        t->close(1000, "");
        {
            std::lock_guard<std::mutex> lk(transport_mu_);
            if (transport_ == t) transport_.reset();
        }
        if (!stop_requested_.load()) {
            set_state(APState::Reconnecting, "Connection lost, reconnecting...");
            std::unique_lock<std::mutex> lk(out_mu_);
            out_cv_.wait_for(lk, std::chrono::milliseconds(backoff_ms),
                             [this] { return stop_requested_.load(); });
            backoff_ms = std::min(backoff_ms * 2, max_backoff_ms);
        }
    }

    std::lock_guard<std::mutex> lk(transport_mu_);
    transport_.reset();
}

void APClient::handle_server_json(const std::string& raw_json) {
    JsonValue root;
    std::string err;
    if (!json_parse(raw_json, root, &err)) {
        APClientEvent ev;
        ev.kind = APEventKind::Error;
        ev.message = err;
        push_event(std::move(ev));
        return;
    }
    if (!root.is_array()) return;
    for (const auto& pkt : root.arr_val) {
        if (!pkt.is_object()) continue;
        const JsonValue* cmd = pkt.find("cmd");
        if (!cmd || !cmd->is_string()) continue;
        handle_packet(cmd->as_string(), pkt);
    }
}

void APClient::handle_packet(const std::string& cmd, const JsonValue& pkt) {
    if (cmd == "RoomInfo") {
        APRoomInfo info;
        if (const auto* pw = pkt.find("password")) info.password_required = pw->as_bool();
        if (const auto* sn = pkt.find("seed_name")) info.seed_name = sn->as_string();
        if (const auto* tm = pkt.find("time")) info.time = tm->as_double();
        if (const auto* tags = pkt.find("tags"); tags && tags->is_array()) {
            for (const auto& t : tags->arr_val) {
                if (t.is_string()) info.tags.push_back(t.as_string());
            }
        }
        if (const auto* ver = pkt.find("version"); ver && ver->is_object()) {
            if (const auto* v = ver->find("major")) info.version.major = static_cast<int>(v->as_int());
            if (const auto* v = ver->find("minor")) info.version.minor = static_cast<int>(v->as_int());
            if (const auto* v = ver->find("build")) info.version.build = static_cast<int>(v->as_int());
        }
        if (const auto* dp = pkt.find("datapackage_checksums"); dp && dp->is_object()) {
            for (const auto& [k, v] : dp->obj_val) {
                if (v.is_string()) info.datapackage_checksums[k] = v.as_string();
            }
        }
        APConfig cfg;
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            if (!seed_name_.empty() && !info.seed_name.empty() && seed_name_ != info.seed_name) {
                last_received_index_.store(0);
            }
            seed_name_ = info.seed_name;
            cfg = active_config_;
        }
        APClientEvent ev;
        ev.kind = APEventKind::RoomInfoReceived;
        ev.room_info = info;
        push_event(std::move(ev));
        send_connect_packet(cfg);
        return;
    }

    if (cmd == "Connected") {
        APSlotData sd;
        if (const auto* t = pkt.find("team")) sd.team = static_cast<int32_t>(t->as_int());
        if (const auto* s = pkt.find("slot")) sd.slot = static_cast<int32_t>(s->as_int());
        {
            std::lock_guard<std::mutex> lk(data_mu_);
            local_team_ = sd.team;
            local_slot_ = sd.slot;
            sd.slot_name = active_config_.slot_name;
            sd.game_name = active_config_.game_name;
            sd.seed_name = seed_name_;
            if (const auto* players = pkt.find("players"); players && players->is_array()) {
                for (const auto& p : players->arr_val) {
                    if (!p.is_object()) continue;
                    const auto* ps = p.find("slot");
                    const auto* pa = p.find("alias");
                    if (ps && pa && pa->is_string()) {
                        player_aliases_[static_cast<int32_t>(ps->as_int())] = pa->as_string();
                    }
                }
            }
        }
        if (const auto* slot_data = pkt.find("slot_data"); slot_data && slot_data->is_object()) {
            for (const auto& [k, v] : slot_data->obj_val) {
                sd.raw_options[k] = json_stringify(v);
                if (k == "death_link" || k == "DeathLink") {
                    sd.death_link = v.is_bool() ? v.as_bool() : (v.as_int() != 0);
                } else if (k == "keysanity" || k == "Keysanity") {
                    sd.keysanity = v.is_bool() ? v.as_bool() : (v.as_int() != 0);
                } else if (k == "goal_requirement" || k == "goal") {
                    if (v.is_number()) sd.goal_requirement = static_cast<int32_t>(v.as_int());
                }
            }
        }
        set_state(APState::Connected, "Connected as " + sd.slot_name);
        APClientEvent ev;
        ev.kind = APEventKind::Connected;
        ev.slot_data = std::move(sd);
        push_event(std::move(ev));
        return;
    }

    if (cmd == "ConnectionRefused") {
        APClientEvent ev;
        ev.kind = APEventKind::ConnectionRefused;
        if (const auto* errs = pkt.find("errors"); errs && errs->is_array()) {
            for (const auto& e : errs->arr_val) {
                if (e.is_string()) ev.refuse_reasons.push_back(e.as_string());
            }
        }
        set_state(APState::Error, "Connection refused");
        push_event(std::move(ev));
        return;
    }

    if (cmd == "ReceivedItems") {
        int32_t start_index = 0;
        if (const auto* idx = pkt.find("index")) start_index = static_cast<int32_t>(idx->as_int());
        const JsonValue* items = pkt.find("items");
        if (!items || !items->is_array()) return;

        const int32_t prev_index = last_received_index_.load();
        // If the server skipped ahead past what we've queued/delivered, request a full Sync.
        if (start_index > prev_index) {
            send_sync();
            return;
        }

        APClientEvent ev;
        ev.kind = APEventKind::ReceivedItems;
        ev.received_index = start_index;

        for (size_t i = 0; i < items->arr_val.size(); ++i) {
            const int32_t item_index = start_index + static_cast<int32_t>(i);
            // Idempotency guard: skip any item index already queued/delivered.
            if (item_index < prev_index) continue;
            const auto& obj = items->arr_val[i];
            if (!obj.is_object()) continue;
            APReceivedItem ri;
            ri.index = item_index;
            if (const auto* v = obj.find("item")) ri.item.item_id = v->as_int();
            if (const auto* v = obj.find("location")) ri.item.location_id = v->as_int();
            if (const auto* v = obj.find("player")) ri.item.player_id = static_cast<int32_t>(v->as_int());
            if (const auto* v = obj.find("flags")) ri.item.flags = static_cast<uint32_t>(v->as_int());
            ri.sender_name = player_name(ri.item.player_id);
            ev.received_items.push_back(std::move(ri));
        }
        if (!ev.received_items.empty()) {
            push_event(std::move(ev));
        }
        return;
    }

    if (cmd == "PrintJSON") {
        APPrintMessage pm;
        if (const auto* t = pkt.find("type")) pm.type = t->as_string();
        if (const auto* r = pkt.find("receiving")) pm.receiving_slot = static_cast<int32_t>(r->as_int());
        pm.text = flatten_print_json(pkt);
        pm.timestamp = unix_timestamp_now();
        APClientEvent ev;
        ev.kind = APEventKind::PrintMessage;
        ev.print_message = std::move(pm);
        push_event(std::move(ev));
        return;
    }

    if (cmd == "Bounced") {
        const JsonValue* tags = pkt.find("tags");
        bool is_death_link = false;
        if (tags && tags->is_array()) {
            for (const auto& t : tags->arr_val) {
                if (t.is_string() && t.as_string() == "DeathLink") {
                    is_death_link = true;
                    break;
                }
            }
        }
        if (is_death_link) {
            APDeathLink dl;
            if (const auto* data = pkt.find("data"); data && data->is_object()) {
                if (const auto* v = data->find("source")) dl.source = v->as_string();
                if (const auto* v = data->find("cause")) dl.cause = v->as_string();
                if (const auto* v = data->find("time")) dl.time = v->as_double();
            }
            APClientEvent ev;
            ev.kind = APEventKind::DeathLinkReceived;
            ev.death_link = std::move(dl);
            push_event(std::move(ev));
        }
        return;
    }

    if (cmd == "DataPackage") {
        if (const auto* data = pkt.find("data")) {
            APClientEvent ev;
            ev.kind = APEventKind::DataPackageReceived;
            ev.datapackage_json = json_stringify(*data);
            push_event(std::move(ev));
        }
        return;
    }

    if (cmd == "Retrieved") {
        if (const auto* keys = pkt.find("keys"); keys && keys->is_object()) {
            for (const auto& [k, v] : keys->obj_val) {
                APClientEvent ev;
                ev.kind = APEventKind::DataStorageRetrieved;
                ev.storage_key = k;
                ev.storage_json_value = json_stringify(v);
                push_event(std::move(ev));
            }
        }
        return;
    }
}

}  // namespace ntr::ap
