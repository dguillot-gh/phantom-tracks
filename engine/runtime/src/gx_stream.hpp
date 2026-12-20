// GX command streams: everything the game sends the 3D geometry engine for one scene (up to a flush). They are
// recorded to interpolate the game's 30 Hz 3D to 60 Hz (docs/ARCHITECTURE.md §5.3): on a frame where a new scene
// arrives, the scene is replayed through melonDS's geometry engine with its matrices blended towards the previous
// scene, and that polygon list is rendered instead; the next frame (which would repeat the scene) shows the real one.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "GPU3D.h"
#include "gx_match.hpp"

namespace ntr::gx {

struct Scene {
    std::vector<Entry> entries;    // up to and including the flush (0x50)
    std::vector<uint8_t> start;    // the geometry engine's state when its first command ran (see save_state)
    uint32_t num_vertices = 0, num_polygons = 0;  // what it built
    uint64_t vblank = 0;           // the VBlank that swapped it in
    uint64_t serial = 0;           // one more than the scene before
    bool swap = false;             // engine A (the 3D) was on the top screen then (POWCNT1 bit 15)
    bool capture = false;          // a display capture ran since the scene before (3D on both screens, effects)
    // Engine A's sprites (OAM) while this scene was on screen: the game places them in the same tick as it builds the
    // scene, and they change at the same VBlank (taken at the VBlank that replaces the scene).
    std::array<uint16_t, 512> oam{};
    bool has_oam = false;
};

// Sprites of engine A's OAM blended from `old` to `now` by num / den (as the scenes are): each sprite of `now` moves
// back towards the one of `old` that matches it (the same tile, size and attributes, at most 48 pixels away; the same
// slot first), and an affine sprite's matrix with it. Sprites without a match stay as in `now`.
// Returns how many sprites moved.
int blend_oam(const uint16_t* old, const uint16_t* now, uint16_t* out, int num, int den);

class Streams {
public:
    explicit Streams(melonDS::GPU3D& gpu3d);
    ~Streams();
    Streams(const Streams&) = delete;
    Streams& operator=(const Streams&) = delete;

    bool probe = false;        // --gx-probe: log how well consecutive scenes match
    bool check = false;        // --gx-check: replay every scene unchanged and compare the polygon lists
    bool interpolate = false;  // show a blended scene on frames where a new one arrives
    bool fill = true;          // with interpolate: blend every frame of a 3-4 frame step too (20 Hz scenes at 60)
    bool display_rate = false; // keep the last three scenes for render_between()
    uint64_t dump_at_vblank = 0;  // debugging: write the first scene swapped in at or after this VBlank to a file
    // Debugging: ST_GX_TRACE=<from>-<to> (VBlanks) writes gx_trace.txt: each blended scene's draws that land away from
    // the straight line between the two scenes (trace_blend), and engine A's sprites as they are blended.
    uint64_t trace_from = 0, trace_to = 0;

    // 3D at the display's refresh rate, between emulated frames. A displayed frame `x` (0 to 1) of an emulated frame
    // after the end of the current one shows the scene the game-frame clock (Pacer) gives for that moment: about a
    // scene and a half behind the latest, on an even pace however long the game held each scene. Between the latest
    // two scenes (A and B) that is A and B blended; further back, the one before A and A. Makes that the render list,
    // calls `render`, and puts the real render list back. Returns what `render` returned, or 0 when the latest scene
    // as the emulated frame shows it is right (no steady stream of scenes yet, a cut, a long gap).
    uint32_t render_between(double x, const std::function<uint32_t()>& render);
    // During render_between's `render`: engine A's sprites blended to the same moment (null: draw them as they are).
    const uint16_t* between_oam() const { return between_oam_on_ ? between_oam_.data() : nullptr; }

    // After a save state is loaded: forgets the scenes kept so far (they are of the time before the load), and a
    // blended render list waiting to be swapped back for the real one (the load replaced both), so the first frames
    // after a load show the loaded scene and are never blended with one from before it.
    void reset();

