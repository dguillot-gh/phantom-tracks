// melonDS-backed implementation of IGameMemoryBridge (backends/melonds/src/).
// Bridges ntr::Runtime's ARM9 peek32/poke32 and frame ticks to engine/remaster/hooks/.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "game_memory_bridge.hpp"

namespace ntr {
class Runtime;
}

namespace ntr::backend::melonds {

// Identifies GameId and RomRegion from the 4-char NDS game code (e.g. "AZEE", "BKIP").
ntr::remaster::hooks::RomIdentity identify_rom(const std::string& game_code, uint8_t revision = 0,
                                               const std::string& sha1 = "", bool patched = false);

class MelonGameMemoryBridge final : public ntr::remaster::hooks::IGameMemoryBridge {
public:
    using Peek32Fn = std::function<uint32_t(uint32_t)>;
    using Poke32Fn = std::function<bool(uint32_t, uint32_t)>;

    explicit MelonGameMemoryBridge(ntr::Runtime* runtime, ntr::remaster::hooks::RomIdentity rom = {});
    MelonGameMemoryBridge(Peek32Fn peek32, Poke32Fn poke32, ntr::remaster::hooks::RomIdentity rom = {});

    void attach_runtime(ntr::Runtime* runtime) { runtime_ = runtime; }
    void set_rom_identity(ntr::remaster::hooks::RomIdentity rom) { rom_ = std::move(rom); }

    // Called once per emulated frame from Host::on_frame().
    // Fast-path: returns immediately with zero work when no frame callbacks are registered.
    void on_frame_tick();

    bool read_u8(uint32_t addr, uint8_t& out) const override;
    bool read_u16(uint32_t addr, uint16_t& out) const override;
    bool read_u32(uint32_t addr, uint32_t& out) const override;
    bool read_bytes(uint32_t addr, uint8_t* out, size_t len) const override;

    bool write_u8(uint32_t addr, uint8_t value) override;
    bool write_u16(uint32_t addr, uint16_t value) override;
    bool write_u32(uint32_t addr, uint32_t value) override;
    bool write_bytes(uint32_t addr, const uint8_t* data, size_t len) override;

    ntr::remaster::hooks::RomIdentity rom_identity() const override { return rom_; }
    uint64_t frame_count() const override { return frame_count_; }

    uint32_t register_frame_tick(FrameTickCallback cb) override;
    void unregister_frame_tick(uint32_t token) override;

private:
    uint32_t raw_peek32(uint32_t aligned_addr) const;
    bool raw_poke32(uint32_t aligned_addr, uint32_t value);

    ntr::Runtime* runtime_ = nullptr;
    Peek32Fn peek32_;
    Poke32Fn poke32_;
    ntr::remaster::hooks::RomIdentity rom_;
    uint64_t frame_count_ = 0;
    uint32_t next_token_ = 1;
    std::vector<std::pair<uint32_t, FrameTickCallback>> callbacks_;
};

}  // namespace ntr::backend::melonds
