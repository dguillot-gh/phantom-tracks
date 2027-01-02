#pragma once
// Pure launcher UX logic: the PC launcher's scene geometry, the round-2 intro
// timeline, per-game music choices and the one-shot generation gate. No SDL,
// so tests/test_launcher_ux_pc.cpp covers the boundaries directly.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
namespace ntr::launcher_ux {

inline double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }
inline double seg(double t, double a, double b) { return clamp01((t - a) / (b - a)); }
inline double smooth(double x) { x = clamp01(x); return x * x * (3 - 2 * x); }
inline double out_cubic(double x) { x = clamp01(x); return 1 - (1 - x) * (1 - x) * (1 - x); }
inline double in_out(double x) { x = clamp01(x); return .5 - .5 * std::cos(3.14159265358979 * x); }
inline double lerp(double a, double b, double x) { return a + (b - a) * x; }

// `s` in lines of at most `max_w`, broken at its spaces, a word too wide by itself (a file name) inside it but never
// inside a UTF-8 character. Of more than `max_lines` the last holds all the rest, for the caller to cut (Window::fit).
template <class Width>
std::vector<std::string> wrap_lines(const std::string& s, double max_w, size_t max_lines, Width width) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < s.size()) {
        if (out.size() + 1 >= max_lines || width(s.substr(at)) <= max_w) {
            out.push_back(s.substr(at));
            break;
        }
        size_t end = at, space = std::string::npos;  // (end: the most that fits, a character at least)
        while (end < s.size()) {
            size_t next = end + 1;
            while (next < s.size() && (uint8_t(s[next]) & 0xC0) == 0x80) next++;
            if (end > at && width(s.substr(at, next - at)) > max_w) break;
            if (s[end] == ' ' && end > at) space = end;
            end = next;
        }
        if (end < s.size() && s[end] == ' ') space = end;
        const size_t cut = space != std::string::npos ? space : end;
        out.push_back(s.substr(at, cut - at));
        for (at = cut; at < s.size() && s[at] == ' ';) at++;
    }
    return out;
}

// ---- PC layout geometry (1280x720 design units, scaled whole) ------------
// A Windows library: the 220-unit sidebar stays, the
// selected game gets a spacious main pane, and the 2000x1440 scene art is
// shown whole in a panel of its own aspect. Nothing is cover-cropped, so the
// hourglass top and the train can never be cut off by the window shape.
inline constexpr double kDesignW = 1280, kDesignH = 720;
inline constexpr double kRailW = 220, kMainX = 248, kMainR = 1252;
inline constexpr double kSceneW = 2000, kSceneH = 1440;
inline constexpr double kHomeSceneW = 660;
inline constexpr double kHomeSceneH = kHomeSceneW * kSceneH / kSceneW;  // 475.2, exact
struct RectD { double x, y, w, h; };
// The largest rect of the image's own aspect inside box, centred: contain,
// never cover. A scene in its home panel comes back as the whole panel.
inline RectD contain_rect(double iw, double ih, RectD box) {
    if (iw <= 0 || ih <= 0) return box;
    const double sc = std::min(box.w / iw, box.h / ih);
    const double w = iw * sc, h = ih * sc;
    return {box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h};
}
// ---- Which page Esc goes back to ------------------------------------------
// Pages: 0 Home, 1 Settings, 2 About, 3 the controller map, 4 a game's page,
// 5 Launcher options. Every move that sets a return page goes through here,
// because deciding it at each button let two pages point at each other: Home
// > Settings > Launcher options (sidebar) > Settings (sidebar) left Options
// going back to Settings and Settings going back to Options, so Esc bounced
// between them and never reached Home.
// The rule that cannot cycle: Launcher options only ever goes back to Home or
// a game's page, never to a sidebar page. Settings and About may go back to
// Options, but only when opened from it, and Options then goes to Home or the
// game's page. The map goes back to the page that opened it.
struct PageNav {
    int page = 0;
    int return_page = 0;   // where Settings and About go back to: 0, 4 or 5
    int options_from = 0;  // where Launcher options goes back to: 0 or 4, nothing else
    int map_return = 1;    // the page that opened the controller map
    void home() { page = 0; }
    void game() { page = 4; }
    void options() {
        if (page == 5) return;
        if (page == 0 || page == 4) options_from = page;
        else if (page == 6) options_from = 0;  // (Boss Rush, opened from Home)
        else if (page == 3 && (map_return == 0 || map_return == 4)) options_from = map_return;
        else if (!(page == 3 && map_return == 5) && (return_page == 0 || return_page == 4))
            options_from = return_page;
        // Otherwise this page was itself opened from Options (return_page 5),
        // so Options keeps the Home or game page it already goes back to.
        if (options_from != 4) options_from = 0;
        page = 5;
    }
    void side(int target) {  // Settings or About
        if (page == 0 || page == 4 || page == 5) return_page = page;
        else if (page == 6) return_page = 0;
        else if (page == 3 && (map_return == 0 || map_return == 4 || map_return == 5)) return_page = map_return;
        // Settings, About and a map opened from Settings keep the return page
        // they were first reached from, so hopping in the sidebar adds no step.
        if (return_page != 4 && return_page != 5) return_page = 0;
        page = target;
    }
    void map() {
        if (page != 3) map_return = page;
        page = 3;
    }
    void back() {  // Esc, B and the Back buttons
        if (page == 3) page = map_return;
        else if (page == 1 || page == 2) page = (return_page == 4 || return_page == 5) ? return_page : 0;
        else if (page == 5) page = options_from == 4 ? 4 : 0;
        else if (page == 4 || page == 6) page = 0;
    }
};

