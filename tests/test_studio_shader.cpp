#include "gl_studio_shader.hpp"
#include "look_files.hpp"
#include "studio_look_packs.hpp"
#include "studio_shader_validator.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace remaster;
namespace fs = std::filesystem;

static void write_file(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(s.data(), static_cast<std::streamsize>(s.size()));
}

static void test_validator_allows_valid_six_tap_glow() {
    const std::string common = R"(
float ptLuma(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}
)";
    const std::string post = R"(
vec3 ptShade(vec3 rgb, vec2 uv) {
    vec3 acc = vec3(0.0);
    for (int i = 0; i < 6; ++i) {
        vec2 off = vec2(float(i), 0.0) * pixel;
        acc += ptSample(uv + off);
    }
    return mix(rgb, acc / 6.0, 0.25);
}
)";
    auto res = validate_studio_shader_sources(common, post);
    assert(res.ok);
    assert(res.total_loops_found == 1);
    // Confirm loop was rewritten onto host-owned counter
    assert(res.rewritten_post.find("_pt_loop_i") != std::string::npos);

    const std::string gl33 = assemble_studio_fragment_shader(res, StudioDialect::Gl33Core);
    const std::string es30 = assemble_studio_fragment_shader(res, StudioDialect::Gles300Es);
    assert(gl33.rfind("#version 330 core\n", 0) == 0);
    assert(es30.rfind("#version 300 es\nprecision highp float;\n", 0) == 0);
    assert(gl33.find("u_pt_day_time") != std::string::npos);
    assert(es30.find("any(isnan(_pt_res))") != std::string::npos);
    assert(es30.find("#line 1 1") != std::string::npos);
    assert(es30.find("#line 1 2") != std::string::npos);
}

static void test_validator_blocks_unsafe_constructs() {
    // 1. Preprocessor '#' banned
    assert(!validate_studio_shader_sources("", "#define X 1\nvec3 ptShade(vec3 rgb, vec2 uv){return rgb;}").ok);

    // 2. Banned identifiers (uniform, texture, while, discard, main, gl_FragCoord)
    assert(!validate_studio_shader_sources("", "uniform float x;\nvec3 ptShade(vec3 rgb, vec2 uv){return rgb;}").ok);
    assert(!validate_studio_shader_sources("", "vec3 ptShade(vec3 rgb, vec2 uv){return texture(u, uv).rgb;}").ok);
    assert(!validate_studio_shader_sources("", "vec3 ptShade(vec3 rgb, vec2 uv){while(true){} return rgb;}").ok);
    assert(!validate_studio_shader_sources("", "vec3 ptShade(vec3 rgb, vec2 uv){discard; return rgb;}").ok);
    assert(!validate_studio_shader_sources("", "void main(){}\nvec3 ptShade(vec3 rgb, vec2 uv){return rgb;}").ok);
    assert(!validate_studio_shader_sources("", "vec3 ptShade(vec3 rgb, vec2 uv){return vec3(gl_FragCoord.x);}").ok);

    // 3. Loop bound out of [1..8]
    assert(!validate_studio_shader_sources("",
        "vec3 ptShade(vec3 rgb, vec2 uv){ for (int i = 0; i < 9; ++i) { rgb *= 1.0; } return rgb; }").ok);
    assert(!validate_studio_shader_sources("",
        "vec3 ptShade(vec3 rgb, vec2 uv){ for (int i = 0; i < 0; ++i) { rgb *= 1.0; } return rgb; }").ok);

    // 4. Shared loop budget across common.glsl + post.frag (max 1 total)
    assert(!validate_studio_shader_sources(
        "vec3 f(vec3 c){ for (int i = 0; i < 2; ++i) { c *= 1.0; } return c; }",
        "vec3 ptShade(vec3 rgb, vec2 uv){ for (int j = 0; j < 2; ++j) { rgb *= 1.0; } return f(rgb); }").ok);

    // 5. Missing ptShade entry point
    assert(!validate_studio_shader_sources("", "vec3 helper(vec3 c){ return c; }").ok);

    // 6. Oversized file (> 16 KiB)
    std::string huge = "vec3 ptShade(vec3 rgb, vec2 uv){ return rgb; } //" + std::string(kMaxStudioFileBytes + 32, 'a');
    assert(!validate_studio_shader_sources("", huge).ok);

    // 7. Excessive brace nesting (> 16)
    std::string deep = "vec3 ptShade(vec3 rgb, vec2 uv)";
    for (int i = 0; i < 18; ++i) deep += "{";
    deep += "return rgb;";
    for (int i = 0; i < 18; ++i) deep += "}";
    assert(!validate_studio_shader_sources("", deep).ok);
}

