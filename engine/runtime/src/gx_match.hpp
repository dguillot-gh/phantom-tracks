// Matching and blending GX command streams (frame interpolation, see gx_stream.hpp). No melonDS dependency, so it is
// unit tested on its own (tests/test_gx.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace ntr::gx {

// One GX command FIFO entry. A command with n parameters takes n entries (at least one), all with its opcode.
struct Entry {
    uint8_t op;
    uint32_t param;
};

// Parameters each GX command takes (0 for unknown opcodes).
inline constexpr std::array<uint8_t, 256> kParamCounts = [] {
    std::array<uint8_t, 256> n{};
    for (int op : {0x10, 0x12, 0x13, 0x14, 0x20, 0x21, 0x22, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x30, 0x31,
                   0x32, 0x33, 0x40, 0x50, 0x60, 0x72})
        n[size_t(op)] = 1;
    n[0x16] = n[0x18] = 16;
    n[0x17] = n[0x19] = 12;
    n[0x1A] = 9;
    n[0x1B] = n[0x1C] = 3;
    n[0x23] = 2;
    n[0x34] = 32;
    n[0x70] = 3;
    n[0x71] = 2;
    return n;
}();
inline int param_count(uint8_t op) { return kParamCounts[op]; }
inline int entry_count(uint8_t op) { return kParamCounts[op] > 1 ? kParamCounts[op] : 1; }
inline bool is_matrix_op(uint8_t op) { return op >= 0x10 && op <= 0x1C; }
// Commands that load or multiply a matrix with parameters from the stream (what interpolation blends).
inline bool is_matrix_param_op(uint8_t op) { return op >= 0x16 && op <= 0x1C; }
// Vertex data: colour, normal, texture coordinates, positions.
inline bool is_vertex_op(uint8_t op) { return op >= 0x20 && op <= 0x28; }

bool same_opcodes(const std::vector<Entry>& a, const std::vector<Entry>& b);

// A run of commands drawn with one matrix setup: it starts where the stream sets the matrix mode or loads or restores
// a matrix after something that was not matrix work. Its key covers the opcodes and the polygon/texture attributes its
// vertex lists are drawn with (not the alpha or polygon ID, which change as an object fades or as others come and go
// before it), so the same object drawn in two scenes gets the same key even when its matrices (or vertices) moved.
struct Chunk {
    uint64_t key = 0;
    uint64_t shape = 0;  // the key without the textures and palettes: the same object with another texture
    uint64_t model = 0;  // its vertices
    uint64_t look = 0;   // its vertices and what they are drawn with, whatever the commands before them
    size_t first = 0, entries = 0;
    size_t head = 0;  // up to its last vertex (0: it has none); what follows sets up the next thing and is not in the key
    // Spatial summary of matrix commands in this chunk (in 1.19.12 fixed point), used by align() to tell repeated
    // identical-key models apart (e.g. grass tufts when one enters or leaves the frustum).
    bool has_pose = false;
    std::array<int32_t, 9> linear = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000};
    int64_t tx = 0, ty = 0, tz = 0;
    // Where its first vertex list stands in the world (its matrix with the scene's camera taken out), when known.
    bool placed = false;
    std::array<float, 9> world_linear = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::array<float, 3> world = {0, 0, 0};
    // The same for a chunk that draws nothing itself (head 0) but stores matrices for what comes after it, a figure's
    // skeleton: where the first of them stands.
    bool sets_up = false;
    std::array<float, 3> root = {0, 0, 0};
};
std::vector<Chunk> chunks(const std::vector<Entry>& e);

// Chunks of `a` and `b` that line up: the longest common subsequence of their keys (weighted by size), as pairs of
// indices. Empty when the scenes are too large to align.
std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b);

// The chunks of streams `a` and `b` that are the same object, whatever order the game drew them in: each chunk is
// known by its model (its vertex data) and where it stands in the world (its first draw's origin, the scene's camera
// taken out). Chunks of the same shape, size and model closer than half a unit are paired, nearest first; the rest
// keep the pairing by order (align(), or the same index for the same opcodes), leaving out chunks known to be
// different objects (a row of statues). Returns pairs (a's chunk, b's chunk) in b's order.
// With `found` / `placed`: how many of b's chunks were found again by place, of how many with a place.
std::vector<std::pair<size_t, size_t>> chunk_pairs(const std::vector<Entry>& a, const std::vector<Entry>& b,
                                                   const std::vector<Chunk>& ca, const std::vector<Chunk>& cb,
                                                   size_t* found = nullptr, size_t* placed = nullptr);

