// Half-Res MXAO / SSAO and Distance-AO Vertex Flatten (Phase 2).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <string>

#include "gl_remaster_common.hpp"
#include "remaster_types.hpp"

namespace ntr::remaster {

struct AoSettings {
    bool enabled = false;               // Default OFF (0.0 ms Classic overhead)
    float ao_strength = 0.60f;          // [0.0 .. 1.5]
    float ao_distance = 1.00f;          // [0.25 .. 4.0]
    bool flatten_ds_vertex_ao = false;  // Flatten blotchy baked DS vertex shading on world geometry
    float flatten_amount = 0.75f;       // [0.0 .. 1.0]
};

inline constexpr void half_res_extent(int full_w, int full_h, int& out_w, int& out_h) noexcept {
    out_w = (full_w > 1) ? (full_w / 2) : 1;
    out_h = (full_h > 1) ? (full_h / 2) : 1;
}

// Flattens dark baked DS vertex AO shading toward neutral white on world geometry.
void flatten_vertex_ao_color(Vertex& v, float amount) noexcept;

// Shared GLSL shader body (GL 3.3 / GLES 3.2 safe).
const char* ao_fragment_body() noexcept;

class EnhancedAoPass {
public:
    void setSettings(const AoSettings& settings) noexcept;
    const AoSettings& settings() const noexcept { return settings_; }

    bool init(int full_w, int full_h, float dpi_scale, ShaderApi api);
    void onContextLost() noexcept;
    bool prepareFrame(int full_w, int full_h, float dpi_scale, ShaderApi api);

    const LazyFboState& fboState() const noexcept { return fbo_; }
    const CachedUniformLocations& uniforms() const noexcept { return uniforms_; }
    const DepthAttachmentSpec& depthSpec() const noexcept { return depth_spec_; }
    PassOrder passOrder() const noexcept { return PassOrder::After3DBefore2D; }

    std::string buildFragmentShader(ShaderApi api) const;

private:
    AoSettings settings_{};
    LazyFboState fbo_{};
    CachedUniformLocations uniforms_{};
    DepthAttachmentSpec depth_spec_{};
};

}  // namespace ntr::remaster