// The intro plays every time the launcher is opened. The old splash_seen key
// is deliberately not consulted (a legacy value in shared.ini changes
// nothing); only "already shown in this process" stops it repeating on every
// view rebuild, and Replay asks for it again on purpose.
inline bool intro_on_open(bool shown_this_process, bool replay_requested, bool legacy_splash_seen) {
    (void)legacy_splash_seen;
    return replay_requested || !shown_this_process;
}

// ---- Round-2 intro: A turns, B arrives ------------------------------------
// 0.00-0.45 mark rises/fades; 0.38-1.08 one real 180 degree turn, slight
// lift; 1.02-1.28 sand settles + gold bloom + damped overshoot; 0.95-1.45
// rails/sleepers; 1.18-1.48 title; dwell on the settled composition to
// 2.32 (longer dwell; was seam at 1.62); 2.32-2.52 gold seam
// from the mark; 2.48-3.00 midnight halves part over the static, already
// composed PC home; rails/title fade 2.48-2.72, mark dissolves 2.68-2.98;
// control 3.00. Reduced motion: settled composition in over 300 ms, hold,
// crossfade 1.40-1.70, control 1.70. Skip: fresh press only, 150 ms fade.
inline constexpr double kSplashSeconds = 3.00;
inline constexpr double kSplashReducedSeconds = 1.70;
inline constexpr double kSplashFade = 0.15;

struct SplashClock {
    bool fade_only = false;
    double t = 0;
    bool released = false;
    double skip_at = -1;
    double duration() const { return fade_only ? kSplashReducedSeconds : kSplashSeconds; }
    // A held button at launch is not a skip: input counts only after release.
    bool step(double dt, bool held) {
        t += dt;
        if (!held) released = true;
        else if (released && skip_at < 0) skip_at = t;
        return t >= end();
    }
    double end() const { return skip_at >= 0 ? std::min(duration(), skip_at + kSplashFade) : duration(); }
    double shown_t() const { return skip_at >= 0 ? skip_at : t; }  // a skip freezes, then fades
    float alpha() const {  // whole-splash alpha: only the skip fade lowers it
        return skip_at >= 0 ? float(1 - smooth(seg(t, skip_at, skip_at + kSplashFade))) : 1.0f;
    }
};

