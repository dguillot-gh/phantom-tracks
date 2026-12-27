// Directional Sun Shadow Map and Stylized Rim Lighting (Phase 2).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <string>

#include "gl_remaster_common.hpp"
#include "i_render_scene_capture.hpp"
#include "remaster_types.hpp"

namespace ntr::remaster {

// Alias matching Phase 2 spec for blob shadow suppression.
inline constexpr uint32_t kDrawBlobShadow = static_cast<uint32_t>(DrawFlags::BlobShadow);

struct ShadowSettings {
    bool enabled = false;                 // Default OFF (0.0 ms Classic overhead)
    bool suppress_ds_blob_shadow = false; // Suppress original blob shadow decals when active
    bool rim_lighting = false;            // View-space Fresnel rim masked by sun direction
    float rim_strength = 0.35f;
    Vec3 sun_dir = {0.38f, 0.82f, 0.43f};
    float shadow_bias = 0.0025f;
    float ortho_extent = 18.0f;           // Half-size of orthographic shadow frustum
    float near_plane = -40.0f;
    float far_plane = 40.0f;

    constexpr bool any_active() const noexcept { return enabled || rim_lighting; }
};

inline constexpr int shadow_map_resolution(ShaderApi api) noexcept {
    return (api == ShaderApi::OpenGLES32) ? 1024 : 2048;
}

inline constexpr const char* shadow_wrap_mode_name(ShaderApi api) noexcept {
    return (api == ShaderApi::OpenGLES32) ? "GL_CLAMP_TO_EDGE" : "GL_CLAMP_TO_BORDER";
}

// Computes a texel-snapped orthographic light-view-projection matrix so directional shadows
// stay rock-solid without shimmering when the camera moves.
Mat4 compute_texel_snapped_shadow_vp(const Vec3& focus_world,
                                     const ShadowSettings& settings,
                                     int shadow_resolution) noexcept;

// Returns true if a draw call should be suppressed by the remaster shadow pass.
inline constexpr bool should_suppress_blob_shadow(const ShadowSettings& settings, uint32_t draw_flags) noexcept {
    return settings.enabled && settings.suppress_ds_blob_shadow &&
           ((draw_flags & kDrawBlobShadow) != 0u);
}

// Shared GLSL shader bodies (strictly GL 3.3 / GLES 3.2 safe, no bit-shifts).
const char* shadow_depth_vertex_body() noexcept;
const char* shadow_depth_fragment_body() noexcept;
const char* shadow_and_rim_fragment_body() noexcept;

class EnhancedShadowsPass {
public:
    void setSettings(const ShadowSettings& settings) noexcept;
    const ShadowSettings& settings() const noexcept { return settings_; }

    bool init(ShaderApi api);
    void onContextLost() noexcept;
    void prepareFrame(const Vec3& focus_world, ShaderApi api);

    const Mat4& lightViewProjection() const noexcept { return light_vp_; }
    const LazyFboState& fboState() const noexcept { return fbo_; }
    const CachedUniformLocations& uniforms() const noexcept { return uniforms_; }
    const DepthAttachmentSpec& depthSpec() const noexcept { return depth_spec_; }
    PassOrder passOrder() const noexcept { return PassOrder::After3DBefore2D; }

    std::string buildDepthVertexShader(ShaderApi api) const;
    std::string buildDepthFragmentShader(ShaderApi api) const;
    std::string buildLitFragmentShader(ShaderApi api) const;

private:
    ShadowSettings settings_{};
    Mat4 light_vp_ = Mat4::identity();
    LazyFboState fbo_{};
    CachedUniformLocations uniforms_{};
    DepthAttachmentSpec depth_spec_{};
};

}  // namespace ntr::remaster