static void test_driver_log_remapping() {
    const std::string raw = "ERROR: 1:4: undeclared identifier 'foo'\nERROR: 2:9: syntax error\n";
    const std::string mapped = format_studio_driver_log(raw);
    assert(mapped.find("common.glsl:4:") != std::string::npos);
    assert(mapped.find("post.frag:9:") != std::string::npos);
}

static void test_pack_loader_and_coexistence_with_flat_looks() {
    const fs::path tmp = fs::temp_directory_path() / "pt_test_studio_coexist";
    std::error_code ec;
    fs::remove_all(tmp, ec);

    // Valid IDs vs invalid IDs
    assert(is_valid_studio_look_id("six-tap-glow"));
    assert(is_valid_studio_look_id("a"));
    assert(!is_valid_studio_look_id("-bad"));
    assert(!is_valid_studio_look_id("BadUpper"));
    assert(!is_valid_studio_look_id("bad_under"));
    assert(!is_valid_studio_look_id(""));

    // Deeply nested JSON (> 5) rejected
    std::string err;
    assert(!parse_studio_look_json(
        R"({"name":"Deep","api_version":1,"extra":{"a":{"b":{"c":{"d":{"e":1}}}}}})",
        "deep-json", &err).has_value());

    // Place BOTH a Part A flat .look file AND a Part C Studio folder pack in the SAME looks/ dir!
    auto saved_flat = save_look_file(tmp, "Warm Flat", builtin_look_params(BuiltinLook::Warm));
    assert(saved_flat.has_value());

    write_file(tmp / "six-tap-glow" / "look.json",
               R"({"name":"Six-Tap Glow","author":"PT","version":"1.0","api_version":1,"default_intensity":0.8,"needs_depth":false})");
    write_file(tmp / "six-tap-glow" / "post.frag",
               "vec3 ptShade(vec3 rgb, vec2 uv) { return rgb; }\n");

    // Also drop a broken pack to verify 1-line warning without stopping scan
    write_file(tmp / "broken-pack" / "look.json", R"({"name":"Broken","api_version":99})");

    std::vector<std::string> studio_warns;
    auto studio_packs = scan_studio_looks_directory(tmp, [&](std::string_view m) {
        studio_warns.emplace_back(m);
    });
    auto flat_looks = scan_looks_directory(tmp);

    assert(flat_looks.size() == 1);
    assert(flat_looks[0].display_name == "Warm Flat");
    assert(studio_packs.size() == 1);
    assert(studio_packs[0].meta.id == "six-tap-glow");
    assert(studio_warns.size() == 1);

    // Zero-GL-call bypass when inactive
    GlStudioShader pass;
    pass.reset_counters();
    assert(!pass.apply(1, 0, 256, 192, 1.0f, 0.5f, 1.0f));
    assert(pass.draw_count() == 0);
    assert(pass.was_skipped_last_frame());

    fs::remove_all(tmp, ec);
}

int main() {
    test_validator_allows_valid_six_tap_glow();
    test_validator_blocks_unsafe_constructs();
    test_driver_log_remapping();
    test_pack_loader_and_coexistence_with_flat_looks();
    std::printf("[PASS] test_studio_shader\n");
    return 0;
}