struct SplashState {
    double mark_alpha, mark_cy, mark_scale, angle_deg, settle, bloom;
    double rails_p, rails_alpha, title_alpha, title_rise, seam_p, part_p, midnight_alpha, stars_alpha;
};
inline SplashState splash_state(double t, bool fade_only) {
    if (fade_only) {
        SplashState s = splash_state(1.60, false);  // the settled composition, no turn at all
        const double in = smooth(seg(t, 0, .30)), out = smooth(seg(t, 1.40, 1.70));
        s.seam_p = 0; s.part_p = 0;
        s.midnight_alpha = in * (1 - out) + (1 - in);  // midnight first, crossfade at the end
        s.midnight_alpha = 1 - out;
        s.mark_alpha *= in * (1 - out);
        s.rails_alpha *= in * (1 - out);
        s.title_alpha *= in * (1 - out);
        s.stars_alpha *= in;
        s.bloom = 0;
        return s;
    }
    SplashState s{};
    const double turn = in_out(seg(t, .38, 1.08));
    s.angle_deg = 180 * turn + (t > 1.08 ? 5 * std::sin(seg(t, 1.08, 1.38) * 3.14159265358979) : 0);
    s.settle = smooth(seg(t, 1.02, 1.28));
    s.mark_scale = lerp(.78, 1.0, out_cubic(seg(t, 0, .45))) *
                   (1 + .035 * std::sin(3.14159265358979 * seg(t, .38, 1.08))) *
                   lerp(1.0, .94, smooth(seg(t, 2.48, 3.00)));
    s.mark_cy = lerp(330, 286, out_cubic(seg(t, 0, .45))) - 26 * std::sin(3.14159265358979 * seg(t, .38, 1.08));
    s.mark_alpha = smooth(seg(t, 0, .28)) * (1 - smooth(seg(t, 2.68, 2.98)));
    s.bloom = t > 1.02 ? .75 * std::sin(3.14159265358979 * seg(t, 1.02, 1.65)) : 0;
    s.rails_p = seg(t, .95, 1.45);
    s.rails_alpha = 1 - smooth(seg(t, 2.48, 2.72));
    s.title_alpha = smooth(seg(t, 1.18, 1.48)) * (1 - smooth(seg(t, 2.48, 2.72)));
    s.title_rise = 18 * (1 - out_cubic(seg(t, 1.18, 1.48)));
    s.seam_p = smooth(seg(t, 2.32, 2.52));
    s.part_p = in_out(seg(t, 2.48, 3.00));
    s.midnight_alpha = 1;
    s.stars_alpha = smooth(seg(t, 0, .35));
    return s;
}

// ---- Per-game music choice --------------------------------------------------
// Stored per game (music_ph / music_st): "off", "track <sequence number>"
// (the number, not a list index, so a longer list later keeps the choice),
// or "file <name>" for the player's own WAV. Absent/unknown: the title theme.
struct MusicChoice {
    int track = 0;        // -1 = off, else an index into the game's track list
    std::string file;     // the player's own WAV (wins over track when set)
};
inline MusicChoice parse_music_choice(const std::string& v, const std::vector<int>& tracks,
                                      const std::vector<std::string>& files) {
    MusicChoice c;
    if (v == "off") { c.track = -1; return c; }
    if (v.rfind("file ", 0) == 0) {
        const std::string name = v.substr(5);
        if (std::find(files.begin(), files.end(), name) != files.end()) c.file = name;
        return c;
    }
    if (v.rfind("track ", 0) == 0) {
        const int n = std::atoi(v.c_str() + 6);
        for (size_t i = 0; i < tracks.size(); i++)
            if (tracks[i] == n) c.track = int(i);
    }
    return c;
}
inline std::string format_music_choice(const MusicChoice& c, const std::vector<int>& tracks) {
    if (!c.file.empty()) return "file " + c.file;
    if (c.track < 0) return "off";
    if (c.track < int(tracks.size())) return "track " + std::to_string(tracks[size_t(c.track)]);
    return "track " + std::to_string(tracks.empty() ? 0 : tracks[0]);
}
// The options row: Off, Title theme, Track 2 of N .. Track N of N, own WAVs.
inline int music_row_index(const MusicChoice& c, const std::vector<int>& tracks,
                           const std::vector<std::string>& files) {
    if (!c.file.empty()) {
        for (size_t i = 0; i < files.size(); i++)
            if (files[i] == c.file) return 1 + int(tracks.size()) + int(i);
        return 1;
    }
    return c.track < 0 ? 0 : 1 + c.track;
}
inline MusicChoice music_choice_for_row(int row, const std::vector<int>& tracks,
                                        const std::vector<std::string>& files) {
    MusicChoice c;
    if (row <= 0) { c.track = -1; return c; }
    if (row <= int(tracks.size())) { c.track = row - 1; return c; }
    const size_t f = size_t(row - 1 - int(tracks.size()));
    if (f < files.size()) c.file = files[f];
    return c;
}
inline double volume_gain(int volume) {  // 0..10, shown x10%, heard quadratic
    const double v = std::clamp(volume, 0, 10);
    return v * v / 100.0;
}
inline std::string music_key(const std::string& game) { return "music_" + game; }
inline std::string continue_picture_key(const std::string& game) { return "continue_picture_" + game; }

