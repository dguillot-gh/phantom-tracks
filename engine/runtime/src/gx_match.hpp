// Matching and blending GX command streams (frame interpolation, see gx_stream.hpp). No melonDS dependency, so it is
// unit tested on its own (tests/test_gx.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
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
// a matrix after something that was not matrix work. Its key covers the opcodes and the polygon/texture attributes
// (not the alpha or polygon ID, which change as an object fades or as others come and go before it), so the same
// object drawn in two scenes gets the same key even when its matrices (or vertices) moved.
struct Chunk {
    uint64_t key = 0;
    uint64_t shape = 0;  // the key without the textures and palettes: the same object with another texture
    size_t first = 0, entries = 0;
    // Spatial summary of matrix commands in this chunk (in 1.19.12 fixed point), used by align() to tell repeated
    // identical-key models apart (e.g. grass tufts when one enters or leaves the frustum).
    bool has_pose = false;
    std::array<int32_t, 9> linear = {0x1000, 0, 0, 0, 0x1000, 0, 0, 0, 0x1000};
    int64_t tx = 0, ty = 0, tz = 0;
};
std::vector<Chunk> chunks(const std::vector<Entry>& e);

// Chunks of `a` and `b` that line up: the longest common subsequence of their keys (weighted by size), as pairs of
// indices. Empty when the scenes are too large to align.
std::vector<std::pair<size_t, size_t>> align(const std::vector<Chunk>& a, const std::vector<Chunk>& b);

// The chunks blended: the aligned ones of the same size, and between two of them, chunks of the same shape and size in
// order (an object whose texture or palette changed between the scenes: Link blinking), which
// were otherwise drawn as in the new scene, a scene ahead of the rest.
std::vector<std::pair<size_t, size_t>> matched_chunks(const std::vector<Chunk>& a, const std::vector<Chunk>& b);

// The chunks of the streams `a` and `b` (chunks(a), chunks(b)) that are the same object, whatever order the game drew
// them in: each chunk is known by its model (its vertex data) and where it stands in the world (its first draw's
// origin, the scene's camera taken out). Chunks of the same shape, size and model closer than half a unit are paired,
// nearest first (a forest: the game hands each slot to another tree every scene as Link walks, and the trees, which
// stand still, are found again wherever they were drawn); the rest keep the pairing by order (matched_chunks, or the
// same index for the same opcodes). As pairs (a's chunk, b's chunk), in b's order.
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
// The share of b's objects (chunks with a place) found again where they were in `a`, in the world (0 to 1): high when
// a cut stays in the same place, about 0 across a fade to somewhere else.
double same_place(const std::vector<Entry>& a, const std::vector<Entry>& b);
// A camera `s` (0 to 1) of the way from `a` to `b`, each turning about the point it looks at (straight ahead at view
// depth `depth_a` / `depth_b`): the rotation along the shortest arc, the point looked at and its depth in straight lines.
Camera camera_between(const Camera& a, double depth_a, const Camera& b, double depth_b, double s);
// A camera `s` of the way from `a` to `b` that keeps looking at what they look at: the eye in a straight line, the point
// looked at (`depth_a` / `depth_b` ahead) in a straight line, aimed at it, its up from the rotation along the shortest arc.
Camera camera_look_between(const Camera& a, double depth_a, const Camera& b, double depth_b, double s);
// Whether camera_look_between suits a transition: the point looked at stays well ahead of the eye all along (not a
// turn about the same spot, where it would pass through the eye and the view would flip).
bool camera_look_fits(const Camera& a, double depth_a, const Camera& b, double depth_b);
// How far the camera turns from `a` to `b` (degrees, the shortest arc) and how far its eye moves (world units).
// False when either has no rotation to read.
bool camera_change(const Camera& a, const Camera& b, double& turn, double& moved);
// The view-space transform that makes `game` into `want` (for apply_view: p game rot + move = p want).
void view_from(const Camera& game, const Camera& want, double rot[3][3], double move[3]);

