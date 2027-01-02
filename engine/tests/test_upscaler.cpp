#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cmath>
#include <sstream>
#include <string>

#include "upscaler.hpp"

// 1. Policy rule: one check for each "when not to run" condition, plus positive cases for FSR and GSR.
static void test_should_run_policy() {
    for (const ntr::Upscaler mode : {ntr::Upscaler::Fsr, ntr::Upscaler::Gsr}) {
        ntr::UpscalerInput base{};
        base.mode = mode;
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
}

// 2. EASU, RCAS, and GSR constants for a given source, cropped sub-rectangle, target, and sharpness.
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
    // At sharpness 50: RCAS stops = 1.0 -> exp2(-1.0) = 0.5; GSR edgeSharpness = 1.5.
    assert(std::fabs(c.rcas_sharpness - 0.5f) < 1e-5f);
    assert(std::fabs(c.gsr_sharpness - 1.5f) < 1e-5f);

    // Sharpness 0 -> RCAS 0.0, GSR 1.0; Sharpness 50 -> GSR 1.5; Sharpness 100 -> RCAS 1.0, GSR 2.0; clamped.
    const auto c0 = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 0);
    assert(c0.rcas_sharpness == 0.0f);
    assert(std::fabs(c0.gsr_sharpness - 1.0f) < 1e-5f);

    const auto c50 = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 50);
    assert(std::fabs(c50.gsr_sharpness - 1.5f) < 1e-5f);

    const auto c100 = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 100);
    assert(std::fabs(c100.rcas_sharpness - 1.0f) < 1e-5f);
    assert(std::fabs(c100.gsr_sharpness - 2.0f) < 1e-5f);

    const auto c_hi = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, 250);
    assert(std::fabs(c_hi.rcas_sharpness - 1.0f) < 1e-5f);
    assert(std::fabs(c_hi.gsr_sharpness - 2.0f) < 1e-5f);

    const auto c_lo = ntr::compute_upscaler_constants(512, 384, 0.0f, 0.0f, 1.0f, 1.0f, 1024.0f, 768.0f, -20);
    assert(c_lo.rcas_sharpness == 0.0f);
    assert(std::fabs(c_lo.gsr_sharpness - 1.0f) < 1e-5f);
}

// 3. GSR gather order: 12 texel offsets worked out by hand from textureGather's
//    x = (0,1), y = (1,1), z = (1,0), w = (0,0) order, plus crop clamping at all edges and corners.
static void test_gsr_gather_and_crop() {
    const auto offs = ntr::gsr_gather_offsets();
    // Hand-worked offsets relative to base = floor(vUV * cropSize - 0.5):
    //   left.xyzw:   (-1, 1), (0, 1), (0, 0), (-1, 0)
    //   right.xyzw:  ( 1, 1), (2, 1), (2, 0), ( 1, 0)
    //   upDown.xy:   ( 0,-1), (1,-1)
    //   upDown.zw:   ( 1, 2), (0, 2)
    constexpr ntr::UpscalerOffset expected[12] = {
        {-1,  1}, {0,  1}, {0, 0}, {-1, 0},
        { 1,  1}, {2,  1}, {2, 0}, { 1, 0},
        { 0, -1}, {1, -1},
        { 1,  2}, {0,  2},
    };
    for (int i = 0; i < 12; ++i) {
        assert(offs[i].dx == expected[i].dx && offs[i].dy == expected[i].dy);
    }

    // Crop clamping: wide 1024x384 texture with middle 512x384 crop -> [256..767] x [0..383].
    const auto c = ntr::compute_upscaler_constants(1024, 384, 0.25f, 0.0f, 0.75f, 1.0f, 1440.0f, 1080.0f, 50);
    const int crop_w = c.crop_bounds[2] - c.crop_bounds[0] + 1;
    const int crop_h = c.crop_bounds[3] - c.crop_bounds[1] + 1;
    assert(crop_w == 512 && crop_h == 384);

    // Check all 4 corners (including sub-pixel base = -1 at top/left) and all 4 edge midpoints.
    const int probe_xs[] = {-1, 0, crop_w / 2, crop_w - 1};
    const int probe_ys[] = {-1, 0, crop_h / 2, crop_h - 1};
    for (const int bx : probe_xs) {
        for (const int by : probe_ys) {
            for (const auto& o : offs) {
                const auto p = ntr::clamp_to_crop_bounds(bx + o.dx, by + o.dy, c.crop_bounds);
                assert(p.dx >= c.crop_bounds[0] && p.dx <= c.crop_bounds[2]);
                assert(p.dy >= c.crop_bounds[1] && p.dy <= c.crop_bounds[3]);
            }
        }
    }
}

