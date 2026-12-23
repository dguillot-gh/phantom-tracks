#undef NDEBUG  // (a Release test must still run the assertions)
// Headless unit test for Phase 2 of the Phantom Tracks remaster stack:
//   - GL 3.3 / GLES 3.2 shader header generation & strict driver-safety audit
//   - Directional Sun Shadow Map (texel snapping, resolution, wrap mode, kDrawBlobShadow)
//   - Stylized Rim Lighting
//   - Half-Res MXAO/SSAO + Distance-AO vertex flatten
//   - 3D Post-FX (Bloom, 4-tap DoF, Warm ACES grading, PassOrder::After3DBefore2D)
//   - Lazy FBO allocation, resize, DPI scaling, Android rotation, EGL context loss
// Compiles and passes strictly WITHOUT melonDS.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "enhanced_ao.hpp"
#include "enhanced_postfx.hpp"
#include "enhanced_shadows.hpp"
#include "gl_remaster_common.hpp"

using namespace ntr::remaster;

static void check_shader_both_apis(const char* name, const char* body) {
    for (ShaderApi api : {ShaderApi::DesktopGL33, ShaderApi::OpenGLES32}) {
        const std::string src = build_shader_source(api, body);
        if (api == ShaderApi::DesktopGL33) {
            assert(src.rfind("#version 330 core\n", 0) == 0);
        } else {
            assert(src.rfind("#version 320 es\nprecision highp float;\n", 0) == 0);
            assert(src.find("precision highp sampler2D;") != std::string::npos);  // (ES default: lowp)
        }
        const ShaderAuditResult audit = audit_glsl_source(src);
        if (!audit.ok) {
            std::fprintf(stderr, "shader audit failed for %s: %s\n", name, audit.reason.c_str());
            assert(false);
        }
    }
}

static void test_shader_audit_compliance() {
    check_shader_both_apis("shadow_depth_vs", shadow_depth_vertex_body());
    check_shader_both_apis("shadow_depth_fs", shadow_depth_fragment_body());
    check_shader_both_apis("shadow_and_rim_fs", shadow_and_rim_fragment_body());
    check_shader_both_apis("ao_fs", ao_fragment_body());
    check_shader_both_apis("postfx_bloom_extract_fs", postfx_bloom_extract_body());
    check_shader_both_apis("postfx_bloom_blur_fs", postfx_bloom_blur_body());
    check_shader_both_apis("postfx_composite_fs", postfx_composite_body());

    // Confirm auditor catches forbidden patterns.
    assert(!audit_glsl_source("void main() { int x = 1 << 2; }").ok);
    assert(!audit_glsl_source("#extension GL_ARB_bindless_texture : enable\nvoid main(){}").ok);
    assert(!audit_glsl_source("void main() {").ok);

    // Confirm cool cel-shaded shadow tint, Fresnel rim, and DoF skip threshold are present.
    assert(std::string(shadow_and_rim_fragment_body()).find("vec3(0.68, 0.72, 0.85)") != std::string::npos);
    assert(std::string(shadow_and_rim_fragment_body()).find("pow(1.0 - max(dot(N, V), 0.0), 3.0)") != std::string::npos);
    assert(std::string(postfx_composite_body()).find("coc > 0.05") != std::string::npos);
}

