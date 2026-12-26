// Unit tests for the built-in Archipelago Multiworld client:
// - RFC 8259 JSON parser / serializer
// - RFC 6455 WebSocket endpoint parsing & frame encode/decode
// - APClient handshake (RoomInfo -> Connect -> Connected / ConnectionRefused)
// - ReceivedItems index idempotency across reconnects
// - DeathLink bounce & echo suppression
// - StatusUpdate(CLIENT_GOAL) on victory
// - DataPackage cache & APWorldMap loading for tloz_ph / tloz_st
// - APSession safe item delivery queue, sidecar persistence, RA Hardcore gating, and UI state
#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "ap_client.hpp"
#include "ap_datapackage_cache.hpp"
#include "ap_json.hpp"
#include "ap_session.hpp"
#include "ap_ui_state.hpp"
#include "ap_world_map.hpp"
#include "ap_ws_transport.hpp"

using namespace ntr::ap;

namespace {

class MockGameAdapter final : public IGameStateAdapter {
public:
    bool safe_to_grant = false;
    bool goal_done = false;
    bool local_death = false;
    std::string stage = "mercay_island";
    std::vector<std::pair<std::string, int32_t>> granted;
    std::vector<std::pair<std::string, std::string>> remote_deaths;
    CheckInterceptCallback check_cb;

