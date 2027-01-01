// The low camera (a trial, off by default): outdoors the free camera (free_camera.hpp) comes down behind Link with a
// wider lens, and nothing of the map stands between it and him. Pure: no game memory (engine/tests/test_low_camera.cpp);
// a game gives it its camera, Link's place and the triangles Link walks on and bumps into (games/st: st_low_camera.hpp).
//
// The DS cameras look from far away through a narrow lens (Spirit Tracks: 12 degrees from top to bottom, 29 units off).
// A wider lens from nearer keeps Link as tall in the picture (distance * tan(half the lens) stays), and shows the land
// behind him. Half the lens stays below the angle it looks down by, so the top of the picture is at the horizon at most:
// the games have no sky there.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace ntr::lowcam {

constexpr float kDeg = 0.0174533f;
constexpr float kHalfLens = 21 * kDeg;   // half of the lens, top to bottom
constexpr float kPitch = 25 * kDeg;      // how steep it looks down with the right stick at rest...
constexpr float kPitchLow = 20 * kDeg;   // ...and all the way down
constexpr float kPitchHigh = 58 * kDeg;  // ...and up
constexpr float kFocusUp = 1.1f;         // it looks at this much above Link's feet
constexpr float kHeadUp = 1.3f;          // what has to stay in sight: his head
constexpr float kGap = 0.35f;            // kept between the camera and what it stopped at
constexpr float kNearest = 3.2f;         // never nearer to Link than this

struct Vec {
    float x = 0, y = 0, z = 0;
};
inline Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// The solid triangles of the map, and how far a way through them is free.
class Walls {
public:
    void clear() { tri_.clear(); }
    void add(Vec a, Vec b, Vec c) { tri_.push_back({a, b - a, c - a}); }
    size_t size() const { return tri_.size(); }
    // From `from` towards `to`: the part of the way (0..1) up to the first triangle, either side of it; 1: all free.
    float free_part(Vec from, Vec to) const {
        const Vec d = to - from;
        float best = 1.0f;
        for (const Tri& t : tri_) {
            const Vec p = cross(d, t.e2);
            const float det = dot(t.e1, p);
            if (std::fabs(det) < 1e-7f) continue;
            const float inv = 1.0f / det;
            const Vec s = from - t.a;
            const float u = dot(s, p) * inv;
            if (u < 0.0f || u > 1.0f) continue;
            const Vec q = cross(s, t.e1);
            const float v = dot(d, q) * inv;
            if (v < 0.0f || u + v > 1.0f) continue;
            const float at = dot(t.e2, q) * inv;
            if (at > 1e-4f && at < best) best = at;
        }
        return best;
    }

private:
    struct Tri {
        Vec a, e1, e2;
    };
    std::vector<Tri> tri_;
};

// The way back from Link to a camera that stands at `yaw` round him (0 = +z, pi/2 = +x) and looks down by `pitch`.
inline Vec back(float pitch, float yaw) {
    return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
}

// How far the camera may be from `focus` at this pitch and yaw, up to `want`: seen from Link's head, in the middle and a
// little to either side (the picture's near edge has a width), less the gap.
inline float room(const Walls& w, Vec focus, Vec head, float pitch, float yaw, float want) {
    const Vec b = back(pitch, yaw), side{std::cos(yaw) * kGap, 0, -std::sin(yaw) * kGap};
    const Vec to = focus + b * (want + kGap);
    float part = w.free_part(head, to);
    part = std::min(part, w.free_part(head, to + side));
    part = std::min(part, w.free_part(head, to - side));
    return part >= 1.0f ? want : std::max(0.0f, part * (want + kGap) - kGap);
}

struct View {
    float pitch = kPitch, dist = 0;
};

// The lowest view from `pitch` up that leaves most of the distance; else the one that leaves the most of it. (A wall
// behind Link: the camera looks over it, as the game's own does; under a cliff it comes nearer.)
inline View clear_view(const Walls& w, Vec focus, Vec head, float pitch, float yaw, float want) {
    View best{pitch, -1.0f};
    for (float p = pitch;; p += 7 * kDeg) {
        p = std::min(p, std::max(pitch, kPitchHigh));
        const float d = room(w, focus, head, p, yaw, want);
        if (d >= 0.6f * want) return {p, d};
        if (d > best.dist + 0.1f) best = {p, d};
        if (p >= kPitchHigh) break;
    }
    best.dist = std::max(best.dist, std::min(want, kNearest));
    return best;
}

// The pitch the right stick's height (free_camera.hpp, -1..1) asks for.
inline float pitch_of(float h) {
    h = std::max(-1.0f, std::min(1.0f, h));
    return h < 0 ? kPitch + h * (kPitch - kPitchLow) : kPitch + h * (kPitchHigh - kPitch);
}

// What the game's camera has, and what it gets instead.
struct Shot {
    Vec pos, look;
    float half_lens = 0;  // radians
};

