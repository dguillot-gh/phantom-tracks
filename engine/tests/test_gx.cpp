// Unit tests for frame interpolation's GX stream matching and blending (runtime/src/gx_match.cpp), on synthetic
// command streams.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include "gx_match.hpp"

using ntr::gx::Entry;

static int failures = 0;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                   \
        }                                                                 \
    } while (0)

namespace {

struct Object {
    uint32_t attr;  // polygon attributes: tells objects apart
    int32_t x;      // translation
};

// A scene as the game sends it: the camera (a 4x3 load in position mode with identity rotation), then each object
// drawn after restoring the camera matrix, moved by a translate.
std::vector<Entry> scene(int32_t camera_x, const std::vector<Object>& objects) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x13, 0);  // store the camera
    for (const Object& o : objects) {
        add(0x14, 0);  // restore the camera
        add(0x1C, uint32_t(o.x)), add(0x1C, 0), add(0x1C, 0);
        add(0x29, o.attr);
        add(0x40, 0);
        add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0);
    }
    add(0x50, 0);
    return s;
}

// The parameter of the n-th command with opcode `op` (its first parameter + k).
uint32_t param(const std::vector<Entry>& s, uint8_t op, int n, int k = 0) {
    for (size_t i = 0; i < s.size(); i += ntr::gx::entry_count(s[i].op))
        if (s[i].op == op && n-- == 0) return s[i + k].param;
    return 0xDEADBEEF;
}

void test_param_counts() {
    CHECK(ntr::gx::param_count(0x16) == 16);
    CHECK(ntr::gx::param_count(0x17) == 12);
    CHECK(ntr::gx::param_count(0x1C) == 3);
    CHECK(ntr::gx::entry_count(0x15) == 1);  // no parameters, but one FIFO entry
    CHECK(ntr::gx::entry_count(0x34) == 32);
}

void test_same_opcodes_blend() {
    const auto a = scene(0, {{1, 0x1000}});
    const auto b = scene(0x2000, {{1, 0x2000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 2);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);  // camera halfway
    CHECK(param(out, 0x1C, 0) == 0x1800);     // object halfway
    CHECK(param(out, 0x17, 0, 0) == 0x1000);  // unchanged parameters stay
}

void test_blend_fraction() {
    const auto a = scene(0, {{1, 0}});
    const auto b = scene(0x3000, {{1, -0xC00}});
    auto out = b;
    ntr::gx::blend(a, b, out, 2, 3);  // two thirds of the way from a to b
    CHECK(param(out, 0x17, 0, 9) == 0x2000);
    CHECK(int32_t(param(out, 0x1C, 0)) == -0x800);
}

void test_camera_cut() {
    const auto a = scene(0, {{1, 0x1000}});
    const auto b = scene(0x100000, {{1, 0x3000}});  // the camera moved 256 units: a cut
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.cut);
    CHECK(r.blended == 0);
    CHECK(param(out, 0x1C, 0) == 0x3000);  // nothing blended
}

void test_teleport() {
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0x2000, {{1, 0x41000}, {2, 0x2000}});  // object 1 jumped 64 units
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x1C, 0) == 0x41000);  // snaps
    CHECK(param(out, 0x1C, 1) == 0x1800);   // the others still blend
    CHECK(param(out, 0x17, 0, 9) == 0x1000);
}

void test_chunk_alignment() {
    // An object appears between two others: the opcode sequences differ, the common objects still line up.
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0, {{1, 0x2000}, {3, 0x5000}, {2, 0x1800}});
    CHECK(!ntr::gx::same_opcodes(a, b));
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 2);
    CHECK(param(out, 0x1C, 0) == 0x1800);  // object 1
    CHECK(param(out, 0x1C, 1) == 0x5000);  // the new object as it is
    CHECK(param(out, 0x1C, 2) == 0x1400);  // object 2
}

void test_chunk_alignment_sprites() {
    // Sprites as the game draws them: each wrapped in matrix mode switches, so nothing but a mode switch separates one
    // from the next. A sprite appears before the second one, whose polygon ID and alpha change as it fades: the
    // second still lines up.
    const auto sprites = [](const std::vector<std::pair<uint32_t, int32_t>>& objects) {
        std::vector<Entry> s;
        const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
        for (const auto& [attr, x] : objects) {
            add(0x10, 2);
            const uint32_t m[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(x), 0, 0};
            for (uint32_t p : m) add(0x17, p);
            add(0x29, attr);
            add(0x40, 0);
            add(0x23, 0x00100010), add(0x23, 0x10);
            add(0x41, 0);
            add(0x10, 0);
            add(0x15, 0);
        }
        add(0x50, 0);
        return s;
    };
    const auto a = sprites({{0x011F0001, 0x1000}, {0x021F0002, 0x1000}});
    const auto b = sprites({{0x011F0001, 0x3000}, {0x021F0003, 0x5000}, {0x030F0002, 0x7000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x17, 0, 9) == 0x2000);  // sprite 1
    CHECK(param(out, 0x17, 1, 9) == 0x5000);  // the new sprite as it is
    CHECK(param(out, 0x17, 2, 9) == 0x4000);  // sprite 2, fading
}

// A scene with one object turned by `yaw` degrees about y and scaled by `scale`, drawn through a 4x3 multiply. With
// `camera_yaw`, the camera load is turned instead.
std::vector<Entry> turning_scene(double yaw, double scale = 1, double camera_yaw = 0) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096))); };
    const auto rot_y = [&](uint8_t op, double deg, double k) {
        const double r = deg * 3.14159265358979323846 / 180, c = std::cos(r) * k, n = std::sin(r) * k;
        const double m[12] = {c, 0, -n, 0, k, 0, n, 0, c, 0, 0, 0};
        for (double v : m) add(op, fx(v));
    };
    add(0x10, 2);
    rot_y(0x17, camera_yaw, 1);
    add(0x13, 0);
    add(0x14, 0);
    rot_y(0x19, yaw, scale);
    add(0x29, 1);
    add(0x40, 0);
    add(0x23, 0x00100010), add(0x23, 0x10);
    add(0x41, 0);
    add(0x50, 0);
    return s;
}

// The 3x3 part of the n-th command with opcode `op`, as doubles.
std::array<double, 9> linear(const std::vector<Entry>& s, uint8_t op, int n = 0) {
    std::array<double, 9> m{};
    for (int k = 0; k < 9; k++) m[k] = int32_t(param(s, op, n, k)) / 4096.0;
    return m;
}

double row_length(const std::array<double, 9>& m, int r) {
    return std::sqrt(m[r * 3] * m[r * 3] + m[r * 3 + 1] * m[r * 3 + 1] + m[r * 3 + 2] * m[r * 3 + 2]);
}

double yaw_of(const std::array<double, 9>& m) { return std::atan2(-m[2], m[0]) * 180 / 3.14159265358979323846; }

bool near(double a, double b, double eps = 0.01) { return std::abs(a - b) < eps; }

void test_rotation_slerp() {
    // A 90-degree turn at the midpoint is a 45-degree turn of the same size (element-wise it would shrink to 0.71).
    const auto a = turning_scene(0), b = turning_scene(90);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended > 0);
    const auto m = linear(out, 0x19);
    CHECK(near(yaw_of(m), 45, 0.1));
    for (int row = 0; row < 3; row++) CHECK(near(row_length(m, row), 1));
}

void test_rotation_with_scale() {
    // A scaled object turning 60 degrees, a third of the way: 20 degrees, still twice the size.
    const auto a = turning_scene(0, 2), b = turning_scene(60, 2);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 3);
    const auto m = linear(out, 0x19);
    CHECK(near(yaw_of(m), 20, 0.1));
    CHECK(near(row_length(m, 0), 2));
    CHECK(near(row_length(m, 1), 2));
}

void test_rotation_snap() {
    // 150 degrees in one step is a snap, not a turn: the new matrix stays.
    const auto a = turning_scene(0), b = turning_scene(150);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(linear(out, 0x19) == linear(b, 0x19));
}

void test_degenerate_falls_back() {
    // An object growing from nothing cannot be decomposed: it is blended element-wise.
    const auto a = turning_scene(0, 0), b = turning_scene(0, 0.25);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(near(linear(out, 0x19)[0], 0.125, 0.001));
}

void test_camera_stays_element_wise() {
    // The camera is blended element-wise: cos 20 = 0.94 halfway towards 1 is 0.97, not cos 10 = 0.985.
    const auto a = turning_scene(0, 1, 0), b = turning_scene(0, 1, 20);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(near(linear(out, 0x17)[0], (1 + std::cos(20 * 3.14159265358979323846 / 180)) / 2, 0.001));
}

void test_identical_scenes() {
    const auto a = scene(0x1000, {{1, 0x1000}});
    auto out = a;
    const auto r = ntr::gx::blend(a, a, out, 1, 2);
    CHECK(r.blended == 0);  // nothing to interpolate
    CHECK(!r.cut);
}

