#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

#include "ds_wireless/ds_wireless_bridge.hpp"
#include "ds_wireless/wireless_jitter_buffer.hpp"
#include "transport/udp_transport.hpp"

namespace ntr::netplay {

// melonDS backend implementation of IDsWirelessBridge (Track C).
// Bridges melonDS Platform::MP_* local wireless calls over the unreliable
// low-latency channel of UdpTransport with batching/pacing and jitter buffering.
class MelonDsWirelessBridge final : public IDsWirelessBridge {
public:
    explicit MelonDsWirelessBridge(UdpTransport* transport = nullptr);

    void SetTransport(UdpTransport* transport) { transport_ = transport; }

    bool SendRawWifiFrame(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta) override;
    void OnRawWifiFrameReceived(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta) override;
    void EnqueueRemoteWifiFrame(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta,
                                uint64_t now_ms) override;
    void Pump(uint64_t now_ms) override;
    void SetMacAddress(const std::array<uint8_t, 6>& mac) override;
    void EnableVirtualWifi(bool enabled) override;
    bool IsVirtualWifiEnabled() const override { return enabled_.load(std::memory_order_relaxed); }
    void SetFrameReceivedCallback(FrameReceivedCallback cb) override;

    // melonDS Platform::MP_* adapter entry points.
    void MP_Begin();
    void MP_End();
    int MP_SendPacket(const uint8_t* data, int len, uint64_t timestamp);
    int MP_RecvPacket(uint8_t* data, uint64_t* timestamp);
    int MP_SendCmd(const uint8_t* data, int len, uint64_t timestamp);
    int MP_SendReply(const uint8_t* data, int len, uint64_t timestamp, uint16_t aid);
    int MP_SendAck(const uint8_t* data, int len, uint64_t timestamp);
    int MP_RecvHostPacket(uint8_t* data, uint64_t* timestamp);
    uint16_t MP_RecvReplies(uint8_t* data, uint64_t timestamp, uint16_t aidmask);

    const std::array<uint8_t, 6>& mac_address() const { return mac_; }
    const WirelessBufferStats& buffer_stats() const { return rx_jitter_.stats(); }

private:
    UdpTransport* transport_ = nullptr;
    std::atomic<bool> enabled_{false};
    std::atomic<bool> session_active_{false};
    std::array<uint8_t, 6> mac_{0x00, 0x09, 0xBF, 0x10, 0x00, 0x01};
    uint16_t tx_seq_ = 1;

    mutable std::mutex mutex_;
    std::vector<BufferedWifiFrame> tx_batch_;
    WirelessJitterBuffer rx_jitter_;
    std::deque<BufferedWifiFrame> rx_raw_queue_;
    std::deque<BufferedWifiFrame> rx_host_queue_;
    std::deque<BufferedWifiFrame> rx_reply_queue_;
    FrameReceivedCallback on_frame_cb_;
};

// Optional global registration used by runtime hooks.
void SetActiveDsWirelessBridge(IDsWirelessBridge* bridge);
IDsWirelessBridge* GetActiveDsWirelessBridge();

}  // namespace ntr::netplay
