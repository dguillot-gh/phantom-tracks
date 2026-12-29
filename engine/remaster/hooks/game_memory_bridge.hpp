// Backend-agnostic ARM9 memory bridge interface for the remaster hook layer.
// Zero melonDS or backend-specific includes: concrete implementations live in backends/<name>/.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace ntr::remaster::hooks {

enum class GameId : uint8_t {
    Unknown = 0,
    PhantomHourglass = 1,
    SpiritTracks = 2,
};

enum class RomRegion : uint8_t {
    Unknown = 0,
    USA = 1,
    Europe = 2,
    Japan = 3,
};

struct RomIdentity {
    GameId game = GameId::Unknown;
    RomRegion region = RomRegion::Unknown;
    std::string game_code;   // e.g. "AZEE", "AZEP", "BKIE", "BKIP"
    uint8_t revision = 0;    // ROM header revision byte
    std::string sha1;        // lowercase hex SHA-1 of the loaded ROM (empty if unknown)
    bool patched = false;    // true when a non-vanilla ROM patch is detected
};

// Standard NDS ARM9 memory map bounds used for runtime safety validation.
constexpr uint32_t kMainRamBase = 0x02000000u;
constexpr uint32_t kMainRamSize = 0x00400000u;  // 4 MB
constexpr uint32_t kDtcmBase    = 0x027E0000u;
constexpr uint32_t kDtcmSize    = 0x00004000u;  // 16 KB
constexpr uint32_t kItcmBase    = 0x01FF8000u;
constexpr uint32_t kItcmSize    = 0x00008000u;  // 32 KB

inline constexpr bool is_in_main_ram(uint32_t addr, size_t len = 1) {
    if (len == 0 || addr < kMainRamBase) return false;
    const uint64_t end = uint64_t(addr) + uint64_t(len);
    return end <= uint64_t(kMainRamBase) + uint64_t(kMainRamSize);
}

inline constexpr bool is_in_dtcm(uint32_t addr, size_t len = 1) {
    if (len == 0 || addr < kDtcmBase) return false;
    const uint64_t end = uint64_t(addr) + uint64_t(len);
    return end <= uint64_t(kDtcmBase) + uint64_t(kDtcmSize);
}

inline constexpr bool is_in_itcm(uint32_t addr, size_t len = 1) {
    if (len == 0 || addr < kItcmBase) return false;
    const uint64_t end = uint64_t(addr) + uint64_t(len);
    return end <= uint64_t(kItcmBase) + uint64_t(kItcmSize);
}

inline constexpr bool is_safe_writable_ram(uint32_t addr, size_t len = 1) {
    return is_in_main_ram(addr, len) || is_in_dtcm(addr, len);
}

inline constexpr bool is_safe_readable_ram(uint32_t addr, size_t len = 1) {
    return is_in_main_ram(addr, len) || is_in_dtcm(addr, len) || is_in_itcm(addr, len);
}

// Abstract bridge for typed ARM9 RAM access, ROM identification, and per-frame tick hooks.
class IGameMemoryBridge {
public:
    using FrameTickCallback = std::function<void(uint64_t frame)>;

    virtual ~IGameMemoryBridge() = default;

    // Bounds-checked typed reads (little-endian). Return false if out of bounds or unavailable.
    virtual bool read_u8(uint32_t addr, uint8_t& out) const = 0;
    virtual bool read_u16(uint32_t addr, uint16_t& out) const = 0;
    virtual bool read_u32(uint32_t addr, uint32_t& out) const = 0;
    virtual bool read_bytes(uint32_t addr, uint8_t* out, size_t len) const = 0;

    // Bounds-checked typed writes (little-endian). Return false if out of bounds or read-only.
    virtual bool write_u8(uint32_t addr, uint8_t value) = 0;
    virtual bool write_u16(uint32_t addr, uint16_t value) = 0;
    virtual bool write_u32(uint32_t addr, uint32_t value) = 0;
    virtual bool write_bytes(uint32_t addr, const uint8_t* data, size_t len) = 0;

    virtual bool is_valid_address(uint32_t addr, size_t len = 4) const {
        return is_safe_readable_ram(addr, len);
    }

    virtual RomIdentity rom_identity() const = 0;
    virtual uint64_t frame_count() const = 0;

    // Frame-tick subscription invoked once per emulated frame on the game thread.
    // Returns a non-zero token used to unregister.
    virtual uint32_t register_frame_tick(FrameTickCallback cb) = 0;
    virtual void unregister_frame_tick(uint32_t token) = 0;

    // Convenience typed helpers with fallback values.
    uint8_t read_u8_or(uint32_t addr, uint8_t fallback = 0) const {
        uint8_t v = fallback;
        return read_u8(addr, v) ? v : fallback;
    }
    uint16_t read_u16_or(uint32_t addr, uint16_t fallback = 0) const {
        uint16_t v = fallback;
        return read_u16(addr, v) ? v : fallback;
    }
    uint32_t read_u32_or(uint32_t addr, uint32_t fallback = 0) const {
        uint32_t v = fallback;
        return read_u32(addr, v) ? v : fallback;
    }
    int32_t read_i32_or(uint32_t addr, int32_t fallback = 0) const {
        uint32_t v = 0;
        return read_u32(addr, v) ? static_cast<int32_t>(v) : fallback;
    }
};

}  // namespace ntr::remaster::hooks