static void test_shadows_and_rim_defaults_and_snapping() {
    EnhancedShadowsPass pass;
    assert(!pass.settings().enabled);
    assert(!pass.settings().suppress_ds_blob_shadow);
    assert(!pass.settings().rim_lighting);
    assert(pass.passOrder() == PassOrder::After3DBefore2D);

    // Classic mode: 0.0 ms fast path, no lazy allocation.
    assert(!pass.init(ShaderApi::DesktopGL33));
    pass.prepareFrame(Vec3{1.0f, 2.0f, 3.0f}, ShaderApi::DesktopGL33);
    assert(!pass.fboState().initialized);

    // Platform resolutions & wrap modes.
    assert(shadow_map_resolution(ShaderApi::DesktopGL33) == 2048);
    assert(shadow_map_resolution(ShaderApi::OpenGLES32) == 1024);
    assert(std::strcmp(shadow_wrap_mode_name(ShaderApi::DesktopGL33), "GL_CLAMP_TO_BORDER") == 0);
    assert(std::strcmp(shadow_wrap_mode_name(ShaderApi::OpenGLES32), "GL_CLAMP_TO_EDGE") == 0);

    // Depth attachment spec check.
    assert(std::strcmp(pass.depthSpec().internal_format, "GL_DEPTH_COMPONENT24") == 0);
    assert(std::strcmp(pass.depthSpec().filter, "GL_NEAREST") == 0);
    assert(std::strcmp(pass.depthSpec().compare_mode, "GL_NONE") == 0);
    assert(pass.depthSpec().requires_msaa_resolve);

    ShadowSettings cfg{};
    cfg.enabled = true;
    cfg.suppress_ds_blob_shadow = true;
    cfg.rim_lighting = true;
    pass.setSettings(cfg);
    assert(pass.init(ShaderApi::OpenGLES32));
    assert(pass.fboState().initialized);
    assert(pass.fboState().width == 1024 && pass.fboState().height == 1024);
    assert(pass.uniforms().valid);

    // Blob shadow suppression.
    assert(should_suppress_blob_shadow(cfg, kDrawBlobShadow));
    assert(!should_suppress_blob_shadow(cfg, static_cast<uint32_t>(DrawFlags::Opaque)));

    // Texel snapping: tiny sub-texel shift within the same texel produces identical snapped X/Y translation.
    const Mat4 vp_a = compute_texel_snapped_shadow_vp(Vec3{1.0f, 0.0f, 1.0f}, cfg, 2048);
    const Mat4 vp_b = compute_texel_snapped_shadow_vp(Vec3{1.0001f, 0.0f, 1.0001f}, cfg, 2048);
    assert(std::fabs(vp_a.m[12] - vp_b.m[12]) < 1e-6f);
    assert(std::fabs(vp_a.m[13] - vp_b.m[13]) < 1e-6f);

    // Depth grows away from the sun: what is nearer to it casts the shadow. The near / far planes map to -1 / 1.
    ShadowSettings noon = cfg;
    noon.sun_dir = {0.0f, 1.0f, 0.0f};
    const Mat4 vp = compute_texel_snapped_shadow_vp(Vec3{0.0f, 0.0f, 0.0f}, noon, 2048);
    const auto depth_at = [&](float y) { return vp.m[6] * y + vp.m[14]; };
    assert(depth_at(5.0f) < depth_at(0.0f));
    assert(std::fabs(depth_at(40.0f) + 1.0f) < 1e-4f && std::fabs(depth_at(-40.0f) - 1.0f) < 1e-4f);

    // EGL context loss & recreation.
    pass.onContextLost();
    assert(!pass.fboState().initialized);
    assert(!pass.uniforms().valid);
    assert(pass.fboState().context_generation == 1);
    pass.prepareFrame(Vec3{0.0f, 0.0f, 0.0f}, ShaderApi::OpenGLES32);
    assert(pass.fboState().initialized);
    assert(pass.uniforms().valid);
}

static void test_ao_and_vertex_flatten() {
    EnhancedAoPass ao;
    assert(!ao.settings().enabled);
    assert(!ao.settings().flatten_ds_vertex_ao);
    assert(ao.passOrder() == PassOrder::After3DBefore2D);
    assert(!ao.init(1280, 720, 1.0f, ShaderApi::DesktopGL33));

    AoSettings cfg{};
    cfg.enabled = true;
    cfg.ao_strength = 0.8f;
    cfg.ao_distance = 1.5f;
    cfg.flatten_ds_vertex_ao = true;
    ao.setSettings(cfg);

    assert(ao.init(1280, 720, 1.0f, ShaderApi::DesktopGL33));
    assert(ao.fboState().width == 640 && ao.fboState().height == 360);

    // Android rotation + DPI scaling resize.
    assert(ao.prepareFrame(720, 1280, 2.0f, ShaderApi::OpenGLES32));
    assert(ao.fboState().width == 720 && ao.fboState().height == 1280);
    assert(ao.fboState().invalidate_after_sample);

    // Flatten blotchy dark DS vertex AO toward neutral white.
    Vertex v{};
    v.color[0] = 100;
    v.color[1] = 100;
    v.color[2] = 100;
    v.color[3] = 255;
    flatten_vertex_ao_color(v, 0.75f);
    assert(v.color[0] > 200 && v.color[1] > 200 && v.color[2] > 200);
    assert(v.color[3] == 255);
}

static void test_postfx_lifecycle_and_order() {
    EnhancedPostFxPass pfx;
    assert(!pfx.settings().enabled);
    assert(pfx.passOrder() == PassOrder::After3DBefore2D);
    assert(!pfx.init(1280, 720, 1.0f, ShaderApi::DesktopGL33));
    assert(!pfx.shouldInvalidateAfterSample(ShaderApi::DesktopGL33));
    assert(pfx.shouldInvalidateAfterSample(ShaderApi::OpenGLES32));

    PostFxSettings cfg{};
    cfg.enabled = true;
    cfg.bloom_enabled = true;
    cfg.dof_enabled = true;
    cfg.warm_aces_grading = true;
    pfx.setSettings(cfg);

    assert(pfx.init(1920, 1080, 1.0f, ShaderApi::OpenGLES32));
    assert(pfx.bloomPingState().width == 960 && pfx.bloomPingState().height == 540);
    assert(pfx.bloomPongState().width == 960 && pfx.bloomPongState().height == 540);
    assert(pfx.bloomPingState().invalidate_after_sample);

    pfx.onContextLost();
    assert(!pfx.bloomPingState().initialized);
    assert(!pfx.bloomPongState().initialized);
    assert(pfx.prepareFrame(1080, 1920, 1.0f, ShaderApi::OpenGLES32));
    assert(pfx.bloomPingState().width == 540 && pfx.bloomPingState().height == 960);
}

int main() {
    test_shader_audit_compliance();
    test_shadows_and_rim_defaults_and_snapping();
    test_ao_and_vertex_flatten();
    test_postfx_lifecycle_and_order();
    std::printf("test_remaster_phase2: all checks passed\n");
    return 0;
}
