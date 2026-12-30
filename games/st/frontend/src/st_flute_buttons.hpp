// Spirit Tracks: button prompts and per-pipe buttons for the Spirit Flute ("Flute buttons" setting, Off by default).
//
// Single source of truth for the 6-pipe button layout (kDefaultLayout): controller input, pipe badges, duet staff
// notes and song stone cues all read this table so exchanging or editing a row updates everything together.
//
// Pure C++20 logic with no SDL dependency so unit tests (games/st/tests/test_flute_buttons.cpp) can exercise every
// rule, layout and fallback path directly.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "button_icons.hpp"
#include "button_map.hpp"
#include "layout.hpp"
#include "obj_rect.hpp"
#include "st_actions.hpp"
#include "st_prompt.hpp"

namespace st::flute_buttons {

constexpr int kPipeCount = st::actions::Flute::kPipeCount;  // 6: 0 green .. 5 purple

// One row of the single flute layout table.
// `pad_button`: physical controller position (D-pad Left/Up/Right; Left/Top/Right face buttons).
// `ds_button`:  canonical DS button name used to follow custom player remappings.
// `scancode`:   default keyboard SDL scancode (keys 1..6 = 30..35).
struct PipeBinding {
    int pipe = 0;
    int pad_button = ntr::kPadNone;
    int ds_button = -1;
    int scancode = 0;
};

using PipeTable = std::array<PipeBinding, kPipeCount>;

// First-try layout (left to right on the controller, matching pipes 0..5):
//   0 green  -> D-pad Left  / key 1
//   1 white  -> D-pad Up    / key 2
//   2 teal   -> D-pad Right / key 3
//   3 orange -> Left face   (DS Y; Xbox X, PS Square)   / key 4
//   4 yellow -> Top face    (DS X; Xbox Y, PS Triangle) / key 5
//   5 purple -> Right face  (DS A; Xbox B, PS Circle)   / key 6
// Bottom face (DS B; Xbox A, PS Cross) always stays the way back from the flute.
constexpr PipeTable kDefaultLayout = {{
    {0, ntr::kPadLeft, ntr::kDsLeft, 30},
    {1, ntr::kPadUp, ntr::kDsUp, 31},
    {2, ntr::kPadRight, ntr::kDsRight, 32},
    {3, ntr::kPadWest, ntr::kDsY, 33},
    {4, ntr::kPadNorth, ntr::kDsX, 34},
    {5, ntr::kPadEast, ntr::kDsA, 35},
}};

// Alternative layout for owner comparison (not reachable from the menu):
// LB, Left face (Xbox X), Top face (Xbox Y), Bottom face (Xbox A), Right face (Xbox B), RB, with Menu/Start to exit.
// Reference layout from ST-PC-Recomp (GPL-2.0-or-later; see NOTICE.md).
constexpr PipeTable kAltShoulderFaceLayout = {{
    {0, ntr::kPadLeftShoulder, ntr::kDsL, 30},
    {1, ntr::kPadWest, ntr::kDsY, 31},
    {2, ntr::kPadNorth, ntr::kDsX, 32},
    {3, ntr::kPadSouth, ntr::kDsB, 33},
    {4, ntr::kPadEast, ntr::kDsA, 34},
    {5, ntr::kPadRightShoulder, ntr::kDsR, 35},
}};

// Which input device's pictures are shown (mirrors main.cpp's last_input rule; Touch = phone with no controller).
enum class InputDevice { Pad, Keyboard, Touch };

// Visual state of a staff diamond note as drawn by the game.
enum class NoteState { Normal, Lit, Faded };

// ---- Setting & ROM release availability ----

// Parses settings.ini value for `flute_buttons`. Missing or unknown words default to false (Off).
bool parse_setting(const std::string& value);
inline const char* format_setting(bool on) { return on ? "1" : "0"; }

// True only for releases whose hooks.txt installs the Spirit Flute hooks (BKIE / USA).
// BKIP and BKIP1 (Europe) lack the flute hooks, so the setting is greyed out there.
bool flute_hooks_available(const std::string& game_code, int revision = 0);

// ---- Layout table & button resolution ----

// Looks up the table row for `pipe` (0..5); nullptr if out of range or absent.
const PipeBinding* find_pipe_row(int pipe, const PipeTable& table = kDefaultLayout);

// Resolves which physical ntr::PadButton plays `pipe` under the player's ButtonMap.
// On Nintendo and Xbox presets (and A/B swaps), pipes 3..5 stay on the physical Left/Top/Right face buttons so
// the bottom face button always remains the way back. Custom remappings of other buttons are followed directly.
int resolve_pipe_pad(int pipe, const ntr::ButtonMap& map, const PipeTable& table = kDefaultLayout);

// Resolves which physical ntr::PadButton exits the flute (DS B / back arrow, or Start/Menu if all face buttons are pipes).
// Guaranteed to never collide with any of the 6 resolved pipe buttons (never leaves the player without a way out).
int resolve_back_pad(const ntr::ButtonMap& map, const PipeTable& table = kDefaultLayout);

// The DS buttons a controller's button is while the flute is out: a pipe's none (it only plays its pipe), the back
// button's B, any other its own `bits`.
uint32_t flute_pad_bits(int pad, uint32_t bits, const ntr::ButtonMap& map, const PipeTable& table = kDefaultLayout);

// Resolves which keyboard scancode plays `pipe` (defaults to 1..6 from `table`).
int resolve_pipe_key(int pipe, const ntr::ButtonMap& map, const PipeTable& table = kDefaultLayout);

// Maps a bitmask of currently held physical ntr::PadButton bits (`1u << pad_button`) to a pipe 0..5, or -1.
// Only active when `setting_on` and `flute_out` are true and no text box (`text_box_open`, e.g. Lokomo lesson) is up.
int pipe_from_pad_mask(uint32_t pad_down_mask, const ntr::ButtonMap& map, bool setting_on, bool flute_out,
                       const PipeTable& table = kDefaultLayout, bool text_box_open = false);

// Maps currently held keyboard keys to a pipe 0..5, or -1 (active when `flute_out` is true and no text box is up).
int pipe_from_keys(const std::function<bool(int scancode)>& key_down, const ntr::ButtonMap& map, bool flute_out,
                   const PipeTable& table = kDefaultLayout, bool text_box_open = false);

// Caps a held pipe button to one short note in a Lokomo duet (kBlowDuetNote = 12 frames) so the judge never
// counts a second note while the button stays held. In free play, a held button plays on as before.
class DuetNoteGate {
public:
    static constexpr int kDuetNoteFrames = 12;  // matches st_hooks.cpp kBlowDuetNote

