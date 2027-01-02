// Runtime for recompiled NDS games: the recompiled ARM9 code runs natively and drives the melonDS core,
// which emulates the rest of the console (ARM7, video, sound, timers, DMA, cartridge, Wi-Fi).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../../remaster/audio/audio_remaster_types.h"  // (enhanced audio's settings)
#include "ntr/recomp.h"

namespace ntr {

// Recompiled code tables (from the generated func_table.c).
struct GameCode {
    std::string game_code;
    const NtrFuncEntry* functions = nullptr;
    size_t function_count = 0;
    const NtrOverlayInfo* overlays = nullptr;
    size_t overlay_count = 0;
    const NtrFuncEntry* arm7_functions = nullptr;
    size_t arm7_function_count = 0;
    std::string arm7_sha1;  // the ARM7 binary they were recompiled from
    std::string arm7_note;  // why there are none
};

// DS buttons (KEYINPUT bit order, with X and Y following L).
enum Key : uint32_t {
    KeyA = 1u << 0, KeyB = 1u << 1, KeySelect = 1u << 2, KeyStart = 1u << 3,
    KeyRight = 1u << 4, KeyLeft = 1u << 5, KeyUp = 1u << 6, KeyDown = 1u << 7,
    KeyR = 1u << 8, KeyL = 1u << 9, KeyX = 1u << 10, KeyY = 1u << 11,
};

// How the DS video output is rendered.
enum class Renderer {
    Software,  // melonDS's software renderer: exact, native 256x192 only
    OpenGL,    // classic OpenGL renderer: 2D and 3D at `scale` x the native resolution (GL 3.2)
    Compute,   // compute-shader renderer: more accurate than OpenGL when upscaled, also at `scale` x (GL 4.3)
};

const char* renderer_name(Renderer r);
void set_link_costume_swap(void (*fn)(uint32_t* buf, uint32_t width, uint32_t height, uint32_t fmt, int choice));

// The renderer to try when `r` cannot start (no context of its OpenGL version, or a shader that does not compile or
// link): Compute, then OpenGL, then Software (which always runs).
constexpr Renderer fallback_renderer(Renderer r) {
    return r == Renderer::Compute ? Renderer::OpenGL : Renderer::Software;
}

// The texture filter for the game's 3D textures (OpenGL renderer only; Compute and Software draw them as the DS does):
// the DS reads each texture with nearest sampling, so upscaled textures show their texels as blocks. Smooth blends the
// four texels around a point (in the 3D shader: third_party/ffcc_smooth_tex.glsl). The others enlarge each texture on
// the CPU once, when the texture cache decodes it (third_party/texfilter, from LinkFarore's PH-PC-Recomp): xBR (Hyllian's
// level 2) or HQx (Maxim Stepin's) at 2x, 3x or 4x; a texture they leave at its size (one that keeps changing, a soft
// see-through one, one too large) is drawn smoothed. The values are the settings' tex_filter (0..7).
enum class TextureFilter { Off, Smooth, Xbr2, Xbr3, Xbr4, Hq2, Hq3, Hq4 };

// The game's HUD, for VideoSettings::hud_sides (third_party: the HUD sides patch, FfccHudProfile).
struct HudProfile {
    bool menu_bar_right = false;   // the Menu button, and the menu bar that slides out with it, are at the right
                                   // (Spirit Tracks); else at the left (Phantom Hourglass)
    bool hanging_from_top = false; // a cluster hanging from the top edge goes to its side whatever its length (Spirit
                                   // Tracks' train horn cord, which swings and is pulled)
    bool hearts_top_left = false;  // the hearts at the top left show that the HUD is up (Phantom Hourglass)
};

struct VideoSettings {
    Renderer renderer = Renderer::Software;
    int scale = 1;                   // internal resolution multiplier for the GL renderers (1-16)
    bool better_polygons = false;    // OpenGL: split quads better (fewer seams in upscaled 3D)
    bool hires_coordinates = true;   // Compute: keep sub-pixel vertex positions when upscaling
    bool stable_textures = false;    // all renderers: cut quads whose texture coordinates no perspective transform fits
                                     // into a grid, so the texture stays on the surface (the DS bends it by the view)
    TextureFilter tex_filter = TextureFilter::Off;  // OpenGL: the game's 3D textures smoothed or enlarged
    bool hd_sprites = false;         // OpenGL/Compute: the 2D sprites (hearts, icons, menu bars) as our own drawings
    int link_clothes = 0;                           // OpenGL/Compute: Link's clothes (0 Original, 1 Red, 2 Blue, 3 Purple)
    bool threaded = true;            // Software: render 3D on a worker thread
    bool interpolate = false;        // 3D at 60 fps: blend the game's 30 Hz scenes (one frame of latency)
    bool display_rate = false;       // with interpolate and a GL renderer: blend for each displayed frame instead,
                                     // through render_between() (3D at the display's refresh rate)
    bool smooth_cuts = false;        // turn camera cuts within the same place into smooth camera moves (0.7 s)
    int wide_extra = 0;              // OpenGL/Compute: extra 3D pixels on each side of the 256-wide picture, at 1x (widescreen);
                                     // the game's projection must be widened to match (cfie::aspect)
    bool hud_edges = false;          // OpenGL: the HUD's sprite clusters sit at the edges of the wide picture, not in the middle
    int hud_scale = 100;             // OpenGL: the HUD's size in percent
    bool hud_sides = false;          // with hud_edges: clusters in the HUD's top and bottom bands go to their side even
                                     // when not touching the edge, and a full-width bottom bar with the Menu button
    HudProfile hud_profile;          // with hud_sides: where the game has its HUD (the game sets it)
    bool wide_follow_scene = false;  // widescreen: a full-screen viewport is set again each frame from the scene's
                                     // wide state (a game that sets its viewport once per scene: Spirit Tracks)
};

// A layer job (GL renderers): a picture of chosen 2D layers of one engine, made with the frame beside the screens
// (Runtime::set_layer_jobs). The Single screen layout builds its scenes from them: a title's logo without its sky, a
// message box without the field, a menu's board without its content. (The idea and the layer rules are LinkFarore's,
// PH-PC-Recomp's include/layers.h, GPL-2.0-or-later.)
struct LayerJob {
    enum : uint8_t { BG0 = 1, BG1 = 2, BG2 = 4, BG3 = 8, OBJ = 16, ALL = 31 };
    int engine = 0;              // 0 engine A (the one with the 3D), 1 engine B
    uint8_t layers = ALL;        // BG0-BG3 and OBJ; BG0 is the 3D on engine A while its 3D is on
    bool backdrop = false;       // keep the backdrop colour (else alpha 0 where only it shows)
    bool no_bitmap = false;      // leave out bitmap backgrounds and bitmap sprites (display capture's pictures)
    bool cpu = false;            // also give its pixels (Frame::LayerPicture::pixels, a frame or more older), for analysis
    bool operator==(const LayerJob& o) const {
        return engine == o.engine && layers == o.layers && backdrop == o.backdrop && no_bitmap == o.no_bitmap &&
               cpu == o.cpu;
    }
    bool operator!=(const LayerJob& o) const { return !(*this == o); }
};
constexpr int kMaxLayerJobs = 16;

// One finished frame of both screens.
struct Frame {
    // Software renderer: the two 256x192 screens (0xAARRGGBB); null for the GL renderers.
    const uint32_t* top = nullptr;
    const uint32_t* bottom = nullptr;
    // GL renderers: a GL_TEXTURE_2D_ARRAY of (256 x 192) * scale texels (wider with widescreen), layer 0 the top screen,
    // layer 1 the bottom.
    unsigned gl_texture = 0;
    int scale = 1;
    // Widescreen: the array texture is (256 + 2 * wide_extra) * scale texels wide (0: 256 * scale). The screen that
    // shows engine A (the 3D one), layer `wide_layer`, fills it; the other screen's 256 pixels are in the middle.
    int wide_extra = 0;
    int wide_layer = 0;
    // The picture's 3D is not this frame's: with VideoSettings::display_rate it is left out while every picture shown comes
    // from Runtime::render_between(). For the frame itself, Runtime::render_shown().
    bool no_3d = false;
    // VideoSettings::hud_edges: the HUD's sprite clusters moved out to the wide picture's edges (DS pixels before the
    // move, and how far they moved): a touch on one belongs to the DS pixel it covers before the move.
    struct HudMove {
        int x0, y0, x1, y1, dx;
    };
    int hud_moves = 0;
    int hud_absent = 0;  // frames without the game's HUD on screen (GPU renderers; 0 with the software one)
    HudMove hud_move[32]{};
    // The layer jobs asked for (Runtime::set_layer_jobs), in the same order, as this frame drew them (GL renderers;
    // none with the software one). gl_texture: a one-layer GL_TEXTURE_2D_ARRAY, `width` x 192 DS pixels at `scale`
    // (engine A's is as wide as its widescreen picture, the DS's 256 in the middle; engine B's 256), 0 if the frame did
    // not draw it. pixels: with LayerJob::cpu, the picture at 1x (width x 192, 0xAARRGGBB), from the frame before, or
    // an older one while the GPU is behind (the game does not wait for it); null until there is one; valid until the
    // next frame. All jobs' pixels that are `pixels_new` in a frame are of one and the same frame, `from`.
    struct LayerFrom {  // the frame `pixels` were drawn in
        int wide_layer = 0;
        int hud_moves = 0;
        HudMove hud_move[32]{};
    };
    struct LayerPicture {
        LayerJob job;
        unsigned gl_texture = 0;
        int width = 0;
        const uint32_t* pixels = nullptr;
        int pixels_width = 0;  // (the width of `pixels`, which may be an older picture's)
        bool pixels_new = false;  // (came with this frame; else the same as in the frame before)
        const LayerFrom* from = nullptr;  // (with `pixels`)
    };
    int layer_count = 0;
    LayerPicture layer[kMaxLayerJobs]{};
    // The 2D engines' registers as the frame ended (both renderers; [0] engine A, [1] engine B): DISPCNT, BG0-3CNT,
    // MASTER_BRIGHT. (Which layers are on, their priorities, a fade the final pass applies to the screens but not to
    // the layer jobs.)
    uint32_t dispcnt[2]{};
    uint16_t bgcnt[2][4]{};
    uint16_t master_bright[2]{};
    // The sprites each engine shows (OAM entries not disabled and not parked below the screen, y 192-223): a title's
    // banner is many sprites, a field's HUD a few.
    int obj_count[2]{};
    // Measurements of the emulation up to this frame (testing, see docs/TESTING.md).
    double emu_ms = 0;               // host time spent emulating this frame (not the frontend's pacing or presenting)
    double render_ms = 0;            // of that, melonDS's renderers on the CPU (only with set_render_timing on)
    uint64_t interp_steps = 0;       // instructions the interpreter ran for the frames' functions this frame
    uint64_t state_hash = 0;         // RuntimeOptions::frame_hash: a hash of the emulated memory and the CPU's clock
};

// Callbacks into the frontend.
class Host {
public:
    virtual ~Host() = default;
    // Called once per emulated frame. Return false to quit.
    virtual bool on_frame(const Frame& frame) = 0;
    // Interleaved stereo samples at 48000 Hz produced during the last frame.
    virtual void on_audio(const int16_t* samples, size_t frames) {}
    // Instead of on_audio while enhanced audio is on: interleaved float frames of 2, 6 or 8 channels (in SDL's order)
    // at 48000 or 96000 Hz.
    virtual void on_audio_enhanced(const float* samples, size_t frames, int rate, int channels) {
        (void)samples, (void)frames, (void)rate, (void)channels;
    }
    virtual void on_save(const uint8_t* data, size_t size) {}
    // The save state asked for with Runtime::request_save_state (empty: the game gave no moment to take it, see
    // there). Called on the game thread.
    virtual void on_state_saved(std::vector<uint8_t> state) {}
    // Asked as a state is taken: may its packing (a good 10 ms) be done later, on another thread? Then on_state_taken gets
    // it in place of on_state_saved; the call it is given packs it, once, on any thread, the game running on meanwhile.
    virtual bool pack_state_later() { return false; }
    virtual void on_state_taken(std::function<std::vector<uint8_t>()> pack) { on_state_saved(pack()); }
    // The state given to Runtime::request_load_state was loaded, or not (`error` says why; the game then goes on as
    // it was). Called on the game thread.
    virtual void on_state_loaded(bool ok, const std::string& error) {}
};

// Which of a game's sounds the volume sliders take for what. A song (a sequence file of its own) is Music and what its
// archives of sound effects hold is Sound effects, but for these. The numbers are those of the game's sound archive.
struct SoundRules {
    uint32_t effect_players = 0;         // songs whose entry names one of these players (a bit each) count as effects
    std::vector<uint16_t> effect_songs;  // and these
    std::vector<uint16_t> music_songs;   // these are music all the same
    int beep_archive = -1;               // the low health beep: its archive of effects...
    std::vector<uint16_t> beeps;         // ...and its numbers in there
};

struct RuntimeOptions {
    std::vector<uint8_t> save_data;  // initial cartridge save memory (may be empty)
    bool trace_calls = false;
    bool trace_threads = false;
    bool perf = false;         // log emulation cost and interpreter use every 60 frames
    std::string interp_census_path;  // optional output path (or env NTR_INTERP_CENSUS) for interpreter attribution census
    bool arm7_recomp = false;  // opt-in recompiled ARM7 (env NTR_ARM7=recomp|interp, Android files/arm7_recomp); default off
    bool fps_probe = false;    // log how often the game makes a new 3D frame, display capture and 3D screen use
    int clock = -2;            // the DS's clock at start (Runtime::set_clock: -2 kClockLeft)
    int clock_days = 0;        // and its days after today
    bool gx_probe = false;     // log how well each 3D scene's GX command stream matches the previous one
    bool gx_check = false;     // replay each 3D scene's GX commands and check the polygon list comes out the same
    uint64_t gx_dump_at_frame = 0;  // write the first 3D scene swapped in at or after this frame to gx_scene.txt
    bool frame_hash = false;   // Frame::state_hash (a few hundred microseconds a frame)
    bool trace_files = false;  // log which ROM file each cartridge read hits (with the frame number)
    // Speed-ups (set_fast_cart, set_cpu_speed) at start.
    bool fast_cart = true;
    int cpu_speed = 4;
    uint8_t language = 1;      // the firmware's language, which the game plays in: 0 Japanese, 1 English, 2 French, 3 German, 4 Italian, 5 Spanish
    std::string console_name;  // the console's name (its firmware nickname, up to 10 characters, UTF-8; empty: melonDS's)
    // Builds with FFCC_TRACE_ENTRY only: write each function's first/last frame and call count here on exit.
    std::string profile_path;
    uint64_t dump_at_frame = 0;  // print the CPU state and recent function entries at this frame (debugging)
    // Write the 4 MB main RAM to <path> after these frames (reverse engineering: diff two dumps to find a variable).
    std::vector<std::pair<uint64_t, std::string>> ram_dumps;
    // The CPU sync interval: the melonDS NextTarget cap in system cycles (64 = melonDS's value).
    int sync_cycles = 64;
    uint64_t sync_after_frame = 0;  // keep 64 until this frame, then sync_cycles (0 = from the start)
    // Scheduler event batching (melonDS ffcc patches): how many RTC ticks and SPU samples run per
    // scheduler event. 1 is melonDS's behaviour; larger values cut how often the ARM7's run is sliced.
    int rtc_batch = 1;
    int spu_batch = 1;
    // Touchscreen/mic SPI transfers complete at once instead of over a scheduled event (melonDS ffcc patch).
    bool spi_instant = false;
    // PH only: the game's silent mic auto-sampler runs natively once a frame, its ARM7 timer IRQ masked
    // (melonDS ffcc patch). Off by default; the runtime re-validates the sampler's layout every frame
    // and runs the real handler on any mismatch or on mic input.
    bool mic_fast = false;
    // Host-only audio output gain percentages (0..100, default 100 = neutral; never modifies guest SPU capture).
    int master_volume = 100;
    int music_volume = 100;
    int sfx_volume = 100;
    int beep_volume = 100;  // the low health beep
    SoundRules sound_rules;
    // Enhanced audio (default off: melonDS's own sound, untouched).
    pt::remaster::audio::AudioRemasterConfig audio;
    // Native subsystems (Track 2, opt-in): "melonds" (default), "compare", or "native".
    // Empty reads NTR_SCHED / NTR_SPI from the environment and defaults to "melonds".
    std::string sched_mode;
    std::string spi_mode;
    // The GL renderers need a current OpenGL context (3.2 core, or 4.3 for Compute) with its functions loaded through
    // melonDS's glad (gladLoadGLLoader) on the thread that calls run(). Without one they fall back to Software.
    VideoSettings video;
};

class Runtime {
public:
    virtual ~Runtime() = default;
    static std::unique_ptr<Runtime> create(std::vector<uint8_t> rom, const GameCode& code, Host& host,
                                           RuntimeOptions options = {});

