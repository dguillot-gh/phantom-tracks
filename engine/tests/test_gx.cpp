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

// Water: a texture scrolled by the texture matrix's translation (s and t, 1/4096 of 1/16 texel: 0x10000 a texel).
std::vector<Entry> water(int32_t s, int32_t t, uint32_t tex, int32_t scale = 0x1000) {
    std::vector<Entry> e;
    const auto add = [&](uint8_t op, uint32_t p) { e.push_back({op, p}); };
    add(0x10, 2);
    const uint32_t camera[12] = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000, 0, 0, 0};
    for (uint32_t p : camera) add(0x17, p);
    add(0x29, 1);
    add(0x2A, tex);
    add(0x2B, 0);
    add(0x10, 3);
    const uint32_t m[16] = {uint32_t(scale), 0, 0, 0, 0, 0x1000, 0, 0, 0, 0, 0x1000, 0, uint32_t(s), uint32_t(t), 0,
                            0x1000};
    for (uint32_t p : m) add(0x16, p);
    add(0x10, 2);
    add(0x40, 0);
    for (int v = 0; v < 3; v++) add(0x22, 0), add(0x23, 0x00100010), add(0x23, 0x10);
    add(0x41, 0);
    add(0x50, 0);
    return e;
}

// Texture parameters: coordinates moved by the texture matrix (mode 1), 16-colour, width and height 8 << w, 8 << h
// texels, repeated (mirrored with `mirror_t`).
uint32_t teximage(int w, int h, bool repeat = true, bool mirror_t = false) {
    return 1u << 30 | 3u << 26 | uint32_t(h) << 23 | uint32_t(w) << 20 | (mirror_t ? 1u << 19 : 0) |
           (repeat ? 3u << 16 : 0);
}

// Whether two streams are the same, command for command and parameter for parameter.
bool same_entries(const std::vector<Entry>& x, const std::vector<Entry>& y) {
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); i++)
        if (x[i].op != y[i].op || x[i].param != y[i].param) return false;
    return true;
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

void test_texture_scroll() {
    // A texture scrolling 6 texels a step: halfway is 3 texels on.
    const auto a = water(0x100000, 0, teximage(4, 4)), b = water(0x160000, 0, teximage(4, 4));
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x130000);
}

void test_texture_wrap() {
    // The same across the wrap of a 128-texel texture (126 texels, then 4): it keeps going forward (the translation
    // passes 128 texels, which shows the same), not 61 texels back.
    const auto a = water(0x7E0000, 0, teximage(4, 4)), b = water(0x40000, 0, teximage(4, 4));
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x810000);
    out = b;
    ntr::gx::blend(a, b, out, 1, 3);
    CHECK(param(out, 0x16, 0, 12) == 0x800000);
}

void test_texture_wrap_mirrored() {
    // Down a 64-texel texture repeated mirrored (it repeats every 128 texels): from 127 texels to 1 is 2 on.
    const auto a = water(0, 0x7F0000, teximage(4, 3, true, true)), b = water(0, 0x10000, teximage(4, 3, true, true));
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 13) == 0x800000);
}

void test_texture_no_repeat() {
    // A texture that does not repeat has no wrap: a small step blends as it is; what would be a wrap of a repeating
    // texture (127.5 texels to 0.5) is a jump, left as in the new scene.
    const uint32_t clamped = teximage(4, 4, false);
    auto a = water(0x100000, 0, clamped), b = water(0x108000, 0, clamped);
    auto out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x104000);
    a = water(0x7F8000, 0, clamped), b = water(0x8000, 0, clamped);
    out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x8000);
    // The same on a repeating texture is the wrap: a texel on.
    a = water(0x7F8000, 0, teximage(4, 4)), b = water(0x8000, 0, teximage(4, 4));
    out = b;
    ntr::gx::blend(a, b, out, 1, 2);
    CHECK(param(out, 0x16, 0, 12) == 0x800000);
}

void test_texture_clamped_scroll() {
    // An effect sliding a texture that does not repeat (32 texels) by 2.2 texels a step: a scroll, blended.
    const auto a = water(0, 0x100000, teximage(2, 2, false)), b = water(0, 0x123380, teximage(2, 2, false));
    auto out = b;
    const auto r = ntr::gx::blend(a, b, out, 1, 2);
    CHECK(r.snapped == 0);
    CHECK(param(out, 0x16, 0, 13) == 0x1119C0);
}

void test_texture_jumps_snap() {
    // A texture that jumps rather than scrolls is left as it is in the new scene: a flipbook cell on a texture that
    // does not repeat, half a repeating texture, a texture scale reset.
    const auto check_snaps = [](const std::vector<Entry>& a, const std::vector<Entry>& b) {
        auto out = b;
        const auto r = ntr::gx::blend(a, b, out, 1, 2);
        CHECK(r.snapped == 1);
        CHECK(same_entries(out, b));
    };
    check_snaps(water(0, 0, teximage(3, 3, false)), water(0x200000, 0, teximage(3, 3, false)));
    check_snaps(water(0, 0, teximage(3, 3)), water(0x200000, 0, teximage(3, 3)));
    check_snaps(water(0, 0, teximage(3, 3), 0x4000), water(0, 0, teximage(3, 3), 0x1000));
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
    test_texture_scroll();
    test_texture_wrap();
    test_texture_wrap_mirrored();
    test_texture_no_repeat();
    test_texture_clamped_scroll();
    test_texture_jumps_snap();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::puts("all tests passed");
    return 0;
}
