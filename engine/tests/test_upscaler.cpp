#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cmath>
#include <sstream>
#include <string>

#include "upscaler.hpp"

// 1. Policy rule: one check for each "when not to run" condition, plus positive cases.
static void test_should_run_policy() {
    ntr::UpscalerInput base{};
    base.mode = ntr::Upscaler::Fsr;
    base.src_tex_w = 512;   // GPU renderer 2x
    base.src_tex_h = 384;
    base.u0 = 0.0f;
    base.v0 = 0.0f;
    base.u1 = 1.0f;
    base.v1 = 1.0f;
    base.dst_w = 1440.0f;
    base.dst_h = 1080.0f;
    base.software_frame = false;
    base.rounded = false;
    base.offscreen = false;
    base.screen_filter_active = false;

    // Positive: GPU 2x -> 1080p 4:3 runs.
    assert(ntr::should_run_upscaler(base));

    // Off by default: never runs when Off.
    {
        auto in = base;
        in.mode = ntr::Upscaler::Off;
        assert(!ntr::should_run_upscaler(in));
    }
    // Target not larger than source in width (equal or smaller).
    {
        auto in = base;
        in.dst_w = 512.0f;
        assert(!ntr::should_run_upscaler(in));
        in.dst_w = 400.0f;
        assert(!ntr::should_run_upscaler(in));
    }
    // Target not larger than source in height (equal or smaller).
    {
        auto in = base;
        in.dst_h = 384.0f;
        assert(!ntr::should_run_upscaler(in));
        in.dst_h = 300.0f;
        assert(!ntr::should_run_upscaler(in));
    }
    // Software renderer's 256 x 192 frames.
    {
        auto in = base;
        in.src_tex_w = 256;
        in.src_tex_h = 192;
        in.software_frame = true;
        assert(!ntr::should_run_upscaler(in));
        // Even if software_frame flag were false, 256 x 192 does not run.
        in.software_frame = false;
        assert(!ntr::should_run_upscaler(in));
    }
    // Rounded screens (round_.alpha > 0).
    {
        auto in = base;
        in.rounded = true;
        assert(!ntr::should_run_upscaler(in));
    }
    // Offscreen capture (offscreen_).
    {
        auto in = base;
        in.offscreen = true;
        assert(!ntr::should_run_upscaler(in));
    }
    // A Screen filter is chosen.
    {
        auto in = base;
        in.screen_filter_active = true;
        assert(!ntr::should_run_upscaler(in));
    }
    // Cropped middle of a widescreen texture (e.g., 1024x384 with middle 512x384 shown at 1440x1080).
    {
        auto in = base;
        in.src_tex_w = 1024;
        in.src_tex_h = 384;
        in.u0 = 0.25f;
        in.u1 = 0.75f;
        assert(ntr::should_run_upscaler(in));
        // If target is only 512 wide (equal to visible crop), must not run.
        in.dst_w = 512.0f;
        assert(!ntr::should_run_upscaler(in));
    }
}

// 2. EASU and RCAS constants for a given source, cropped sub-rectangle, target, and sharpness.
static void test_constants() {
    // Wide 1024x384 source, middle 512x384 crop (u0=0.25, u1=0.75), target 1440x1080, sharpness 50.
    const auto c = ntr::compute_upscaler_constants(1024, 384, 0.25f, 0.0f, 0.75f, 1.0f, 1440.0f, 1080.0f, 50);
    assert(c.crop_bounds[0] == 256);
    assert(c.crop_bounds[1] == 0);
    assert(c.crop_bounds[2] == 767);
    assert(c.crop_bounds[3] == 383);
    assert(c.dst_w == 1440);
    assert(c.dst_h == 1080);

    const float expected_sx = 512.0f / 1440.0f;
    const float expected_sy = 384.0f / 1080.0f;
    assert(std::fabs(c.easu_con0[0] - expected_sx) < 1e-5f);
    assert(std::fabs(c.easu_con0[1] - expected_sy) < 1e-5f);
    assert(std::fabs(c.easu_con0[2] - (0.5f * expected_sx - 0.5f)) < 1e-5f);
    assert(std::fabs(c.easu_con0[3] - (0.5f * expected_sy - 0.5f)) < 1e-5f);
    // At sharpness 50: stops = 1.0 -> exp2(-1.0) = 0.5.
    assert(std::fabs(c.rcas_sharpness - 0.5f) < 1e-5f);

    // Sharpness 0 -> 0.0 (no sharpening); Sharpness 100 -> 1.0 (max); out of range clamped.
    const auto c0 = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 0);
    assert(c0.rcas_sharpness == 0.0f);
    const auto c100 = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 100);
    assert(std::fabs(c100.rcas_sharpness - 1.0f) < 1e-5f);
    const auto c_hi = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 250);
    assert(std::fabs(c_hi.rcas_sharpness - 1.0f) < 1e-5f);
    const auto c_lo = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, -20);
    assert(c_lo.rcas_sharpness == 0.0f);
}