// A detached sound render may only land in the session that asked for it:
// stopping for a game launch bumps the generation, so a late puzzle jingle
// can never resurrect under the game or on the way back.
struct ShotGate {
    uint64_t generation = 0;
    uint64_t begin() const { return generation; }
    void invalidate() { generation++; }
    bool accept(uint64_t g) const { return g == generation; }
};

// Picture and state written together; allow a generous window, reject stale.
inline bool picture_current(int64_t state_mtime, int64_t picture_mtime) {
    int64_t d = state_mtime - picture_mtime;
    if (d < 0) d = -d;
    return d <= 600;
}
// Which continue picture, if any: 0 none, 1 resume_bottom.png (a current-
// scale capture, when a build produces one), 2 resume.png (both screens,
// the file the PC games actually write at quit). -1 means the file is not
// there. Only pictures written with this resume state count, and of those
// the newest wins (a tie keeps the dedicated bottom capture), so a stale
// bottom file can never shadow a fresh resume.png.
inline int choose_continue_picture(int64_t state_mtime, int64_t bottom_mtime, int64_t both_mtime) {
    const bool bottom = bottom_mtime >= 0 && picture_current(state_mtime, bottom_mtime);
    const bool both = both_mtime >= 0 && picture_current(state_mtime, both_mtime);
    if (bottom && both) return bottom_mtime >= both_mtime ? 1 : 2;
    return bottom ? 1 : both ? 2 : 0;
}
// A cached continue-picture texture is keyed by path AND the file's stamp,
// never by path alone: the games rewrite states/resume.png at the same path
// on every quit, and the launcher window (and its cache) lives across the
// whole session, so a path-only key showed the pre-game picture forever.
struct PictureStamp {
    std::string path;
    int64_t mtime = 0;   // whatever clock the caller stats with, compared only
    uint64_t size = 0;
    bool present = false;
};
inline bool picture_cache_current(const PictureStamp& cached, const PictureStamp& now) {
    return now.present && cached.present && cached.path == now.path && cached.mtime == now.mtime &&
           cached.size == now.size;
}
// 0 off, 1 on, 2 the retired test mode: still accepted as on so an old
// config keeps its launch sound, but never written again.
inline int clamp_sounds(int v) { return std::clamp(v, 0, 2); }

