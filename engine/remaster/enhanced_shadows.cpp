// Implementation of Directional Sun Shadow Map and Stylized Rim Lighting (Phase 2).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "enhanced_shadows.hpp"

#include <cmath>

namespace ntr::remaster {

namespace {

Vec3 normalize_vec(const Vec3& v) noexcept {
    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len < 1e-6f) return Vec3{0.0f, 1.0f, 0.0f};
    const float inv = 1.0f / len;
    return Vec3{v.x * inv, v.y * inv, v.z * inv};
}

Vec3 cross_vec(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

float dot_vec(const Vec3& a, const Vec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

const char* kShadowDepthVS = R"(
layout(location = 0) in vec3 a_pos;
uniform mat4 u_light_vp;
uniform mat4 u_model;
void main() {
    gl_Position = u_light_vp * (u_model * vec4(a_pos, 1.0));
}
)";

const char* kShadowDepthFS = R"(
void main() {
    // Depth written automatically to sampleable GL_DEPTH_COMPONENT24 attachment.
}
)";

const char* kShadowAndRimFS = R"(
in vec2 v_uv;
in vec3 v_normal_vs;
in vec3 v_view_dir;
in vec4 v_shadow_coord;

uniform sampler2D u_color_tex;
uniform sampler2D u_shadow_map;
uniform vec2 u_shadow_texel_size;
uniform vec3 u_sun_dir_vs;
uniform float u_shadow_bias;
uniform float u_shadow_enabled;
uniform float u_rim_enabled;
uniform float u_rim_strength;

out vec4 frag_color;

float sample_shadow_pcf4(vec4 shadow_coord) {
    vec3 proj = shadow_coord.xyz / max(shadow_coord.w, 0.0001);
    vec2 uv = proj.xy * 0.5 + 0.5;
    float depth = proj.z * 0.5 + 0.5;
    // Explicit [0,1] bounds check required for GLES 3.2 GL_CLAMP_TO_EDGE parity.
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || depth < 0.0 || depth > 1.0) {
        return 1.0;
    }
    vec2 o = u_shadow_texel_size * 0.5;
    float lit = 0.0;
    lit += (depth - u_shadow_bias <= texture(u_shadow_map, uv + vec2(-o.x, -o.y)).r) ? 1.0 : 0.0;
    lit += (depth - u_shadow_bias <= texture(u_shadow_map, uv + vec2( o.x, -o.y)).r) ? 1.0 : 0.0;
    lit += (depth - u_shadow_bias <= texture(u_shadow_map, uv + vec2(-o.x,  o.y)).r) ? 1.0 : 0.0;
    lit += (depth - u_shadow_bias <= texture(u_shadow_map, uv + vec2( o.x,  o.y)).r) ? 1.0 : 0.0;
    return lit * 0.25;
}

void main() {
    vec4 base = texture(u_color_tex, v_uv);
    vec3 color = base.rgb;

    if (u_shadow_enabled > 0.5) {
        float lit = sample_shadow_pcf4(v_shadow_coord);
        // Cool cel-shaded shadow tint.
        vec3 shadow_tint = vec3(0.68, 0.72, 0.85);
        color *= mix(shadow_tint, vec3(1.0), lit);
    }

    if (u_rim_enabled > 0.5) {
        vec3 N = normalize(v_normal_vs);
        vec3 V = normalize(v_view_dir);
        vec3 L = normalize(u_sun_dir_vs);
        float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.0);
        float sun_mask = max(dot(N, L), 0.0);
        color += vec3(1.0, 0.96, 0.88) * (fresnel * sun_mask * u_rim_strength);
    }

    frag_color = vec4(color, base.a);
}
)";

}  // namespace