    // Boots the game and runs until the host asks to quit. Returns a process exit code.
    virtual int run() = 0;

    // Input (thread-safe to call from Host::on_frame).
    // Key bits that are held, and those that went down since the last call even if already released (input events
    // see taps shorter than a frame).
    virtual void set_buttons(uint32_t held, uint32_t pressed) = 0;
    virtual void touch(int x, int y) = 0;
    virtual void release_touch() = 0;

    // Video settings. A change takes effect at the next frame boundary; video() reports what is in use (a GL
    // renderer that failed to start falls back to Software).
    virtual void set_video(const VideoSettings& settings) = 0;
    virtual VideoSettings video() const = 0;

    // Speed-ups against the game's stalls. When an attack lands, the game loads and sets up data for a frame or two
    // of ARM9 time, more than its 30 Hz tick leaves: the tick runs late and the picture hitches (on the DS as well).
    // Cartridge reads without the card's delays (most of that load time; the game waits on every word):
    virtual void set_fast_cart(bool on) = 0;
    // The ARM9 at 1, 2 or 4 times the DS's 67 MHz (from the next frame). The game is paced by VBlank, so a faster
    // CPU only waits longer in between.
    virtual void set_cpu_speed(int multiplier) = 0;

    // The DS's clock (its RTC, which the game reads for the time and the date), from the next frame and again after
    // each state loaded (a state carries the time it was taken at): kClockReal the computer's local time; 0 to 23
    // `days` days after today at that hour (clock_date.hpp), from where it goes on by itself; kClockLeft as it is
    // (melonDS's: 1 January 2000, midnight).
    static constexpr int kClockReal = -1, kClockLeft = -2;
    virtual void set_clock(int hour, int days) = 0;