// The launch jingle, chosen once for both games, and the only launcher
// sound there is: it plays on Play/Continue and nowhere else, never on
// focus, selection or navigation. One row shows it, with Off as a choice;
// the two stored keys behind the row stay for compatibility. Sounds off
// (or missing, a fresh install) shows Off whatever launch_sound says;
// sounds on, legacy 2 included, shows the stored choice, where missing
// reads as the puzzle and an unknown value is the puzzle too, never a
// surprise silence. Choosing a sound writes launcher_sounds=1 with it;
// choosing Off writes launch_sound=5 and launcher_sounds=0.
inline constexpr int kLaunchPuzzle = 0, kLaunchItem = 1, kLaunchSmallItem = 2,
                     kLaunchHeart = 3, kLaunchGem = 4, kLaunchOff = 5;
inline int clamp_launch_sound(int v) { return v >= 0 && v <= kLaunchOff ? v : kLaunchPuzzle; }
inline int launch_row_choice(int sounds, int choice) {
    return clamp_sounds(sounds) == 0 ? kLaunchOff : clamp_launch_sound(choice);
}
inline bool launch_jingle_wanted(int sounds, int choice, bool has_rom) {
    return launch_row_choice(sounds, choice) != kLaunchOff && has_rom;
}
// Where a choice lives in that game's own sound archive: -1 for the puzzle
// (a sequence-archive effect, both games) and for off, else the sequence
// number. Numbers only, as with the music tracks: the sound itself is made
// from the player's own ROM, in memory.
inline int launch_sequence(const std::string& game, int choice) {
    static constexpr int kSequences[2][4] = {{40, 41, 45, 46}, {100, 101, 103, 106}};
    const int c = clamp_launch_sound(choice);
    if (c == kLaunchPuzzle || c == kLaunchOff) return -1;
    return kSequences[game == "st" ? 1 : 0][c - 1];
}
// The jingle's real length, capped so a bad render can never ring for ever.
// The longest offered sound (the Spirit Tracks gem) rings for under four
// seconds, so the cap is headroom, not a cut. Zero for anything unusable,
// which launches at once. This bounds the sound, not the launch: the launch
// only waits launch_head_start_ms of it.
inline long long launch_jingle_ms(long long samples, long long rate, long long channels) {
    if (samples < 2 || rate <= 0 || channels <= 0) return 0;
    return std::min(4500LL, (samples / channels) * 1000LL / rate);
}
// How long a launch actually waits: a short head start so the first notes
// are heard with the launcher still in front, then the game starts and the
// rest of the jingle rings out over its first moments (the game is a
// process of its own on both platforms, so the launcher's audio outlives
// the handoff). Waiting the whole sound out was the bug hands-on testing
// found: Play sat there for seconds. A sound shorter than the head start
// is never padded, and nothing unusable waits at all.
inline long long launch_head_start_ms(long long jingle_ms) {
    return std::max(0LL, std::min(200LL, jingle_ms));
}

