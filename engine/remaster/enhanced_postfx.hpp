// 3D Post-FX: Half-Res Ping-Pong Bloom, 4-Tap Tilt-Shift DoF, Warm ACES Grading (Phase 2).
// Runs strictly AFTER 3D scene rendering and BEFORE 2D DS compositing so 2D layers/text
// never pass through DoF or Bloom.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <string>

#include "gl_remaster_common.hpp"

namespace ntr::remaster {

struct PostFxSettings {
    bool enabled = false;           // Master toggle, default OFF (0.0 ms Classic overhead)
    bool bloom_enabled = false;
    float bloom_threshold = 0.85f;
    float bloom_strength = 0.28f;
    bool dof_enabled = false;
    float dof_focus_depth = 0.55f;
    float dof_aperture = 0.35f;
    bool warm_aces_grading = false;
    float grading_exposure = 1.05f;
    float grading_warmth = 0.12f;

    constexpr bool any_active() const noexcept {
        return enabled && (bloom_enabled || dof_enabled || warm_aces_grading);
    }
};

// Shared GLSL shader bodies (GL 3.3 / GLES 3.2 safe).
const char* postfx_bloom_extract_body() noexcept;
const char* postfx_bloom_blur_body() noexcept;
const char* postfx_composite_body() noexcept;

class EnhancedPostFxPass {
public:
    void setSettings(const PostFxSettings& settings) noexcept;
    const PostFxSettings& settings() const noexcept { return settings_; }

    bool init(int full_w, int full_h, float dpi_scale, ShaderApi api);
    void onContextLost() noexcept;
    bool prepareFrame(int full_w, int full_h, float dpi_scale, ShaderApi api);

    const LazyFboState& bloomPingState() const noexcept { return bloom_ping_; }
    const LazyFboState& bloomPongState() const noexcept { return bloom_pong_; }
    const CachedUniformLocations& uniforms() const noexcept { return uniforms_; }
    const DepthAttachmentSpec& depthSpec() const noexcept { return depth_spec_; }
    PassOrder passOrder() const noexcept { return PassOrder::After3DBefore2D; }
    bool shouldInvalidateAfterSample(ShaderApi api) const noexcept {
        return api == ShaderApi::OpenGLES32;
    }

    std::string buildBloomExtractShader(ShaderApi api) const;
    std::string buildBloomBlurShader(ShaderApi api) const;
    std::string buildCompositeShader(ShaderApi api) const;

private:
    PostFxSettings settings_{};
    LazyFboState bloom_ping_{};
    LazyFboState bloom_pong_{};
    CachedUniformLocations uniforms_{};
    DepthAttachmentSpec depth_spec_{};
};

}  // namespace ntr::remaster