// Eases between the game's camera and the low one, and round what is in the way. One step for each camera update.
class LowCamera {
public:
    void reset() { *this = LowCamera(); }
    // `weight`: 0 the game's own shot, 1 the low one. `turn`: the free camera's turn. False: nothing to change.
    bool step(const Shot& game, Vec link, float turn, float height, float weight, const Walls& walls, Shot& out) {
        if (weight < 0.002f) {
            have_ = false;
            return false;
        }
        const Vec d = game.pos - game.look;
        const float n = std::sqrt(dot(d, d));
        if (n < 0.5f || d.y <= 0.05f * n || game.half_lens < 0.01f || game.half_lens > 1.2f) return false;
        const float pitch0 = std::asin(d.y / n), yaw = std::atan2(d.x, d.z) + turn;
        const Vec jump = link - link_;
        if (!have_ || dot(jump, jump) > 9.0f) foot_ = link, settled_ = false;  // (another place: no flight there)
        link_ = link;
        foot_.x = link.x, foot_.z = link.z, foot_.y += (link.y - foot_.y) * 0.25f;  // (steps and jumps: softly)
        const Vec focus = foot_ + Vec{0, kFocusUp, 0}, head = foot_ + Vec{0, kHeadUp, 0};
        const float want = n * std::tan(game.half_lens) / std::tan(kHalfLens);
        const View v = clear_view(walls, focus, head, pitch_of(height), yaw, want);
        if (!settled_) now_ = v, settled_ = true;
        now_.pitch += (v.pitch - now_.pitch) * (v.pitch > now_.pitch ? 0.16f : 0.05f);  // (up quickly, down slowly)
        now_.dist += (v.dist - now_.dist) * (v.dist < now_.dist ? 0.18f : 0.05f);  // (in quickly, out slowly)
        // (On the way up over a low wall it may cover him for a moment: better than a jump in to him and out again.)
        have_ = true;
        const float w = std::min(1.0f, weight);
        const float pitch = pitch0 + (now_.pitch - pitch0) * w;
        const float tan0 = std::tan(game.half_lens), t = tan0 * std::pow(std::tan(kHalfLens) / tan0, w);
        const float dist = n * std::pow(now_.dist / n, w);
        out.look = game.look + (focus - game.look) * w;
        out.pos = out.look + back(pitch, yaw) * dist;
        out.half_lens = std::atan(t);
        return true;
    }
    const View& view() const { return now_; }

private:
    bool have_ = false, settled_ = false;
    Vec foot_, link_;
    View now_;
};

// TRIAL ONLY, for test pictures: a fixed view from Link's eyes, from the file the PT_EYE_VIEW variable names: "UP AHEAD PITCH
// YAW HALF [SKY]": how far above his feet and before him, degrees down and round (0 = +z), half the lens in degrees, the
// colour behind everything (15 bits, as the DS has it). Read again
// twice a second. Without the variable nothing happens.
struct EyeTest {
    bool on = false;
    float up = 0, ahead = 0, pitch = 0, yaw = 0, half = 0;
    int sky = -1;
    bool shot(Vec link, Shot& out) const {
        if (!on) return false;
        const Vec b = back(pitch * kDeg, yaw * kDeg + 3.14159265f);
        out.pos = link + Vec{std::sin(yaw * kDeg) * ahead, up, std::cos(yaw * kDeg) * ahead};
        out.look = out.pos - b * 4.0f, out.half_lens = half * kDeg;
        return true;
    }
};
inline const EyeTest& eye_test() {
    static EyeTest v;
    static const char* const path = std::getenv("PT_EYE_VIEW");
    static int wait = 0;
    if (!path || --wait > 0) return v;
    wait = 30;
    EyeTest n;
    if (std::FILE* f = std::fopen(path, "r")) {
        n.on = std::fscanf(f, "%f %f %f %f %f %d", &n.up, &n.ahead, &n.pitch, &n.yaw, &n.half, &n.sky) >= 5 && n.half > 2 &&
               n.half < 60 && std::fabs(n.pitch) < 80;
        std::fclose(f);
    }
    return v = n;
}

// The camera matrix (Q12 rows of right, up, back, then the position in camera space) for a shot; false: straight down.
inline bool matrix(const Shot& s, int32_t m[12]) {
    Vec b = s.pos - s.look;
    const float n = std::sqrt(dot(b, b));
    if (n < 1e-4f) return false;
    b = b * (1.0f / n);
    Vec r{b.z, 0, -b.x};
    const float rl = std::sqrt(dot(r, r));
    if (rl < 1e-4f) return false;
    r = r * (1.0f / rl);
    const Vec u = cross(b, r), ax[3] = {r, u, b};
    for (int j = 0; j < 3; j++) {
        m[j] = int32_t(std::lround(ax[j].x * 4096)), m[3 + j] = int32_t(std::lround(ax[j].y * 4096));
        m[6 + j] = int32_t(std::lround(ax[j].z * 4096)), m[9 + j] = int32_t(std::lround(-dot(ax[j], s.pos) * 4096));
    }
    return true;
}

}  // namespace ntr::lowcam
