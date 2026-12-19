// Unit tests for frame interpolation's GX stream matching and blending (runtime/src/gx_match.cpp), on synthetic
// command streams.
#include <algorithm>
#include <array>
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
    const auto b = scene(0x2000, {{1, 0x3000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 2);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);  // camera halfway
    CHECK(param(out, 0x1C, 0) == 0x2000);     // object halfway
    CHECK(param(out, 0x17, 0, 0) == 0x1000);  // unchanged parameters stay
}

void test_blend_fraction() {
    const auto a = scene(0, {{1, 0}});
    const auto b = scene(0x3000, {{1, -0x3000}});
    auto out = b;
    ntr::gx::blend(a, b, out, 2, 3);  // two thirds of the way from a to b
    CHECK(param(out, 0x17, 0, 9) == 0x2000);
    CHECK(int32_t(param(out, 0x1C, 0)) == -0x2000);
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
    const auto b = scene(0x2000, {{1, 0x41000}, {2, 0x3000}});  // object 1 jumped 64 units
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x1C, 0) == 0x41000);  // snaps
    CHECK(param(out, 0x1C, 1) == 0x2000);   // the others still blend
    CHECK(param(out, 0x17, 0, 9) == 0x1000);
}

void test_chunk_alignment() {
    // An object appears between two others: the opcode sequences differ, the common objects still line up.
    const auto a = scene(0, {{1, 0x1000}, {2, 0x1000}});
    const auto b = scene(0, {{1, 0x3000}, {3, 0x5000}, {2, 0x7000}});
    CHECK(!ntr::gx::same_opcodes(a, b));
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(r.blended == 2);
    CHECK(param(out, 0x1C, 0) == 0x2000);  // object 1
    CHECK(param(out, 0x1C, 1) == 0x5000);  // the new object as it is
    CHECK(param(out, 0x1C, 2) == 0x4000);  // object 2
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
    const auto b = scene(0x2000, {{2, 0x3000}});
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(!r.cut);
    CHECK(param(out, 0x17, 0, 9) == 0x1000);  // camera still blended
    CHECK(param(out, 0x1C, 0) == 0x2000);     // object 2 still blended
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
    const auto b = scene(0x2000, {{1, 0x3000}, {2, 0x5000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(!r.cut);
    CHECK(r.dropped == 1 && r.restored == 0);
    CHECK((drawn(early) == std::vector<uint32_t>{1}));
    CHECK(count_op(early, 0x23) == 1);         // (one vertex: object 1's)
    CHECK(param(early, 0x1C, 1) == 0x5000);    // object 2's matrix commands kept
    CHECK(param(early, 0x1C, 0) == 0x1800);    // object 1 still blended, a quarter of the way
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
    const auto b = scene(0x2000, {{1, 0x3000}});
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

// An older thing that cannot be drawn in the newer stream exactly (here it sets a material, state the next chunk
// would inherit): its gap is left as it is, so the newer thing is not hidden either (it would blink).
void test_halfway_unsafe_gap_left() {
    auto a = scene(0, {{1, 0x1000}, {7, 0x5000}});
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].op == 0x29 && a[i].param == 7) {
            a.insert(a.begin() + ptrdiff_t(i) + 1, Entry{0x30, 0x7FFF7FFF});
            break;
        }
    const auto b = scene(0x2000, {{1, 0x3000}, {8, 0x5000}});
    auto early = b;
    const auto r = ntr::gx::blend(a, b, early, 1, 4);
    CHECK(r.restored == 0 && r.dropped == 0);
    CHECK(early.size() == b.size());
    CHECK((drawn(early) == std::vector<uint32_t>{1, 8}));
    CHECK(param(early, 0x1C, 0) == 0x1800);  // the rest still blended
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

// Phantom Hourglass's sea with its camera turning (two scenes dumped from the game): the ship, close to the camera and
// far from the world's origin, stays where the exact blend puts it, to a small part of a DS pixel. (Blending each
// element with its own rounding moved it by up to 0.75 pixels.)
void test_turning_camera_far_from_origin() {
    const uint32_t ca[12] = {0xfffffafb, 0x000000f4, 0x00000f2a, 0, 0x00000ff8, 0xfffffeff, 0xfffff0cf, 0xffffffaf, 0xfffffafd,
                             0x0005667b, 0xffffe0d8, 0xfffe57bc};
    const uint32_t cb[12] = {0xfffffa73, 0x00000109, 0x00000ef8, 0, 0x00000ff6, 0xfffffee5, 0xfffff0fe, 0xffffff9e, 0xfffffa77,
                             0x00057395, 0xffffe1a5, 0xfffe896f};
    const auto matrix = [](const uint32_t* c, bool four) {
        std::vector<Entry> e = {{0x10, 2}};
        for (int p = 0; p < 12; p++) {
            e.push_back({uint8_t(four ? 0x16 : 0x17), c[p]});
            if (four && p % 3 == 2) e.push_back({0x16, p == 11 ? 0x1000u : 0u});
        }
        return e;
    };
    const double ship[3][3] = {{51.115, -0.156, 74.024}, {50.809, 0.080, 73.968}, {48.0, 0.5, 70.0}};  // (the last: 5 units ahead)
    const auto shown = [](const double* m, const double* w, double* at) {  // as the game projects it, in DS pixels
        double v[3];
        for (int k = 0; k < 3; k++) v[k] = w[0] * m[k] + w[1] * m[3 + k] + w[2] * m[6 + k] + m[9 + k];
        at[0] = 128 + 128 * (0x1284 / 4096.0) * v[0] / -v[2];
        at[1] = 96 - 96 * (0x18af / 4096.0) * v[1] / -v[2];
    };
    for (const bool four : {false, true})
        for (const auto& [num, den] : {std::pair{1, 2}, std::pair{1, 3}, std::pair{2, 3}, std::pair{1, 4}, std::pair{3, 4}}) {
            const std::vector<Entry> a = matrix(ca, four), b = matrix(cb, four);
            std::vector<Entry> out = b;
            const auto r = ntr::gx::blend(a, b, out, num, den);
            CHECK(r.blended > 0 && r.snapped == 0 && !r.cut);
            double got[12], exact[12];
            for (int p = 0; p < 12; p++) {
                const size_t i = 1 + size_t(four ? p / 3 * 4 + p % 3 : p);
                got[p] = int32_t(out[i].param) / 4096.0;
                exact[p] = (int32_t(ca[p]) + (double(int32_t(cb[p])) - int32_t(ca[p])) * num / den) / 4096.0;
                if (p < 9) CHECK(std::abs(got[p] - exact[p]) <= 0.51 / 4096);  // (the turn itself element by element)
            }
            if (four)
                for (const size_t w : {size_t(4), size_t(8), size_t(12), size_t(16)}) CHECK(out[w].param == b[w].param);
            for (const auto& s : ship) {
                double x[2], y[2];
                shown(got, s, x);
                shown(exact, s, y);
                CHECK(std::abs(x[0] - y[0]) < 0.08 && std::abs(x[1] - y[1]) < 0.08);
            }
        }
}

int main() {
    test_param_counts();
    test_same_opcodes_blend();
    test_blend_fraction();
    test_camera_cut();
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
    test_pacer_even_pace();
    test_pacer_restarts();
    {
        using namespace ntr::gx;
        // Pairs cache produces identical blended output across sub-frames and consecutive scenes.
        const auto a = scene(0, {{1, 0x1000}});
        const auto b = scene(0x2000, {{1, 0x3000}});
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
    test_turning_camera_far_from_origin();
    {
        // A 2-degree turn 720 units from the origin moves the raw view translation by ~25 units (> 16),
        // which used to trigger a false camera cut. The eye itself barely moved, so it must blend (!cut).
        auto cam_scene = [](double yaw_deg, double eye_x) {
            const double r = yaw_deg * 3.14159265358979323846 / 180.0;
            const double c = std::cos(r), s = std::sin(r);
            const double ex = eye_x, ez = 0.0;
            const double tx = -(ex * c + ez * (-s));
            const double tz = -(ex * s + ez * c);
            const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096.0))); };
            std::vector<Entry> e;
            e.push_back({0x10, 2});
            const uint32_t m[12] = {fx(c), 0, fx(s), 0, 0x1000, 0, fx(-s), 0, fx(c), fx(tx), 0, fx(tz)};
            for (uint32_t p : m) e.push_back({0x17, p});
            e.push_back({0x29, 1});
            e.push_back({0x40, 0});
            e.push_back({0x23, 0x00100010});
            e.push_back({0x23, 0x10});
            e.push_back({0x41, 0});
            return e;
        };
        const auto a = cam_scene(0.0, 720.0);
        const auto b = cam_scene(2.0, 720.0);
        auto out = b;
        CHECK(!ntr::gx::blend(a, b, out, 1, 2).cut);
        // An actual eye teleport (> 16 units) must still cut.
        const auto c = cam_scene(0.0, 750.0);
        out = c;
        CHECK(ntr::gx::blend(a, c, out, 1, 2).cut);
    }
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("all tests passed");
    return 0;
}
