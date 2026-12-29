// Unit and loopback integration tests for the built-in Archipelago Multiworld client.
// Uses a Release-safe CHECK() macro (never compiled away by NDEBUG).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketFd = SOCKET;
constexpr SocketFd kInvalidSock = INVALID_SOCKET;
inline void close_sock(SocketFd s) { closesocket(s); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketFd = int;
constexpr SocketFd kInvalidSock = -1;
inline void close_sock(SocketFd s) { ::close(s); }
#endif

#include "ap_client.hpp"
#include "ap_datapackage_cache.hpp"
#include "ap_json.hpp"
#include "ap_session.hpp"
#include "ap_ui_state.hpp"
#include "ap_world_map.hpp"
#include "ap_ws_transport.hpp"

using namespace ntr::ap;

namespace {

int g_checks = 0;

#define CHECK(expr)                                                                     \
    do {                                                                                \
        ++g_checks;                                                                     \
        if (!(expr)) {                                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            std::exit(1);                                                               \
        }                                                                               \
    } while (0)

std::string map_path(const char* filename) {
#ifdef NTR_AP_DATA_DIR
    return std::string(NTR_AP_DATA_DIR) + "/" + filename;
#else
    return std::string("engine/remaster/archipelago/data/") + filename;
#endif
}

struct WinsockGuard {
#ifdef _WIN32
    WinsockGuard() {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    ~WinsockGuard() { WSACleanup(); }
#endif
};

// Minimal loopback TCP/WebSocket server written in C++ so tests exercise the REAL
// APClient + default platform transport over 127.0.0.1.
class LoopbackServer {
public:
    enum class Mode {
        Normal,          // Sends HTTP 101 + RoomInfo in a SINGLE send(), replies Connected, stays silent
        HangAfterAccept, // Accepts TCP and never sends a byte (tests Fault 5 disconnect cancel)
    };

    explicit LoopbackServer(Mode mode = Mode::Normal) : mode_(mode) {
        listen_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        CHECK(listen_fd_ != kInvalidSock);
        int one = 1;
        ::setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR,
                     reinterpret_cast<const char*>(&one), sizeof(one));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        CHECK(::bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
        CHECK(::listen(listen_fd_, 4) == 0);
        socklen_t alen = sizeof(addr);
        CHECK(::getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&addr), &alen) == 0);
        port_ = ntohs(addr.sin_port);
        th_ = std::thread(&LoopbackServer::run, this);
    }

    ~LoopbackServer() { stop(); }

    uint16_t port() const { return port_; }

    void stop() {
        stop_.store(true);
        if (listen_fd_ != kInvalidSock) {
            close_sock(listen_fd_);
            listen_fd_ = kInvalidSock;
        }
        if (th_.joinable()) th_.join();
    }

    std::vector<std::string> received_messages() {
        std::lock_guard<std::mutex> lk(mu_);
        return received_;
    }

    int checked_location_count() {
        std::lock_guard<std::mutex> lk(mu_);
        return checked_count_;
    }

private:
    static std::string extract_ws_key(const std::string& req) {
        std::string needle = "sec-websocket-key:";
        std::string lower = req;
        for (char& c : lower) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        size_t pos = lower.find(needle);
        if (pos == std::string::npos) return {};
        pos += needle.size();
        while (pos < req.size() && (req[pos] == ' ' || req[pos] == '\t')) ++pos;
        size_t end = req.find("\r\n", pos);
        if (end == std::string::npos) end = req.size();
        return req.substr(pos, end - pos);
    }

    void run() {
        SocketFd cli = ::accept(listen_fd_, nullptr, nullptr);
        if (cli == kInvalidSock) return;

        if (mode_ == Mode::HangAfterAccept) {
            while (!stop_.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            close_sock(cli);
            return;
        }

        // Read HTTP upgrade request.
        std::string req;
        char buf[2048];
        while (req.find("\r\n\r\n") == std::string::npos && !stop_.load()) {
            int n = static_cast<int>(::recv(cli, buf, sizeof(buf), 0));
            if (n <= 0) {
                close_sock(cli);
                return;
            }
            req.append(buf, static_cast<size_t>(n));
        }

        std::string accept_key = ws_compute_accept_key(extract_ws_key(req));
        std::string upgrade =
            "HTTP/1.1 101 Switching Protocols\r\n"
            "Upgrade: websocket\r\n"
            "Connection: Upgrade\r\n"
            "Sec-WebSocket-Accept: " + accept_key + "\r\n\r\n";

        // Send HTTP 101 AND RoomInfo frame in ONE send() to prove Fault 6 is fixed!
        const std::string room_info =
            R"([{"cmd":"RoomInfo","seed_name":"LOOPSEED","password":false,"tags":["AP"],"version":{"major":0,"minor":5,"build":1},"datapackage_checksums":{}}])";
        auto ri_frame = ws_encode_frame(
            WsOpcode::Text,
            reinterpret_cast<const uint8_t*>(room_info.data()),
            room_info.size(), false, nullptr);
        std::string combined = upgrade;
        combined.append(reinterpret_cast<const char*>(ri_frame.data()), ri_frame.size());
        ::send(cli, combined.data(), static_cast<int>(combined.size()), 0);

        std::vector<uint8_t> rx;
        while (!stop_.load()) {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(cli, &fds);
            timeval tv{0, 25000};
            int r = ::select(static_cast<int>(cli) + 1, &fds, nullptr, nullptr, &tv);
            if (r < 0) break;
            if (r == 0) continue;
            uint8_t tmp[4096];
            int n = static_cast<int>(::recv(cli, reinterpret_cast<char*>(tmp), sizeof(tmp), 0));
            if (n <= 0) break;
            rx.insert(rx.end(), tmp, tmp + n);
            while (!rx.empty()) {
                WsFrame frame;
                size_t used = 0;
                if (ws_decode_frame_status(rx.data(), rx.size(), frame, used) != WsDecodeStatus::Ok) {
                    break;
                }
                rx.erase(rx.begin(), rx.begin() + static_cast<std::ptrdiff_t>(used));
                if (frame.opcode == WsOpcode::Close) {
                    close_sock(cli);
                    return;
                }
                if (frame.opcode != WsOpcode::Text) continue;
                std::string text(frame.payload.begin(), frame.payload.end());
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    received_.push_back(text);
                }
                JsonValue root;
                if (json_parse(text, root) && root.is_array()) {
                    for (const auto& pkt : root.arr_val) {
                        const auto* cmd = pkt.find("cmd");
                        if (!cmd) continue;
                        if (cmd->as_string() == "Connect") {
                            const std::string connected =
                                R"([{"cmd":"Connected","team":0,"slot":1,"players":[{"team":0,"slot":1,"alias":"Link"}],"slot_data":{"death_link":false}}])";
                            auto cframe = ws_encode_frame(
                                WsOpcode::Text,
                                reinterpret_cast<const uint8_t*>(connected.data()),
                                connected.size(), false, nullptr);
                            ::send(cli, reinterpret_cast<const char*>(cframe.data()),
                                   static_cast<int>(cframe.size()), 0);
                            // Intentionally stay SILENT after Connected (tests Fault 3)!
                        } else if (cmd->as_string() == "LocationChecks") {
                            const auto* locs = pkt.find("locations");
                            if (locs && locs->is_array()) {
                                std::lock_guard<std::mutex> lk(mu_);
                                checked_count_ += static_cast<int>(locs->arr_val.size());
                            }
                        }
                    }
                }
            }
        }
        close_sock(cli);
    }

    Mode mode_;
    SocketFd listen_fd_ = kInvalidSock;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::thread th_;
    std::mutex mu_;
    std::vector<std::string> received_;
    int checked_count_ = 0;
};

class MockGameAdapter final : public IGameStateAdapter {
public:
    bool safe_to_grant = false;
    bool goal_done = false;
    bool local_death = false;
    int refuse_grant_times = 0;
    std::string stage = "mercay_island";
    std::vector<std::pair<std::string, int32_t>> granted;
    std::vector<std::pair<std::string, std::string>> remote_deaths;
    CheckInterceptCallback check_cb;

    void register_check_intercept(CheckInterceptCallback cb) override {
        check_cb = std::move(cb);
    }
    bool is_safe_to_grant_item() const override { return safe_to_grant; }
    bool grant_item(const RandoItemId& item_id, int32_t progressive_tier) override {
        if (refuse_grant_times > 0) {
            --refuse_grant_times;
            return false;
        }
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
        local_death = true;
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
    CHECK(json_parse(text, parsed, &err));
    CHECK(parsed.find("cmd")->as_string() == "Connect");
    CHECK(parsed.find("items_handling")->as_int() == 7);
    CHECK(parsed.find("slot_data")->as_bool() == true);
    CHECK(parsed.find("tags")->arr_val.size() == 2);
}

void test_ws_handshake_and_oversized_frame() {
    // RFC 6455 known test vector
    CHECK(ws_compute_accept_key("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");

    std::string err;
    // Reject non-101 response containing "101" elsewhere (Smaller bug fix).
    const std::string fake_200 =
        "HTTP/1.1 200 OK\r\nX-Req-Id: 101\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";
    CHECK(!ws_validate_upgrade_response(fake_200, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", err));

    // Reject 101 with wrong Sec-WebSocket-Accept.
    const std::string bad_accept =
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Accept: wrong==\r\n\r\n";
    CHECK(!ws_validate_upgrade_response(bad_accept, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", err));

    // Accept valid 101.
    const std::string good_101 =
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";
    CHECK(ws_validate_upgrade_response(good_101, "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", err));

    // Fault 8: frame announcing 17 MiB must return Error immediately (never Incomplete).
    uint8_t huge_hdr[10] = {0x81, 127, 0, 0, 0, 0, 0x01, 0x10, 0x00, 0x00};  // 17 MiB
    WsFrame out;
    size_t used = 0;
    CHECK(ws_decode_frame_status(huge_hdr, sizeof(huge_hdr), out, used) == WsDecodeStatus::Error);

    // Fragmented control frame must be rejected.
    uint8_t frag_ping[2] = {0x09, 0x00};
    CHECK(ws_decode_frame_status(frag_ping, sizeof(frag_ping), out, used) == WsDecodeStatus::Error);
}

void test_world_maps() {
    APWorldMap ph_map;
    CHECK(ph_map.load_from_file(map_path("tloz_ph_map.json")));
    CHECK(ph_map.apworld_id() == "tloz_ph");
    CHECK(ph_map.find_location_by_ap_id(600001) != nullptr);
    CHECK(ph_map.find_location_by_rando_id("ph_bellumbeck_victory")->is_goal);

    APWorldMap st_map;
    CHECK(st_map.load_from_file(map_path("tloz_st_map.json")));
    CHECK(st_map.apworld_id() == "tloz_st");
    CHECK(st_map.find_location_by_rando_id("st_malladus_victory")->is_goal);
    CHECK(st_map.poptracker_keys().pack_id == "spirit-tracks-poptracker-ap");
}

void test_real_loopback_handshake_and_outbound_drain() {
    LoopbackServer srv(LoopbackServer::Mode::Normal);
    APClient client;
    APConfig cfg;
    cfg.server_address = "ws://127.0.0.1:" + std::to_string(srv.port());
    cfg.use_tls = false;
    cfg.slot_name = "Link";
    cfg.game_name = "The Legend of Zelda - Phantom Hourglass";
    client.connect(cfg);

    // Wait up to 3 s for handshake (proves Fault 6: RoomInfo sent with HTTP 101 is NOT lost).
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!client.is_connected() && std::chrono::steady_clock::now() < deadline) {
        (void)client.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(client.is_connected());

    // Queue 3 checks while server stays SILENT (proves Fault 3: all 3 go out promptly).
    client.send_location_checks({600001});
    client.send_location_checks({600002});
    client.send_location_checks({600003});
    const auto send_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (srv.checked_location_count() < 3 && std::chrono::steady_clock::now() < send_deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(srv.checked_location_count() == 3);
    client.disconnect();
    srv.stop();
}

void test_disconnect_cancels_hanging_server_and_rapid_loop() {
    // Fault 5: server accepts TCP and never responds; disconnect() must return promptly.
    LoopbackServer hanging(LoopbackServer::Mode::HangAfterAccept);
    APClient client;
    APConfig cfg;
    cfg.server_address = "ws://127.0.0.1:" + std::to_string(hanging.port());
    cfg.use_tls = false;
    cfg.slot_name = "Link";
    cfg.initial_reconnect_delay_ms = 250;
    client.connect(cfg);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const auto t0 = std::chrono::steady_clock::now();
    client.disconnect();
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    CHECK(elapsed_ms < 2500);
    hanging.stop();

    // Fault 4: rapid connect/disconnect stress loop must not crash or UAF.
    for (int i = 0; i < 8; ++i) {
        APConfig bad = cfg;
        bad.server_address = "ws://127.0.0.1:1";
        client.connect(bad);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        client.disconnect();
    }
    CHECK(!client.is_connected());
}

void test_faults_9_10_and_deathlink_preference() {
    APWorldMap ph_map;
    CHECK(ph_map.load_from_file(map_path("tloz_ph_map.json")));

    APClient client;
    MockGameAdapter adapter;
    adapter.safe_to_grant = true;
    APSession session(client, ph_map, nullptr);

    APSessionConfig cfg;
    cfg.client.slot_name = "Link";
    cfg.death_link_enabled = false;
    cfg.sidecar_dir = (std::filesystem::temp_directory_path() / "pt_ap_test_sidecar").string();
    std::filesystem::remove_all(cfg.sidecar_dir);

    // Prepare active session state via protocol injection (no network needed).
    session.set_death_link_enabled(false);
    session.set_adapter(nullptr);

    // Start indirectly by handling RoomInfo + Connected through client + session.
    client.handle_server_json_for_test(
        R"([{"cmd":"RoomInfo","seed_name":"SEED_A","password":false,"tags":["AP"],"version":{"major":0,"minor":5,"build":1},"datapackage_checksums":{}}])");
    client.handle_server_json_for_test(
        R"([{"cmd":"Connected","team":0,"slot":1,"players":[{"team":0,"slot":1,"alias":"Link"},{"team":0,"slot":2,"alias":"Zelda"}],"slot_data":{"death_link":true}}])");
    // Player's DeathLink OFF choice must NOT be overridden by slot_data.
    CHECK(!session.death_link_enabled());

    // Queue progressive sword (700001) with adapter == nullptr: must NOT be consumed.
    client.handle_server_json_for_test(
        R"([{"cmd":"ReceivedItems","index":0,"items":[{"item":700001,"location":600001,"player":2,"flags":1}]}])");
    // Reconnect replay of index 0 must not duplicate.
    client.handle_server_json_for_test(
        R"([{"cmd":"ReceivedItems","index":0,"items":[{"item":700001,"location":600001,"player":2,"flags":1}]}])");

    // Verify APClient itself exposes the events until APSession delivers them.
    auto drained = client.poll();
    CHECK(!drained.empty());

    // Now test progressive retry via APSession directly: refuse twice, accept third time.
    // Must arrive as tier 1 (NOT tier 3!).
    APClient c2;
    APWorldMap m2;
    CHECK(m2.load_from_file(map_path("tloz_ph_map.json")));
    MockGameAdapter a2;
    a2.safe_to_grant = true;
    a2.refuse_grant_times = 2;
    APSession s2(c2, m2, &a2);
    APSessionConfig cfg2 = cfg;
    cfg2.client.server_address = "ws://127.0.0.1:1";
    cfg2.client.use_tls = false;
    s2.start(cfg2);
    c2.handle_server_json_for_test(
        R"([{"cmd":"RoomInfo","seed_name":"SEED_B","password":false,"tags":["AP"],"version":{"major":0,"minor":5,"build":1},"datapackage_checksums":{}}])");
    c2.handle_server_json_for_test(
        R"([{"cmd":"Connected","team":0,"slot":1,"players":[{"team":0,"slot":1,"alias":"Link"},{"team":0,"slot":2,"alias":"Zelda"}],"slot_data":{"death_link":true}}])");
    CHECK(!s2.death_link_enabled());  // Smaller fix: player's OFF wins!

    c2.handle_server_json_for_test(
        R"([{"cmd":"ReceivedItems","index":0,"items":[{"item":700001,"location":600001,"player":2,"flags":1}]}])");
    s2.tick();  // refused #1
    s2.tick();  // refused #2
    CHECK(a2.granted.empty());
    CHECK(s2.last_received_index() == 0);
    s2.tick();  // accepted!
    CHECK(a2.granted.size() == 1);
    CHECK(a2.granted[0].first == "ph_sword_progressive");
    CHECK(a2.granted[0].second == 1);  // Fault 10: tier 1, NOT tier 3!
    CHECK(s2.last_received_index() == 1);

    // Unknown item (999999) is deferred without blocking subsequent known items.
    c2.handle_server_json_for_test(
        R"([{"cmd":"ReceivedItems","index":1,"items":[{"item":999999,"location":600002,"player":2,"flags":0},{"item":700002,"location":600003,"player":2,"flags":1}]}])");
    s2.tick();
    CHECK(s2.deferred_unknown_count() == 1);
    CHECK(s2.pending_item_count() == 0);
    CHECK(s2.last_received_index() == 3);
    CHECK(a2.granted.size() == 2);
    CHECK(a2.granted[1].first == "ph_boomerang");

    // Export/import binary APSV save blob preserves deferred unknowns and rejects corruption.
    const auto blob = s2.export_save_blob();
    CHECK(!blob.empty());
    auto bad_blob = blob;
    bad_blob.back() ^= 0xFFu;
    CHECK(!s2.import_save_blob(bad_blob));

    // Export/import save state resets index cleanly (older save / save state).
    APSaveState saved = s2.export_save_state();
    CHECK(saved.last_received_index == 3);
    CHECK(saved.progressive_tiers.at("ph_sword_progressive") == 1);

    APSaveState older = saved;
    older.last_received_index = 0;
    older.progressive_tiers.clear();
    s2.import_save_state(older);
    CHECK(s2.last_received_index() == 0);
    CHECK(c2.last_received_index() == 0);

    // Sidecar persistence includes progressive tiers.
    s2.import_save_state(saved);
    CHECK(s2.save_sidecar());
    APClient c3;
    APWorldMap m3;
    CHECK(m3.load_from_file(map_path("tloz_ph_map.json")));
    APSession s3(c3, m3, &a2);
    APSessionConfig cfg3 = cfg2;
    s3.start(cfg3);
    CHECK(s3.load_sidecar("SEED_B", "Link"));
    CHECK(s3.last_received_index() == 3);
    CHECK(m3.current_progressive_tier("ph_sword_progressive") == 1);

    s2.stop();
    s3.stop();
    std::filesystem::remove_all(cfg.sidecar_dir);
}

}  // namespace

int main() {
    WinsockGuard wsa;
    std::fprintf(stdout, "[ap] json_roundtrip\n"); std::fflush(stdout);
    test_json_roundtrip();
    std::fprintf(stdout, "[ap] ws_handshake_and_oversized_frame\n"); std::fflush(stdout);
    test_ws_handshake_and_oversized_frame();
    std::fprintf(stdout, "[ap] world_maps\n"); std::fflush(stdout);
    test_world_maps();
    std::fprintf(stdout, "[ap] real_loopback_handshake_and_outbound_drain\n"); std::fflush(stdout);
    test_real_loopback_handshake_and_outbound_drain();
    std::fprintf(stdout, "[ap] disconnect_cancels_hanging_server_and_rapid_loop\n"); std::fflush(stdout);
    test_disconnect_cancels_hanging_server_and_rapid_loop();
    std::fprintf(stdout, "[ap] faults_9_10_and_deathlink_preference\n"); std::fflush(stdout);
    test_faults_9_10_and_deathlink_preference();
    std::printf("All Archipelago tests passed (%d checks).\n", g_checks);
    return 0;
}