// 4. Shader text completeness for GL 3.3 and ES 3.00, no textureGather, no bit shifts.
static void test_shaders() {
    for (const bool es : {false, true}) {
        const std::string easu_v = ntr::upscaler_easu_vertex_glsl(es);
        const std::string easu_f = ntr::upscaler_easu_fragment_glsl(es);
        const std::string rcas_v = ntr::upscaler_rcas_vertex_glsl(es);
        const std::string rcas_f = ntr::upscaler_rcas_fragment_glsl(es);
        const std::string gsr_v = ntr::upscaler_gsr_vertex_glsl(es);
        const std::string gsr_f = ntr::upscaler_gsr_fragment_glsl(es);

        for (const std::string* s : {&easu_v, &easu_f, &rcas_v, &rcas_f, &gsr_v, &gsr_f}) {
            assert(!s->empty());
            assert(s->find(es ? "#version 300 es" : "#version 330 core") == 0);
            if (es) {
                assert(s->find("precision highp float;") != std::string::npos);
                assert(s->find("precision highp sampler2DArray;") != std::string::npos);
            }
            assert(s->find("void main()") != std::string::npos);
            assert(s->find("textureGather(") == std::string::npos);
            // Adreno 5xx driver rule: no integer shift operators.
            assert(s->find("<<") == std::string::npos && s->find(">>") == std::string::npos);
        }
        assert(easu_f.find("texelFetch") != std::string::npos);
        assert(easu_f.find("uCropBounds") != std::string::npos);
        assert(easu_f.find("uSwap") != std::string::npos);
        assert(rcas_v.find("uShift") != std::string::npos);
        assert(rcas_f.find("uFade") != std::string::npos);
        assert(rcas_f.find("texelFetch") != std::string::npos);

        assert(gsr_v.find("uShift") != std::string::npos);
        assert(gsr_f.find("texelFetch") != std::string::npos);
        assert(gsr_f.find("uCropBounds") != std::string::npos);
        assert(gsr_f.find("uSwap") != std::string::npos);
        assert(gsr_f.find("uFade") != std::string::npos);
        assert(gsr_f.find("uSharpness") != std::string::npos);
        assert(gsr_f.find("highp vec2 pos") != std::string::npos);
        assert(gsr_f.find("mediump vec3 color") != std::string::npos);
    }
}

// 5. Settings: missing, out of range, FSR and GSR words/numbers, saved and read back.
static void test_settings() {
    static_assert(ntr::kUpscalerCount == 3, "Off + FSR + GSR");
    assert(int(ntr::Upscaler::Off) == 0);
    assert(int(ntr::Upscaler::Fsr) == 1);
    assert(int(ntr::Upscaler::Gsr) == 2);
    assert(ntr::kUpscalerSharpnessDefault == 50);

    // Missing / empty / unknown -> Off; default sharpness -> 50.
    assert(ntr::parse_upscaler("") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("off") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("0") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("unknown") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("3") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("99") == ntr::Upscaler::Off);
    assert(ntr::parse_upscaler("-1") == ntr::Upscaler::Off);

    // Valid FSR forms (unchanged from PR 497).
    assert(ntr::parse_upscaler("fsr") == ntr::Upscaler::Fsr);
    assert(ntr::parse_upscaler("FSR") == ntr::Upscaler::Fsr);
    assert(ntr::parse_upscaler("fsr1") == ntr::Upscaler::Fsr);
    assert(ntr::parse_upscaler("1") == ntr::Upscaler::Fsr);

    // Valid GSR forms.
    assert(ntr::parse_upscaler("gsr") == ntr::Upscaler::Gsr);
    assert(ntr::parse_upscaler("GSR") == ntr::Upscaler::Gsr);
    assert(ntr::parse_upscaler("gsr1") == ntr::Upscaler::Gsr);
    assert(ntr::parse_upscaler("sgsr") == ntr::Upscaler::Gsr);
    assert(ntr::parse_upscaler("2") == ntr::Upscaler::Gsr);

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
    assert(std::string(ntr::upscaler_help(ntr::Upscaler::Gsr, false)).find("Snapdragon GSR 1") != std::string::npos);
    assert(std::string(ntr::upscaler_help(ntr::Upscaler::Fsr, true)).find("Screen filter") != std::string::npos);
    assert(std::string(ntr::upscaler_help(ntr::Upscaler::Gsr, true)).find("FSR") == std::string::npos);

    // Save and read back round-trip (settings.ini format) for both FSR and GSR.
    for (const ntr::Upscaler want : {ntr::Upscaler::Fsr, ntr::Upscaler::Gsr}) {
        std::ostringstream out;
        out << "upscaler=" << ntr::upscaler_key(want) << "\n";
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
        assert(loaded_mode == want);
        assert(loaded_sharpness == 70);
    }
}

int main() {
    test_should_run_policy();
    test_constants();
    test_gsr_gather_and_crop();
    test_shaders();
    test_settings();
    return 0;
}
