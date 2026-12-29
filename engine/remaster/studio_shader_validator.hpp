#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace remaster {

// Security & sandbox limits matching PT-SHADER-STUDIO-DESIGN-2026-12-28.
inline constexpr std::size_t kMaxStudioFileBytes = 16 * 1024;  // 16 KiB per source file
inline constexpr std::size_t kMaxStudioPackBytes = 64 * 1024;  // 64 KiB total per look
inline constexpr int         kMaxStudioBraces    = 16;
inline constexpr int         kMaxStudioParens    = 64;
inline constexpr int         kMaxStudioLoops     = 1;          // Shared across common.glsl + post.frag
inline constexpr int         kMinStudioLoopBound = 1;
inline constexpr int         kMaxStudioLoopBound = 8;

enum class StudioDialect {
    Gl33Core,   // Desktop OpenGL 3.3 Core (#version 330 core)
    Gles300Es,  // Android GLES 3.2 & WebGL 2 (#version 300 es + precision highp float)
};

struct StudioValidationResult {
    bool ok = false;
    std::string error;               // Formatted "file:line: message" on failure
    std::string rewritten_common;    // Loop-rewritten common.glsl
    std::string rewritten_post;      // Loop-rewritten post.frag
    int total_loops_found = 0;
};

// Validates and rewrites untrusted user GLSL (`common.glsl` optional, `post.frag` required).
// Enforces:
//   - 16 KiB per file, 64 KiB combined
//   - Character allowlist (no '#' preprocessor directives, no NUL/control chars)
//   - Banned identifiers (layout, uniform, attribute, varying, in, out, inout, discard,
//     main, while, do, struct, sampler, texture, texelFetch, etc.)
//   - Banned identifier prefixes (gl_, image, atomic, sampler, subpass, _pt_, u_pt_, v_pt_)
//   - Nesting caps (max 16 braces, max 64 parens)
//   - At most ONE `for` loop across both files combined, strictly matching:
//       for (int <id> = 0; <id> < <N>; ++<id>) {
//     with literal integer bound 1 <= N <= 8, rewritten onto a host-owned counter `_pt_loop_i`
//     with `int <id> = _pt_loop_i;` inside the loop body so user code cannot extend the bound.
//   - Verifies `post.frag` declares `ptShade`.
StudioValidationResult validate_studio_shader_sources(std::string_view common_glsl,
                                                      std::string_view post_frag);

// Assembles the final compilable fragment shader for Desktop GL 3.3 Core or GLES 3.00 ES / WebGL 2.
// Injects host uniforms (`pixel`, `time`, `dayTime`, `u_pt_intensity`), helpers (`ptSample`,
// `ptDepth`), `#line` markers (file 1 = common.glsl, file 2 = post.frag), and a host `main()`
// with NaN/Inf guard, [0,1] clamp, and intensity mix preserving alpha.
std::string assemble_studio_fragment_shader(const StudioValidationResult& validated,
                                            StudioDialect dialect);

// Returns the stock fullscreen-triangle vertex shader for the studio pass.
const char* studio_vertex_shader_source(StudioDialect dialect) noexcept;

// Maps GLSL driver compiler error log lines referencing `#line` file IDs (1 = common.glsl,
// 2 = post.frag) back to readable `common.glsl:<line>: ...` or `post.frag:<line>: ...` text.
std::string format_studio_driver_log(std::string_view raw_log);

}  // namespace remaster
