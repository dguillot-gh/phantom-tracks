// Verifies that all 7 production Apple Metal MSL shader libraries compile cleanly on the system GPU
// and expose every expected vertex/fragment entry point.
#import <Metal/Metal.h>

#include <cstdio>
#include <string>
#include <vector>

#include "Metal2DShaders.h"
#include "Metal3DShaders.h"
#include "MetalContext.h"
#include "MetalFinalShaders.h"
#include "mtl_cinema_shaders.hpp"
#include "mtl_layer_jobs_shaders.hpp"
#include "mtl_lighting_shaders.hpp"
#include "mtl_shaders.hpp"

struct ShaderSpec {
    const char* label;
    const char* source;
    std::vector<const char*> entries;
};

int main() {
    std::string err;
    if (!ntr::mtl::init(err)) {
        std::printf("SKIP: Metal device unavailable (%s)\n", err.c_str());
        return 0;
    }

    const ShaderSpec specs[] = {
        {"present", ntr::mtl_shaders::kPresentMsl, {
            "present_vs", "present_fs", "filter_vs", "filter_fs",
            "easu_vs", "easu_fs", "rcas_vs", "rcas_fs", "gsr_vs", "gsr_fs",
        }},
        {"melonDS_2D", melonDS::mtl2d::k2DShadersMSL, {
            "layer_pre_vs", "layer_pre_fs", "sprite_pre_vs", "sprite_pre_fs",
            "sprite_vs", "sprite_fs", "compositor_vs", "compositor_fs",
        }},
        {"melonDS_3D", melonDS::mtl3d::k3DShadersMSL, {
            "fullscreen_vs", "clear_bitmap_fs", "render_vs",
            "render_fs_z", "render_fs_w", "dof_alpha_fs_z", "dof_alpha_fs_w",
            "final_edge_fs", "final_fog_fs",
        }},
        {"melonDS_Final", melonDS::mtlfinal::kFinalShadersMSL, {
            "final_pass_vs", "final_pass_fs", "capture_vs", "capture_fs",
            "capture_down_vs", "capture_down_fs",
        }},
        {"lighting", ntr::mtl_shaders::kLightingMSL, {
            "shadow_vs", "shadow_fs", "glow_vs", "glow_fs", "full_vs",
            "ao_fs", "ao_blur_fs", "bloom_extract_fs", "bloom_down_fs",
            "bloom_up_fs", "bloom_add_fs", "light_fs",
        }},
        {"cinema", ntr::mtl_shaders::kCinemaMSL, {
            "cinema_vs", "focus_fs", "tile_fs", "main_fs",
        }},
        {"layer_jobs", ntr::mtl_shaders::kDownscaleMSL, {
            "down_vs", "down_fs",
        }},
    };

    int failures = 0;
    for (const ShaderSpec& spec : specs) {
        err.clear();
        id<MTLLibrary> lib = ntr::mtl::compile_library(spec.source, spec.label, err);
        if (!lib) {
            std::fprintf(stderr, "FAIL: %s: %s\n", spec.label, err.c_str());
            failures++;
            continue;
        }
        for (const char* name : spec.entries) {
            id<MTLFunction> fn = [lib newFunctionWithName:[NSString stringWithUTF8String:name]];
            if (!fn) {
                std::fprintf(stderr, "FAIL: %s missing entry point '%s'\n", spec.label, name);
                failures++;
            }
        }
        std::printf("OK: %s (%zu entry points)\n", spec.label, spec.entries.size());
    }

    ntr::mtl::shutdown();
    return failures == 0 ? 0 : 1;
}
