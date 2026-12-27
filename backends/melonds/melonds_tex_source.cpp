// melonDS adapter implementing ITextureSource.
// All melonDS headers are strictly isolated inside backends/melonds/.
#include "melonds_tex_source.hpp"

#include <cstring>

#include "GPU.h"
#include "NDSCart.h"

namespace ntr::remaster::melonds {

GameId MelonDSTextureSource::detectGameIdFromCode(const char* game_code) noexcept {
    if (!game_code) return GameId::Unknown;
    // DS header game codes:
    //   AZE* = Phantom Hourglass (AZEE / AZEP / AZEJ)
    //   BKI* = Spirit Tracks (BKIE / BKIP / BKIJ)
    if (game_code[0] == 'A' && game_code[1] == 'Z' && game_code[2] == 'E') {
        return GameId::PH;
    }
    if (game_code[0] == 'B' && game_code[1] == 'K' && game_code[2] == 'I') {
        return GameId::ST;
    }
    return GameId::Unknown;
}

uint32_t MelonDSTextureSource::computeCrc32(const uint8_t* data, size_t size) noexcept {
    if (!data || size == 0) return 0;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

void MelonDSTextureSource::attach(melonDS::GPU* gpu, melonDS::NDSCart::CartCommon* cart) {
    gpu_ = gpu;
    if (!cart) {
        game_id_ = GameId::Unknown;
        rom_crc32_ = 0;
        return;
    }

    const auto& header = cart->GetHeader();
    char code[5] = {};
    std::memcpy(code, header.GameCode, 4);
    game_id_ = detectGameIdFromCode(code);

    const uint8_t* rom = cart->GetROM();
    const size_t header_bytes = (cart->GetROMLength() >= 0x200) ? 0x200 : static_cast<size_t>(cart->GetROMLength());
    rom_crc32_ = computeCrc32(rom, header_bytes);
}

void MelonDSTextureSource::setActiveRomInfo(GameId game_id, uint32_t rom_crc32) noexcept {
    game_id_ = game_id;
    rom_crc32_ = rom_crc32;
}

void MelonDSTextureSource::setCachingEnabled(bool enabled) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    caching_enabled_ = enabled;
    if (!enabled) {
        cache_.clear();
    }
}

void MelonDSTextureSource::clearCache() {
    std::lock_guard<std::mutex> lock(mutex_);
    cache_.clear();
}

void MelonDSTextureSource::onVramTextureUpload(uint64_t tex_hash,
                                               uint64_t pal_hash,
                                               uint32_t width,
                                               uint32_t height,
                                               uint32_t format,
                                               const uint8_t* rgba8,
                                               size_t rgba8_bytes) {
    // Classic mode fast path: avoid locking or copying pixels when unused.
    if (!has_interceptor_ && !caching_enabled_) {
        return;
    }

    TextureKey key{};
    key.game_id = game_id_;
    key.tex_hash = tex_hash;
    key.pal_hash = pal_hash;

    TextureUploadInterceptor interceptor_copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (caching_enabled_ && rgba8 && rgba8_bytes > 0) {
            CachedTexture entry;
            entry.width = width;
            entry.height = height;
            entry.rgba8.assign(rgba8, rgba8 + rgba8_bytes);
            cache_[key] = std::move(entry);
        }
        interceptor_copy = interceptor_;
    }

    if (interceptor_copy) {
        TextureUploadEvent ev{};
        ev.key = key;
        ev.width = width;
        ev.height = height;
        ev.format = format;
        ev.rgba8 = rgba8;
        ev.rgba8_bytes = rgba8_bytes;
        interceptor_copy(ev);
    }
}

GameId MelonDSTextureSource::activeGameId() const {
    return game_id_;
}

uint32_t MelonDSTextureSource::activeRomCrc32() const {
    return rom_crc32_;
}

bool MelonDSTextureSource::fetchRgba8(const TextureKey& key,
                                      uint32_t& out_width,
                                      uint32_t& out_height,
                                      std::vector<uint8_t>& out_rgba8) const {
    if (!caching_enabled_) {
        out_width = 0;
        out_height = 0;
        out_rgba8.clear();
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = cache_.find(key);
    if (it == cache_.end()) {
        out_width = 0;
        out_height = 0;
        out_rgba8.clear();
        return false;
    }
    out_width = it->second.width;
    out_height = it->second.height;
    out_rgba8 = it->second.rgba8;
    return true;
}

void MelonDSTextureSource::setUploadInterceptor(TextureUploadInterceptor interceptor) {
    std::lock_guard<std::mutex> lock(mutex_);
    has_interceptor_ = static_cast<bool>(interceptor);
    interceptor_ = std::move(interceptor);
}

}  // namespace ntr::remaster::melonds
