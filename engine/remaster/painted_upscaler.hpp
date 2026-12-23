// 3-Stage Painted (Kuwahara) texture upscaler and multi-threaded ROM cache baker.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "i_texture_source.hpp"
#include "remaster_types.hpp"
#include "rom_asset_cache.hpp"

namespace ntr::remaster {

// Extended texture filter modes including Painted (Kuwahara) alongside existing Smooth/xBR/HQx.
enum class TexFilterMode : int {
    Off       = 0,
    Smooth    = 1,
    Xbr2      = 2,
    Xbr3      = 3,
    Xbr4      = 4,
    Hq2       = 5,
    Hq3       = 6,
    Hq4       = 7,
    Painted2x = 8,  // Medium / Android: 2x Directional Cubic + 3x3 Kuwahara + Fitted Boundaries
    Painted4x = 9,  // High / PC:        4x Directional Cubic + 5x5 Kuwahara + Fitted Boundaries
};

inline constexpr int kTexFilterModeCount = 10;

inline constexpr bool is_painted_mode(TexFilterMode mode) noexcept {
    return mode == TexFilterMode::Painted2x || mode == TexFilterMode::Painted4x;
}

inline constexpr int painted_scale_for(TexFilterMode mode) noexcept {
    if (mode == TexFilterMode::Painted2x) return 2;
    if (mode == TexFilterMode::Painted4x) return 4;
    return 1;
}

enum class PaintedQuality : uint8_t {
    Off      = 0,
    Medium2x = 1,  // 2x scale, 3x3 Kuwahara (Android recommended)
    High4x   = 2,  // 4x scale, 5x5 Kuwahara (PC recommended)
};

struct PaintedUpscaleParams {
    PaintedQuality quality = PaintedQuality::Off;
    bool hard_alpha = true;          // Snap cutouts (grass/fences) to prevent dark/magenta fringes
    float boundary_strength = 0.65f; // [0..1] Stage 3 fitted color boundary snap factor
};

struct BakedTextureInput {
    TextureKey key{};
    uint32_t width = 0;
    uint32_t height = 0;
    bool hard_alpha = true;
    std::vector<uint8_t> rgba8;  // width * height * 4 bytes
};

// Pure CPU 3-stage Painted (Kuwahara) texture upscaler.
// Pipeline:
//   1. Directional Cubic upscale (2x Medium / 4x High) in premultiplied alpha space.
//   2. Kuwahara filter (3x3 Medium / 5x5 High) quadrant-variance brushwork smoothing.
//   3. Fitted Color Boundaries (snap blurred transitions toward dominant local boundary color).
// Returns false if quality is Off or input is invalid.
bool upscale_painted_rgba8(const uint8_t* src_rgba8,
                           uint32_t src_w,
                           uint32_t src_h,
                           const PaintedUpscaleParams& params,
                           uint32_t& out_w,
                           uint32_t& out_h,
                           std::vector<uint8_t>& out_rgba8);

// Simple binary format (.ptx) stored inside <rom_cache>/textures/ for zero-cost runtime load.
std::string format_baked_texture_filename(const TextureKey& key);
bool write_baked_texture_file(const std::filesystem::path& path,
                              uint32_t width,
                              uint32_t height,
                              const std::vector<uint8_t>& rgba8);
bool read_baked_texture_file(const std::filesystem::path& path,
                             uint32_t& out_width,
                             uint32_t& out_height,
                             std::vector<uint8_t>& out_rgba8);

// Builds a RomBakePipeline stage that upscales all provided ROM textures using bounded worker
// threads (std::thread::hardware_concurrency()) with zero race conditions.
BakeStage make_painted_bake_stage(std::vector<BakedTextureInput> inputs,
                                  PaintedUpscaleParams params,
                                  uint32_t max_threads = 0);

// Runtime cache of upfront-baked Painted textures served via ITextureSource::setUploadInterceptor.
// Zero per-frame upscaling cost (O(1) hash lookup only when enabled).
class PaintedTextureRegistry {
public:
    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept { return enabled_.load(std::memory_order_acquire); }

    size_t loadFromDirectory(const std::filesystem::path& textures_dir, GameId game_id);
    bool lookup(const TextureKey& key,
                uint32_t& out_width,
                uint32_t& out_height,
                std::shared_ptr<const std::vector<uint8_t>>& out_rgba8) const;  // (stays valid after a reload)
    void clear();
    size_t size() const;

    // Installs a zero-overhead interceptor on `source` when enabled (clears it when disabled). The registry must outlive
    // it: detach (setEnabled(false), attachInterceptor again) before destroying the registry.
    void attachInterceptor(ITextureSource& source,
                           std::function<void(const TextureKey&, uint32_t, uint32_t, const std::vector<uint8_t>&)> on_hit);

private:
    struct Entry {
        uint32_t width = 0;
        uint32_t height = 0;
        std::shared_ptr<const std::vector<uint8_t>> rgba8;
    };

    std::atomic<bool> enabled_{false};
    mutable std::mutex mutex_;
    std::unordered_map<TextureKey, Entry, TextureKeyHash> entries_;
};

}  // namespace ntr::remaster