    int step(int pipe, bool in_duet);
    void reset();

private:
    int held_pipe_ = -1;
    int held_frames_ = 0;
};

// Icon or short text label for `pipe` on the current input device (Pad: Xbox/PS/Nintendo icon; Keyboard: key icon;
// Touch: "1".."6"). Follows `table` and `map`.
std::string pipe_label(int pipe, InputDevice device, ntr::icons::Family family, const std::array<int, 4>& pad_face,
                       const ntr::ButtonMap& map, bool use_icons = true, const PipeTable& table = kDefaultLayout);

// ---- Section 3: Staff diamond notes ----

struct StaffNote {
    float ds_x = 0.0f;    // centre X in DS pixels (0..255)
    float ds_y = 0.0f;    // centre Y in DS pixels (0..191)
    float ds_size = 16.0f;
    int pipe = -1;        // 0..5
    int oam_index = -1;
    int screen = 0;       // 0 = top, 1 = bottom
    NoteState state = NoteState::Normal;
};

using DiamondProbe = std::function<int(const ntr::ObjRect& obj, int screen, NoteState& out_state)>;

// Probe (Needs measuring): matches one DS OAM sprite to a flute staff diamond note (pipe 0..5) and its hit/miss state.
// Returns -1 ("not known") until the exact diamond tile numbers / palette indices are measured in-game, leaving
// the game's own diamond untouched.
int probe_staff_diamond_pipe(const ntr::ObjRect& obj, int screen, NoteState& out_state);

// Scans a screen's OAM sprites and returns only notes whose pipe is known for certain (0..5).
// Unknown sprites are omitted so the game's diamond stays visible as-is.
std::vector<StaffNote> collect_staff_notes(const std::vector<ntr::ObjRect>& objs, int screen,
                                           const DiamondProbe& probe = probe_staff_diamond_pipe);

// ---- Section 4: Song stones in the world ----

struct StoneBubble {
    float ds_x = 0.0f;
    float ds_y = 0.0f;
    float ds_size = 16.0f;
    int pipe = -1;        // 0..5
    float alpha = 1.0f;   // 0..1 fade as the bubble rises
};

using Peek32 = std::function<uint32_t(uint32_t)>;

// Probes (Needs measuring): each returns "not known" until measured in-game while a song stone sings.
int probe_song_stone_song(const Peek32& peek);
bool probe_song_stone_note_start(const Peek32& peek, int& out_pipe, uint32_t& out_seq);
int probe_song_stone_bubbles(const Peek32& peek, const st::prompt::Matrices& cam, StoneBubble* out, int max_count);

struct SongStoneProbes {
    std::function<int(const Peek32&)> song = probe_song_stone_song;
    std::function<bool(const Peek32&, int&, uint32_t&)> note_start = probe_song_stone_note_start;
    std::function<int(const Peek32&, const st::prompt::Matrices&, StoneBubble*, int)> bubbles =
        probe_song_stone_bubbles;
};

// Tracks a singing song stone: bubbles while listening, and the short row of button prompts above the flute
// while playing the song back. Clears when the song is played, the flute is put away, or the area is left.
class SongStoneTracker {
public:
    static constexpr int kMaxRowNotes = 6;