// A scene with a projection first: a 4x4 load in projection mode, [0][0] = x, [1][1] = y (perspective).
std::vector<Entry> projected(int32_t x, int32_t y, int32_t camera_x, int32_t object_x) {
    std::vector<Entry> s;
    s.push_back({0x10, 0});
    const uint32_t proj[16] = {uint32_t(x), 0, 0, 0, 0, uint32_t(y), 0, 0, 0, 0, uint32_t(-0x1000), uint32_t(-0x1000),
                               0, 0, uint32_t(-0x200), 0};
    for (uint32_t p : proj) s.push_back({0x16, p});
    const auto rest = scene(camera_x, {{1, object_x}});
    s.insert(s.end(), rest.begin(), rest.end());
    return s;
}

void test_projection_aspect_cut() {
    // Widescreen switched on between the scenes: [0][0] narrower by 3/4, the camera and object barely moved.
    const auto a = projected(0x1800, 0x2000, 0, 0x1000);
    const auto b = projected(0x1200, 0x2000, 0x100, 0x1100);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.cut);
    CHECK(param(out, 0x1C, 0) == 0x1100);  // shown as it is
}

void test_projection_fov_cut() {
    const auto a = projected(0x1800, 0x2000, 0, 0x1000);
    const auto b = projected(0x2400, 0x3000, 0, 0x1000);  // same aspect, field of view much narrower: another camera
    auto out = b;
    CHECK(ntr::gx::blend(a, b, out, 1, 2).cut);
}

void test_projection_zoom_blended() {
    const auto a = projected(0x1800, 0x2000, 0, 0x1000);
    const auto b = projected(0x1830, 0x2040, 0, 0x1000);  // a slow zoom, same aspect
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x16, 0, 0) == 0x1818);
    CHECK(param(out, 0x16, 0, 5) == 0x2020);
}

void test_repeated_chunks_frustum_shift() {
    // Identical objects (grass tufts, same attr/key) sliding across the frustum: tuft 0 leaves and tuft 4 enters.
    // Tufts 1-3 must align to themselves rather than shifting one slot left (0->1, 1->2, ...).
    const auto a = scene(0, {{10, 0x0000}, {10, 0x2000}, {10, 0x4000}, {10, 0x6000}});
    const auto b = scene(0, {{10, 0x2100}, {10, 0x4100}, {10, 0x6100}, {10, 0x8100}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x1C, 0) == 0x2080);  // tuft 1 -> tuft 1 (not 0 -> 1!)
    CHECK(param(out, 0x1C, 1) == 0x4080);  // tuft 2 -> tuft 2
    CHECK(param(out, 0x1C, 2) == 0x6080);  // tuft 3 -> tuft 3
    CHECK(param(out, 0x1C, 3) == 0x8100);  // newly entered tuft 4 left as in b
}

void test_repeated_view_model_first_culled() {
    // Pre-multiplied 4x3 objects (same key): when the first disappears, the remaining one aligns to itself, not the
    // missing first chunk.
    const auto view_objects = [](const std::vector<int32_t>& xs) {
        std::vector<Entry> s;
        const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
        for (int32_t x : xs) {
            add(0x10, 2);
            const uint32_t m[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(x), 0, 0};
            for (uint32_t p : m) add(0x17, p);
            add(0x29, 0x011F0007);
            add(0x40, 0);
            add(0x23, 0x00100010), add(0x23, 0x10);
            add(0x41, 0);
            add(0x10, 0);
            add(0x15, 0);
        }
        add(0x50, 0);
        return s;
    };
    const auto a = view_objects({0x0000, 0x2000});
    const auto b = view_objects({0x2100});
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x17, 0, 9) == 0x2080);
}

void test_camera_preserved_when_first_object_culled() {
    // Culling the first object right after 0x13 (MTX_STORE) must not prevent the camera from blending.
    const auto a = scene(0x0000, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0x2000, {{2, 0x2000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);  // camera still blended
    CHECK(param(out, 0x1C, 0) == 0x1800);     // object 2 still blended
}


// A textured quad: the camera, the texture (TEXIMAGE_PARAM `teximage`), and one vertex list whose texture coordinates
// are a 16x16-texel square starting at (s, t) (12.4 fixed point: 16 = one texel).
std::vector<Entry> textured(uint32_t teximage, int32_t s, int32_t t) {
    std::vector<Entry> e;
    const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, 0, 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x29, 0x001F00C0);
    add(0x2A, teximage);
    add(0x40, 1);
    const int32_t corners[4][2] = {{0, 0}, {256, 0}, {256, 256}, {0, 256}};
    for (const auto& c : corners) {
        add(0x22, (uint32_t(uint16_t(int16_t(t + c[1]))) << 16) | uint16_t(int16_t(s + c[0])));
        add(0x23, 0x00100010), add(0x23, 0x10);
    }
    add(0x41, 0);
    add(0x50, 0);
    return e;
}
int32_t tex_s(const std::vector<Entry>& e, int n) { return int16_t(param(e, 0x22, n) & 0xFFFF); }
int32_t tex_t(const std::vector<Entry>& e, int n) { return int16_t(param(e, 0x22, n) >> 16); }

// TEXIMAGE_PARAM sizes: 64x64 texels (8 << 3), repeating in s and t (bits 16, 17) or not.
constexpr uint32_t kTex64 = (3u << 20) | (3u << 23);
constexpr uint32_t kTex64Repeat = kTex64 | (1u << 16) | (1u << 17);

// Scrolling water: the texture coordinates slid 4 texels in s and 2 in t (less than half the quad's 16): blended.
void test_texcoord_slide() {
    const auto a = textured(kTex64Repeat, 0, 0);
    const auto b = textured(kTex64Repeat, 64, -32);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 4);
    for (int v = 0; v < 4; v++) {
        CHECK(tex_s(out, v) == tex_s(b, v) - 32);
        CHECK(tex_t(out, v) == tex_t(b, v) + 16);
    }
    auto quarter = b;
    ntr::gx::blend(a, b, quarter, 1, 4);
    CHECK(tex_s(quarter, 0) == 16);  // a quarter of the way from 0 to 64
}

// An animation swapping pictures in one sheet: the coordinates jumped 32 texels, more than half the quad's span, so
// they are not blended (slid across the sheet, other pictures would show in between).
void test_texcoord_jump() {
    const auto a = textured(kTex64, 0, 0);
    const auto b = textured(kTex64, 512, 0);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.blended == 0);
    for (int v = 0; v < 4; v++) CHECK(param(out, 0x22, v) == param(b, 0x22, v));
}

// A repeating texture scrolled past its edge: from s = 62 texels to 0.5 texel (the same as 64.5), 2.5 texels on the
// short way round, not 61.5 back.
void test_texcoord_wraps_short_way() {
    const auto a = textured(kTex64Repeat, 62 * 16, 0);
    const auto b = textured(kTex64Repeat, 8, 0);
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.blended == 4);
    CHECK(tex_s(out, 0) == 8 - 20);  // half of 40 (2.5 texels) back from the new place
    CHECK(tex_s(out, 1) == 8 + 256 - 20);
    // Not repeating: the same values are a jump of 61.5 texels, left as they are.
    const auto c = textured(kTex64, 62 * 16, 0), d = textured(kTex64, 8, 0);
    auto out2 = d;
    CHECK(ntr::gx::blend(c, d, out2, 1, 2).blended == 0);
    CHECK(tex_s(out2, 0) == 8);
}

// ---- Halfway switching: what is in one scene only ----

int count_op(const std::vector<Entry>& e, uint8_t op) {
    int n = 0;
    for (size_t i = 0; i < e.size(); i += ntr::gx::entry_count(e[i].op)) n += e[i].op == op;
    return n;
}
// The polygon attributes in effect at each BEGIN_VTXS (the objects drawn, by their attr).
std::vector<uint32_t> drawn(const std::vector<Entry>& e) {
    std::vector<uint32_t> out;
    uint32_t attr = 0;
    for (size_t i = 0; i < e.size(); i += ntr::gx::entry_count(e[i].op)) {
        if (e[i].op == 0x29) attr = e[i].param;
        if (e[i].op == 0x40) out.push_back(attr);
    }
    return out;
}

