// Implementation of Half-Res MXAO / SSAO and Distance-AO Vertex Flatten (Phase 2).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "enhanced_ao.hpp"

#include <algorithm>
#include <cmath>

namespace ntr::remaster {

namespace {

const char* kAoFS = R"(
in vec2 v_uv;

uniform sampler2D u_depth_tex;
uniform vec2 u_texel_size;
uniform float u_ao_strength;
uniform float u_ao_distance;

out vec4 frag_ao;

float linearize_depth(float d) {
    float z = d * 2.0 - 1.0;
    return (2.0 * 0.1 * 100.0) / max(100.0 + 0.1 - z * (100.0 - 0.1), 0.0001);
}

void main() {
    float center_d = texture(u_depth_tex, v_uv).r;
    if (center_d >= 0.9999) {
        frag_ao = vec4(1.0);
        return;
    }
    float center_z = linearize_depth(center_d);
    float radius = clamp(u_ao_distance * (2.5 / max(center_z, 0.5)), 0.75, 6.0);

    vec2 offsets[8];
    offsets[0] = vec2( 1.0,  0.0);
    offsets[1] = vec2(-1.0,  0.0);
    offsets[2] = vec2( 0.0,  1.0);
    offsets[3] = vec2( 0.0, -1.0);
    offsets[4] = vec2( 0.7071,  0.7071);
    offsets[5] = vec2(-0.7071,  0.7071);
    offsets[6] = vec2( 0.7071, -0.7071);
    offsets[7] = vec2(-0.7071, -0.7071);

    float occ = 0.0;
    float max_range = max(u_ao_distance * 2.2, 0.25);
    for (int i = 0; i < 8; i = i + 1) {
        vec2 suv = clamp(v_uv + offsets[i] * u_texel_size * radius, vec2(0.0), vec2(1.0));
        float sample_z = linearize_depth(texture(u_depth_tex, suv).r);
        float delta = center_z - sample_z;
        if (delta > 0.02 && delta < max_range) {
            float weight = 1.0 - (delta / max_range);
            occ += weight;
        }
    }

    float ao = clamp(1.0 - (occ * 0.125) * u_ao_strength * 2.0, 0.15, 1.0);
    frag_ao = vec4(ao, ao, ao, 1.0);
}
)";

}  // namespace

void flatten_vertex_ao_color(Vertex& v, float amount) noexcept {
    const float t = std::max(0.0f, std::min(1.0f, amount));
    if (t <= 0.0f) return;
    for (int c = 0; c < 3; ++c) {
        const float cur = static_cast<float>(v.color[c]);
        const float flattened = cur + (255.0f - cur) * t;
        v.color[c] = static_cast<uint8_t>(std::lround(std::max(0.0f, std::min(255.0f, flattened))));
    }
}

const char* ao_fragment_body() noexcept { return kAoFS; }

void EnhancedAoPass::setSettings(const AoSettings& settings) noexcept {
    settings_.enabled = settings.enabled;
    settings_.ao_strength = std::max(0.0f, std::min(1.5f, settings.ao_strength));
    settings_.ao_distance = std::max(0.25f, std::min(4.0f, settings.ao_distance));
    settings_.flatten_ds_vertex_ao = settings.flatten_ds_vertex_ao;
    settings_.flatten_amount = std::max(0.0f, std::min(1.0f, settings.flatten_amount));
}

bool EnhancedAoPass::init(int full_w, int full_h, float dpi_scale, ShaderApi api) {
    if (!settings_.enabled) {
        return false;
    }
    int hw = 1, hh = 1;
    half_res_extent(full_w, full_h, hw, hh);
    fbo_.syncViewport(hw, hh, dpi_scale, api);
    fbo_.markAllocated();
    uniforms_.valid = true;
    uniforms_.tex_depth = 0;
    uniforms_.texel_size = 1;
    uniforms_.param0 = 2;
    uniforms_.param1 = 3;
    return true;
}

void EnhancedAoPass::onContextLost() noexcept {
    fbo_.markContextLost();
    uniforms_.reset();
}

bool EnhancedAoPass::prepareFrame(int full_w, int full_h, float dpi_scale, ShaderApi api) {
    // Classic mode fast path: 0.0 ms overhead.
    if (!settings_.enabled) {
        return false;
    }
    int hw = 1, hh = 1;
    half_res_extent(full_w, full_h, hw, hh);
    if (fbo_.syncViewport(hw, hh, dpi_scale, api)) {
        fbo_.markAllocated();
    }
    return fbo_.initialized;
}

std::string EnhancedAoPass::buildFragmentShader(ShaderApi api) const {
    return build_shader_source(api, kAoFS);
}

}  // namespace ntr::remaster
