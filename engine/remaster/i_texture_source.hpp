// Backend-agnostic texture source interface for the remaster stack.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "remaster_types.hpp"

namespace ntr::remaster {

// Metadata + RGBA8 pixels reported when the active backend uploads a texture.
struct TextureUploadEvent {
    TextureKey key{};
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t format = 0;  // Backend-defined raw format tag (opaque to remaster code)
    const uint8_t* rgba8 = nullptr;
    size_t rgba8_bytes = 0;
};

using TextureUploadInterceptor = std::function<void(const TextureUploadEvent&)>;

// Supplies active ROM identity, decoded RGBA8 textures, and upload interception hooks.
class ITextureSource {
public:
    virtual ~ITextureSource() = default;

    // Active game being emulated/run (PH, ST, or Unknown).
    virtual GameId activeGameId() const = 0;

    // CRC32 of the active ROM header/image (0 if unknown / no ROM loaded).
    virtual uint32_t activeRomCrc32() const = 0;

    // Fetches decoded RGBA8 pixel data for the given TextureKey.
    // Returns false if the texture is unavailable.
    virtual bool fetchRgba8(const TextureKey& key,
                            uint32_t& out_width,
                            uint32_t& out_height,
                            std::vector<uint8_t>& out_rgba8) const = 0;

    // Installs or clears (nullptr) an upload interceptor callback.
    // When unset, the backend must take a zero-overhead fast path.
    virtual void setUploadInterceptor(TextureUploadInterceptor interceptor) = 0;
};

}  // namespace ntr::remaster