Mat4 compute_texel_snapped_shadow_vp(const Vec3& focus_world,
                                     const ShadowSettings& settings,
                                     int shadow_resolution) noexcept {
    const int res = (shadow_resolution > 0) ? shadow_resolution : 1024;
    const float extent = (settings.ortho_extent > 1.0f) ? settings.ortho_extent : 18.0f;
    const float world_per_texel = (2.0f * extent) / static_cast<float>(res);

    const Vec3 forward = normalize_vec(Vec3{-settings.sun_dir.x, -settings.sun_dir.y, -settings.sun_dir.z});
    const Vec3 ref_up = (std::fabs(forward.y) > 0.95f) ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 right = normalize_vec(cross_vec(ref_up, forward));
    const Vec3 up = normalize_vec(cross_vec(forward, right));

    // Snap focus point onto the exact shadow-map texel grid in light space.
    float lx = dot_vec(focus_world, right);
    float ly = dot_vec(focus_world, up);
    const float lz = dot_vec(focus_world, forward);
    lx = std::floor(lx / world_per_texel) * world_per_texel;
    ly = std::floor(ly / world_per_texel) * world_per_texel;

    const float inv_e = 1.0f / extent;
    const float z_range = (settings.far_plane - settings.near_plane);
    const float inv_z = (std::fabs(z_range) > 1e-4f) ? (2.0f / z_range) : 0.025f;  // (`forward` points away from the sun: depth grows with it)
    const float tz = -(settings.far_plane + settings.near_plane) / ((std::fabs(z_range) > 1e-4f) ? z_range : 80.0f);

    Mat4 out = Mat4::identity();
    out.m[0] = right.x * inv_e;
    out.m[4] = right.y * inv_e;
    out.m[8] = right.z * inv_e;
    out.m[12] = -lx * inv_e;

    out.m[1] = up.x * inv_e;
    out.m[5] = up.y * inv_e;
    out.m[9] = up.z * inv_e;
    out.m[13] = -ly * inv_e;

    out.m[2] = forward.x * inv_z;
    out.m[6] = forward.y * inv_z;
    out.m[10] = forward.z * inv_z;
    out.m[14] = -lz * inv_z + tz;

    out.m[3] = 0.0f;
    out.m[7] = 0.0f;
    out.m[11] = 0.0f;
    out.m[15] = 1.0f;
    return out;
}

const char* shadow_depth_vertex_body() noexcept { return kShadowDepthVS; }
const char* shadow_depth_fragment_body() noexcept { return kShadowDepthFS; }
const char* shadow_and_rim_fragment_body() noexcept { return kShadowAndRimFS; }

void EnhancedShadowsPass::setSettings(const ShadowSettings& settings) noexcept {
    settings_ = settings;
}

bool EnhancedShadowsPass::init(ShaderApi api) {
    if (!settings_.any_active()) {
        return false;
    }
    const int res = shadow_map_resolution(api);
    fbo_.syncViewport(res, res, 1.0f, api);
    fbo_.markAllocated();
    // Uniform locations cached once at init().
    uniforms_.valid = true;
    uniforms_.tex_color = 0;
    uniforms_.tex_depth = 1;
    uniforms_.light_vp = 2;
    uniforms_.sun_dir = 3;
    uniforms_.texel_size = 4;
    uniforms_.param0 = 5;
    uniforms_.param1 = 6;
    uniforms_.param2 = 7;
    return true;
}

void EnhancedShadowsPass::onContextLost() noexcept {
    fbo_.markContextLost();
    uniforms_.reset();
}

void EnhancedShadowsPass::prepareFrame(const Vec3& focus_world, ShaderApi api) {
    // Classic mode fast path: 0.0 ms overhead.
    if (!settings_.any_active()) {
        return;
    }
    const int res = shadow_map_resolution(api);
    if (!fbo_.initialized || fbo_.width != res || fbo_.height != res) {
        init(api);
    }
    if (settings_.enabled) {
        light_vp_ = compute_texel_snapped_shadow_vp(focus_world, settings_, res);
    }
}

std::string EnhancedShadowsPass::buildDepthVertexShader(ShaderApi api) const {
    return build_shader_source(api, kShadowDepthVS);
}

std::string EnhancedShadowsPass::buildDepthFragmentShader(ShaderApi api) const {
    return build_shader_source(api, kShadowDepthFS);
}

std::string EnhancedShadowsPass::buildLitFragmentShader(ShaderApi api) const {
    return build_shader_source(api, kShadowAndRimFS);
}

}  // namespace ntr::remaster
