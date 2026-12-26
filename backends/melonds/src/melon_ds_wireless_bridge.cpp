#include "melon_ds_wireless_bridge.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace ntr::netplay {

namespace {
std::atomic<IDsWirelessBridge*> g_active_bridge{nullptr};
}

void SetActiveDsWirelessBridge(IDsWirelessBridge* bridge) {
    g_active_bridge.store(bridge, std::memory_order_release);
}

IDsWirelessBridge* GetActiveDsWirelessBridge() {
    return g_active_bridge.load(std::memory_order_acquire);
}

MelonDsWirelessBridge::MelonDsWirelessBridge(UdpTransport* transport)
    : transport_(transport), rx_jitter_(24, 128) {}

bool MelonDsWirelessBridge::SendRawWifiFrame(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta) {
    if (!enabled_.load(std::memory_order_relaxed) || !data || len == 0) return false;

    BufferedWifiFrame frame;
    frame.meta = meta;
    frame.meta.seq = tx_seq_++;
    frame.bytes.assign(data, data + len);

    std::lock_guard<std::mutex> lock(mutex_);
    tx_batch_.push_back(std::move(frame));
    return true;
}

void MelonDsWirelessBridge::EnqueueRemoteWifiFrame(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta,
                                                   uint64_t now_ms) {
    if (!enabled_.load(std::memory_order_relaxed) || !data || len == 0) return;
    std::lock_guard<std::mutex> lock(mutex_);
    rx_jitter_.push(data, len, meta, now_ms);
}

void MelonDsWirelessBridge::OnRawWifiFrameReceived(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta) {
    if (!enabled_.load(std::memory_order_relaxed) || !data || len == 0) return;

    FrameReceivedCallback cb_copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        BufferedWifiFrame frame;
        frame.meta = meta;
        frame.bytes.assign(data, data + len);
        switch (meta.kind) {
            case DsWifiFrameKind::HostCmd:
            case DsWifiFrameKind::HostAck:
                rx_host_queue_.push_back(std::move(frame));
                break;
            case DsWifiFrameKind::ClientReply:
                rx_reply_queue_.push_back(std::move(frame));
                break;
            case DsWifiFrameKind::RawPacket:
            default:
                rx_raw_queue_.push_back(std::move(frame));
                break;
        }
        cb_copy = on_frame_cb_;
    }

    if (cb_copy) {
        cb_copy(data, len, meta);
    }
}

void MelonDsWirelessBridge::SetMacAddress(const std::array<uint8_t, 6>& mac) {
    std::lock_guard<std::mutex> lock(mutex_);
    mac_ = mac;
}

void MelonDsWirelessBridge::EnableVirtualWifi(bool enabled) {
    enabled_.store(enabled, std::memory_order_relaxed);
    if (!enabled) {
        std::lock_guard<std::mutex> lock(mutex_);
        tx_batch_.clear();
        rx_jitter_.clear();
        rx_raw_queue_.clear();
        rx_host_queue_.clear();
        rx_reply_queue_.clear();
    }
}

void MelonDsWirelessBridge::SetFrameReceivedCallback(FrameReceivedCallback cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    on_frame_cb_ = std::move(cb);
}

void MelonDsWirelessBridge::Pump(uint64_t now_ms) {
    if (!enabled_.load(std::memory_order_relaxed)) return;

    std::vector<BufferedWifiFrame> to_send;
    std::vector<BufferedWifiFrame> ready_rx;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        to_send.swap(tx_batch_);
        BufferedWifiFrame ready;
        while (rx_jitter_.pop_ready(now_ms, ready)) {
            ready_rx.push_back(std::move(ready));
        }
    }

    if (transport_ && !to_send.empty()) {
        std::vector<uint8_t> encoded;
        if (WirelessJitterBuffer::encode_batch(to_send, encoded)) {
            transport_->send(PacketType::DsWifiBatch, Channel::UnreliableSequenced,
                             encoded.data(), encoded.size(), now_ms);
        }
    }

    for (const auto& frame : ready_rx) {
        OnRawWifiFrameReceived(frame.bytes.data(), frame.bytes.size(), frame.meta);
    }
}