    void update(bool listening, bool flute_active, uint32_t scene_id, bool song_completed, const Peek32& peek,
                const st::prompt::Matrices* cam, const SongStoneProbes& probes = {});

    // Notes to show in the horizontal row above the flute (empty when away from a stone or unknown).
    const std::vector<int>& row_notes() const { return row_notes_; }
    bool show_row() const { return show_row_ && !row_notes_.empty(); }
    // Active world-projected bubbles while listening.
    const std::vector<StoneBubble>& bubbles() const { return bubbles_; }
    void reset();

private:
    bool at_stone_ = false;
    bool flute_was_out_ = false;
    bool show_row_ = false;
    uint32_t last_scene_ = 0;
    bool has_scene_ = false;
    int known_song_ = -1;
    uint32_t last_note_seq_ = 0;
    bool has_note_seq_ = false;
    std::vector<int> row_notes_;
    std::vector<StoneBubble> bubbles_;
};

// ---- Section 5: Pipe badge positions & OAM sprite detection ----

struct PipeSlideParams {
    std::array<float, kPipeCount> base_x;  // DS X centres of pipes 0..5 at neutral slide
    float badge_y;                         // DS Y on front of pipe under coloured rim
    float slide_center;                    // neutral value of r0 + 0x2B8 in st_flute_screen (Needs measuring)
    float px_per_unit;                     // DS pixels per slide step of r0 + 0x2B8 (Needs measuring)
    float badge_radius;                    // DS-pixel half-size used for screen bounds clipping
};

// Named default constants; slide_center and px_per_unit are used only as a fallback when OAM pipe sprites
// are not available (upper screen pipes are read directly from OAM sprites; see find_upper_pipe_spots).
constexpr PipeSlideParams kDefaultPipeSlide = {
    {38.0f, 74.0f, 110.0f, 146.0f, 182.0f, 218.0f},
    152.0f,
    0.0f,  // Needs measuring: neutral value of r0 + 0x2B8 (touch-screen fallback only)
    0.0f,  // Needs measuring: DS pixels per unit of r0 + 0x2B8 (touch-screen fallback only)
    9.0f,
};

struct PipeSpot {
    int pipe = 0;
    float ds_x = 0.0f;
    float ds_y = 0.0f;
    bool visible = false;  // false if outside the flute's screen bounds or sprite absent
};

// Reads the six upper-screen (engine A, screen 0) pipe sprites directly from OAM (USA facts from ST-PC-Recomp):
// 64x64 sprites, tile 0, palettes 2..7 from left to right (37 px apart). No slide constant needed.
std::array<PipeSpot, kPipeCount> find_upper_pipe_spots(const std::vector<ntr::ObjRect>& top_objs,
                                                       float badge_y_offset = 44.0f, float badge_radius = 9.0f);

// Reads the mouthpiece indicator on the upper screen (tiles 64, 68, 72 near x 124, palette 2..7) -> pipe 0..5, or -1.
int find_mouthpiece_pipe(const std::vector<ntr::ObjRect>& top_objs);

// Reads the touch-screen (engine B, screen 1) pipe tops: 64x64 sprites, tile 40, palettes 2..7 for pipes 0..5. They
// move with the slide (measured in the USA release: x0 3, 40, 77, 113, 150, 187 at rest).
std::array<PipeSpot, kPipeCount> find_touch_pipe_spots(const std::vector<ntr::ObjRect>& touch_objs,
                                                       float badge_y_offset = 24.0f, float badge_radius = 9.0f);

// True if either screen currently has visible flute pipe sprites (after a duet the game stays in flute mode
// while the pipes are gone; buttons must be hidden once pipe sprites disappear).
bool has_pipe_sprites(const std::vector<ntr::ObjRect>& top_objs, const std::vector<ntr::ObjRect>& touch_objs);

// True if at least one PipeSpot in `spots` is visible.
bool any_pipe_visible(const std::array<PipeSpot, kPipeCount>& spots);

// Computes each pipe's badge position in DS bottom-screen pixels for `slide_raw` (from r0 + 0x2B8).
// Any badge that would extend outside the flute's screen ([0, 256) x [kFluteCropY, 192)) is marked visible = false.
std::array<PipeSpot, kPipeCount> compute_pipe_spots(int slide_raw, const PipeSlideParams& params = kDefaultPipeSlide);

// ---- Section 9: DS-to-window coordinate transform for every layout ----

struct WindowPoint {
    float x = 0.0f;
    float y = 0.0f;
    float scale_x = 1.0f;  // window pixels per DS pixel
    float scale_y = 1.0f;
    bool visible = false;
};

// Maps a DS screen coordinate (ds_x in [0, 256), ds_y in [0, 192)) on `screen_layer` (0 = top, 1 = bottom)
// to window pixels for any layout (Single, Both, Touch, Auto, compute_flute_views, portrait/landscape, 4:3..21:9).
WindowPoint ds_to_window(const ntr::Views& views, int screen_layer, float ds_x, float ds_y, int wide_extra = 0,
                         int wide_layer = 1, bool flute_cropped = false);

// ---- Section 6: Shared badge renderer (dark round button, thin light edge, sharp icon/label) ----

// Draws one round button badge centered at (cx, cy) with radius `r` in window pixels.
// `opaque_cover`: true when replacing a staff diamond so the diamond underneath is hidden cleanly.
template <class G>
void draw_badge(G& gl, float cx, float cy, float r, const std::string& label, NoteState state = NoteState::Normal,
                float alpha = 1.0f, bool opaque_cover = false) {
    if (r < 2.0f || label.empty() || alpha <= 0.02f) return;
    const float a = std::clamp(alpha * (state == NoteState::Faded ? 0.50f : 1.0f), 0.0f, 1.0f);
    const auto with_alpha = [a](uint32_t argb) -> uint32_t {
        const uint32_t base_a = (argb >> 24) & 0xFFu;
        const uint32_t out_a = uint32_t(std::lround(float(base_a) * a));
        return (std::min(out_a, 255u) << 24) | (argb & 0x00FFFFFFu);
    };
    const uint32_t bg = with_alpha(opaque_cover ? 0xFF16181Eu : 0xE6181A22u);
    const uint32_t border = with_alpha(state == NoteState::Lit ? 0xFFFFE066u : 0xFFEAF0F8u);
    const uint32_t ink = with_alpha(state == NoteState::Lit ? 0xFFFFF4B8u : 0xFFFFFFFFu);
    const ntr::Rect box{cx - r, cy - r, 2.0f * r, 2.0f * r};
    const float edge = std::max(1.25f, r * (state == NoteState::Lit ? 0.14f : 0.09f));
    gl.round_rect(box, r, bg);
    gl.round_rect(box, r, border, edge);
    const float cap = r * (ntr::icons::starts_with_icon(label) ? 1.08f : 0.96f);
    const float w = gl.sharp_label(0.0f, 0.0f, cap, label, 0u, 0u, 0.0f, false);
    if (w > 0.0f) {
        gl.sharp_label(cx - w * 0.5f, cy, cap, label, ink, 0u, 0.0f, true);
    } else {
        const float sz = std::max(6.0f, r * 0.95f);
        const float tw = sz * ntr::icons::cells(label);
        gl.text(cx - tw * 0.5f, cy - sz * 0.5f, sz, label, ink);
    }
}

// Draws the song stone's short horizontal row of button badges centered above the flute on the bottom screen.
template <class G>
void draw_stone_row(G& gl, const ntr::Views& views, const std::vector<int>& notes, int wide_extra, int wide_layer,
                    bool flute_cropped, const std::function<std::string(int pipe)>& label_for_pipe) {
    if (notes.empty()) return;
    const int n = int(notes.size());
    constexpr float kSpacingDs = 22.0f;
    constexpr float kRowDsY = 118.0f;  // above the pipes (152), inside the flute crop (>= 104)
    const float start_x = 128.0f - 0.5f * float(n - 1) * kSpacingDs;
    for (int i = 0; i < n; i++) {
        const int pipe = notes[size_t(i)];
        if (pipe < 0 || pipe >= kPipeCount) continue;
        const WindowPoint wp = ds_to_window(views, 1, start_x + float(i) * kSpacingDs, kRowDsY, wide_extra,
                                            wide_layer, flute_cropped);
        if (!wp.visible) continue;
        const float r = std::max(8.0f, 9.0f * std::min(wp.scale_x, wp.scale_y));
        draw_badge(gl, wp.x, wp.y, r, label_for_pipe(pipe), NoteState::Normal, 1.0f, false);
    }
}

}  // namespace st::flute_buttons
