#include "wireless_jitter_buffer.hpp"

#include <algorithm>
#include <cstring>

#include "../transport/netplay_protocol.hpp"

namespace ntr::netplay {

WirelessJitterBuffer::WirelessJitterBuffer(uint32_t target_delay_ms, size_t max_queue_frames)
    : target_delay_ms_(target_delay_ms), max_queue_frames_(max_queue_frames) {}

void WirelessJitterBuffer::push(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta, uint64_t now_ms) {
    if (!data || len == 0) return;

    if (queue_.size() >= max_queue_frames_) {
        queue_.pop_front();
        stats_.dropped_overflow++;
    }

    BufferedWifiFrame frame;
    frame.meta = meta;
    frame.bytes.assign(data, data + len);
    frame.arrival_ms = now_ms;

    // Insert keeping sequence order for packets with the same arrival window.
    auto it = queue_.end();
    while (it != queue_.begin()) {
        auto prev = std::prev(it);
        if (prev->meta.seq <= meta.seq) break;
        it = prev;
    }
    queue_.insert(it, std::move(frame));
    stats_.queued_frames = static_cast<uint32_t>(queue_.size());
}

bool WirelessJitterBuffer::pop_ready(uint64_t now_ms, BufferedWifiFrame& out) {
    if (queue_.empty()) return false;
    const auto& front = queue_.front();
    if (now_ms < front.arrival_ms + target_delay_ms_) return false;
    out = std::move(queue_.front());
    queue_.pop_front();
    stats_.queued_frames = static_cast<uint32_t>(queue_.size());
    return true;
}

bool WirelessJitterBuffer::encode_batch(const std::vector<BufferedWifiFrame>& frames, std::vector<uint8_t>& out,
                                        size_t max_bytes) {
    out.clear();
    ByteWriter w(out);
    w.write_u8(0);  // Placeholder for frame count
    uint8_t count = 0;

    for (const auto& f : frames) {
        const size_t entry_size = 1 + 8 + 2 + 2 + 2 + f.bytes.size();
        if (out.size() + entry_size > max_bytes || count == 255) break;
        w.write_u8(static_cast<uint8_t>(f.meta.kind));
        w.write_u64(f.meta.timestamp_us);
        w.write_u16(f.meta.aid);
        w.write_u16(f.meta.seq);
        w.write_u16(static_cast<uint16_t>(f.bytes.size()));
        w.write_bytes(f.bytes.data(), f.bytes.size());
        count++;
    }
    if (count == 0) {
        out.clear();
        return false;
    }
    out[0] = count;
    return true;
}

bool WirelessJitterBuffer::decode_batch(const uint8_t* data, size_t len, std::vector<BufferedWifiFrame>& out) {
    out.clear();
    if (!data || len < 1) return false;
    ByteReader r(data, len);
    uint8_t count = 0;
    if (!r.read_u8(count)) return false;

    out.reserve(count);
    for (uint8_t i = 0; i < count; ++i) {
        BufferedWifiFrame f;
        uint8_t kind_raw = 0;
        uint16_t frame_len = 0;
        if (!r.read_u8(kind_raw)) return false;
        if (!r.read_u64(f.meta.timestamp_us)) return false;
        if (!r.read_u16(f.meta.aid)) return false;
        if (!r.read_u16(f.meta.seq)) return false;
        if (!r.read_u16(frame_len)) return false;
        if (r.remaining() < frame_len) return false;
        f.meta.kind = static_cast<DsWifiFrameKind>(kind_raw);
        f.bytes.resize(frame_len);
        if (!r.read_bytes(f.bytes.data(), frame_len)) return false;
        out.push_back(std::move(f));
    }
    return true;
}

void WirelessJitterBuffer::clear() {
    queue_.clear();
    stats_.queued_frames = 0;
}

}  // namespace ntr::netplay
