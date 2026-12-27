// Portable Archipelago Multiworld protocol client (v0.5+ JSON over WebSocket/TLS).
// Runs networking on a dedicated background thread with mutex-guarded inbound/outbound
// queues so the 60 Hz emulation loop never stalls.
#pragma once

#include "ap_types.hpp"
#include "ap_ws_transport.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace ntr::ap {

class APClient {
public:
    using TransportFactory = std::function<std::unique_ptr<IWebSocketTransport>()>;

    explicit APClient(TransportFactory factory = create_default_ws_transport);
    ~APClient();

    APClient(const APClient&) = delete;
    APClient& operator=(const APClient&) = delete;

    // Starts the background networking thread and initiates connection + AP handshake.
    void connect(const APConfig& config);

    // Gracefully disconnects and stops the background thread (thread-safe, race-free).
    void disconnect();

    // Non-blocking drain of inbound protocol events; call once per emulation frame tick.
    std::vector<APClientEvent> poll();

    // Current connection state (thread-safe).
    APState state() const { return state_.load(); }
    bool is_connected() const { return state_.load() == APState::Connected; }

    // Outbound Archipelago protocol commands (thread-safe, queued asynchronously).
    void send_location_checks(const std::vector<int64_t>& location_ids);
    void send_say(const std::string& text);
    void send_death_link(const std::string& source, const std::string& cause = "");
    void send_status_update(APClientStatus status);
    void send_sync();
    void request_data_package(const std::vector<std::string>& games);
    void send_data_storage_get(const std::vector<std::string>& keys);
    void send_data_storage_set(const std::string& key, const std::string& json_value);

    // Monotonic high-water mark update (used during normal delivery).
    void set_last_received_index(int32_t index);
    // Explicit reset (used when switching seeds or loading an older save / save state).
    void reset_last_received_index(int32_t index);
    int32_t last_received_index() const { return last_received_index_.load(); }

    // Resolves a player slot alias from the Connected packet metadata.
    std::string player_name(int32_t slot) const;
    int32_t local_slot() const;
    std::string seed_name() const;

    // Direct message handler exposed for deterministic unit tests without threads.
    void handle_server_json_for_test(const std::string& raw_json);

private:
    void worker_loop(APConfig config);
    void enqueue_outbound(std::string json_text);
    void push_event(APClientEvent ev);
    void set_state(APState s, const std::string& msg = "");
    void handle_server_json(const std::string& raw_json);
    void handle_packet(const std::string& cmd, const struct JsonValue& pkt);
    void send_connect_packet(const APConfig& config);

    TransportFactory transport_factory_;
    std::mutex transport_mu_;
    std::shared_ptr<IWebSocketTransport> transport_;

    std::atomic<APState> state_{APState::Disconnected};
    std::atomic<bool> stop_requested_{false};
    std::atomic<int32_t> last_received_index_{0};
    std::thread worker_;

    mutable std::mutex data_mu_;
    APConfig active_config_;
    int32_t local_slot_ = -1;
    int32_t local_team_ = 0;
    std::string seed_name_;
    std::unordered_map<int32_t, std::string> player_aliases_;

    std::mutex out_mu_;
    std::condition_variable out_cv_;
    std::deque<std::string> outbound_queue_;

    std::mutex in_mu_;
    std::deque<APClientEvent> inbound_events_;
};

}  // namespace ntr::ap