// Blends the matrix parameters of `out` (a copy of `b`) back towards `a` by (den - num) / den, where the two streams
// match (the same opcodes, or aligned chunks). Object matrices (position mode) have their 3x3 part blended as a
// rotation along the shortest arc plus a linear scale/shear, and the camera as a turn about the point it looks at (so
// the world does not shrink while it turns; its translation worked out in the world, so it is as precise far from the
// world's origin as near it); everything else is blended element-wise. Matrix commands that jumped are left as they
// are in `b`; if the camera jumped (camera_cut), nothing is blended and `cut` is set.
// Texture coordinates (TEXCOORD) that slid by less than half their polygon's span of the texture are
// blended too, the short way round a repeating texture; ones that jumped further (another picture in the sheet) are
// left as they are in `b`.
// Before half way (num / den < 1/2) what is in one scene only switches at half way, as in LinkFarore's PH-PC-Recomp
// (runtime/src/interp3d.c, render_pair; GPL-2.0-or-later): drawn all through from the newer scene, a thing appearing
// jumped ahead and back at each of the game's own scenes. So the newer scene's vertex lists in chunks that align with
// nothing are left out of `out` (their matrix, colour and texture commands stay, so the state after them is right),
// and the older scene's chunks that align with nothing are put back in where they were, with the state they had.
// That is done gap by gap between aligned chunks, only where it is exact: each older chunk sets its matrix whole and
// restores only matrices that aligned chunks stored in both scenes (the camera), changes no matrix mode, stack
// position or lights, and goes before a newer chunk that sets its matrix whole. A gap where it cannot be done is left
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
// What `blend` works from: which commands of `a` and `b` are the same, worked out once for two scenes and given to
// every blend between them (in Free mode two or three a scene, and each worked it all out again: on the train, on an
// Intel Mac, 2.6 of a blend's 3.4 ms, and as much again for entry_map, the same pairing, at each new scene).
struct Match {
    std::vector<Chunk> ca, cb;                      // chunks(a), chunks(b)
    std::vector<std::pair<size_t, size_t>> pairs;   // chunk_pairs(a, b, ca, cb)
    // Matrix commands outside `pairs` that place a paired object (found through the matrix chains of its draws), as
    // (index in a, index in b).
    std::vector<std::pair<size_t, size_t>> chains;
    std::vector<size_t> to_a;  // entry_map(a, b)
    // What the camera turns about (camera_pivot), in a's view and in b's.
    std::array<double, 3> pivot_a{}, pivot_b{};
};
Match match(const std::vector<Entry>& a, const std::vector<Entry>& b);
// With `why` (debugging), it is sized as `b` and each matrix command's first entry gets how it was blended:
// 'C' the camera, 'c' a copy of it, 'W' in the world (blend_in_world), 'w' the same but jumped, 'L' as a rotation,
// 'E' element-wise, 'S' snapped, '=' unchanged, 'X' a camera that did not decompose; 0 where the streams do not match.
//
// With `older` (the scene before `a`) and `a_to_older` (entry_map(older, a)): an object that moves more than a unit
// at a speed more than a unit off the one it had from `older` to `a` is not blended either: the game gave its slot to
// another object (Link's village: as he walks, each slot of the forest is another tree every scene), which was drawn
// sliding between the two. Something really moving keeps its speed and is blended, also faster than the 4 units a
// scene past which an object otherwise counts as jumping (the train at full speed), as long as it keeps its speed to
// within a quarter.
// With `m` (match(a, b)), the pairing is not worked out again.
Blend blend(const std::vector<Entry>& a, const std::vector<Entry>& b, std::vector<Entry>& out, int num, int den,
            std::vector<char>* why = nullptr, const std::vector<Entry>* older = nullptr,
            const std::vector<size_t>* a_to_older = nullptr, const Match* m = nullptr);

// A view of our own (testing the camera): every whole matrix loaded in a position mode (the camera, its copies,
// whatever the game made with the camera in it) is followed by the view-space affine transform `rot` (3x3, rows) and
// `move` (a point p is then drawn at (p M) rot + move). What is multiplied onto them follows; what the game draws in
// the view itself (an identity load: some particles) stays on the screen.
void apply_view(std::vector<Entry>& e, const double rot[3][3], const double move[3]);
// The view depth of what is drawn in the middle of the picture (the train, Link), or NaN.
double middle_depth_of(const std::vector<Entry>& e);

// Where each entry of `b` is in `a` (SIZE_MAX where nothing matches): the same index for the same opcodes, else
// through the matched chunks.
std::vector<size_t> entry_map(const std::vector<Entry>& a, const std::vector<Entry>& b);

// Debugging (ST_GX_TRACE): runs the matrix stacks of `a`, `b` and the blended `out` (a copy of `b`), projects the
// first vertex of every BEGIN_VTXS to the screen (256 x 192) in each, and reports in text the draws whose blended
// position is further than `threshold` pixels from where a straight line from `a` to `b` puts it at `t`, with the
// matrix commands that made their position matrix (and `why` for each), plus a one-line summary.
// Smoothness (60 fps, every scene two frames after the last, each shown blended halfway then as it is): with
// `prev_out`, where the previous blended frame drew each draw of `a` (x, y per entry index, NaN for none), each draw's
// four frames in a row (the previous blend, `a`, this blend, `b`) should take steps of the same size: a "smooth" line
// gives how far they are from it (the change in step, in screen pixels: 0.1 is a tenth of a pixel), and the draws
// worst at it. `this_out` gets where this blend drew each draw of `b`, for the next call.
// The depth of field's focus in `b`: the solid object that moved in the world since `a` (the camera's own moves taken
// out) nearest the middle of the picture, keeping to the one near (held_u, held_v) if it still moves. As u, v on the
// picture (0-1, y down). False when nothing moves. `why`: each candidate, for a log. `spots`: where each object of
// `b` is on the picture (FocusSpot, for ST_DOF_DEBUG's depth view).
struct FocusSpot {
    float u = 0, v = 0;
    int kind = 0;  // 0 an object it sees, 1 one that moves (a candidate), 2 the one chosen
};
// `still`: when nothing moves, the solid object nearest the middle (and near the held point), still or not: what a
// shot that stands still is of (the title's train and Link), not the bare middle of the picture (the sky).
struct FocusPick {
    bool on = false;
    double u = 0, v = 0, score = 0;
};
// (`mid_u`, `mid_v`: the middle of the picture shown, in `b`'s 0-1, for a screen's half of a joined view; `score`:
// the one chosen's, lower is better, to weigh it against the other screen's.)
bool moving_focus(const std::vector<Entry>& a, const std::vector<Entry>& b, double held_u, double held_v, double& u,
                  double& v, std::string* why = nullptr, std::vector<FocusSpot>* spots = nullptr, double mid_u = 0.5,
                  double mid_v = 0.5, double* score = nullptr, FocusPick* still = nullptr);

std::string trace_blend(const std::vector<Entry>& a, const std::vector<Entry>& b, const std::vector<Entry>& out,
                        double t, const std::vector<char>& why, double threshold,
                        const std::vector<double>* prev_out = nullptr, std::vector<double>* this_out = nullptr);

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