    // Logs the statistics every 60 frames.
    void report(uint64_t frame);

    // A view of our own (testing the camera): the game's view turned by `yaw` and `pitch` (degrees) about the point it
    // looks at (straight ahead at the depth of what is in the middle of the picture, taken when the view is turned
    // on), then moved by x, y and `dolly` (units, in the view; dolly towards what it looks at). All 0: the game's own.
    // Every frame shown is the scene replayed with it, interpolated or not.
    struct View {
        double yaw = 0, pitch = 0, x = 0, y = 0, dolly = 0;
        bool on() const { return yaw != 0 || pitch != 0 || x != 0 || y != 0 || dolly != 0; }
    };
    void set_view(const View& v);

    // Smooth cuts: when the camera jumps to another shot of the same place (the train leaving a station: from the
    // platform to behind the train), the view goes from the old shot to the game's camera over kCutFrames frames,
    // turning about the points each looks at, instead of cutting. Not across a fade to somewhere else.
    bool smooth_cuts = false;
    // In cutscenes (the game's HUD gone: runtime.cpp), a cut is kept unless nearly everything is still in its place:
    // between two shots the game moves its characters where the next shot wants them, and a camera gliding while
    // they jump looked wrong. Elsewhere a few objects in place are enough (the train leaving a station).
    bool cutscene = false;
    static constexpr double kCutSamePlace = 0.15, kCutSamePlaceCutscene = 0.9;
    static constexpr int kCutFrames = 42;  // 0.7 s

    // The depth of field's focus: on each new scene, the object that moves nearest the middle of the picture
    // (moving_focus), held a second and a half after it stops; else the still object nearest the middle, else the
    // middle, a little low. On the picture, 0-1, y down. The point is on the target, following it as it is; from one
    // target to the next it goes in a straight line (kFocusTransition scenes, eased), and the depth in focus with it,
    // from the one it had to the new target's (`mix`, 0 to 1; `transition` counts them, a new one: a new start).
    // For the screen of the latest scene (with 3D on both, each has its own).
    bool find_focus = false;
    void focus_point(float& u, float& v, float& target_u, float& target_v, float& mix, int& transition) const {
        const Focus& f = focus_[prev_.swap ? 1 : 0];
        u = float(f.su), v = float(f.sv), target_u = float(f.tu), target_v = float(f.tv);
        mix = float(focus_ease(f.trans)), transition = f.transition;
    }
    // The pace of a change of target, 0 to 1 over 0 to 1: a cubic Bezier from (0, 0) to (1, 1) with its handles at
    // (kEaseOut, 0) and (1 - kEaseOut, 1), as CSS's cubic-bezier: it starts still, speeds up, slows down to a stop.
    static constexpr double kEaseOut = 0.6;
    static double focus_ease(double x) {
        if (x <= 0) return 0;
        if (x >= 1) return 1;
        const double x1 = kEaseOut, x2 = 1 - kEaseOut;
        const auto bez = [](double t, double a, double b) { return 3 * a * t * (1 - t) * (1 - t) + 3 * b * t * t * (1 - t) + t * t * t; };
        double t = x;  // (the curve's parameter at x: Newton's method, then halving if it strays)
        for (int i = 0; i < 8; i++) {
            const double dx = 3 * x1 * (1 - t) * (1 - t) + 6 * (x2 - x1) * t * (1 - t) + 3 * (1 - x2) * t * t;
            if (dx < 1e-6) break;
            t = std::clamp(t - (bez(t, x1, x2) - x) / dx, 0.0, 1.0);
        }
        double lo = 0, hi = 1;
        for (int i = 0; i < 30 && std::abs(bez(t, x1, x2) - x) > 1e-7; i++) {
            (bez(t, x1, x2) < x ? lo : hi) = t;
            t = (lo + hi) / 2;
        }
        return bez(t, 0, 1);
    }
    // Debugging (ST_DOF_DEBUG's views): keep where each object is on the picture, and which were candidates.
    bool show_spots = false;
    const std::vector<FocusSpot>& focus_spots() const { return focus_[prev_.swap ? 1 : 0].spots; }

private:
    static void command_hook(void* self, uint8_t op, uint32_t param);
    static void oam_hook(void* self, int engine, uint16_t* oam);
    static void vblank_hook(void* self, bool flushed);
    void on_command(uint8_t op, uint32_t param);
    void on_vblank(bool flushed);
    bool tracing() const { return trace_ && vblanks_ >= trace_from && vblanks_ <= trace_to; }
    void trace_sprites(const char* what, const uint16_t* old, const uint16_t* now, const uint16_t* out);