    // With VideoSettings::display_rate, from Host::on_frame: a frame shown `x` (0 to 1) of an emulated frame after
    // the current one, its 3D blended between the game's last two scenes. Returns a GL texture laid out like
    // Frame::gl_texture (valid until the next call), or 0 when the current frame is the one to show.
    virtual unsigned render_between(double x) = 0;
    // The same in two-screen 3D (each screen's scene every second frame), for the screen with the 3D in the current frame
    // (Frame::wide_layer) alone: `t` (0 to 1) of the way from its scene before to its latest. 0: nothing to blend.
    virtual unsigned render_dual(double t) = 0;
    // The current frame's picture as it should be, when Frame::no_3d. 0: there is none better.
    virtual unsigned render_shown() = 0;

    // Layer jobs (GL renderers) for the frames after this one, until set again (`count` 0: none). Call from
    // Host::on_frame: the next frame draws them, and its Frame::layer holds the pictures. Asking one frame ahead
    // costs nothing in latency for a scene chosen from the frame before. Up to kMaxLayerJobs; each is one more
    // pass of the 2D compositor over the engine's screen.
    virtual void set_layer_jobs(const LayerJob* jobs, int count) {
        (void)jobs;
        (void)count;
    }

    // Save states: the whole console and the game's threads, in a byte string (savestate.cpp). Both from
    // Host::on_frame. A state is taken at the next moment every guest thread but the running one is parked, which
    // comes within a frame or two (Host::on_state_saved gets it); after about five seconds without one the request
    // ends with an empty state. A state loads at the end of the frame (Host::on_state_loaded). The cartridge's save
    // memory comes back with the state (the game's RAM and its save must match); the player's save file changes
    // only when the game next saves (Host::on_save).
    virtual void request_save_state() = 0;
    virtual void request_load_state(std::vector<uint8_t> state) = 0;
    // Marks the states taken from now on (kStateSandbox...; 0, the start value: none). A state with no marks is
    // written as before, so other builds read it; one with marks is read only by builds that know them.
    virtual void set_state_flags(uint32_t flags) = 0;

