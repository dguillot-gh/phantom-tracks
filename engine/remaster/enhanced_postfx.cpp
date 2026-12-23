// Implementation of 3D Post-FX: Half-Res Ping-Pong Bloom, 4-Tap DoF, Warm ACES Grading.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "enhanced_postfx.hpp"

#include <algorithm>

#include "enhanced_ao.hpp"

namespace ntr::remaster {

namespace {

const char* kBloomExtractFS = R"(
in vec2 v_uv;
uniform sampler2D u_color_tex;
uniform float u_bloom_threshold;
out vec4 frag_color;

void main() {
    vec3 col = texture(u_color_tex, v_uv).rgb;
    float luma = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float soft = max(luma - u_bloom_threshold, 0.0);
    frag_color = vec4(col * (soft / max(luma, 0.0001)), 1.0);
}
)";

const char* kBloomBlurFS = R"(
in vec2 v_uv;
uniform sampler2D u_color_tex;
uniform vec2 u_texel_dir;
out vec4 frag_color;

void main() {
    vec3 sum = texture(u_color_tex, v_uv).rgb * 0.227027;
    sum += texture(u_color_tex, clamp(v_uv + u_texel_dir * 1.384615, vec2(0.0), vec2(1.0))).rgb * 0.316216;
    sum += texture(u_color_tex, clamp(v_uv - u_texel_dir * 1.384615, vec2(0.0), vec2(1.0))).rgb * 0.316216;
    sum += texture(u_color_tex, clamp(v_uv + u_texel_dir * 3.230769, vec2(0.0), vec2(1.0))).rgb * 0.070270;
    sum += texture(u_color_tex, clamp(v_uv - u_texel_dir * 3.230769, vec2(0.0), vec2(1.0))).rgb * 0.070270;
    frag_color = vec4(sum, 1.0);
}
)";

const char* kCompositeFS = R"(
in vec2 v_uv;
uniform sampler2D u_color_tex;
uniform sampler2D u_depth_tex;
uniform sampler2D u_bloom_tex;
uniform vec2 u_texel_size;
uniform float u_bloom_enabled;
uniform float u_bloom_strength;
uniform float u_dof_enabled;
uniform float u_dof_focus_depth;
uniform float u_dof_aperture;
uniform float u_grading_enabled;
uniform float u_grading_exposure;
uniform float u_grading_warmth;

out vec4 frag_color;

vec3 aces_filmic(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), vec3(0.0), vec3(1.0));
}

void main() {
    vec4 base = texture(u_color_tex, v_uv);
    vec3 color = base.rgb;

    if (u_dof_enabled > 0.5) {
        float depth = texture(u_depth_tex, v_uv).r;
        float coc = clamp(abs(depth - u_dof_focus_depth) * u_dof_aperture * 3.0, 0.0, 1.0);
        // Skip blur taps entirely when inside the sharp focal band.
        if (coc > 0.05) {
            vec2 o = u_texel_size * (coc * 2.5);
            vec3 blur = vec3(0.0);
            blur += texture(u_color_tex, clamp(v_uv + vec2( o.x,  o.y), vec2(0.0), vec2(1.0))).rgb;
            blur += texture(u_color_tex, clamp(v_uv + vec2(-o.x,  o.y), vec2(0.0), vec2(1.0))).rgb;
            blur += texture(u_color_tex, clamp(v_uv + vec2( o.x, -o.y), vec2(0.0), vec2(1.0))).rgb;
            blur += texture(u_color_tex, clamp(v_uv + vec2(-o.x, -o.y), vec2(0.0), vec2(1.0))).rgb;
            color = mix(color, blur * 0.25, coc * 0.65);
        }
    }

    if (u_bloom_enabled > 0.5) {
        color += texture(u_bloom_tex, v_uv).rgb * u_bloom_strength;
    }

    if (u_grading_enabled > 0.5) {
        // Warm Wind Waker tint + ACES filmic roll-off.
        vec3 warm_tint = mix(vec3(1.0), vec3(1.08, 1.02, 0.90), u_grading_warmth);
        color = aces_filmic(color * u_grading_exposure * warm_tint);
    }

    frag_color = vec4(color, base.a);
}
)";

}  // namespace

const char* postfx_bloom_extract_body() noexcept { return kBloomExtractFS; }
const char* postfx_bloom_blur_body() noexcept { return kBloomBlurFS; }
const char* postfx_composite_body() noexcept { return kCompositeFS; }

void EnhancedPostFxPass::setSettings(const PostFxSettings& settings) noexcept {
    settings_.enabled = settings.enabled;
    settings_.bloom_enabled = settings.bloom_enabled;
    settings_.bloom_threshold = std::max(0.0f, std::min(4.0f, settings.bloom_threshold));
    settings_.bloom_strength = std::max(0.0f, std::min(2.0f, settings.bloom_strength));
    settings_.dof_enabled = settings.dof_enabled;
    settings_.dof_focus_depth = std::max(0.0f, std::min(1.0f, settings.dof_focus_depth));
    settings_.dof_aperture = std::max(0.0f, std::min(2.0f, settings.dof_aperture));
    settings_.warm_aces_grading = settings.warm_aces_grading;
    settings_.grading_exposure = std::max(0.25f, std::min(4.0f, settings.grading_exposure));
    settings_.grading_warmth = std::max(0.0f, std::min(1.0f, settings.grading_warmth));
}

bool EnhancedPostFxPass::init(int full_w, int full_h, float dpi_scale, ShaderApi api) {
    if (!settings_.any_active()) {
        return false;
    }
    int hw = 1, hh = 1;
    half_res_extent(full_w, full_h, hw, hh);
    bloom_ping_.syncViewport(hw, hh, dpi_scale, api);
    bloom_ping_.markAllocated();
    bloom_pong_.syncViewport(hw, hh, dpi_scale, api);
    bloom_pong_.markAllocated();
    uniforms_.valid = true;
    uniforms_.tex_color = 0;
    uniforms_.tex_depth = 1;
    uniforms_.tex_aux = 2;
    uniforms_.texel_size = 3;
    uniforms_.param0 = 4;
    uniforms_.param1 = 5;
    uniforms_.param2 = 6;
    return true;
}

void EnhancedPostFxPass::onContextLost() noexcept {
    bloom_ping_.markContextLost();
    bloom_pong_.markContextLost();
    uniforms_.reset();
}

bool EnhancedPostFxPass::prepareFrame(int full_w, int full_h, float dpi_scale, ShaderApi api) {
    // Classic mode fast path: 0.0 ms overhead.
    if (!settings_.any_active()) {
        return false;
    }
    int hw = 1, hh = 1;
    half_res_extent(full_w, full_h, hw, hh);
    if (bloom_ping_.syncViewport(hw, hh, dpi_scale, api)) {
        bloom_ping_.markAllocated();
    }
    if (bloom_pong_.syncViewport(hw, hh, dpi_scale, api)) {
        bloom_pong_.markAllocated();
    }
    return bloom_ping_.initialized && bloom_pong_.initialized;
}

std::string EnhancedPostFxPass::buildBloomExtractShader(ShaderApi api) const {
    return build_shader_source(api, kBloomExtractFS);
}

std::string EnhancedPostFxPass::buildBloomBlurShader(ShaderApi api) const {
    return build_shader_source(api, kBloomBlurFS);
}

std::string EnhancedPostFxPass::buildCompositeShader(ShaderApi api) const {
    return build_shader_source(api, kCompositeFS);
}

}  // namespace ntr::remaster
