#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace ntr::netplay {

enum class DsWifiFrameKind : uint8_t {
    RawPacket = 0,
    HostCmd = 1,
    ClientReply = 2,
    HostAck = 3,
};

struct DsWifiFrameMeta {
    DsWifiFrameKind kind = DsWifiFrameKind::RawPacket;
    uint64_t timestamp_us = 0;
    uint16_t aid = 0;
    uint16_t seq = 0;
};

// Strictly decoupled DS local-wireless bridge interface.
// Lives in engine/remaster/netplay/ with zero emulator/melonDS headers.
// Implemented by backends/melonds/src/melon_ds_wireless_bridge.cpp.
class IDsWirelessBridge {
public:
    using FrameReceivedCallback =
        std::function<void(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta)>;

    virtual ~IDsWirelessBridge() = default;

    // Sends a raw DS Wi-Fi/NiFi frame from the emulated core toward the network layer.
    virtual bool SendRawWifiFrame(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta) = 0;

    // Injects a raw DS Wi-Fi/NiFi frame immediately into the emulated core's RX queues.
    virtual void OnRawWifiFrameReceived(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta) = 0;

    // Queues a network-received frame into the jitter buffer for paced playout via Pump().
    virtual void EnqueueRemoteWifiFrame(const uint8_t* data, size_t len, const DsWifiFrameMeta& meta,
                                        uint64_t now_ms) {
        (void)now_ms;
        OnRawWifiFrameReceived(data, len, meta);
    }

    // Drains outgoing batches and plays out ready jitter-buffered frames.
    virtual void Pump(uint64_t now_ms) { (void)now_ms; }

    // Sets the virtual 6-byte DS MAC address for this peer.
    virtual void SetMacAddress(const std::array<uint8_t, 6>& mac) = 0;

    // Enables or disables the virtual DS local wireless adapter.
    virtual void EnableVirtualWifi(bool enabled) = 0;

    virtual bool IsVirtualWifiEnabled() const = 0;
    virtual void SetFrameReceivedCallback(FrameReceivedCallback cb) = 0;
};

}  // namespace ntr::netplay