// ---- Home layout: Original / Side by side -----------------------------------
// The same row, key and default as Android: "Home layout", launcher_layout,
// 0 Original (the PC library), 1 Side by side (the default). Side by side is
// the two-game suite only; a one-game or standalone launcher stays Original
// whatever a stale key says.
inline constexpr int kDefaultLayout = 1;
inline int clamp_layout(int v) { return v == 1 ? 1 : 0; }
inline bool side_by_side(int layout, bool suite, int games) {
    return clamp_layout(layout) == 1 && suite && games == 2;
}
// The slanted picker, 1280x720 design units (the Switch/Android audit): the
// chosen game is 770 at the seam's mid height, the other 510, the seam
// slants 0.16 units right per unit up, and it travels in 0.28 s, linear in
// time with smoothstep at draw, retargeting from where it actually was.
// Reduced motion lands at once. Raw 0 is the first game chosen, 1 the second.
inline constexpr double kPickerSeconds = 0.28;
inline constexpr double kPickerChosen = 770, kPickerSlant = 0.16;
inline double picker_raw(double from, double to, double elapsed_s, bool reduced) {
    if (reduced || elapsed_s >= kPickerSeconds) return to;
    if (elapsed_s <= 0) return from;
    return lerp(from, to, elapsed_s / kPickerSeconds);
}
inline double picker_seam_mid(double raw) {
    return lerp(kPickerChosen, kDesignW - kPickerChosen, smooth(raw));
}
inline double picker_seam_x(double raw, double y) {
    return picker_seam_mid(raw) + (kDesignH / 2 - y) * kPickerSlant;
}
inline double picker_on(double raw, int index) { return clamp01(1 - std::abs(smooth(raw) - index)); }
inline int picker_hit(double raw, double x, double y) { return x < picker_seam_x(raw, y) ? 0 : 1; }
// Scene chosen 1.00, other 0.42; a continue picture sits darker under the
// titles, 0.52 chosen and 0.30 other.
// The game's own painting (launcher_art.hpp) stays clear enough to be enjoyed beside the chosen one: 0.66.
inline double picker_light(double on, bool continue_picture, bool rom_art = false) {
    if (rom_art) return .66 + .34 * clamp01(on);
    return continue_picture ? .30 + .22 * clamp01(on) : .42 + .58 * clamp01(on);
}
// Where a painting goes behind one side (x0..x1 by y0..y1, its widest at the slant): large enough for the widest that
// side gets (`widest`), so that the seam uncovers it and never zooms it; its focus in the middle as far as the side stays
// filled; its ragged edge (kArtEdge) left out.
inline constexpr double kArtEdge = .0118;
inline RectD art_rect(double iw, double ih, double x0, double x1, double y0, double y1, double widest, double focus_x,
                      double focus_y, double zoom) {
    if (iw <= 0 || ih <= 0) return {x0, y0, x1 - x0, y1 - y0};
    const double in = 1 - 2 * kArtEdge;
    const double s = std::max(std::max(widest, x1 - x0) / (iw * in), (y1 - y0) / (ih * in)) * zoom;
    const double w = iw * s, h = ih * s;
    const double x = std::max(std::min((x0 + x1) / 2 - focus_x * w, x0 - kArtEdge * w), x1 - (1 - kArtEdge) * w);
    return {x, y0 - kArtEdge * h - (h * in - (y1 - y0)) * focus_y, w, h};
}
// The logo over a painting: at the foot, above the status line, or at the top under the rail (`lower`: a message or the
// update button is there), inside its side.
inline RectD art_logo(double iw, double ih, double centre, double side_w, double on, bool top, bool lower) {
    if (iw <= 0 || ih <= 0) return {centre, 566, 0, 0};
    double h = lerp(112, 138, clamp01(on)), w = h * iw / ih;
    const double room = std::max(0.0, side_w - 88);
    if (w > room) h *= room / w, w = room;
    return {centre - w / 2, top ? (lower ? 126 : 76) : 566 - h, w, h};
}
// The chosen game's home actions, one set in either layout: Play (or Choose
// ROM), Resume only when there is a real resume point, Details. Never a
// disabled resume on Home.
struct HomeActions { bool play, resume, details; };
inline HomeActions home_actions(bool installed, bool has_resume) {
    return {true, installed && has_resume, true};
}
// The main button's words: with an old build it says that the game is updated before it starts.
inline const char* play_label(bool installed, bool old_build) {
    return !installed ? "Choose ROM" : old_build ? "Update & Play" : "Play";
}
// Side by side chrome. The seam never crosses a control or a line of text:
// navigation lives in one opaque rail above the scenes (the seam starts
// under it), and the chosen game's actions and line are centred in that
// game's own panel, inside the seam's slant at every y they occupy. The
// geometry takes the seam where it actually is, so it holds mid-travel too:
// the action group narrows rather than crossing while its panel is still
// growing. Drawing and the mouse read the same rects.
inline constexpr double kPickerRailH = 64, kPickerMargin = 24;
// A window wider than 16:9 gets a wider slanted canvas (the scenes and the
// rail run to its edges) instead of black side bars. Height stays 720, the
// 1280 composition stays centred, and the cap keeps an extreme window from
// stretching the picker beyond recognition. Taller windows, and every other
// page, keep the letterboxed 1280x720 design.
inline double picker_canvas_w(double pw, double ph) {
    if (pw <= 0 || ph <= 0) return kDesignW;
    return std::clamp(kDesignH * pw / ph, kDesignW, 1920.0);
}
inline double picker_offset(double canvas_w) { return (canvas_w - kDesignW) / 2; }
// The x span of one game's panel between y0 and y1, clear of the seam (the
// slant means the tight end differs by side) and of the window edge.
struct SpanD { double x0, x1; double w() const { return x1 - x0; } double mid() const { return (x0 + x1) / 2; } };
inline SpanD picker_safe(int game, double raw, double y0, double y1, double canvas_w) {
    const double ox = picker_offset(canvas_w);
    const double top = picker_seam_x(raw, y0) + ox, bot = picker_seam_x(raw, y1) + ox;
    return game == 0 ? SpanD{kPickerMargin, std::min(top, bot) - kPickerMargin}
                     : SpanD{std::max(top, bot) + kPickerMargin, canvas_w - kPickerMargin};
}
struct PickerActions { RectD play, resume, details; };
inline PickerActions picker_actions(int game, double raw, bool resume, double canvas_w) {
    const double y = 636, h = 52, gap = 10;
    const SpanD safe = picker_safe(game, raw, y, y + h, canvas_w);
    double widths[3] = {resume ? 160.0 : 184.0, resume ? 148.0 : 0.0, 128.0};
    const double total = widths[0] + widths[1] + widths[2] + gap * (resume ? 2 : 1);
    const double scale = total > safe.w() ? safe.w() / total : 1.0;  // mid-travel: narrow, never cross
    double x = safe.mid() - total * scale / 2;
    PickerActions a{};
    a.play = {x, y, widths[0] * scale, h}; x += (widths[0] + gap) * scale;
    if (resume) { a.resume = {x, y, widths[1] * scale, h}; x += (widths[1] + gap) * scale; }
    a.details = {x, y, widths[2] * scale, h};
    return a;
}
// The top rail, right-aligned as one group: Launcher options, Settings,
// About, music when there is any, Quit. No button depends on the seam.
struct PickerRail { RectD options, settings, about, music, quit; };
inline PickerRail picker_rail(double canvas_w, bool music) {
    const double y = 12, h = 40, gap = 6;
    double widths[5] = {176, 104, 84, music ? 152.0 : 0.0, 80};
    double total = gap * (music ? 4 : 3);
    for (double w : widths) total += w;
    double x = canvas_w - 20 - total;
    RectD r[5]{};
    for (int i = 0; i < 5; i++) {
        if (widths[i] <= 0) continue;
        r[i] = {x, y, widths[i], h};
        x += widths[i] + gap;
    }
    return {r[0], r[1], r[2], r[3], r[4]};
}
// A trial ("Play the openings", off by default), two styles over the same video and music (pc_launcher_openings.hpp).
// Strip: a plain strip with both logos at the left, the chosen game's opening over the rest, one video at a time; a pick
// starts that game's opening and theme together from their beginning.
// Split: each side plays its game's opening from edge to edge, with no rail over it. Plain flat buttons: the chosen game's at the foot of its side, the launcher's own in one
// bar at the bottom right, where they stay whichever game is chosen. The mouse chooses a side by resting on it.
enum class OpeningMode { Off = 0, Strip = 1, Chosen = 2, Both = 3 };  // Chosen: Split, the other side stands still
inline int clamp_openings(int v) { return v < 0 || v > 3 ? 0 : v; }
inline constexpr double kStripW = 153;
struct StripPage { RectD logo[2], bar[2], foot[3], line, resume, play, details; };  // foot: Boss Rush, Settings, Quit
inline StripPage strip_page(bool resume, bool boss_rush, double canvas_w) {
    StripPage p{};
    for (int i = 0; i < 2; i++) p.logo[i] = {12, 36 + 104.0 * i, 130, 76}, p.bar[i] = {0, 33 + 107.0 * i, 7, 80};
    for (int i = boss_rush ? 0 : 1; i < 3; i++) p.foot[i] = {7, 556 + 40.0 * i, kStripW - 14, 38};
    const double y = 619, h = 61, gap = 9, right = canvas_w - 40;
    p.details = {right - 138, y, 138, h};
    const double pw = resume ? 104 : 190;
    p.play = {p.details.x - gap - pw, y, pw, h};
    if (resume) p.resume = {p.play.x - gap - 176, y, 176, h};
    p.line = {resume ? p.resume.x : p.play.x, y - 36, right - (resume ? p.resume.x : p.play.x), 36};
    return p;
}
// Its Settings: a cream page over the right of the scene.
inline constexpr double kFlatX = 507, kFlatPad = 47, kFlatRow = 56, kFlatTop = 160;
inline constexpr int kFlatRows = 7, kFlatTabs = 5;
// The first row shown, so that `row` of `rows` is.
inline int flat_scroll(int first, int row, int rows) {
    if (row >= 0 && row < rows) first = std::clamp(first, row - kFlatRows + 1, row);
    return std::clamp(first, 0, std::max(0, rows - kFlatRows));
}
inline constexpr unsigned kOpeningRestMs = 180;  // crossing the line for less changes nothing
struct OpeningPage { RectD line, resume, play, details, options, settings, music, quit, bar; };
inline OpeningPage opening_page(int game, double raw, bool resume, bool music, double canvas_w) {
    OpeningPage p{};
    const double y = 592, h = 58, gap = 9;
    const SpanD safe = picker_safe(game, raw, 556, y + h, canvas_w);
    const double w[3] = {resume ? 176.0 : 0.0, 148, 138};
    double x = game == 0 ? 40 : safe.x0 + 12;
    const double total = w[0] + w[1] + w[2] + gap * (resume ? 2 : 1);
    const double k = std::min(1.0, std::max(0.1, (safe.x1 - x) / total));  // mid-travel: narrow, never cross
    p.line = {x, y - 36, total * k, 36};
    if (resume) p.resume = {x, y, w[0] * k, h}, x += (w[0] + gap) * k;
    p.play = {x, y, w[1] * k, h}, x += (w[1] + gap) * k;
    p.details = {x, y, w[2] * k, h};
    const double u[4] = {154, 92, music ? 128.0 : 0.0, 64};
    const double bw = u[0] + u[1] + u[2] + u[3];
    double bx = canvas_w - 40 - bw;
    p.bar = {bx, 668, bw, 36};
    RectD* at[4] = {&p.options, &p.settings, &p.music, &p.quit};
    for (int i = 0; i < 4; i++) {
        if (u[i] > 0) *at[i] = {bx, 668, u[i], 36};
        bx += u[i];
    }
    return p;
}
// Launcher options sections, in row order: both games first (the launcher
// itself), then this game's music, continue picture and background, then
// updates. The last five rows are always those, with or without a layout row.
inline int launcher_section_row(int rows, int section) {
    return section == 0 ? 0 : section == 1 ? rows - 5 : rows - 2;
}
// ---- One press, one action, however many controllers report it --------------
// Windows often shows one PlayStation controller twice (Steam or DS4Windows adds
// a virtual Xbox pad beside it), so a single press arrives as two button-downs
// from two gamepads. Remapping took the first as "start listening" and the echo
// as the binding, then the real button as navigation. The same button from
// another gamepad within kEchoMs of the one taken is that echo, and is dropped.
// The same gamepad again is always a press: a quick double tap stays two.
struct PadEcho {
    static constexpr uint64_t kEchoMs = 120;
    int button = -1;
    uint32_t pad = 0;
    uint64_t at = 0;
    // True if this button-down is a press to act on, false if it is an echo.
    bool accept(int b, uint32_t from, uint64_t now) {
        if (b == button && from != pad && now - at < kEchoMs) return false;
        button = b, pad = from, at = now;
        return true;
    }
};
}  // namespace ntr::launcher_ux
