// GX command streams: everything the game sends the 3D geometry engine for one scene (up to a flush). They are
// recorded to interpolate the game's 30 Hz 3D to 60 Hz (docs/ARCHITECTURE.md §5.3): on a frame where a new scene
// arrives, the scene is replayed through melonDS's geometry engine with its matrices blended towards the previous
// scene, and that polygon list is rendered instead; the next frame (which would repeat the scene) shows the real one.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "GPU3D.h"
#include "gx_ahead.hpp"
#include "gx_match.hpp"

namespace ntr::gx {

// The 3D registers a scene is drawn with (fog, the toon and edge colours, what is behind it), latched as it was swapped in.
struct Registers {
    uint32_t disp_cnt = 0, fog_color = 0, fog_offset = 0, fog_shift = 0, clear1 = 0, clear2 = 0;
    uint8_t alpha_ref = 0;
    std::array<uint16_t, 32> toon{};
    std::array<uint16_t, 8> edge{};
    std::array<uint8_t, 34> fog{};
};

struct Scene {
    std::vector<Entry> entries;    // up to and including the flush (0x50)
    std::vector<uint8_t> start;    // the geometry engine's state when its first command ran (see save_state)
    uint32_t num_vertices = 0, num_polygons = 0;  // what it built
    uint64_t vblank = 0;           // the VBlank that swapped it in
    uint64_t serial = 0;           // one more than the scene before
    bool swap = false;             // engine A (the 3D) was on the top screen then (POWCNT1 bit 15)
    bool capture = false;          // a display capture ran since the scene before (3D on both screens, effects)
    int fade = 0;                  // how far the 3D's screen was faded to black or white then, 0..16 (fade_of)
    Registers regs;
    bool cut = false;              // the camera jumped to it, though not far (CameraSteps): not blended with the one before
};

// Runs `entries` from `scene`'s start state through `engine`, which is not the console's; its render list is the result.
void replay_other(melonDS::GPU3D& engine, const Scene& scene, const std::vector<Entry>& entries);

// How far engine A's screen (the 3D's) is faded to black or white, 0..16 (gx_stream.cpp).
int fade_of(const melonDS::GPU& gpu);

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
    // Smooth cuts: when the camera jumps to another shot of the same place, the view goes from the old shot to the
    // game's camera over kCutFrames frames instead of cutting. Not across a fade to somewhere else or two-screen 3D.
    bool smooth_cuts = false;
    // The player turned the camera in this frame (the free camera).
    void camera_by_hand() { by_hand_ = vblanks_ + 1; }
    static constexpr int kCutFrames = 42;  // 0.7 s
    static constexpr int kCutFade = 8;     // a cut with the screen this far faded (of 16) stays a cut
    uint64_t dump_at_vblank = 0;  // debugging: write the first scene swapped in at or after this VBlank to a file

    // 3D at the display's refresh rate, between emulated frames. A displayed frame `x` (0 to 1) of an emulated frame
    // after the end of the current one shows the scene the game-frame clock (Pacer) gives for that moment: about a
    // scene and a half behind the latest, on an even pace however long the game held each scene. Between the latest
    // two scenes (A and B) that is A and B blended; further back, the one before A and A. Makes that the render list,
    // calls `render`, and puts the real render list back. Returns what `render` returned, or 0 when the latest scene
    // as the emulated frame shows it is right (no steady stream of scenes yet, a cut, a long gap).
    uint32_t render_between(double x, const std::function<uint32_t()>& render);

    // Two-screen 3D: the game draws one screen's scene in one frame and the other's in the next, so each screen has a new
    // one every second frame, and consecutive scenes are of different screens. The screen engine A draws in the current
    // frame, `t` (0 to 1) of the way from its scene before to its latest: its pictures for this frame and the next are
    // 0 <= t < 1, all of them drawn now, while engine A's 2D is that screen's. 0 when there is no such pair (the scene
    // as the emulated frame shows it is right).
    uint32_t render_dual(double t, const std::function<uint32_t()>& render);

