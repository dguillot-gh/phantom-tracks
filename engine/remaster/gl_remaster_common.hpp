// Cross-platform GL 3.3 / GLES 3.2 shader & FBO foundation for Phase 2 remaster passes.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <string>

namespace ntr::remaster {

enum class ShaderApi : uint8_t {
    DesktopGL33 = 0,  // Windows / Linux (Mesa, NVIDIA, AMD, Intel)
    OpenGLES32  = 1,  // Android (Adreno, Mali)
};

// All Phase 2 passes MUST execute strictly after the 3D scene and before 2D DS compositing
// so 2D DS layers, HUD, and dialogue text never pass through Shadows, AO, DoF, or Bloom.
enum class PassOrder : uint8_t {
    After3DBefore2D = 0,
};

inline constexpr const char* kDesktopGL33Header =
    "#version 330 core\n";

inline constexpr const char* kOpenGLES32Header =
    "#version 320 es\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "precision highp sampler2D;\n";  // (ES default is lowp: too coarse for the depth textures)

inline constexpr ShaderApi default_shader_api() noexcept {
#ifdef __ANDROID__
    return ShaderApi::OpenGLES32;
#else
    return ShaderApi::DesktopGL33;
#endif
}

// Prepends the platform-appropriate GLSL header to a single shared shader body.
std::string build_shader_source(ShaderApi api, const char* body);

struct ShaderAuditResult {
    bool ok = true;
    std::string reason;
};

// Strict static compliance audit for Desktop GL 3.3 and Android GLES 3.2:
//   - Rejects integer bit-shifts (<<, >>) which break older Adreno/Mali drivers
//   - Rejects desktop-only #extension directives
//   - Checks balanced braces
ShaderAuditResult audit_glsl_source(const std::string& glsl);

// Sampleable 3D depth attachment specification (shared across Windows, Linux, Android).
struct DepthAttachmentSpec {
    const char* internal_format = "GL_DEPTH_COMPONENT24";
    const char* fallback_format = "GL_DEPTH24_STENCIL8";
    const char* filter = "GL_NEAREST";
    const char* compare_mode = "GL_NONE";
    bool requires_msaa_resolve = true;
};

// Backend-agnostic FBO lifecycle state tracking lazy allocation, window resize, DPI scaling,
// Android rotation, and EGL context loss/recreation.
struct LazyFboState {
    bool initialized = false;
    bool needs_realloc = false;
    bool invalidate_after_sample = false;  // True on GLES 3.2 (glInvalidateFramebuffer)
    int width = 0;
    int height = 0;
    float dpi_scale = 1.0f;
    uint32_t context_generation = 0;
    PassOrder order = PassOrder::After3DBefore2D;

    void markContextLost() noexcept {
        initialized = false;
        needs_realloc = true;
        ++context_generation;
    }

    // Returns true if allocation/resize is required for the given viewport/DPI/API.
    bool syncViewport(int logical_w, int logical_h, float new_dpi_scale, ShaderApi api) noexcept {
        invalidate_after_sample = (api == ShaderApi::OpenGLES32);
        const float safe_dpi = (new_dpi_scale > 0.25f) ? new_dpi_scale : 1.0f;
        const int target_w = (logical_w > 0) ? static_cast<int>(logical_w * safe_dpi + 0.5f) : 0;
        const int target_h = (logical_h > 0) ? static_cast<int>(logical_h * safe_dpi + 0.5f) : 0;
        if (!initialized || width != target_w || height != target_h || dpi_scale != safe_dpi) {
            width = target_w;
            height = target_h;
            dpi_scale = safe_dpi;
            needs_realloc = (target_w > 0 && target_h > 0);
            if (!needs_realloc) initialized = false;  // (a minimised window: nothing to draw into)
            return needs_realloc;
        }
        return false;
    }

    void markAllocated() noexcept {
        initialized = (width > 0 && height > 0);
        needs_realloc = false;
    }
};

// Cached uniform locations resolved once at init() (never queried per frame).
struct CachedUniformLocations {
    bool valid = false;
    int tex_color = -1;
    int tex_depth = -1;
    int tex_aux = -1;
    int resolution = -1;
    int texel_size = -1;
    int light_vp = -1;
    int sun_dir = -1;
    int param0 = -1;
    int param1 = -1;
    int param2 = -1;

    void reset() noexcept { *this = CachedUniformLocations{}; }
};

}  // namespace ntr::remaster
