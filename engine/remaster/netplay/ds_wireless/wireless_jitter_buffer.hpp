#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

#include "ds_wireless_bridge.hpp"

namespace ntr::netplay {

struct BufferedWifiFrame {
    DsWifiFrameMeta meta;
    std::vector<uint8_t> bytes;
    uint64_t arrival_ms = 0;
};

struct WirelessBufferStats {
    uint32_t queued_frames = 0;
    uint32_t dropped_overflow = 0;
    uint32_t dropped_stale = 0;
    uint32_t batches_emitted = 0;
};

// Packet batching/pacing and jitter buffer tuned for DS Battle Mode latency
// (PH Force Gem Battle and ST 4-Player Battle Mode over WAN).
class WirelessJitterBuffer {
public:
    explicit WirelessJitterBuffer(uint32_t target_delay_ms = 24, size_t max_queue_frames = 128);

    void set_target_delay_ms(uint32_t delay_ms) { target_delay_ms_ = delay_ms; }
    uint32_t target_delay_ms() const { return target_delay_ms_; }

    // Push a single incoming frame into the ordered jitter buffer.
    void push(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta, uint64_t now_ms);

    // Pop the next frame whose playout delay has elapsed. Returns false if none ready.
    bool pop_ready(uint64_t now_ms, BufferedWifiFrame& out);

    // Encode/decode compact batches of DS Wi-Fi frames to fit inside one UDP datagram.
    static bool encode_batch(const std::vector<BufferedWifiFrame>& frames, std::vector<uint8_t>& out,
                             size_t max_bytes = 1280);
    static bool decode_batch(const uint8_t* data, size_t len, std::vector<BufferedWifiFrame>& out);

    void clear();
    size_t size() const { return queue_.size(); }
    const WirelessBufferStats& stats() const { return stats_; }

private:
    uint32_t target_delay_ms_;
    size_t max_queue_frames_;
    std::deque<BufferedWifiFrame> queue_;
    WirelessBufferStats stats_;
};

}  // namespace ntr::netplay