    // The picture of the current frame as the emulated one should be, for one whose 3D was left out (steady()). 0: no
    // scene to draw it from.
    uint32_t render_shown(const std::function<uint32_t()>& render);

    // Every picture of the last frames came from render_between(), and the scenes keep coming on the same screen, with no
    // display capture: the emulated frame's own 3D is not looked at.
    bool steady() const;

    // After a save state is loaded: forgets the scenes kept so far (they are of the time before the load), and a
    // blended render list waiting to be swapped back for the real one (the load replaced both), so the first frames
    // after a load show the loaded scene and are never blended with one from before it.
    void reset();

    // Once the current frame's pictures are drawn: starts on the next frame's, on another thread (gx_ahead.hpp), for the
    // same moments of it.
    void prepare_next();
    bool second_thread = true;  // (off: every picture is made when it is drawn, on the game thread)

    // Logs the statistics every 60 frames.
    void report(uint64_t frame);

private:
    static void command_hook(void* self, uint8_t op, uint32_t param);
    static void vblank_hook(void* self, bool flushed);
    void on_command(uint8_t op, uint32_t param);
    void on_vblank(bool flushed);

    void add_probe(const Scene& prev, const Scene& scene);
    void dump(const Scene& prev, const Scene& scene);
    void check_replay(const Scene& scene);
    void interpolate_scene(const Scene& prev, const Scene& scene);
    static bool blendable(const Scene& a, const Scene& b);
    // Runs `entries` from `scene`'s start state through the geometry engine and makes the result the render list,
    // keeping the rest of the engine's state as it was. `real` is the scene in the render list (`scene`, or a later one
    // when an older scene is replayed). restore_real() brings back the real render list.
    void replay(const Scene& scene, const std::vector<Entry>& entries, const Scene& real);
    // Whether scenes a and b (one after the other) can be blended for render_between().
    bool pair_ok(const Scene& a, bool have_a, const Scene& b) const;
    // Renders `a` blended towards `b` by t (0 to 1) with `render`, the real render list being `real`. 0 when it cannot.
    uint32_t render_pair(const Kept& a, const Kept& b, double t, const Scene& real,
                         const std::function<uint32_t()>& render);
    // Renders one scene with these commands (its own, or a blend).
    uint32_t render_scene(const Scene& scene, const std::vector<Entry>& entries, const Scene& real,
                          const std::function<uint32_t()>& render);
    uint32_t render_whole(const Kept& scene, const Scene& real, const std::function<uint32_t()>& render);
    // The same with a picture made in an engine of its own (ahead_).
    uint32_t render_made(const Ahead::Picture& p, const std::function<uint32_t()>& render);
    bool own_engine() const;  // pictures can be made so now: not with the seam camera, nor during a smooth cut
    uint32_t between(double x, const std::function<uint32_t()>& render);
    int drawn_ = 0;           // frames in a row whose pictures were all drawn here (steady())
    uint64_t drawn_at_ = 0;   // the last of them
    void restore_real();
    std::vector<Entry> viewed(const std::vector<Entry>& e);  // `e` with an active smooth-cut transition applied
    void log_camera(const Scene& prev, const Scene& scene) const;  // NTR_CAMERA_LOG: each scene's camera and what it was taken for
    void check_cut(const Scene& prev, const Scene& scene);   // at a new scene: start a smooth-cut transition?
    double cut_progress() const;                             // 0 to 1 of the transition at the frame being drawn