// 3. Shader text completeness for GL 3.3 and ES 3.00, no textureGather, no bit shifts.
static void test_shaders() {
    for (const bool es : {false, true}) {
        const std::string easu_v = ntr::upscaler_easu_vertex_glsl(es);
        const std::string easu_f = ntr::upscaler_easu_fragment_glsl(es);
        const std::string rcas_v = ntr::upscaler_rcas_vertex_glsl(es);
        const std::string rcas_f = ntr::upscaler_rcas_fragment_glsl(es);

        for (const std::string* s : {&easu_v, &easu_f, &rcas_v, &rcas_f}) {
            assert(!s->empty());
            assert(s->find(es ? "#version 300 es" : "#version 330 core") == 0);
            if (es) {
                assert(s->find("precision highp float;") != std::string::npos);
                assert(s->find("precision highp sampler2DArray;") != std::string::npos);
            }
            assert(s->find("void main()") != std::string::npos);
            assert(s->find("textureGather") == std::string::npos);
            // Adreno 5xx driver rule: no integer shift operators.
            assert(s->find("<<") == std::string::npos && s->find(">>") == std::string::npos);
        }
        assert(easu_f.find("texelFetch") != std::string::npos);
        assert(easu_f.find("uCropBounds") != std::string::npos);
        assert(easu_f.find("uSwap") != std::string::npos);
        assert(rcas_v.find("uShift") != std::string::npos);
        assert(rcas_f.find("uFade") != std::string::npos);
        assert(rcas_f.find("texelFetch") != std::string::npos);
    }
}

// 4. Settings: missing, out of range, saved and read back.
static void test_settings() {
    static_assert(ntr::kUpscalerCount == 2, "Off + FSR");
    assert(ntr::kUpscalerSharpnessDefault == 50);

    // Missing / empty / unknown -> Off; default sharpness -> 50.
    assert(ntr::parse_upscaler("") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("off") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("0") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("gsr") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("99") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("-1") == ntr::Upscaler::Off);

    // Valid FSR forms.
    assert(ntr::parse_upscaler("fsr") == ntr::Upscaler::Fsr);
    assert(ntr::parse_upscaler("FSR") == ntr::Upscaler::Fsr);
    assert(ntr::parse_upscaler("fsr1") == ntr::Upscaler::Fsr);
    assert(ntr::parse_upscaler("1") == ntr::Upscaler::Fsr);

    // Sharpness clamping (out of range).
    assert(ntr::clamp_upscaler_sharpness(-50) == 0);
    assert(ntr::clamp_upscaler_sharpness(0) == 0);
    assert(ntr::clamp_upscaler_sharpness(50) == 50);
    assert(ntr::clamp_upscaler_sharpness(100) == 100);
    assert(ntr::clamp_upscaler_sharpness(999) == 100);

    // Names and help strings (including blocked-by-screen-filter help).
    for (int i = 0; i < ntr::kUpscalerCount; ++i) {
        const auto u = ntr::Upscaler(i);
        assert(std::string(ntr::upscaler_name(u)) != "?");
        assert(!std::string(ntr::upscaler_help(u, false)).empty());
        assert(!std::string(ntr::upscaler_help(u, true)).empty());
        assert(ntr::parse_upscaler(ntr::upscaler_key(u)) == u);
    }
    assert(std::string(ntr::upscaler_help(ntr::Upscaler::Fsr, true)).find("Screen filter") != std::string::npos);

    // Save and read back round-trip (settings.ini format).
    std::ostringstream out;
    out << "upscaler=" << ntr::upscaler_key(ntr::Upscaler::Fsr) << "\n";
    out << "upscaler_sharpness=" << ntr::clamp_upscaler_sharpness(70) << "\n";

    ntr::Upscaler loaded_mode = ntr::Upscaler::Off;
    int loaded_sharpness = ntr::kUpscalerSharpnessDefault;
    std::istringstream in(out.str());
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq);
        const std::string v = line.substr(eq + 1);
        if (k == "upscaler") loaded_mode = ntr::parse_upscaler(v);
        else if (k == "upscaler_sharpness") loaded_sharpness = ntr::clamp_upscaler_sharpness(std::atoi(v.c_str()));
    }
    assert(loaded_mode == ntr::Upscaler::Fsr);
    assert(loaded_sharpness == 70);
}

int main() {
    test_should_run_policy();
    test_constants();
    test_shaders();
    test_settings();
    return 0;
}