// Something appears: before half way its vertices are left out (its matrix commands stay); from half way it is drawn.
void test_halfway_appearing() {
    const auto a = scene(0, {{1, 0x1000}});
    const auto b = scene(0x2000, {{1, 0x2000}, {2, 0x5000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(!r.cut);
    CHECK(r.dropped == 1 && r.restored == 0);
    CHECK((drawn(early) == std::vector<uint32_t>{1}));
    CHECK(count_op(early, 0x23) == 1);         // (one vertex: object 1's)
    CHECK(param(early, 0x1C, 1) == 0x5000);    // object 2's matrix commands kept
    CHECK(param(early, 0x1C, 0) == 0x1400);    // object 1 still blended, a quarter of the way
    auto half = b;
    const auto h = ntr::gx::blend(a, b, half, 1, 2);  // (exactly half way: as before, the 60 fps path)
    CHECK(h.dropped == 0 && h.restored == 0);
    CHECK(half.size() == b.size());
    CHECK((drawn(half) == std::vector<uint32_t>{1, 2}));
    auto late = b;
    CHECK(ntr::gx::blend(a, b, late, 3, 4).dropped == 0);
    CHECK((drawn(late) == std::vector<uint32_t>{1, 2}));
}

// Something vanishes: before half way it is drawn from the older scene, where it was, under the newer camera.
void test_halfway_vanishing() {
    const auto a = scene(0, {{1, 0x1000}, {2, 0x5000}});
    const auto b = scene(0x2000, {{1, 0x2000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.restored == 1 && r.dropped == 0);
    CHECK((drawn(early) == std::vector<uint32_t>{1, 2}));
    CHECK(param(early, 0x1C, 1) == 0x5000);  // the older scene's own matrix
    CHECK(param(early, 0x17, 0, 9) == 0x800);  // the camera blended as before
    CHECK(early.back().op == 0x50);            // drawn before the flush
    auto late = b;
    CHECK(ntr::gx::blend(a, b, late, 3, 4).restored == 0);
    CHECK((drawn(late) == std::vector<uint32_t>{1}));
}

// A thing whose key changed (an animation swapping its texture or attributes): the older one before half way, the
// newer one after, never both and never neither.
void test_halfway_replaced() {
    const auto a = scene(0, {{1, 0x1000}, {7, 0x5000}});
    const auto b = scene(0, {{1, 0x1000}, {8, 0x5000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.restored == 1 && r.dropped == 1);
    CHECK(r.changed());
    CHECK((drawn(early) == std::vector<uint32_t>{1, 7}));
    auto late = b;
    CHECK(!ntr::gx::blend(a, b, late, 3, 4).changed());
    CHECK((drawn(late) == std::vector<uint32_t>{1, 8}));
}

// An older thing that cannot be drawn in the newer stream exactly (here it sets a light's colour, state the next chunk
// would inherit): its gap is left as it is, so the newer thing is not hidden either (it would blink).
void test_halfway_unsafe_gap_left() {
    auto a = scene(0, {{1, 0x1000}, {7, 0x5000}});
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].op == 0x29 && a[i].param == 7) {
            a.insert(a.begin() + ptrdiff_t(i) + 1, Entry{0x33, 0x7FFF});
            break;
        }
    const auto b = scene(0x2000, {{1, 0x2000}, {8, 0x5000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.restored == 0 && r.dropped == 0);
    CHECK(early.size() == b.size());
    CHECK((drawn(early) == std::vector<uint32_t>{1, 8}));
    CHECK(param(early, 0x1C, 0) == 0x1400);  // the rest still blended
}

// A row of things each drawn from the camera on the stack (POP 1, PUSH, then its own move), as Aboda's palm trees.
// With attr_first, each sets its attributes between the POP and the PUSH.
std::vector<Entry> row_scene(int32_t camera_x, const std::vector<Object>& objects, bool store_after_push = false,
                             bool attr_first = false) {
    std::vector<Entry> s;
    const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, uint32_t(camera_x), 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x11, 0);  // push the camera
    if (store_after_push) add(0x13, 1);
    for (const Object& o : objects) {
        add(0x12, 1);  // back to the camera, and keep it there
        if (attr_first) add(0x29, o.attr);
        add(0x11, 0);
        add(0x1C, uint32_t(o.x)), add(0x1C, 0), add(0x1C, 0);
        add(0x30, 0x8000 | o.attr);  // its material (and vertex colour)
        if (!attr_first) add(0x29, o.attr);
        add(0x40, 0);
        add(0x23, 0x00100010), add(0x23, 0x10);
        add(0x41, 0);
    }
    add(0x12, 1);
    add(0x50, 0);
    return s;
}

// One of a row of things drawn from the matrix on the stack vanishes: before half way it is drawn from the older scene,
// popping back to the camera as there, and the stack is left as it was.
void test_halfway_vanishing_popped() {
    const auto a = row_scene(0, {{1, 0x1000}, {2, 0x5000}});
    const auto b = row_scene(0x2000, {{1, 0x2000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.restored == 1 && r.dropped == 0);
    CHECK((drawn(early) == std::vector<uint32_t>{1, 2}));
    CHECK(param(early, 0x1C, 1) == 0x5000);
    CHECK(count_op(early, 0x11) == count_op(b, 0x11) + 1 && count_op(early, 0x12) == count_op(b, 0x12) + 1);
    CHECK(early.back().op == 0x50);
    // (The older stream's material before it, as there,) its own, then the newer stream's back (thing 1's), before the rest of the newer stream.
    CHECK(param(early, 0x30, 2) == (0x8000 | 2) && param(early, 0x30, 3) == (0x8000 | 1));
    // The first of the row, popping back to the camera pushed before them: the same.
    const auto e = row_scene(0, {{2, 0x5000}, {1, 0x1000}});
    auto early1 = b;
    CHECK(ntr::gx::blend(e, b, early1, 1, 4).restored == 1);
    CHECK((drawn(early1) == std::vector<uint32_t>{2, 1}));
    // Several in a row (each popping back to what the one before it pushed again: the camera), attributes set before
    // the PUSH.
    const auto f = row_scene(0, {{1, 0x1000}, {2, 0x5000}, {3, 0x6000}}, false, true);
    const auto g = row_scene(0x2000, {{1, 0x2000}}, false, true);
    auto early3 = g;
    CHECK(ntr::gx::blend(f, g, early3, 1, 4).restored == 2);
    CHECK((drawn(early3) == std::vector<uint32_t>{1, 2, 3}));
    // What the stack holds is not known after a STORE (it may have written over the pushed camera): left as it is.
    const auto c = row_scene(0, {{2, 0x5000}, {1, 0x1000}}, true);
    const auto d = row_scene(0x2000, {{1, 0x2000}}, true);
    auto early2 = d;
    const auto r2 = ntr::gx::blend(c, d, early2, 1, 4);
    CHECK(r2.restored == 0 && r2.dropped == 0);
    CHECK((drawn(early2) == std::vector<uint32_t>{1}));
}

// Where the vertices with polygon attributes `attr` are drawn: their translation in scene().
std::vector<int32_t> places(const std::vector<Entry>& e, uint32_t attr) {
    std::vector<int32_t> out;
    int32_t x = 0;
    uint32_t at = 0;
    for (size_t i = 0; i < e.size(); i += ntr::gx::entry_count(e[i].op)) {
        if (e[i].op == 0x1C) x = int32_t(e[i].param);
        if (e[i].op == 0x29) at = e[i].param;
        if (e[i].op == 0x40 && at == attr) out.push_back(x);
    }
    return out;
}

// A tree goes out of view as another of the same model comes in, 8 units away: two trees, not one that moved. (Paired,
// a tree stood half way between them for one picture, in the open: Spirit Tracks, the Forest Sanctuary.)
void test_one_leaves_as_its_like_enters() {
    const auto a = scene(0, {{1, 0x1000}, {2, 0x2000}, {7, 0}});
    const auto b = scene(0x400, {{1, 0x1400}, {2, 0x2400}, {7, 0x8000}});
    for (int t = 1; t < 8; t++) {
        auto out = b;
        const auto r = ntr::gx::blend(a, b, out, t, 8);
        CHECK(!r.cut);
        CHECK((places(out, 7) == std::vector<int32_t>{t < 4 ? 0 : 0x8000}));
        CHECK((places(out, 1) == std::vector<int32_t>{0x1000 + 0x80 * t}));  // what did move is still blended
    }
    // The same with more of them in view.
    const auto c = scene(0, {{1, 0x1000}, {2, 0x2000}, {7, 0}, {7, 0x20000}});
    const auto d = scene(0x400, {{1, 0x1400}, {2, 0x2400}, {7, 0x8000}, {7, 0x20000}});
    auto half = d;
    ntr::gx::blend(c, d, half, 1, 2);
    CHECK((places(half, 7) == std::vector<int32_t>{0x8000, 0x20000}));
}

// Trees 1.5 units apart, 30 units ahead, each with its whole matrix (the camera in it). The camera turns 3 degrees, so
// in its view all of them shift by about as much as they stand apart, and the first goes out of view: each still pairs
// with itself.
void test_row_with_whole_matrices_camera_turns() {
    const auto row = [](double deg, const std::vector<double>& xs) {
        const double an = deg * 3.14159265358979323846 / 180.0, c = std::cos(an), s = std::sin(an);
        const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
        std::vector<Entry> e;
        const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
        const auto load = [&](double x, double z) {
            for (double v : {c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c, x * c + z * s, 0.0, z * c - x * s}) add(0x17, fx(v));
        };
        add(0x10, 2);
        load(0, 0);
        add(0x13, 0);
        for (double x : xs) {
            load(x, -30);
            add(0x29, 7), add(0x40, 0), add(0x23, 0x00100010), add(0x23, 0x10), add(0x41, 0);
        }
        add(0x50, 0);
        return e;
    };
    const auto a = row(0, {0, 1.5, 3, 4.5, 6}), b = row(3, {1.5, 3, 4.5, 6});
    // (Chunk 0 is the camera; then one chunk each: b's k-th tree is a's k + 1-th.)
    int trees = 0;
    for (const auto& [i, j] : ntr::gx::align(ntr::gx::chunks(a), ntr::gx::chunks(b))) {
        if (j < 1 || j > 4) continue;
        ++trees;
        CHECK(i == j + 1);
    }
    CHECK(trees == 4);
}

// 1500 things of one model that stand still, all within a step of each other, and the first goes out of view: each
// still pairs with itself, and soon. (The model's were all gone through again for every pair: seconds, not a blink.)
void test_many_alike_stand_still() {
    std::vector<ntr::gx::Chunk> a;
    for (int k = 0; k < 1500; k++) {
        ntr::gx::Chunk c;
        c.key = 1, c.model = 2, c.entries = 5, c.head = 5, c.has_pose = c.placed = true;
        c.world = {float(k % 10) * 0.1f, float(k / 10 % 10) * 0.1f, float(k / 100) * 0.1f};
        c.tx = std::lround(c.world[0] * 4096), c.ty = std::lround(c.world[1] * 4096), c.tz = std::lround(c.world[2] * 4096);
        a.push_back(c);
    }
    std::vector<ntr::gx::Chunk> b(a.begin() + 1, a.end());
    for (auto& c : b) c.tx += 8;  // (the camera moved: no matrix is the same)
    const auto start = std::chrono::steady_clock::now();
    const auto pairs = ntr::gx::align(a, b);
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    CHECK(pairs.size() == b.size());
    for (const auto& [i, j] : pairs) CHECK(i == j + 1);
    CHECK(took.count() < 3.0);  // (far above what it takes, so that a busy machine passes)
}

// The same things drawn in another order (the game sorts what it draws): all blended, none left out.
void test_drawn_in_another_order() {
    const auto a = scene(0, {{1, 0x1000}, {2, 0x2000}, {3, 0x3000}, {4, 0x4000}});
    const auto b = scene(0, {{1, 0x1000}, {3, 0x3400}, {4, 0x4000}, {2, 0x2400}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.dropped == 0 && r.restored == 0);
    CHECK((drawn(early) == std::vector<uint32_t>{1, 3, 4, 2}));
    CHECK((places(early, 2) == std::vector<int32_t>{0x2100}));
    CHECK((places(early, 3) == std::vector<int32_t>{0x3100}));
}

// Puffs of smoke: one flat picture each, (x, y, texture), the texture and palette sent after the puff before it.
std::vector<Entry> smoke(const std::vector<std::array<int32_t, 3>>& puffs) {
    std::vector<Entry> e = {{0x10, 2}, {0x17, 0x1000}, {0x17, 0}, {0x17, 0}, {0x17, 0}, {0x17, 0x1000}, {0x17, 0},
                            {0x17, 0}, {0x17, 0}, {0x17, 0x1000}, {0x17, 0}, {0x17, 0}, {0x17, 0}, {0x13, 0}};
    uint32_t last = 0;
    for (const auto& [x, y, tex] : puffs) {
        if (uint32_t(tex) != last) e.push_back({0x2A, uint32_t(tex)}), e.push_back({0x2B, uint32_t(tex)});
        last = uint32_t(tex);
        for (const Entry& v : std::vector<Entry>{{0x14, 0}, {0x1C, uint32_t(x)}, {0x1C, uint32_t(y)}, {0x1C, 0},
                                                 {0x40, 1}, {0x24, 0x00100010}, {0x24, 0x00200020}, {0x41, 0}})
            e.push_back(v);
    }
    e.push_back({0x50, 0});
    return e;
}
// Where each puff is drawn: (x, y, texture), in order of x.
std::vector<std::array<int32_t, 3>> puffs_drawn(const std::vector<Entry>& e) {
    std::vector<std::array<int32_t, 3>> out;
    int32_t x = 0, y = 0, tex = 0;
    for (size_t i = 0; i < e.size(); i += size_t(ntr::gx::entry_count(e[i].op))) {
        if (e[i].op == 0x1C) x = int32_t(e[i].param), y = int32_t(e[i + 1].param);
        if (e[i].op == 0x2A) tex = int32_t(e[i].param);
        if (e[i].op == 0x40) out.push_back({x, y, tex});
    }
    std::sort(out.begin(), out.end());
    return out;
}

// A cloud of puffs of three textures, close together and rising a little; one is gone in the newer scene and another
// has come. Each stays with itself, though the commands after it (the next one's texture) changed. (Paired with a
// neighbour, a puff right in front of the camera was missing for one picture: Phantom Hourglass, the ship's cannon.)
void test_puff_of_smoke_gone() {
    const auto a = smoke({{0, 0, 1}, {0x400, 0, 2}, {0x800, 0, 3}, {0xC00, 0, 1}, {0x1000, 0, 3}, {0x1400, 0, 1}});
    const auto b = smoke({{0, 0x80, 1}, {0x400, 0x80, 2}, {0xC00, 0x80, 1}, {0x1000, 0x80, 3}, {0x1400, 0x80, 1},
                          {0x1800, 0, 1}});
    auto early = b, half = b;
    ntr::gx::blend(a, b, early, 1, 4);
    CHECK((puffs_drawn(early) == std::vector<std::array<int32_t, 3>>{
               {0, 0x20, 1}, {0x400, 0x20, 2}, {0x800, 0, 3}, {0xC00, 0x20, 1}, {0x1000, 0x20, 3}, {0x1400, 0x20, 1}}));
    ntr::gx::blend(a, b, half, 1, 2);
    CHECK((puffs_drawn(half) == std::vector<std::array<int32_t, 3>>{
               {0, 0x40, 1}, {0x400, 0x40, 2}, {0xC00, 0x40, 1}, {0x1000, 0x40, 3}, {0x1400, 0x40, 1}, {0x1800, 0, 1}}));
}

// Not certain to be the same puff: among others that stay, one is gone and one has come 0.75 units from it. Never drawn
// between the two. (A lone thing that moves as far is blended, and so are the links of a chain that move together.)
void test_unsure_pairs_not_blended() {
    const std::vector<std::array<int32_t, 3>> still = {{0, 0, 1}, {0x2000, 0, 1}, {0x1000, 0x400, 1}};
    auto pa = still, pb = still;
    pa.push_back({0x1000, 0x1000, 1}), pb.push_back({0x1C00, 0x1000, 1});
    const auto a = smoke(pa), b = smoke(pb);
    for (int t = 1; t < 4; t++) {
        auto out = b;
        ntr::gx::blend(a, b, out, t, 4);
        auto want = t < 2 ? pa : pb;
        std::sort(want.begin(), want.end());
        CHECK(puffs_drawn(out) == want);
    }
    const auto c = smoke({{0x1000, 0, 1}}), d = smoke({{0x1C00, 0, 1}});
    auto lone = d;
    ntr::gx::blend(c, d, lone, 1, 2);
    CHECK((puffs_drawn(lone) == std::vector<std::array<int32_t, 3>>{{0x1600, 0, 1}}));
    const auto e = smoke({{0, 0, 1}, {0x1000, 0, 1}, {0x2000, 0, 1}, {0x3000, 0, 1}});
    const auto f = smoke({{0, 0x900, 1}, {0x1000, 0x900, 1}, {0x2000, 0x900, 1}, {0x3000, 0x900, 1}});
    auto chain = f;
    ntr::gx::blend(e, f, chain, 1, 2);
    CHECK((puffs_drawn(chain) == std::vector<std::array<int32_t, 3>>{
               {0, 0x480, 1}, {0x1000, 0x480, 1}, {0x2000, 0x480, 1}, {0x3000, 0x480, 1}}));
}

// Phantom Hourglass's shadows after the room: the last matrix is scaled once more before the first shadow loads the camera,
// and the shadows after it only pop it. The fairy's, the first, goes: Link's is the first then, and is never drawn between
// where the fairy's was and his own. (Paired by their place in the stream, his shadow left his feet and slid across.)
void test_first_shadow_gone() {
    const auto shadows = [](const std::vector<std::array<int32_t, 2>>& at) {
        std::vector<Entry> e = {{0x10, 2}};
        const auto camera = [&] {
            for (uint32_t k = 0; k < 12; k++) e.push_back({0x17, k % 4 == 0 && k < 9 ? 0x1000u : 0u});
        };
        const auto add = [&](std::initializer_list<Entry> v) { e.insert(e.end(), v); };
        camera();
        add({{0x13, 0}, {0x29, 1}, {0x40, 0}, {0x24, 0x7}, {0x24, 0x8}, {0x24, 0x9}, {0x41, 0}, {0x00, 0}});  // the room
        add({{0x1B, 0x400}, {0x1B, 0x400}, {0x1B, 0x400}});
        camera();
        for (const auto& [x, z] : at) {
            add({{0x2A, 5}, {0x2B, 5}, {0x29, 0x80}, {0x11, 0}, {0x1C, uint32_t(x)}, {0x1C, 0}, {0x1C, uint32_t(z)}});
            add({{0x40, 1}, {0x24, 0x00100010}, {0x24, 0x00200020}, {0x41, 0}, {0x12, 1}});
        }
        add({{0x50, 0}});
        return e;
    };
    const auto a = shadows({{0x2600, 0x8300}, {0x0980, 0xAF00}}), b = shadows({{0x0990, 0xAF00}});
    for (int t = 1; t < 4; t++) {
        auto out = b;
        ntr::gx::blend(a, b, out, t, 4);
        for (size_t i = 0; i < out.size(); i += size_t(ntr::gx::entry_count(out[i].op)))
            if (out[i].op == 0x1C) {
                const auto x = int32_t(out[i].param);
                CHECK((x >= 0x0980 && x <= 0x0990) || (t < 2 && x == 0x2600));
            }
    }
}

// A skinned thing (one vertex list, another bone's matrix restored between its vertices) vanishes: its chunks are put
// back together.
void test_halfway_vanishing_skinned() {
    auto a = scene(0, {{1, 0x1000}});
    const std::vector<Entry> skinned = {
        {0x14, 0}, {0x1C, 0x5000}, {0x1C, 0}, {0x1C, 0}, {0x29, 9}, {0x40, 0}, {0x23, 0x00100010}, {0x23, 0x10},
        {0x14, 0}, {0x1C, 0x6000}, {0x1C, 0}, {0x1C, 0}, {0x23, 0x00200020}, {0x23, 0x20}, {0x41, 0}};
    a.insert(a.end() - 1, skinned.begin(), skinned.end());
    const auto b = scene(0x2000, {{1, 0x2000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.restored == 1 && r.dropped == 0);
    CHECK((drawn(early) == std::vector<uint32_t>{1, 9}));
    CHECK(count_op(early, 0x23) == 3);
    CHECK(param(early, 0x1C, 1) == 0x5000 && param(early, 0x1C, 2) == 0x6000);
    CHECK(early.back().op == 0x50);
}
}  // namespace

// The game-frame clock (Pacer): the game's scenes arrive every 2 frames, every fifth held 3. Shown 4 times a frame, the
// scene shown moves at an even pace (no slow motion while a scene is held), never ahead of the newest scene, and
// about a scene and a half behind it.
void test_pacer_even_pace() {
    ntr::gx::Pacer pacer;
    uint64_t serial = 0, next_at = 10;
    int held = 0;
    double last = -1, min_step = 1e9, max_step = 0;
    bool ahead = false, behind_too_far = false, backwards = false;
    for (uint64_t f = 10; f < 610; f++) {
        if (f == next_at) {
            pacer.arrived(++serial, f);
            next_at = f + (++held % 5 == 0 ? 3 : 2);
        }
        for (int k = 0; k < 4; k++) {
            const double c = pacer.shown(double(f) + k / 4.0, serial);
            if (f >= 130) {  // (after it settled: two seconds)
                ahead |= c > double(serial) + 1e-9;
                behind_too_far |= c < double(serial) - 2.6;
                if (last >= 0) {
                    backwards |= c < last;
                    min_step = std::min(min_step, c - last), max_step = std::max(max_step, c - last);
                }
                last = c;
            }
        }
    }
    CHECK(!ahead);
    CHECK(!behind_too_far);
    CHECK(!backwards);
    // 5 scenes in 11 frames, 4 pictures a frame: 0.114 of a scene per picture, within a few percent everywhere (timed
    // by the frame it would be half that while a scene is held).
    CHECK(min_step > 0.105 && max_step < 0.125);
    CHECK(pacer.delay() > 1.0 && pacer.delay() <= 2.5);
}

// Too few scenes, or a pause: the newest scene as it is, until the clock has a steady stream again.
void test_pacer_restarts() {
    ntr::gx::Pacer pacer;
    pacer.arrived(1, 10);
    pacer.arrived(2, 12);
    CHECK(pacer.shown(12.5, 2) == 2.0);  // (two scenes: nothing to fit)
    for (uint64_t s = 3, f = 14; s <= 20; s++, f += 2) pacer.arrived(s, f);
    CHECK(pacer.shown(48.0, 20) < 20.0);  // (a steady stream: behind the newest)
    pacer.arrived(21, 200);               // a pause (loading): start again
    CHECK(pacer.shown(200.5, 21) == 21.0);
    pacer.reset();
    CHECK(pacer.shown(201.0, 21) == 21.0);
}

// A camera turned `yaw` degrees about y, looking at (0, 0, 8) from 10 units away (as in upstream test_gx.cpp).
std::vector<Entry> orbit_scene(double yaw) {
    const double r = yaw * 3.14159265358979323846 / 180.0, c = std::cos(r), s = std::sin(r);
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
    // p' = p R + t, where R rotates by yaw about y and target (0, 0, 8) maps to (0, 0, 10).
    const double t[3] = {-8.0 * s, 0.0, 10.0 - 8.0 * c};
    std::vector<Entry> e;
    const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
    add(0x10, 2);
    for (double v : {c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c, t[0], t[1], t[2]}) add(0x17, fx(v));
    add(0x13, 0);
    add(0x14, 0);
    add(0x1C, 0), add(0x1C, 0), add(0x1C, fx(8.0));
    add(0x29, 1), add(0x40, 0), add(0x23, 0x00100010), add(0x23, 0x10), add(0x41, 0);
    add(0x50, 0);
    return e;
}

void test_camera_turn_far_from_origin() {
    // Eye at (1000, 0, 0), turning 10 degrees about y: the raw loaded translation moves ~173 units (> 16),
    // but the eye barely moved, so camera_cut() and blend() must NOT treat it as a cut.
    const auto make = [](double yaw) {
        const double r = yaw * 3.14159265358979323846 / 180.0, c = std::cos(r), s = std::sin(r);
        const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
        const double t[3] = {-1000.0 * c, 0.0, 1000.0 * s};
        std::vector<Entry> e;
        const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
        add(0x10, 2);
        for (double v : {c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c, t[0], t[1], t[2]}) add(0x17, fx(v));
        add(0x50, 0);
        return e;
    };
    const auto a = make(0.0), b = make(10.0);
    CHECK(!ntr::gx::camera_cut(a, b));
    auto out = b;
    CHECK(!ntr::gx::blend(a, b, out, 1, 2).cut);
}

// The camera loaded again for a piece of the map (Phantom Hourglass loads it for each one), 40 units from the world's
// origin, turning 6 degrees round what it looks at: halfway, a point there is halfway between where the two scenes show
// it, for each load alike. (Turned on an arc with its move on a straight line, it was off to a side: #527.) A thing that
// turns by itself still turns on the arc.
void test_camera_loaded_again() {
    const auto make = [](double yaw) {
        const double r = yaw * 3.14159265358979323846 / 180.0, c = std::cos(r), s = std::sin(r);
        const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
        // p' = p R + t: the point (40, 0, 0) maps to (0, 0, -10).
        const double t[3] = {-40.0 * c, 0.0, -10.0 + 40.0 * s};
        std::vector<Entry> e;
        const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
        add(0x10, 2);
        for (int piece = 0; piece < 3; piece++) {
            for (double v : {c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c, t[0], t[1], t[2]}) add(0x17, fx(v) + (v == c && piece));
            add(0x29, uint32_t(piece)), add(0x40, 0), add(0x23, 0x00100010), add(0x23, 0x10), add(0x41, 0);
        }
        add(0x50, 0);
        return e;
    };
    const auto at = [](const std::vector<Entry>& e, int n, int k) {  // where (40, 0, 0) is by the n-th load
        return 40.0 * int32_t(param(e, 0x17, n, k)) / 4096.0 + int32_t(param(e, 0x17, n, 9 + k)) / 4096.0;
    };
    const auto a = make(30.0), b = make(36.0);
    auto out = b;
    CHECK(!ntr::gx::blend(a, b, out, 1, 2).cut);
    for (int n = 0; n < 3; n++)
        for (int k = 0; k < 3; k++) CHECK(near(at(out, n, k), (at(a, n, k) + at(b, n, k)) / 2, 0.02));
}

void test_cut_transition() {
    // A cut from behind the target to 90 degrees round it: halfway through the transition the camera is 45 degrees
    // round, the target still straight ahead 10 units away; the view that makes the game's camera into it does so.
    const auto a = orbit_scene(0), b = orbit_scene(90);
    CHECK(ntr::gx::camera_cut(a, b));
    ntr::gx::Camera ca, cb;
    CHECK(ntr::gx::scene_camera(a, ca) && ntr::gx::scene_camera(b, cb));
    const ntr::gx::Camera mid = ntr::gx::camera_between(ca, 10, cb, 10, 0.5);
    CHECK(near(mid.r[0][0], std::cos(45 * 3.14159265358979323846 / 180), 0.01));
    const double x = 8 * mid.r[2][0] + mid.t[0], z = 8 * mid.r[2][2] + mid.t[2];
    CHECK(near(x, 0, 0.01));
    CHECK(near(z, 10, 0.01));
    double turn = 0, moved = 0;
    CHECK(ntr::gx::camera_change(ca, cb, turn, moved));
    CHECK(near(turn, 90, 0.1));
    CHECK(moved > 1.0);
    double rot[3][3], move[3];
    ntr::gx::view_from(cb, mid, rot, move);
    auto v = b;
    ntr::gx::apply_view(v, rot, move);
    ntr::gx::Camera got;
    CHECK(ntr::gx::scene_camera(v, got));
    CHECK(near(got.r[0][0], mid.r[0][0], 0.001));
    CHECK(near(got.t[2], mid.t[2], 0.001));
    // The same place: the target is found again where it was.
    CHECK(ntr::gx::same_place(a, b) > 0.5);
}

void test_cut_transition_aimed() {
    // The aimed transition: at its ends the game's cameras exactly; halfway, the point both look at (10 ahead, the same
    // point) still straight ahead.
    const auto a = orbit_scene(0), b = orbit_scene(90);
    ntr::gx::Camera ca, cb;
    CHECK(ntr::gx::scene_camera(a, ca) && ntr::gx::scene_camera(b, cb));
    CHECK(ntr::gx::camera_look_fits(ca, 10, cb, 10));
    for (double s : {0.0, 1.0}) {
        const ntr::gx::Camera c = ntr::gx::camera_look_between(ca, 10, cb, 10, s), &want = s == 0 ? ca : cb;
        for (int i = 0; i < 3; i++) {
            CHECK(near(c.t[i], want.t[i], 0.001));
            for (int j = 0; j < 3; j++) CHECK(near(c.r[i][j], want.r[i][j], 0.001));
        }
    }
    const ntr::gx::Camera mid = ntr::gx::camera_look_between(ca, 10, cb, 10, 0.5);
    const double x = 8 * mid.r[2][0] + mid.t[0], y = 8 * mid.r[2][1] + mid.t[1];
    CHECK(near(x, 0, 0.01));
    CHECK(near(y, 0, 0.01));
    // A turn about the same spot does not fit: the point looked at would pass by the eye.
    CHECK(!ntr::gx::camera_look_fits(ca, 10, ca, -10));
}

void test_row_of_statues_chunk_pairs() {
    // A row of statues: the first loads the camera (11 entries more than the others, which pop it), then a translate
    // and a turn. When the first goes off screen, the next one takes its size and could not be found by place;
    // chunk_pairs() must not pair it by order with the statue that went off screen.
    const uint32_t turned[9] = {0, 0, 0x1000, 0, 0x1000, 0, 0xFFFFF000, 0, 0};  // a quarter turn about y
    const uint32_t straight[9] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000};
    struct Statue {
        int32_t x;
        const uint32_t* turn;
    };
    const auto row = [](const std::vector<Statue>& statues) {
        std::vector<Entry> s;
        const auto add = [&](uint8_t op, uint32_t p) { s.push_back({op, p}); };
        const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, 0, 0, 0xFFFF8000};
        add(0x10, 2);
        for (uint32_t p : camera) add(0x17, p);
        add(0x29, 9), add(0x40, 0), add(0x23, 0x00200020), add(0x23, 0x20), add(0x41, 0);  // the floor
        for (size_t k = 0; k < statues.size(); k++) {
            if (k == 0)
                for (uint32_t p : camera) add(0x17, p);
            else
                add(0x12, 1);
            add(0x11, 0);
            add(0x1C, uint32_t(statues[k].x)), add(0x1C, 0), add(0x1C, 0);
            for (int p = 0; p < 9; p++) add(0x1A, statues[k].turn[p]);
            add(0x29, 1), add(0x40, 0), add(0x23, 0x00100010), add(0x23, 0x10), add(0x41, 0);
        }
        add(0x12, 1);
        add(0x50, 0);
        return s;
    };
    const auto a = row({{-0x8000, turned}, {-0x1000, straight}, {0x6000, straight}});
    const auto b = row({{-0x1000, straight}, {0x6000, straight}});
    const auto ca = ntr::gx::chunks(a), cb = ntr::gx::chunks(b);
    const auto pairs = ntr::gx::chunk_pairs(a, b, ca, cb);
    // The first statue in b (-1) must NOT pair with the first statue in a (-8, turned).
    for (const auto& [i, j] : pairs) {
        if (cb[j].first < b.size() && b[cb[j].first].op == 0x17 && ca[i].first < a.size()) {
            // Check that if paired, it is not the turned statue at x = -8.
            bool has_neg8 = false;
            for (size_t k = ca[i].first; k < ca[i].first + ca[i].entries && k < a.size(); k++)
                if (a[k].op == 0x1C && a[k].param == uint32_t(-0x8000)) has_neg8 = true;
            CHECK(!has_neg8);
        }
    }
}

// A wood seen by a camera at `eye`: a layer of trees and one of their shadows. Each layer loads the camera again, in one
// chunk with its first thing; the others take it back from the stack.
std::vector<Entry> wood(double eye, const std::vector<double>& trees, const std::vector<double>& shadows) {
    std::vector<Entry> e;
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
    const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
    const auto layer = [&](const std::vector<double>& xs, uint32_t texture, uint32_t vertex) {
        add(0x10, 2);
        for (size_t k = 0; k < 12; k++) add(0x17, fx(k == 0 || k == 4 || k == 8 ? 1 : k == 9 ? -eye : k == 11 ? -30 : 0));
        for (size_t i = 0; i < xs.size(); i++) {
            if (i) add(0x12, 1);
            add(0x2A, texture);
            add(0x11, 0);
            for (const double v : {xs[i], 0.0, 0.0}) add(0x1C, fx(v));
            add(0x40, 0);
            for (uint32_t k = 0; k < 3; k++) add(0x24, vertex + k);
            add(0x41, 0);
        }
        add(0x12, 1);
    };
    layer(trees, 7, 0x100), layer(shadows, 9, 0x200);
    add(0x50, 0);
    return e;
}

// Where the lists of texture `texture` are drawn on the screen (x, in the order drawn).
std::vector<double> drawn_at(const std::vector<Entry>& e, uint32_t texture) {
    std::vector<double> out;
    double x = 0, top = 0;
    uint32_t tex = 0;
    for (size_t i = 0; i < e.size(); i += size_t(ntr::gx::entry_count(e[i].op))) {
        if (e[i].op == 0x17) x = int32_t(e[i + 9].param) / 4096.0;
        if (e[i].op == 0x11) top = x;
        if (e[i].op == 0x12) x = top;
        if (e[i].op == 0x1C) x += int32_t(e[i].param) / 4096.0;
        if (e[i].op == 0x2A) tex = e[i].param;
        if (e[i].op == 0x24 && e[i - 1].op == 0x40 && tex == texture) out.push_back(x);
    }
    return out;
}

// The first shadow goes out of view: the others stay under their trees. (The camera's load went with the first one's
// chunk, which has no pair: every shadow stepped ahead of its tree.)
void test_shadows_stay_under_trees() {
    const auto a = wood(0, {0, 5, 9}, {0, 5, 9});
    const auto b = wood(1, {0, 5, 9}, {5, 9});
    for (int t = 1; t < 4; t++) {
        std::vector<Entry> out = b;
        ntr::gx::blend(a, b, out, t, 4);
        const auto trees = drawn_at(out, 7), shadows = drawn_at(out, 9);
        CHECK(trees.size() == 3 && shadows.size() >= 2);
        for (const double s : shadows) {
            bool under = false;
            for (const double x : trees) under |= std::abs(x - s) < 0.002;
            CHECK(under);
        }
        CHECK(std::abs(trees[1] - (5 - t / 4.0)) < 0.002);
    }
}

// The same with an identity loaded, and something drawn with it, before the camera (Spirit Tracks' boss tunnels): the
// camera is the load after it.
void test_identity_before_camera() {
    const auto with_identity = [](const std::vector<Entry>& scene) {
        std::vector<Entry> e;
        e.push_back({0x10, 2});
        for (uint32_t k = 0; k < 12; k++) e.push_back({0x17, k == 0 || k == 4 || k == 8 ? 0x1000u : 0u});
        e.push_back({0x2A, 3}), e.push_back({0x40, 0});
        for (uint32_t k = 0; k < 3; k++) e.push_back({0x24, 0x300 + k});
        e.push_back({0x41, 0});
        e.insert(e.end(), scene.begin(), scene.end());
        return e;
    };
    const auto a = with_identity(wood(0, {0, 5, 9}, {0, 5, 9}));
    const auto b = with_identity(wood(1, {0, 5, 9}, {5, 9}));
    for (int t = 1; t < 4; t++) {
        std::vector<Entry> out = b;
        ntr::gx::blend(a, b, out, t, 4);
        const auto trees = drawn_at(out, 7), shadows = drawn_at(out, 9);
        CHECK(trees.size() == 3 && shadows.size() >= 2);
        for (const double s : shadows)
            CHECK(std::any_of(trees.begin(), trees.end(), [&](double x) { return std::abs(x - s) < 0.002; }));
    }
    // A jump of that camera is a cut.
    std::vector<Entry> far = with_identity(wood(100, {0, 5, 9}, {5, 9}));
    CHECK(ntr::gx::camera_cut(a, far));
}

// A thing whose drawn sides change (the culling bits of its attributes) is the same thing.
void test_other_sides_drawn() {
    const auto a = scene(0, {{0x1F0080, 0x1000}}), b = scene(0, {{0x1F00C0, 0x2000}});
    std::vector<Entry> out = b;
    ntr::gx::blend(a, b, out, 3, 4);
    CHECK(param(out, 0x1C, 0) == 0x1C00);
}

// The first tree goes out of view, and the next, less than a step away, is drawn first: it does not slide there.
void test_next_tree_does_not_slide() {
    const auto a = wood(0, {0, 0.9, 6}, {0, 0.9, 6});
    const auto b = wood(0.5, {0.9, 6}, {0.9, 6});
    for (int t = 1; t < 4; t++) {
        std::vector<Entry> out = b;
        ntr::gx::blend(a, b, out, t, 4);
        for (const uint32_t texture : {7u, 9u})
            for (const double x : drawn_at(out, texture)) {
                const double world = x + t / 8.0;
                CHECK(std::abs(world) < 0.002 || std::abs(world - 0.9) < 0.002 || std::abs(world - 6) < 0.002);
            }
    }
}

// A flame in a bowl, its own matrix whole and seen from the camera (the camera is taken into it before it is sent), as
// its picture changes or as another flame takes its place, while the camera moves: it keeps to its bowl.
void test_flame_stays_in_its_bowl() {
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
    const auto make = [&](double camera, double flame, uint32_t picture, int sides) {
        std::vector<Entry> e = wood(camera, {0, 5}, {});
        e.pop_back();
        for (const Entry& v : std::vector<Entry>{{0x2A, picture}, {0x2B, picture}}) e.push_back(v);
        for (int k = 0; k < 9; k++) e.push_back({0x17, k % 4 ? 0u : 0x1000u});
        for (const double v : {flame - camera, 0.0, 0.0}) e.push_back({0x17, fx(v)});
        e.push_back({0x40, 1});
        for (int k = 0; k < sides; k++) e.push_back({0x24, 0x00100010u * uint32_t(k + 1)});
        e.push_back({0x41, 0});
        // (and something after it, so that what is gone can be drawn before that)
        for (int k = 0; k < 9; k++) e.push_back({0x17, k % 4 ? 0u : 0x1000u});
        for (const double v : {5 - camera, 0.0, 0.0}) e.push_back({0x17, fx(v)});
        for (const Entry& v : std::vector<Entry>{{0x2A, 77}, {0x40, 1}, {0x24, 0x00100010}, {0x41, 0}, {0x50, 0}})
            e.push_back(v);
        return e;
    };
    for (const int sides : {3, 4})  // (the same flame with another picture; another one)
        for (int t = 1; t < 4; t++) {
            const auto a = make(0, 0, 20, 3), b = make(0.8, 0, 21, sides);
            std::vector<Entry> out = b;
            ntr::gx::blend(a, b, out, t, 4);
            const auto trees = drawn_at(out, 7);
            auto flames = drawn_at(out, 20);
            for (const double x : drawn_at(out, 21)) flames.push_back(x);
            CHECK(flames.size() == 1);
            for (const double x : flames) CHECK(std::abs(x - trees[0]) < 0.002);
        }
}

// A bone written as one 4x3 matrix in one scene and as a translation, a scale and a rotation in the other, after the
// last vertex of the thing before it: blended, both ways round.
void test_bone_written_another_way() {
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
    const auto make = [&](bool stretched, double deg, double x) {
        std::vector<Entry> e = wood(0, {0}, {});
        e.pop_back();
        while (e.back().op != 0x41) e.pop_back();
        const double c = std::cos(deg * 3.14159265358979 / 180), s = std::sin(deg * 3.14159265358979 / 180);
        const double r[9] = {c, s, 0, -s, c, 0, 0, 0, 1};
        if (stretched) {
            for (const double v : {x, 0.0, 0.0}) e.push_back({0x1C, fx(v)});
            for (int k = 0; k < 3; k++) e.push_back({0x1B, fx(1.002)});
            for (const double v : r) e.push_back({0x1A, fx(v)});
        } else {
            for (const double v : r) e.push_back({0x19, fx(v)});
            for (const double v : {x, 0.0, 0.0}) e.push_back({0x19, fx(v)});
        }
        e.push_back({0x13, 5});
        e.push_back({0x50, 0});
        return e;
    };
    for (const bool first : {false, true}) {
        const auto a = make(first, 0, 1), b = make(!first, 40, 2);
        std::vector<Entry> out = b;
        const ntr::gx::Blend r = ntr::gx::blend(a, b, out, 1, 2);
        CHECK(r.snapped == 0 && out.size() == b.size());
        const size_t at = size_t(std::find_if(out.begin(), out.end(), [](const Entry& e) { return e.op == 0x19; }) - out.begin());
        CHECK(at < out.size());
        if (at >= out.size()) continue;
        CHECK(std::abs(int32_t(out[at].param) / 4096.0 - std::cos(20 * 3.14159265358979 / 180)) < 0.004);
        CHECK(std::abs(int32_t(out[at + 9].param) / 4096.0 - 1.5) < 0.004);
        size_t n = 0;
        for (size_t i = 0; i < out.size(); i += size_t(ntr::gx::entry_count(out[i].op))) n += out[i].op == 0x1A || out[i].op == 0x1B;
        CHECK(n == 0);
    }
}

// Two people stand apart, each drawn from bones stored first. As the first goes out of view the other's bones are set up
// the way the first one's were: they are not blended with those (she stood half way between the two for a picture).
void test_next_figure_keeps_her_bones() {
    const auto people = [](const std::vector<int32_t>& at, bool camera_again) {
        std::vector<Entry> e = {{0x10, 2}};
        const auto add = [&](std::initializer_list<Entry> v) { e.insert(e.end(), v); };
        const auto camera = [&] {
            for (uint32_t k = 0; k < 12; k++) e.push_back({0x17, k % 4 == 0 && k < 9 ? 0x1000u : 0u});
        };
        camera();
        add({{0x11, 0}, {0x29, 1}, {0x40, 0}, {0x24, 0x7}, {0x24, 0x8}, {0x24, 0x9}, {0x41, 0}});  // the room
        for (size_t i = 0; i < at.size(); i++) {
            if (i && camera_again) camera();
            else add({{0x12, 1}, {0x11, 0}});
            add({{0x1C, uint32_t(at[i])}, {0x1C, 0}, {0x1C, 0}, {0x13, 1}, {0x1C, 0}, {0x1C, 0x400}, {0x1C, 0}, {0x13, 2}});
            for (const uint32_t bone : {1u, 2u})
                add({{0x14, bone}, {0x29, 0x80 + bone + (at[i] > 0 ? 8u : 0u)}, {0x40, 0}, {0x24, bone}, {0x24, 0x00100010},
                     {0x24, 0x00200020}, {0x41, 0}});
        }
        add({{0x50, 0}});
        return e;
    };
    const auto a = people({-0x4800, 0x1800}, true), b = people({0x1810}, false);
    for (int t = 1; t < 4; t++) {
        auto out = b;
        ntr::gx::blend(a, b, out, t, 4);
        bool there = false;
        for (size_t i = 0; i < out.size(); i += size_t(ntr::gx::entry_count(out[i].op)))
            if (out[i].op == 0x1C && out[i + 1].param == 0) {
                const auto x = int32_t(out[i].param);
                there |= x >= 0x1800 && x <= 0x1810;
                CHECK((x >= 0x1800 && x <= 0x1810) || (t < 2 && x == -0x4800));
            }
        CHECK(there);
    }
}

// A mine whose pieces hang from one matrix set before them (they have none of their own). One leaves at one side as another
// comes in at the other, 3 units away: two mines, and none is drawn in the middle (Phantom Hourglass's salvage dive).
// Half a unit is one that moved.
void test_pieces_of_another_mine() {
    const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
    const auto make = [&](double x) {
        std::vector<Entry> e = scene(0, {{1, 0}});
        e.pop_back();
        e.push_back({0x14, 0});
        for (const double v : {x, 0.0, 0.0}) e.push_back({0x1C, fx(v)});
        e.push_back({0x13, 5});
        for (uint32_t piece = 0; piece < 2; piece++) {
            e.push_back({0x14, 5});
            e.push_back({0x29, 7 + piece});
            e.push_back({0x40, 0});
            for (const uint32_t v : {0x00200020u, 0x20u + piece}) e.push_back({0x23, v});
            e.push_back({0x41, 0});
        }
        e.push_back({0x50, 0});
        return e;
    };
    const auto places = [](const std::vector<Entry>& e) {
        std::vector<double> x;
        for (const auto& c : ntr::gx::chunks(e))
            if (c.placed && c.model != ntr::gx::chunks(scene(0, {{1, 0}}))[1].model) x.push_back(c.world[0]);
        return x;
    };
    for (int t = 1; t < 4; t++) {
        const auto a = make(0), far = make(3), near = make(0.5);
        std::vector<Entry> out = far;
        ntr::gx::blend(a, far, out, t, 4);
        CHECK(places(out).size() == 2);
        for (const double x : places(out)) CHECK(std::abs(x) < 0.01 || std::abs(x - 3) < 0.01);
        out = near;
        ntr::gx::blend(a, near, out, t, 4);
        CHECK(places(out).size() == 2);
        for (const double x : places(out)) CHECK(std::abs(x - t / 8.0) < 0.01);
    }
}

// Cuts to a shot from close by, as measured in the games (CameraSteps): told from a camera that moves by the step before.
void test_cut_close_by() {
    using ntr::gx::Camera;
    using ntr::gx::CameraSteps;
    // The story's first talk in Spirit Tracks, in Link's house: two shots, each standing still, 3.84 units and 4.2 degrees
    // apart. Not far enough to be a cut by itself.
    const Camera first{{{1, 0, 0}, {0, 1, -0.00024}, {0, 0.00024, 1}}, {0.1211, -1.1367, 0.3542}},
        second{{{0.99976, 0.00146, -0.02148}, {0, 0.99756, 0.07056}, {0.02148, -0.07056, 0.99731}}, {0.1748, -1.3103, -3.5652}};
    {
        CameraSteps s;
        CHECK(!s.jumped(first, 100, false, false));  // (nothing before it)
        CHECK(!s.jumped(first, 102, false, false));
        CHECK(s.jumped(second, 104, false, false));
        CHECK(!s.jumped(second, 106, false, false));
        CHECK(!s.jumped(second, 108, false, false));
        CHECK(s.jumped(first, 110, false, false));  // and back
        CHECK(!s.jumped(second, 112, false, false));  // (right after a cut there is no step to go by)
        CHECK(!s.jumped(second, 114, false, false));
        CHECK(!s.jumped(first, 120, false, false));  // (after a wait: nothing is blended there)
    }
    // A path of steps {units, degrees}, a scene every `gap` frames: how many are taken for cuts.
    using Steps = std::vector<std::pair<double, double>>;
    const auto jumps = [](const Steps& steps, uint64_t gap, bool by_hand) {
        CameraSteps s;
        double eye = 0, way = 0;
        uint64_t at = 10;
        int n = 0;
        const auto next = [&] {
            const double r = way * 3.14159265358979323846 / 180, c = std::cos(r), q = std::sin(r);
            // (row vectors: a point p is drawn at p r + t, so t = -eye r)
            const Camera cam{{{c, 0, -q}, {0, 1, 0}, {q, 0, c}}, {-eye * c, 0, eye * q}};
            n += s.jumped(cam, at += gap, false, by_hand);
        };
        next(), next(), next();
        for (const auto& [units, degrees] : steps) eye += units, way += degrees, next();
        return n;
    };
    // The game's own moves, as quick as they get: none.
    // A character speaks in Phantom Hourglass, and the camera glides over to her.
    CHECK(jumps({{0, 0}, {0, 0}, {0.039, 0.08}, {0.256, 0.49}, {0.705, 1.3}, {1.306, 2.21}, {1.837, 2.72},
                 {2.193, 2.78}, {2.439, 2.59}, {2.503, 2.23}, {2.444, 1.86}, {2.212, 1.45}, {1.857, 1.08},
                 {1.335, 0.71}, {0.734, 0.38}, {0.276, 0.14}}, 2, false) == 0);
    // Astrid, the quickest start.
    CHECK(jumps({{0, 0}, {0.048, 0.02}, {0.376, 0.15}, {0.941, 0.41}, {1.463, 0.65}, {1.877, 0.95}, {2.158,
                 1.24}, {2.352, 1.58}, {2.394, 1.93}, {2.358, 2.31}, {2.169, 2.59}}, 2, false) == 0);
    // A shot that pans in Spirit Tracks.
    CHECK(jumps({{0, 0.84}, {0, 0.98}, {0, 1.13}, {0, 1.32}, {0, 1.49}, {0, 1.77}, {0, 2}, {0, 2.38}, {0, 2.74},
                 {0, 3.14}, {0, 3.73}, {0, 4.26}, {0, 4.99}, {0, 5.67}, {0, 6.43}, {0, 7.14}, {0, 7.6}, {0,
                 7.77}, {0, 7.78}, {0, 7.24}, {0, 6.8}, {0, 5.93}, {0, 5.24}, {0, 4.44}, {0, 3.66}, {0, 3.08},
                 {0, 2.49}, {0, 1.98}, {0, 1.49}}, 2, false) == 0);
    // Fraaz, closing in.
    CHECK(jumps({{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0.069, 0.44}, {0.208, 1.31},
                 {0.338, 2.05}, {0.457, 2.65}, {0.568, 3.1}, {0.664, 3.34}, {0.75, 3.44}, {0.835, 3.44}, {0.897,
                 3.29}, {0.951, 3.07}, {1.013, 2.86}, {1.069, 2.64}, {1.116, 2.37}, {1.154, 2.14}, {1.182,
                 1.89}, {1.212, 1.71}, {1.214, 1.47}, {1.216, 1.32}, {1.208, 1.15}, {1.192, 1}, {1.164, 0.88},
                 {1.124, 0.75}, {1.075, 0.65}}, 2, false) == 0);
    // The stick looks round from the train.
    CHECK(jumps({{0.028, 0}, {0.028, 0}, {0.028, 0}, {0.028, 0}, {0.059, 1.97}, {0.08, 2.94}, {0.09, 3.4},
                 {0.097, 3.68}, {0.1, 3.79}, {0.101, 3.79}, {0.093, 3.42}}, 2, false) == 0);
    // A fish pulls in Phantom Hourglass: the camera turns on the spot, quickly from the start.
    CHECK(jumps({{0, 0}, {0.027, 6.38}, {0.032, 8.22}, {0.04, 9.33}, {0.045, 10.91}, {0.051, 11.05}, {0.048, 11.45},
                 {0.011, 19.95}, {0.035, 15.04}, {0.048, 10.08}, {0.053, 6.75}}, 2, false) == 0);
    // Stagnox: to another shot, which then settles.
    CHECK(jumps({{0.15, 0}, {0.15, 0}, {0.15, 0}, {1.193, 6.35}, {0.302, 0}, {0.181, 0}, {0.109, 0}}, 2, false) == 1);
    // The free camera is at full speed at once. By the player's hand that is a move; the game's own would be a cut.
    const Steps free = {{1.91, 5.2}, {1.91, 5.2}, {1.91, 5.2}, {0, 0}, {1.91, 5.2}};
    CHECK(jumps(free, 2, true) == 0);
    CHECK(jumps(free, 2, false) == 2);
    // A camera that moves, and then is somewhere else.
    CHECK(jumps({{0.3, 0}, {0.35, 0}, {0.4, 0}, {3.5, 2}, {0, 0}}, 2, false) == 1);
    // A scene a frame: half the step, the same speed.
    CHECK(jumps({{0.4, 1}, {0.9, 2}, {1.2, 2.5}, {1.2, 2.5}}, 1, false) == 0);
    CHECK(jumps({{2.0, 1}}, 1, false) == 1);
    CHECK(jumps({{0, 12}}, 2, false) == 1);  // turned on the spot
}

int main() {
    test_param_counts();
    test_same_opcodes_blend();
    test_blend_fraction();
    test_camera_cut();
    test_cut_close_by();
    test_teleport();
    test_chunk_alignment();
    test_chunk_alignment_sprites();
    test_rotation_slerp();
    test_rotation_with_scale();
    test_rotation_snap();
    test_degenerate_falls_back();
    test_camera_stays_element_wise();
    test_identical_scenes();
    test_projection_aspect_cut();
    test_projection_fov_cut();
    test_projection_zoom_blended();
    test_repeated_chunks_frustum_shift();
    test_repeated_view_model_first_culled();
    test_camera_preserved_when_first_object_culled();
    test_texcoord_slide();
    test_texcoord_jump();
    test_texcoord_wraps_short_way();
    test_halfway_appearing();
    test_halfway_vanishing();
    test_halfway_replaced();
    test_halfway_unsafe_gap_left();
    test_halfway_vanishing_popped();
    test_halfway_vanishing_skinned();
    test_one_leaves_as_its_like_enters();
    test_row_with_whole_matrices_camera_turns();
    test_many_alike_stand_still();
    test_drawn_in_another_order();
    test_puff_of_smoke_gone();
    test_unsure_pairs_not_blended();
    test_first_shadow_gone();
    test_pacer_even_pace();
    test_pacer_restarts();
    test_camera_turn_far_from_origin();
    test_camera_loaded_again();
    test_cut_transition();
    test_cut_transition_aimed();
    test_row_of_statues_chunk_pairs();
    test_shadows_stay_under_trees();
    test_identity_before_camera();
    test_other_sides_drawn();
    test_next_tree_does_not_slide();
    test_bone_written_another_way();
    test_flame_stays_in_its_bowl();
    test_next_figure_keeps_her_bones();
    test_pieces_of_another_mine();
    {
        using namespace ntr::gx;
        // Pairs cache produces identical blended output across sub-frames and consecutive scenes.
        const auto a = scene(0, {{1, 0x1000}});
        const auto b = scene(0x2000, {{1, 0x2000}});
        std::vector<Entry> out1 = b, out2 = b;
        Pairs cache;
        const Blend r1 = blend(a, b, out1, 1, 3);
        const Blend r2 = blend(a, b, out2, 1, 3, &cache);
        CHECK(r1.blended == r2.blended && out1.size() == out2.size());
        for (size_t i = 0; i < out1.size(); i++) CHECK(out1[i].param == out2[i].param);
        std::vector<Entry> out3 = b;
        const Blend r3 = blend(a, b, out3, 2, 3, &cache);
        CHECK(r3.blended == r2.blended && param(out3, 0x1C, 0) != param(out2, 0x1C, 0));
    }
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("all tests passed");
    return 0;
}