    melonDS::GPU3D& g_;
    // prev_: the latest scene (B); with display_rate, older_ the one before it (A) and oldest_ the one before that (Z);
    // before_ (what came before Z) is for render_dual().
    // (Shared: the other thread may still be reading one the game has gone past.)
    Scene current_;
    Kept prev_ = none(), older_ = none(), oldest_ = none(), before_ = none();
    static Kept none() { return std::make_shared<const Scene>(); }
    // The pictures made ahead, and what the current frame's were asked for (between: its x; dual: its t).
    Ahead ahead_;
    std::vector<double> asked_;
    bool asked_dual_ = false;
    uint64_t asked_at_ = 0;    // the VBlank those were in
    uint64_t planned_at_ = 0;  // the VBlank whose pictures were started
    int found_ = 0, unused_ = 0, rest_ = 0;  // used this frame; frames in a row none was; frames left without any
    void asked(double at, bool dual);
    static Ahead::Want picture(const Kept& a, const Kept& b, double t);
    // The picture between() makes for the moment `c` (Pacer) from the scenes there are now. False: not one of two scenes.
    bool wanted_at(double c, Ahead::Want& out) const;
    // A scene arrived: the pictures of this frame that had to wait for it are started too, while the first is drawn.
    void prepare_more();
    // A picture made for a moment this near (of Ahead::kDen a scene) is the same to the eye: a scene that arrives moves
    // the clock that little (Pacer).
    static constexpr int kNear = Ahead::kDen / 50;
    uint64_t ahead_found_ = 0, ahead_made_ = 0;  // (statistics)
    std::vector<Scene> done_;
    bool have_prev_ = false, prev_flushed_ = false, have_older_ = false, have_oldest_ = false,
         have_before_ = false;
    uint64_t serial_ = 0;  // scenes so far
    CameraSteps steps_[2];  // for each screen the 3D may be on
    uint64_t by_hand_ = 0;  // the VBlank after the last frame the player turned the camera in (0: never)
    Pacer pacer_;          // when to show which scene (display_rate)
    bool capture_seen_ = false;  // a display capture ran since the last scene arrived
    uint64_t vblanks_ = 0;

    // Saved around a replay: the engine state, and the real scene's part of vertex and polygon RAM.
    std::vector<uint8_t> post_;
    std::vector<melonDS::Vertex> real_vertices_;
    std::vector<melonDS::Polygon> real_polygons_;
    std::array<melonDS::Polygon*, 2048> real_list_{};
    uint32_t real_count_ = 0, real_bank_ = 0;
    int real_iris_[2] = {0, 0};  // (FfccIris of the emulated frame, while a replayed scene has its own)
    // And, when an older scene is replayed (it builds in the other bank, where the game is building its next scene),
    // the part of that bank in use.
    std::vector<melonDS::Vertex> build_vertices_;
    std::vector<melonDS::Polygon> build_polygons_;
    uint32_t build_bank_ = 0;
    bool restore_pending_ = false;
    struct Cut {
        bool on = false;
        bool look = false;   // aimed at what the cameras look at (camera_look_between), else turned about a point
        uint64_t start = 0;  // the VBlank it began
        Camera from;         // the shot it leaves
        double from_depth = 0, to_depth = 0;
        Camera last;         // the camera it showed last (where a transition that starts during one begins)
        double last_depth = 0;
    } cut_;
    double between_x_ = 0;  // (render_between: x of the frame being drawn)
    std::vector<std::vector<Entry>> later_blends_;  // fill: remaining sub-frames of a 20 Hz step
    Pairs pairs_;  // cached chunk alignment across consecutive scenes and sub-frames

    // Statistics since the last report.
    std::string pattern_;
    int scenes_ = 0, identical_ = 0;
    uint64_t entries_ = 0, matrix_params_ = 0, vertex_params_ = 0;
    uint64_t same_matrix_ = 0, same_vertex_ = 0;                    // params in identical-opcode pairs
    uint64_t diff_matrix_ = 0, diff_vertex_ = 0, diff_other_ = 0;  // of which changed
    uint64_t diff_projection_ = 0;                                  // of which in the projection matrix
    uint64_t chunk_entries_ = 0, chunk_matched_ = 0;                // in the other pairs
    std::unique_ptr<melonDS::GPU3D> check_engine_;  // (--gx-check)
    int checked_ = 0, check_failed_ = 0;
    int interpolated_ = 0, not_interpolated_ = 0, cuts_ = 0, snapped_ = 0, held_ = 0;
    double replay_ms_ = 0;
};

}  // namespace ntr::gx