void MelonDsWirelessBridge::MP_Begin() {
    session_active_.store(true, std::memory_order_relaxed);
    EnableVirtualWifi(true);
}

void MelonDsWirelessBridge::MP_End() {
    session_active_.store(false, std::memory_order_relaxed);
    EnableVirtualWifi(false);
}

int MelonDsWirelessBridge::MP_SendPacket(const uint8_t* data, int len, uint64_t timestamp) {
    if (!data || len <= 0) return 0;
    DsWifiFrameMeta meta{DsWifiFrameKind::RawPacket, timestamp, 0, 0};
    return SendRawWifiFrame(data, static_cast<size_t>(len), meta) ? len : 0;
}

int MelonDsWirelessBridge::MP_RecvPacket(uint8_t* data, uint64_t* timestamp) {
    if (!data) return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    if (rx_raw_queue_.empty()) return 0;
    auto frame = std::move(rx_raw_queue_.front());
    rx_raw_queue_.pop_front();
    std::memcpy(data, frame.bytes.data(), frame.bytes.size());
    if (timestamp) *timestamp = frame.meta.timestamp_us;
    return static_cast<int>(frame.bytes.size());
}

int MelonDsWirelessBridge::MP_SendCmd(const uint8_t* data, int len, uint64_t timestamp) {
    if (!data || len <= 0) return 0;
    DsWifiFrameMeta meta{DsWifiFrameKind::HostCmd, timestamp, 0, 0};
    return SendRawWifiFrame(data, static_cast<size_t>(len), meta) ? len : 0;
}

int MelonDsWirelessBridge::MP_SendReply(const uint8_t* data, int len, uint64_t timestamp, uint16_t aid) {
    if (!data || len <= 0) return 0;
    DsWifiFrameMeta meta{DsWifiFrameKind::ClientReply, timestamp, aid, 0};
    return SendRawWifiFrame(data, static_cast<size_t>(len), meta) ? len : 0;
}

int MelonDsWirelessBridge::MP_SendAck(const uint8_t* data, int len, uint64_t timestamp) {
    if (!data || len <= 0) return 0;
    DsWifiFrameMeta meta{DsWifiFrameKind::HostAck, timestamp, 0, 0};
    return SendRawWifiFrame(data, static_cast<size_t>(len), meta) ? len : 0;
}

int MelonDsWirelessBridge::MP_RecvHostPacket(uint8_t* data, uint64_t* timestamp) {
    if (!data) return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    if (rx_host_queue_.empty()) return 0;
    auto frame = std::move(rx_host_queue_.front());
    rx_host_queue_.pop_front();
    std::memcpy(data, frame.bytes.data(), frame.bytes.size());
    if (timestamp) *timestamp = frame.meta.timestamp_us;
    return static_cast<int>(frame.bytes.size());
}

uint16_t MelonDsWirelessBridge::MP_RecvReplies(uint8_t* data, uint64_t timestamp, uint16_t aidmask) {
    (void)timestamp;
    if (!data) return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    uint16_t received_mask = 0;
    for (auto it = rx_reply_queue_.begin(); it != rx_reply_queue_.end();) {
        if (it->meta.aid >= 1 && it->meta.aid <= 15) {
            const uint16_t bit = static_cast<uint16_t>(1u << it->meta.aid);
            if ((aidmask & bit) != 0) {
                const size_t offset = static_cast<size_t>(it->meta.aid - 1) * 1024;
                const size_t copy_len = std::min<size_t>(it->bytes.size(), 1024);
                std::memcpy(data + offset, it->bytes.data(), copy_len);
                received_mask |= bit;
                it = rx_reply_queue_.erase(it);
                continue;
            }
        }
        ++it;
    }
    return received_mask;
}

}  // namespace ntr::netplay
