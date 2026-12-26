#pragma once

#include <cstdint>

namespace ntr {

// Function-pointer bridge between melonDS Platform::MP_* callbacks (in engine/runtime)
// and backends/melonds/src/melon_ds_wireless_bridge.cpp, keeping zero circular dependencies.
struct WirelessPlatformHooks {
    void* ctx = nullptr;
    void (*mp_begin)(void* ctx) = nullptr;
    void (*mp_end)(void* ctx) = nullptr;
    int (*mp_send_packet)(void* ctx, const uint8_t* data, int len, uint64_t timestamp) = nullptr;
    int (*mp_recv_packet)(void* ctx, uint8_t* data, uint64_t* timestamp) = nullptr;
    int (*mp_send_cmd)(void* ctx, const uint8_t* data, int len, uint64_t timestamp) = nullptr;
    int (*mp_send_reply)(void* ctx, const uint8_t* data, int len, uint64_t timestamp, uint16_t aid) = nullptr;
    int (*mp_send_ack)(void* ctx, const uint8_t* data, int len, uint64_t timestamp) = nullptr;
    int (*mp_recv_host_packet)(void* ctx, uint8_t* data, uint64_t* timestamp) = nullptr;
    uint16_t (*mp_recv_replies)(void* ctx, uint8_t* data, uint64_t timestamp, uint16_t aidmask) = nullptr;
};

void set_wireless_platform_hooks(const WirelessPlatformHooks* hooks);

}  // namespace ntr