// A camera as the DS loads it: a point p is drawn at p r + t.
struct Camera {
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double t[3] = {0, 0, 0};
};
// The scene's camera (its first whole load in a position mode). False when it has none.
bool scene_camera(const std::vector<Entry>& e, Camera& c);
// Whether the camera jumped from `a` to `b` (a cut: blend does not blend across it): its eye moved more than 16 units
// (as `b` sees it), or an element of its 3x3 part more than 0.5 (a turn of some 30 degrees). (Not its translation as
// loaded, which moves by the eye's distance from the world's origin times the turn.)
bool camera_cut(const std::vector<Entry>& a, const std::vector<Entry>& b);
// For a log: whether the lens jumped, and how tall the picture is a unit away (0: no perspective).
bool lens_cut(const std::vector<Entry>& a, const std::vector<Entry>& b);
double lens_height(const std::vector<Entry>& e);
// The share of b's objects (chunks with a place) found again where they were in `a`, in the world (0 to 1): high when
// a cut stays in the same place, about 0 across a fade to somewhere else.
double same_place(const std::vector<Entry>& a, const std::vector<Entry>& b);
// A camera `s` (0 to 1) of the way from `a` to `b`, each turning about the point it looks at (straight ahead at view
// depth `depth_a` / `depth_b`): the rotation along the shortest arc, the point looked at and its depth in straight lines.
Camera camera_between(const Camera& a, double depth_a, const Camera& b, double depth_b, double s);
// A camera `s` (0 to 1) of the way from `a` to `b` keeping what each looks at (`depth` ahead) in view: the eye and
// that point each go in a straight line, the up from the rotation along the shortest arc.
Camera camera_look_between(const Camera& a, double depth_a, const Camera& b, double depth_b, double s);
// False when that path would bring the point looked at too close to the eye (a turn about the same spot).
bool camera_look_fits(const Camera& a, double depth_a, const Camera& b, double depth_b);
// How far the camera turns from `a` to `b` (degrees, the shortest arc) and how far its eye moves (world units).
// False when either has no rotation to read.
bool camera_change(const Camera& a, const Camera& b, double& turn, double& moved);
// Tells a cut to a shot from close by from a camera that moves. One step alone does not: the story's first talk in Spirit
// Tracks cuts to a shot 3.8 units and 4 degrees away, and a camera that glides over goes as far in a step. But that one
// gathers speed (the quickest start seen in either game: 0.8 units in a step of two frames), and before a cut the camera
// stood, or moved far less. One of these for each screen's 3D.
class CameraSteps {
public:
    // The next scene's camera. True: out of line with the step before it. `cut`: known for a cut by itself. `by_hand`: the
    // player turns the camera (the free camera: at once at full speed); then a quick step is no cut.
    bool jumped(const Camera& now, uint64_t vblank, bool cut, bool by_hand);
    void reset() { *this = {}; }

private:
    Camera last_;
    uint64_t at_ = 0;
    bool have_ = false, known_ = false;  // (known_: the step before, below, was one of a move, or none)
    double moved_ = 0, turn_ = 0;        // units and degrees a frame
};
// The view-space transform that makes `game` into `want` (for apply_view: p game rot + move = p want).
void view_from(const Camera& game, const Camera& want, double rot[3][3], double move[3]);
// Every whole matrix loaded in a position mode is followed by the view-space affine transform `rot` (3x3, rows) and
// `move` (a point p is then drawn at (p M) rot + move). Identity loads (some particles) stay on screen.
void apply_view(std::vector<Entry>& e, const double rot[3][3], const double move[3]);
// The view depth of what is drawn in the middle of the picture (the train, Link), or NaN.
double middle_depth_of(const std::vector<Entry>& e);