    // Reads the ARM9's view of main RAM, DTCM or ITCM (a game hook in the frontend looking at the game's state),
    // without touching the bus: 0 elsewhere. From Host::on_frame.
    virtual uint32_t peek32(uint32_t address) const = 0;
    // A halfword of the picture's own memory as the frame that ended had it: the 2D engines' registers that can be read and
    // their layers' scroll, the palettes, video memory and the sprites (OAM). 0 elsewhere. From Host::on_frame.
    virtual uint16_t video16(uint32_t address) const {
        (void)address;
        return 0;
    }
    // Writes a word of main RAM (0x02000000-0x023FFFFF) or DTCM (0x027E0000-0x027E3FFF), aligned down to 4, between
    // frames, as a game hook in the frontend changing the game's state (where Phantom Hourglass's ship is). False, and
    // nothing written, elsewhere.
    // From Host::on_frame.
    virtual bool poke32(uint32_t, uint32_t) { return false; }
    // The player turns the camera in this frame (a free camera, which the game knows nothing of): its quick steps are no
    // camera cuts. From Host::on_frame.
    virtual void camera_by_hand() {}
    // Engine A (the 3D one) shows on the top screen now (POWCNT1 bit 15), as the game last set it. Phantom Hourglass
    // moves it there when the map comes down to the touch screen. From Host::on_frame.
    virtual bool engine_a_on_top() const { return false; }
    // POWCNT1 bit 15: engine A (the 3D) on the top screen this frame. From Host::on_frame.
    virtual bool screen_swap() const { return false; }
    // Cinema effects on the 3D picture (before 2D, so text and the HUD stay on top): black bars, and a depth of field
    // focused on the middle of the picture (OpenGL renderer only). Each 0 off, 1 in cutscenes (the game's HUD gone),
    // 2 always; they come in and go out over half a second.
    virtual void set_cinema(int bars, int depth_of_field) {
        (void)bars;
        (void)depth_of_field;
    }
    // Real-time lighting on the 3D picture (before 2D; OpenGL renderer only): shadows from a sun, and light from flames
    // and magic. Off by default; nothing is done while it is off.
    virtual void set_lighting(bool on) { (void)on; }
    virtual void set_lighting_indoors(bool indoors) { (void)indoors; }
    // Contact shadows (ambient occlusion) and glow (bloom) on the 3D picture (before 2D; OpenGL renderer only):
    // 0 Off (default), 1 Soft, 2 Strong.
    virtual void set_contact_shadows(int mode) { (void)mode; }
    virtual void set_glow(int mode) { (void)mode; }
    // Host-only audio gain sliders (0..100%, thread-safe from main/UI thread; smoothed over ~10 ms in SPU mix).
    virtual void set_audio_gains(int master_percent, int music_percent, int sfx_percent, int beep_percent) {
        (void)master_percent;
        (void)music_percent;
        (void)sfx_percent;
        (void)beep_percent;
    }
    // Enhanced audio, from the next frame. Thread-safe.
    virtual void set_enhanced_audio(const pt::remaster::audio::AudioRemasterConfig& config) { (void)config; }
    // The enhanced songs that are made, and how many there will be (0: not known yet).
    struct MusicProgress {
        int made = 0, all = 0;
    };
    virtual MusicProgress music_progress() const { return {}; }
};

// A save state's marks (Runtime::set_state_flags).
constexpr uint32_t kStateSandbox = 1u << 0;  // taken in the developer sandbox: its save memory is not the player's
// The marks of the save state in `data` (0: none, as in every state from before there were marks), or -1 if `data` is
// not a save state. Reads its header only.
int state_flags(const uint8_t* data, size_t size);

// The microphone: while on, the DS's mic hears loud noise, as when the player blows into it or shouts (a button can
// stand in for the mic). Thread-safe.
void set_mic_blow(bool on);
// The frame timing log (the frontend's Performance log): measure the CPU time melonDS's renderers take each frame
// (Frame::render_ms). Off by default: a few hundred clock reads a frame.
void set_render_timing(bool on);
// Widescreen with the HUD at the sides: a cluster at a side edge half way down the touch screen goes to that edge too
// (a vehicle's controls - Phantom Hourglass's Go / Stop lever; never on foot, where such sprites are the scene's).
// From the game thread (Host::on_frame), which also draws.
// `columns` 1: the sprites in the left 48 columns too (fishing's gauge), `column_in` DS pixels in from the edge
// (neither: all of the HUD's left side that far in). 2: those in the right 48 columns too, to the right edge (the gauge
// in a left-handed save).
void set_hud_edge_controls(bool on, int columns = 0, int column_in = 0);
// A cutscene's black bars above and below are left out: the scene fills the screens. From the game thread too.
void set_no_letterbox(bool on);
// The pause screen's veil (every other row dark) as an even half shade (the GPU renderers). From the game thread too.
void set_even_veil(bool on);
// A bar as wide as the DS screen (the Items and Menu bars) spans the wide picture (wide_bar.hpp). From there too.
void set_full_bars(bool on);
bool mic_blow();
// Play the embedded blow sample while held (separate from generated noise for shout interactions).
void set_mic_sample(bool on);
bool mic_sample_active();
// A shout while held: full-scale noise with no blow in it, for the places that ask the player to shout (a blow fails
// them, and a shout is not a blow). It comes before the two above. Thread-safe.
void set_mic_shout(bool on);
bool mic_shout();

// The lid: closed while on (games that ask to close the DS, e.g. to stamp a map from one screen onto the other). The
// runtime applies it at the next frame boundary. Thread-safe.
void set_lid_closed(bool closed);
bool lid_closed();
// One tap of the lid: closed for `frames` emulated frames (with set_lid_closed's own hold, either one closes it), then
// open again, which wakes a DS that went to sleep. Another tap meanwhile only lengthens it. Thread-safe.
constexpr int kLidPulseFrames = 30;
void pulse_lid_close(int frames = kLidPulseFrames);
// Whether the DS is asleep (its lid closed, the game put it to sleep): the screens are off. Thread-safe.
bool is_sleeping();

// The message of the last fatal error ("" if there was none). A crash report quotes it: the log may not have it yet.
const char* last_fatal();

}  // namespace ntr