    void add_probe(const Scene& prev, const Scene& scene);
    void dump(const Scene& prev, const Scene& scene);
    void check_replay(const Scene& scene);
    void interpolate_scene(const Scene& prev, const Scene& scene);
    bool want_older() const { return interpolate || display_rate; }
    static bool blendable(const Scene& a, const Scene& b);
    // Runs `entries` from `scene`'s start state through the geometry engine and makes the result the render list,
    // keeping the rest of the engine's state as it was. `real` is the scene in the render list (`scene`, or a later one
    // when an older scene is replayed). restore_real() brings back the real render list.
    void replay(const Scene& scene, const std::vector<Entry>& entries, const Scene& real);
    // Whether scenes a and b (one after the other) can be blended for render_between().
    bool pair_ok(const Scene& a, bool have_a, const Scene& b) const;
    // Renders `a` blended towards `b` by t (0 to 1) with `render`, the real render list being `real`. 0 when it cannot.
    // `before`: the scene before `a`. `oam`: engine A's sprites of `b`.
    uint32_t render_pair(const Scene* before, const Scene& a, const Scene& b, const uint16_t* oam, double t, const Scene& real,
                         const std::function<uint32_t()>& render);
    void restore_real();
    std::vector<Entry> viewed(const std::vector<Entry>& e);  // `e` seen from view_ (as it is when off)
    bool view_active() const { return view_.on() || cut_.on; }
    void check_cut(const Scene& prev, const Scene& scene);  // at a new scene: start a transition?
    double cut_progress() const;                             // 0 to 1 of the transition at the frame being drawn
    void replay_viewed(const Scene& scene) { replay(scene, viewed(scene.entries), scene); }

    melonDS::GPU3D& g_;
    // prev_: the latest scene (B); older_ the one before it (A), oldest_ the one before that (Z), eldest_ the one before Z
    // (its commands only: what blending Z with A needs to tell a slot another object took, blend's `older`).
    Scene current_, prev_, older_, oldest_, eldest_;
    // The pairing (match) of two scenes one after the other, worked out once for all the blends between them, and for
    // the next pair's blends (its entry map is their `a_to_older`).
    struct Paired {
        uint64_t serial = 0;  // of the second scene (0: none)
        Match m;
    };
    std::array<Paired, 3> paired_;
    const Match& pairing(const Scene& a, const Scene& b);
    std::vector<Scene> done_;
    bool have_prev_ = false, prev_flushed_ = false, have_older_ = false, have_oldest_ = false, have_eldest_ = false;
    uint64_t serial_ = 0;  // scenes so far
    Pacer pacer_;          // when to show which scene (display_rate)
    bool capture_seen_ = false;  // a display capture ran since the last scene arrived
    uint64_t vblanks_ = 0;