// Blends the matrix parameters of `out` (a copy of `b`) back towards `a` by (den - num) / den, where the two streams
// match (the same opcodes, or aligned chunks). Object matrices (position mode, other than the camera) have their 3x3
// part blended as a rotation along the shortest arc plus a linear scale/shear; everything else is blended
// element-wise. Matrix commands that jumped are left as they are in `b`; if the camera jumped, nothing is blended and
// `cut` is set. Texture coordinates (TEXCOORD) that slid by less than half their polygon's span of the texture are
// blended too, the short way round a repeating texture; ones that jumped further (another picture in the sheet) are
// left as they are in `b`.
// Before half way (num / den < 1/2) what is in one scene only switches at half way, as in LinkFarore's PH-PC-Recomp
// (runtime/src/interp3d.c, render_pair; GPL-2.0-or-later): drawn all through from the newer scene, a thing appearing
// jumped ahead and back at each of the game's own scenes. So the newer scene's vertex lists in chunks that align with
// nothing are left out of `out` (their matrix, colour and texture commands stay, so the state after them is right),
// and the older scene's chunks that align with nothing are put back in where they were, with the state they had.
// That is done gap by gap between aligned chunks, only where it is exact: each older chunk sets its matrix whole, or
// pops back to and pushes again a matrix that aligned chunks pushed in both scenes (a row of trees drawn from the
// camera), restores only matrices that aligned chunks stored in both scenes (the camera), changes no matrix mode,
// stack position or lights, and goes before a newer chunk that sets its matrix whole. Chunks one vertex list runs
// through (a skinned model) are put back together. A gap where it cannot be done is left
// as it is (hiding a newer thing whose older one cannot be drawn would make it blink), and so is a scene whose
// aligned chunks hold less than half of it. `out` then has another length than `b`.
struct Blend {
    size_t blended = 0;   // parameters changed (0: nothing to interpolate)
    size_t snapped = 0;   // matrix commands that jumped, left as they are in `b`
    bool cut = false;
    size_t dropped = 0;   // before half way: the newer scene's vertex lists left out (it alone has them)
    size_t restored = 0;  // before half way: the older scene's chunks drawn (it alone had them)
    bool changed() const { return blended || dropped || restored; }
};
// Cached chunk breakdown, alignment and plan for a pair of scenes (reused across sub-frame blends; the newer scene's
// chunks also for the pair after it).
struct Plan;
struct Pairs {
    const Entry* a = nullptr;
    const Entry* b = nullptr;
    size_t na = 0, nb = 0;
    std::vector<Chunk> ca, cb;
    std::vector<std::pair<size_t, size_t>> pairs;
    std::vector<std::pair<size_t, size_t>> moved;  // the same thing drawn at another point of the stream
    std::shared_ptr<Plan> plan;
};
Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            Pairs* pairs = nullptr);

// When each scene is shown at a high frame rate (Streams::render_between). The game moves its world one step per
// scene but holds about one scene in five for 3 frames instead of 2; timed by the frame, the pictures in between then
// slowed to half speed for those 3 frames, several times a second (a judder that smooth motion makes plain). So the
// shown time is counted in scenes instead: a straight line fitted to when the recent scenes arrived (scene number
// against frame) gives an even clock, and the scene shown is that clock less a delay (in scenes) just long enough that
// the scene it needs has always arrived (about 1.5 scenes). From LinkFarore's PH-PC-Recomp (runtime/src/interp3d.c:
// hist_add, hist_fit, interp3d_show; GPL-2.0-or-later).
class Pacer {
public:
    void reset();
    // A scene arrived: its number (one more than the scene before) and the frame (VBlank) it arrived at.
    void arrived(uint64_t serial, uint64_t frame);
    // The scene to show at moment `x` (in frames: the frame number and how far into it), as a scene number with a
    // fraction (5.25: a quarter of the way from scene 5 to scene 6); `latest` (the newest scene's number) when there is
    // no steady stream of scenes to go on. Call it with moments that go forward.
    double shown(double x, uint64_t latest);
    double delay() const { return dly_; }

private:
    bool fit(double& a, double& rate, double& need) const;
    static constexpr int kHist = 48;
    double hs_[kHist] = {}, hf_[kHist] = {};  // recent scenes: number, and the frame each arrived
    int hn_ = 0, hi_ = 0;
    double dly_ = 0;                          // the delay, in scenes
    double last_x_ = 0, cs_ = -1;             // the last moment shown; the fitted clock, smoothed
};

}  // namespace ntr::gx