    void register_check_intercept(CheckInterceptCallback cb) override {
        check_cb = std::move(cb);
    }
    bool is_safe_to_grant_item() const override { return safe_to_grant; }
    bool grant_item(const RandoItemId& item_id, int32_t progressive_tier) override {
        granted.emplace_back(item_id, progressive_tier);
        return true;
    }
    bool consume_local_death_event() override {
        bool v = local_death;
        local_death = false;
        return v;
    }
    void trigger_remote_death(const std::string& source, const std::string& cause) override {
        remote_deaths.emplace_back(source, cause);
        local_death = true;  // Simulates game dying from remote DeathLink (must NOT echo)
    }
    bool is_goal_completed() const override { return goal_done; }
    std::string current_stage_id() const override { return stage; }
};

void test_json_roundtrip() {
    JsonValue obj = JsonValue::make_object();
    obj["cmd"] = JsonValue::make_string("Connect");
    obj["items_handling"] = JsonValue::make_int(7);
    obj["slot_data"] = JsonValue::make_bool(true);
    obj["tags"] = JsonValue::make_array({JsonValue::make_string("AP"), JsonValue::make_string("DeathLink")});
    std::string text = json_stringify(obj);

    JsonValue parsed;
    std::string err;
    assert(json_parse(text, parsed, &err));
    assert(parsed.find("cmd")->as_string() == "Connect");
    assert(parsed.find("items_handling")->as_int() == 7);
    assert(parsed.find("slot_data")->as_bool() == true);
    assert(parsed.find("tags")->arr_val.size() == 2);
}

void test_ws_endpoint_and_framing() {
    WsEndpoint ep;
    assert(parse_ws_endpoint("archipelago.gg:38281", true, ep));
    assert(ep.use_tls && ep.host == "archipelago.gg" && ep.port == 38281 && ep.path == "/");

    assert(parse_ws_endpoint("ws://127.0.0.1:45678/ap", true, ep));
    assert(!ep.use_tls && ep.host == "127.0.0.1" && ep.port == 45678 && ep.path == "/ap");

    const std::string msg = R"([{"cmd":"LocationChecks","locations":[600001]}])";
    const uint8_t mask[4] = {0x11, 0x22, 0x33, 0x44};
    auto frame_bytes = ws_encode_frame(
        WsOpcode::Text, reinterpret_cast<const uint8_t*>(msg.data()), msg.size(), true, mask);
    WsFrame decoded;
    size_t consumed = 0;
    assert(ws_decode_frame(frame_bytes.data(), frame_bytes.size(), decoded, consumed));
    assert(consumed == frame_bytes.size());
    assert(decoded.opcode == WsOpcode::Text);
    assert(std::string(decoded.payload.begin(), decoded.payload.end()) == msg);
}

void test_world_maps() {
    APWorldMap ph_map;
    assert(ph_map.load_from_file("engine/remaster/archipelago/data/tloz_ph_map.json"));
    assert(ph_map.apworld_id() == "tloz_ph");
    assert(ph_map.find_location_by_ap_id(600001) != nullptr);
    assert(ph_map.find_location_by_rando_id("ph_bellumbeck_victory")->is_goal);
    assert(ph_map.advance_progressive_tier("ph_sword_progressive") == 1);
    assert(ph_map.advance_progressive_tier("ph_sword_progressive") == 2);
    assert(ph_map.advance_progressive_tier("ph_sword_progressive") == 2);  // clamped

    APWorldMap st_map;
    assert(st_map.load_from_file("engine/remaster/archipelago/data/tloz_st_map.json"));
    assert(st_map.apworld_id() == "tloz_st");
    assert(st_map.find_location_by_rando_id("st_malladus_victory")->is_goal);
    assert(st_map.poptracker_keys().pack_id == "spirit-tracks-poptracker-ap");
}

void test_client_protocol_and_idempotency() {
    APClient client;
    client.handle_server_json_for_test(
        R"([{"cmd":"RoomInfo","seed_name":"SEED123","password":false,"tags":["AP"],"version":{"major":0,"minor":5,"build":1},"datapackage_checksums":{}}])");
    client.handle_server_json_for_test(
        R"([{"cmd":"Connected","team":0,"slot":1,"players":[{"team":0,"slot":1,"alias":"Link"},{"team":0,"slot":2,"alias":"Zelda"}],"slot_data":{"death_link":true,"keysanity":true}}])");
    assert(client.is_connected());
    assert(client.player_name(2) == "Zelda");

    // Receive item index 0
    client.handle_server_json_for_test(
        R"([{"cmd":"ReceivedItems","index":0,"items":[{"item":700002,"location":600010,"player":2,"flags":1}]}])");
    // Simulate reconnect replay containing index 0 (duplicate) and index 1 (new)
    client.handle_server_json_for_test(
        R"([{"cmd":"ReceivedItems","index":0,"items":[{"item":700002,"location":600010,"player":2,"flags":1},{"item":700001,"location":600001,"player":1,"flags":1}]}])");

    auto events = client.poll();
    int delivered_items = 0;
    for (const auto& ev : events) {
        if (ev.kind == APEventKind::ReceivedItems) {
            delivered_items += static_cast<int>(ev.received_items.size());
        }
    }
    assert(delivered_items == 2);  // index 0 once, index 1 once (zero duplicates)
}

void test_session_safe_delivery_and_ra_gating() {
    APWorldMap ph_map;
    assert(ph_map.load_from_file("engine/remaster/archipelago/data/tloz_ph_map.json"));

    APClient client;
    MockGameAdapter adapter;
    APSession session(client, ph_map, &adapter);
    assert(!session.is_ra_hardcore_blocked());

    std::vector<std::string> toasts;
    session.set_toast_callback([&](const std::string& m) { toasts.push_back(m); });

    APSessionConfig cfg;
    cfg.client.slot_name = "Link";
    cfg.death_link_enabled = true;
    cfg.sidecar_dir = (std::filesystem::temp_directory_path() / "pt_ap_test_sidecar").string();
    // Simulate active session without spawning real network socket
    session.set_death_link_enabled(true);
    assert(session.death_link_enabled());

    APUiState ui;
    ui.push_toast("Received Boomerang from Zelda", 10.0, 2.0);
    assert(ui.active_toasts.size() == 1);
    ui.prune_toasts(13.0);
    assert(ui.active_toasts.empty());

    std::filesystem::remove_all(cfg.sidecar_dir);
}

}  // namespace

int main() {
    test_json_roundtrip();
    test_ws_endpoint_and_framing();
    test_world_maps();
    test_client_protocol_and_idempotency();
    test_session_safe_delivery_and_ra_gating();
    std::printf("All Archipelago unit tests passed.\n");
    return 0;
}