    // Saved around a replay: the engine state, and the real scene's part of vertex and polygon RAM.
    std::vector<uint8_t> post_;
    std::vector<melonDS::Vertex> real_vertices_;
    std::vector<melonDS::Polygon> real_polygons_;
    std::array<melonDS::Polygon*, 2048> real_list_{};
    uint32_t real_count_ = 0, real_bank_ = 0;
    // And, when an older scene is replayed (it builds in the other bank, where the game is building its next scene),
    // the part of that bank in use.
    std::vector<melonDS::Vertex> build_vertices_;
    std::vector<melonDS::Polygon> build_polygons_;
    uint32_t build_bank_ = 0;
    bool restore_pending_ = false;
    struct Later {
        std::vector<Entry> entries;
        int num, den;
    };
    std::vector<Later> later_blends_;  // fill: remaining sub-frames of a 20 Hz step
    // Sprites on an interpolated frame (60 fps): engine A's copy of OAM blended from the previous scene's.
    std::array<uint16_t, 512> oam_from_{};
    int oam_num_ = 0, oam_den_ = 0;  // 0: not this frame
    std::array<uint16_t, 512> between_oam_{};
    bool between_oam_on_ = false;

    // Statistics since the last report.
    std::string pattern_;
    int scenes_ = 0, identical_ = 0;
    uint64_t entries_ = 0, matrix_params_ = 0, vertex_params_ = 0;
    uint64_t same_matrix_ = 0, same_vertex_ = 0;                    // params in identical-opcode pairs
    uint64_t diff_matrix_ = 0, diff_vertex_ = 0, diff_other_ = 0;  // of which changed
    uint64_t diff_projection_ = 0;                                  // of which in the projection matrix
    uint64_t chunk_entries_ = 0, chunk_matched_ = 0;                // in the other pairs
    int checked_ = 0, check_failed_ = 0;
    int interpolated_ = 0, not_interpolated_ = 0, cuts_ = 0, snapped_ = 0, sprites_moved_ = 0, held_ = 0;
    double replay_ms_ = 0;
    std::FILE* trace_ = nullptr;
    View view_;
    double view_depth_ = 0;  // the depth turned about (set when the view is turned on)
    struct Cut {
        bool on = false;
        bool look = false;   // aimed at what the cameras look at (camera_look_between), else turned about a point
        uint64_t start = 0;  // the VBlank it began
        Camera from;         // the shot it leaves
        double from_depth = 0, to_depth = 0;
        Camera last;         // the camera it showed last (where a transition that starts during one begins)
        double last_depth = 0;
    } cut_;
    void update_focus(const Scene& prev, const Scene& scene);
    static constexpr int kFocusHold = 45;  // scenes
    // A new object away from what it follows (kFocusFar) is followed only once found kFocusConfirm scenes in a row: a
    // detection off for a scene does not move the focus.
    static constexpr double kFocusFar = 0.12;
    static constexpr int kFocusTransition = 18;  // scenes (about 0.6 s)
    static constexpr int kFocusConfirm = 4;
    struct Focus {
        double u = 0.5, v = 0.55;    // what it follows
        double su = 0.5, sv = 0.55;  // the point shown: on the target, or on its way to it
        double tu = 0.5, tv = 0.55;  // the target: what it follows, the still object or the middle
        double fu = 0.5, fv = 0.55;  // where the point was when the target changed
        double trans = 1;            // how far from there to the target (1: on it)
        int transition = 0;          // (counts the changes of target)
        double pu = 0, pv = 0;       // a new object away from it, found `pending` scenes in a row
        int pending = 0;
        int age = 1000;            // scenes since something moved
        std::vector<Entry> last;  // the screen's scene before
        std::vector<FocusSpot> spots;  // (show_spots: the objects it saw in the last scene, on the picture)
    } focus_[2];                  // each screen's (Scene::swap)
    bool focus_log_ = false;
    double between_x_ = 0;  // (render_between: x of the frame being drawn)
    std::vector<double> trace_out_;  // where the last blended frame drew each draw of its scene (trace_blend)
    uint64_t trace_out_vblank_ = 0;  // that scene's VBlank (0: none)
    uint64_t older_vblank_ = 0;      // the VBlank of the scene before the last one blended
};

}  // namespace ntr::gx
