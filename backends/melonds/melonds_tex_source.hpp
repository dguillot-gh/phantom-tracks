// melonDS adapter implementing ITextureSource.
// Hooks melonDS VRAM texture uploads and ROM CRC/game-ID detection.
// All melonDS headers are strictly isolated inside backends/melonds/.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "i_texture_source.hpp"

namespace melonDS {
class GPU;
namespace NDSCart {
class CartCommon;
}
}  // namespace melonDS

namespace ntr::remaster::melonds {

class MelonDSTextureSource final : public ITextureSource {
public:
    MelonDSTextureSource() = default;

    // Attaches optional melonDS GPU and cartridge handles for ROM identity detection.
    // Passing nullptr detaches.
    void attach(melonDS::GPU* gpu, melonDS::NDSCart::CartCommon* cart);

    // Explicitly sets ROM identity (useful when detected by host loader / ROM header).
    void setActiveRomInfo(GameId game_id, uint32_t rom_crc32) noexcept;

    // Invoked by the melonDS VRAM texture upload hook.
    // Zero-overhead fast path when no interceptor is installed and caching is disabled.
    void onVramTextureUpload(uint64_t tex_hash,
                             uint64_t pal_hash,
                             uint32_t width,
                             uint32_t height,
                             uint32_t format,
                             const uint8_t* rgba8,
                             size_t rgba8_bytes);

    void setCachingEnabled(bool enabled) noexcept;
    bool cachingEnabled() const noexcept { return caching_enabled_; }
    void clearCache();

    // ITextureSource
    GameId activeGameId() const override;
    uint32_t activeRomCrc32() const override;
    bool fetchRgba8(const TextureKey& key,
                    uint32_t& out_width,
                    uint32_t& out_height,
                    std::vector<uint8_t>& out_rgba8) const override;
    void setUploadInterceptor(TextureUploadInterceptor interceptor) override;

private:
    struct CachedTexture {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint8_t> rgba8;
    };

    static GameId detectGameIdFromCode(const char* game_code) noexcept;
    static uint32_t computeCrc32(const uint8_t* data, size_t size) noexcept;

    melonDS::GPU* gpu_ = nullptr;
    // (atomic: read on the render thread without the lock, set from the menu's or the loader's)
    std::atomic<GameId> game_id_{GameId::Unknown};
    std::atomic<uint32_t> rom_crc32_{0};
    std::atomic<bool> caching_enabled_{false};
    std::atomic<bool> has_interceptor_{false};

    mutable std::mutex mutex_;
    TextureUploadInterceptor interceptor_;
    std::unordered_map<TextureKey, CachedTexture, TextureKeyHash> cache_;
};

}  // namespace ntr::remaster::melonds
