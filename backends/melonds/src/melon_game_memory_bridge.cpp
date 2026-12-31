// melonDS-backed IGameMemoryBridge implementation.
#include "melon_game_memory_bridge.hpp"

#include <algorithm>
#include <cctype>

#include "ntr/runtime.hpp"

namespace ntr::backend::melonds {

using ntr::remaster::hooks::GameId;
using ntr::remaster::hooks::RomIdentity;
using ntr::remaster::hooks::RomRegion;
using ntr::remaster::hooks::is_safe_readable_ram;
using ntr::remaster::hooks::is_safe_writable_ram;

RomIdentity identify_rom(const std::string& game_code, uint8_t revision, const std::string& sha1, bool patched) {
    RomIdentity id;
    id.game_code = game_code;
    id.revision = revision;
    id.sha1 = sha1;
    id.patched = patched;

    std::string upper = game_code;
    for (char& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));

    if (upper.size() >= 3) {
        if (upper.compare(0, 3, "AZE") == 0) {
            id.game = GameId::PhantomHourglass;
        } else if (upper.compare(0, 3, "BKI") == 0) {
            id.game = GameId::SpiritTracks;
        }
    }

    if (upper.size() >= 4) {
        switch (upper[3]) {
            case 'E': id.region = RomRegion::USA; break;
            case 'P': id.region = RomRegion::Europe; break;
            case 'J': id.region = RomRegion::Japan; break;
            default:  id.region = RomRegion::Unknown; break;
        }
    }
    return id;
}

MelonGameMemoryBridge::MelonGameMemoryBridge(ntr::Runtime* runtime, RomIdentity rom)
    : runtime_(runtime), rom_(std::move(rom)) {}

MelonGameMemoryBridge::MelonGameMemoryBridge(Peek32Fn peek32, Poke32Fn poke32, RomIdentity rom)
    : peek32_(std::move(peek32)), poke32_(std::move(poke32)), rom_(std::move(rom)) {}

uint32_t MelonGameMemoryBridge::raw_peek32(uint32_t aligned_addr) const {
    if (runtime_) return runtime_->peek32(aligned_addr);
    if (peek32_) return peek32_(aligned_addr);
    return 0;
}

bool MelonGameMemoryBridge::raw_poke32(uint32_t aligned_addr, uint32_t value) {
    if (runtime_) return runtime_->poke32(aligned_addr, value);
    if (poke32_) return poke32_(aligned_addr, value);
    return false;
}

bool MelonGameMemoryBridge::read_u8(uint32_t addr, uint8_t& out) const {
    if (!is_safe_readable_ram(addr, 1)) return false;
    const uint32_t word = raw_peek32(addr & ~3u);
    out = static_cast<uint8_t>((word >> ((addr & 3u) * 8u)) & 0xFFu);
    return true;
}

bool MelonGameMemoryBridge::read_u16(uint32_t addr, uint16_t& out) const {
    if (!is_safe_readable_ram(addr, 2)) return false;
    if ((addr & 3u) <= 2u) {
        const uint32_t word = raw_peek32(addr & ~3u);
        out = static_cast<uint16_t>((word >> ((addr & 3u) * 8u)) & 0xFFFFu);
        return true;
    }
    uint8_t lo = 0, hi = 0;
    if (!read_u8(addr, lo) || !read_u8(addr + 1u, hi)) return false;
    out = static_cast<uint16_t>(uint16_t(lo) | (uint16_t(hi) << 8u));
    return true;
}

bool MelonGameMemoryBridge::read_u32(uint32_t addr, uint32_t& out) const {
    if (!is_safe_readable_ram(addr, 4)) return false;
    if ((addr & 3u) == 0u) {
        out = raw_peek32(addr);
        return true;
    }
    uint8_t b[4]{};
    if (!read_bytes(addr, b, 4)) return false;
    out = uint32_t(b[0]) | (uint32_t(b[1]) << 8u) | (uint32_t(b[2]) << 16u) | (uint32_t(b[3]) << 24u);
    return true;
}

bool MelonGameMemoryBridge::read_bytes(uint32_t addr, uint8_t* out, size_t len) const {
    if (len == 0) return true;
    if (!out || !is_safe_readable_ram(addr, len)) return false;
    size_t i = 0;
    while (i < len) {
        const uint32_t cur = addr + uint32_t(i);
        const uint32_t word = raw_peek32(cur & ~3u);
        const uint32_t shift = (cur & 3u) * 8u;
        out[i] = static_cast<uint8_t>((word >> shift) & 0xFFu);
        ++i;
    }
    return true;
}

bool MelonGameMemoryBridge::write_u8(uint32_t addr, uint8_t value) {
    if (!is_safe_writable_ram(addr, 1)) return false;
    const uint32_t aligned = addr & ~3u;
    const uint32_t shift = (addr & 3u) * 8u;
    const uint32_t cur = raw_peek32(aligned);
    const uint32_t next = (cur & ~(0xFFu << shift)) | (uint32_t(value) << shift);
    return raw_poke32(aligned, next);
}

bool MelonGameMemoryBridge::write_u16(uint32_t addr, uint16_t value) {
    if (!is_safe_writable_ram(addr, 2)) return false;
    if ((addr & 3u) <= 2u) {
        const uint32_t aligned = addr & ~3u;
        const uint32_t shift = (addr & 3u) * 8u;
        const uint32_t cur = raw_peek32(aligned);
        const uint32_t next = (cur & ~(0xFFFFu << shift)) | (uint32_t(value) << shift);
        return raw_poke32(aligned, next);
    }
    return write_u8(addr, uint8_t(value & 0xFFu)) && write_u8(addr + 1u, uint8_t((value >> 8u) & 0xFFu));
}

bool MelonGameMemoryBridge::write_u32(uint32_t addr, uint32_t value) {
    if (!is_safe_writable_ram(addr, 4)) return false;
    if ((addr & 3u) == 0u) {
        return raw_poke32(addr, value);
    }
    const uint8_t b[4] = {
        uint8_t(value & 0xFFu),
        uint8_t((value >> 8u) & 0xFFu),
        uint8_t((value >> 16u) & 0xFFu),
        uint8_t((value >> 24u) & 0xFFu),
    };
    return write_bytes(addr, b, 4);
}

bool MelonGameMemoryBridge::write_bytes(uint32_t addr, const uint8_t* data, size_t len) {
    if (len == 0) return true;
    if (!data || !is_safe_writable_ram(addr, len)) return false;
    for (size_t i = 0; i < len; ++i) {
        if (!write_u8(addr + uint32_t(i), data[i])) return false;
    }
    return true;
}

uint32_t MelonGameMemoryBridge::register_frame_tick(FrameTickCallback cb) {
    if (!cb) return 0;
    const uint32_t token = next_token_++;
    callbacks_.emplace_back(token, std::move(cb));
    return token;
}

void MelonGameMemoryBridge::unregister_frame_tick(uint32_t token) {
    callbacks_.erase(
        std::remove_if(callbacks_.begin(), callbacks_.end(),
                       [token](const auto& pair) { return pair.first == token; }),
        callbacks_.end());
}

void MelonGameMemoryBridge::on_frame_tick() {
    ++frame_count_;
    if (callbacks_.empty()) return;
    // Copy list so callbacks may safely unregister during tick.
    auto snapshot = callbacks_;
    for (auto& [tok, cb] : snapshot) {
        (void)tok;
        if (cb) cb(frame_count_);
    }
}

}  // namespace ntr::backend::melonds
