// The PC launcher (Phantom Tracks & standalone PH/ST): SDL3 2D renderer + embedded Inter font (stb_truetype) +
// embedded PNG cover art (SDL_LoadPNG_IO). Sidebar rail + Hero view + Unified Settings + About view.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "button_map.hpp"
#include "launch_options.hpp"
#include "launcher_ux_logic.hpp"
#include "vehicle_binds.hpp"

namespace ntr::launcher {

class BossRushLauncherModel;
struct LauncherScript;

enum class Action {
    None,
    Play,
    Continue,
    ChangeRom,
    Rebuild,
    OpenFolder,
    ReportBug,
    Migrate,
    Quit,
    Changed,
    ControlsChanged,
    SelectGame,
    Install,
    Uninstall,
    ImportLegacy,
    ChangeScope,
    RestoreDefaults,
    CheckUpdates,
    DownloadUpdate,
    ApplyUpdate,
    LaunchTestState,
    OpenGitHub,
    OpenControllerMap,
    CloseControllerMap,
    ToggleMusic,
    MakePortable,
    LaunchBossRush,
};

enum class Category {
    Display = 0,
    Graphics = 1,
    Audio = 2,
    Controls = 3,
    Accessibility = 4,
    Game = 5,  // (up to here: settings, with the "Settings for" row)
    Launcher = 6,
    Games = 7,
    Advanced = 8,
    Count = 9,
};

// A game's own painting and logo from the player's ROM (pc_launcher_art.hpp): plainly enlarged at once, then the better
// ones. Empty: none (yet).
struct ArtPixels {
    int w = 0, h = 0;
    std::vector<uint32_t> argb;
};
struct RomArtShown {
    std::shared_ptr<const ArtPixels> plain, plain_logo, fine, fine_logo;
    float focus_x = .5f, focus_y = .5f, zoom = 1;
    bool logo_top = false;
    bool empty() const { return !plain && !fine; }
};

// A picture of a game's opening (pc_launcher_openings.hpp), and whether the video is being made. No frame: none (yet).
struct VideoFrame {
    int w = 0, h = 0;
    std::vector<uint8_t> nv12;
};
struct OpeningShown {
    std::shared_ptr<const VideoFrame> frame;
    uint64_t serial = 0;  // another number: another picture
    bool making = false;
    bool expected = false;  // there is a video to come
    bool fresh = false;     // (Strip) the picture is of the opening as it began for this pick
};

struct GameEntry {
    std::string id;
    std::string short_name;
    std::string series;
    std::string title;
    std::string subtitle;
    int art = 0;
    uint32_t accent = 0x22B8CF;
    bool installed = false;
    bool can_play = false;
    bool old_build = false;  // (with can_play: another version built the game, Play builds it again)
    std::string rom_line;
    std::string rom_note;  // a D-pad patched ROM: ntr::kDpadPatchedNote
    std::string game_line;
    std::string resume_time;
    std::string migrate_line;
    bool can_migrate = false;
    std::string legacy_import_line;
    bool can_import_legacy = false;
    std::string resume_picture;  // validated by caller against resume.state
    bool resume_bottom_half = false;
    bool continue_picture = false;  // this game's own opt-in
    std::string background;  // the player's own picture (launcher_background.hpp), before every other; "" = none
    bool has_save = false;
    std::string rom_path;    // where the ROM is, or where it goes
    std::string saves_path;
};

struct Option {
    // Text: a button (choices[0]) that opens a one-line text field on `value`.
    // Slider: a level, its choices along a bar (Left / Right step it, the mouse drags it; Action::Changed when let go).
    enum class Kind { Stepper, Toggle, Action, Text, Slider };

    std::string label;
    std::vector<std::string> choices;
    int chosen = 0;
    std::vector<bool> enabled;
    Kind kind = Kind::Stepper;
    int category = 0;  // Category index (for unified Settings)
    std::string sublabel;
    std::string key;   // optional identifier for main.cpp
    std::string value; // (Text) what is typed, handed back with Action::Changed
    std::string help;  // (Text) shown under the field, a line break between its lines
    std::string section;  // a heading above this row
    std::string badge;    // a small word beside the label, as in the game's menu ("BETA"; "": none)
};

// The option with a word beside its label.
inline Option with_badge(Option o, const char* badge) {
    o.badge = badge;
    return o;
}

struct View {
    std::string app_name;     // "Phantom Tracks"
    std::string short_name;   // "PH" / "ST"
    std::string series;       // "The Legend of Zelda"
    std::string title;        // "Phantom Hourglass"
    std::string subtitle;     // hero description
    std::string version;      // "v0.1.0 (abc1234)"
    int art = 0;              // 0 = sea, 1 = railway
    uint32_t accent = 0x22B8CF;
    std::string rom_line;
    std::string rom_note;  // shown under the ROM line, in the warning colour
    std::string game_line;
    std::string data_dir;
    std::string portable_line;       // Settings > Files > Portable copy (suite_paths.hpp)
    bool can_make_portable = false;  // (the per-user folder is in use, or a portable copy did not finish)
    std::string portable_button = "Make portable";  // ("Copy again" when a copy did not finish)
    std::string resume_time;
    bool can_play = false;
    bool old_build = false;  // (with can_play: another version built the game, Play builds it again)
    std::string migrate_line;
    bool can_migrate = false;
    std::vector<Option> options;
    bool has_controls = false;
    ntr::ButtonMap buttons = ntr::default_button_map();
    // The Controller Mapping page's vehicle pages beside On foot (vehicle_binds.hpp): the train's and the ship's
    // buttons (index: ntr::VehicleSet), each kept in its own game's settings.ini. Shown when vehicle_pages is set.
    bool vehicle_pages = false;
    std::array<ntr::VehicleBinds, ntr::kVehicleSets> vehicle_binds{ntr::default_vehicle_binds(ntr::VehicleSet::Train),
                                                                   ntr::default_vehicle_binds(ntr::VehicleSet::Boat),
                                                                   ntr::default_vehicle_binds(ntr::VehicleSet::Salvage)};

    // Its Items page: the keys that put an item in Link's hand, [0] Phantom Hourglass's and [1] Spirit Tracks's, each
    // kept in its own game's settings.ini (item_keys).
    std::array<std::array<int, ntr::kMaxItemKeys>, 2> item_keys{};

    // Suite mode fields
    std::vector<GameEntry> games;
    int selected_game = 0;
    int settings_scope = 0;  // 0 = All games (shared), 1..N = games[i-1]
    bool suite_settings = false;  // true when using the unified Settings
    const unsigned char* suite_icon_png = nullptr;
    size_t suite_icon_png_size = 0;
    std::string dropped_rom_path;

    // Updater UI state
    std::string update_banner;
    std::string launcher_update_status;
    bool update_available = false;
    bool update_downloading = false;
    bool update_ready = false;
    float update_progress = 0.0f;

    // Advanced dev test states (for active game when dev=1)
    bool dev_enabled = false;
    std::vector<std::string> test_states;
    int selected_test_state = -1;

    // Optional feedback toast
    std::string toast;
    bool splash_pending = false;
    bool splash_fade = false;       // reduced motion
    bool continue_picture = false;  // opt-in, default off (standalone)
    int launcher_layout = 0;  // launcher_layout: 0 Original, 1 Side by side (the setting's default), suite two games only
    const unsigned char* mark_png = nullptr;  // shape-drawn hourglass mark
    size_t mark_png_size = 0;
    // 0 = no music hint, 1 = on, 2 = off, 3 = making; read live when set.
    std::function<int()> music_hint;
    std::function<void(View&)> refresh_update;  // live updater state, polled in run()
    std::function<RomArtShown(int)> rom_art;  // a game's pictures as they are now, asked every frame (one game: of 0)
    int openings = 0;  // launcher_ux::OpeningMode, a trial: the home page with the games' openings playing
    const unsigned char* flat_font = nullptr;  // (its letters: RocknRoll One)
    std::function<OpeningShown(int)> opening;
    // Every turn of run(): the page is up, the window is in use, the intro does not cover it any more.
    std::function<void(bool home, bool in_use, bool seen)> openings_play;
    std::function<void()> on_splash_done;  // optional; the intro plays on every open
    BossRushLauncherModel* boss_rush = nullptr;
};

struct BuildProgress {
    std::string title;         // e.g. "Building Phantom Hourglass"
    std::string stage_label;   // e.g. "Recompiling ROM to C..."
    std::string compiler_tag;  // e.g. "Clang -O2" or "TinyCC"
    std::string footer_note;   // e.g. "Built once on this device. Saves and settings are preserved."
    int stage_index = 0;       // 0=Unpack, 1=Recompile, 2=Compile, 3=Link
    int percent = 0;           // 0..100
    uint64_t elapsed_sec = 0;
    uint32_t accent = 0x22B8CF;
    int game = -1;  // whose picture is beside the title (0 or 1; -1: cover_png)
    const unsigned char* cover_png = nullptr;
    size_t cover_png_size = 0;
};

class Window {
public:
    Window(const char* title, const unsigned char* font, size_t font_size);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool ok() const { return renderer_ != nullptr; }
    Action run(View& view);
    void render_build_progress(const View& view, const BuildProgress& bp);
    void on_resize_event() { fit_window(); }
    int changed_option = -1;
    int active_category() const { return category_; }
    void hide();
    void show();
    // Back from a game: the controllers again from scratch (see the .cpp).
    void reopen_pads();
    // Headless screenshots (dummy video + software renderer): one composed
    // frame of a synthetic view to a PNG, splash time injected, no GUI.
    bool capture(View& view, int page, const std::string& path, double splash_t = -1, bool fade_only = false, int category = -1, int window_w = 1280, int controls_mode = -1, int edit_option = -1, int window_h = 720);

private:
    struct Fonts;
    struct CoverTex {
        const unsigned char* ptr = nullptr;
        SDL_Texture* tex = nullptr;
        int w = 0, h = 0;
    };
    struct Stop {
        SDL_FRect at{};
        Action action = Action::None;
        int rail_page = -1;     // 0 = Hero, 1 = Settings, 2 = About
        int rail_game = -1;     // game index in sidebar
        int category = -1;      // settings category index
        int scope_delta = 0;    // -1 / +1 on Game scope stepper
        int option = -1;        // index into view.options
        int option_delta = 0;   // -1 / +1 for stepper or toggle
        int control_ds = -1;    // 0..13 ntr::PadSlot (the DS buttons, the screen swap, the blow)
        int control_extra = -1; // 1 = lid_key, 2 = zelda_key
        int control_preset = -1; // 0=Nintendo, 1=Xbox, 2=DefaultKeys, 3=WasdKeys, 4=the vehicle's defaults
        int test_state = -1;    // index into view.test_states
        std::string text;
        bool enabled = true;
        bool primary = false;
        // (after the rest: some stops are built with the fields in order)
        int control_mode = -1;   // the mapping page's chips: 0 On foot, 1 Train, 2 Boat, 3 Salvage, 4 Items
        int control_action = -1; // a vehicle action's row (vehicle_binds.hpp)
        int ui = -1;             // suite home / game page / options control
        int ui_arg = 0;
    };

    std::vector<Stop> layout(const View& view) const;
    void draw(const View& view, const std::vector<Stop>& stops, bool present = true);
    bool suite(const View& view) const;
    void rail_stops(const View& view, std::vector<Stop>& stops) const;
    bool side_page() const;  // Settings, About or the controller map
    Action to_side_page(int page);
    // Page moves, all through launcher_ux::PageNav so no two pages can point at each other.
    launcher_ux::PageNav page_nav() const;
    void set_page_nav(const launcher_ux::PageNav& nav);
    void nav_home();
    void nav_game();
    void nav_options();
    void nav_side(int page);
    void nav_map();
    void nav_back();
    void draw_picker(const View& view, const std::vector<Stop>& stops);
    void draw_side_by_side(const View& view, const std::vector<Stop>& stops);
    bool side_by_side_home(const View& view) const;
    bool openings_home(const View& view) const;
    void draw_openings(const View& view, const std::vector<Stop>& stops);
    bool opening_video(const View& view, int game, double raw, double light);
    SDL_Texture* video_texture(const OpeningShown& shown, int game);  // brought up to date
    // The logo strip (launcher_ux::strip_page) and its Settings (page_ 7).
    bool strip(const View& view) const;
    bool strip_up(const View& view) const { return strip(view) && (page_ == 0 || page_ == 7); }
    void draw_strip(const View& view, const std::vector<Stop>& stops);
    void draw_strip_scene(const View& view, int game, double alpha, bool fresh_only);
    void draw_flat_settings(const View& view, const std::vector<Stop>& stops);
    void layout_strip(const View& view, std::vector<Stop>& stops) const;
    Action strip_key(View& view, int code);
    Action flat_change(View& view, int option, int delta);
    void flat_open(bool open);
    std::vector<int> flat_options(const View& view) const;  // the rows of the tab shown
    SDL_Texture* grey_logo(const std::shared_ptr<const ArtPixels>& p, int game);
    struct Grey { std::shared_ptr<const ArtPixels> of, grey; } greys_[2];
    int strip_on_ = -1, strip_to_ = -1;  // the scene shown, and the one it fades to (-1: none)
    int strip_pick_ = -1;
    uint64_t strip_pick_at_ = 0, strip_fade_at_ = 0;
    int strip_row_ = 0;  // 0..2 Continue, Play, Details; 3..5 the strip's foot
    int flat_tab_ = 0, flat_row_ = 0, flat_first_ = 0;  // flat_row_: -1 the tabs, then the rows, then the three links
    std::unique_ptr<Fonts> flat_fonts_;
    void flat_letters(const View& view, bool on);
    struct VideoTex { SDL_Texture* tex = nullptr; int w = 0, h = 0; uint64_t serial = 0; bool failed = false; };
    VideoTex videos_[2];
    uint64_t video_since_[2] = {};  // (0: none) when its first picture came: it fades in
    int rest_game_ = -1;            // the other side, with the mouse on it since rest_since_
    uint64_t rest_since_ = 0;
    std::unique_ptr<LauncherScript> script_;  // a scripted run (PT_LAUNCHER_SCRIPT, a test)
    double picker_travel(const View& view) const;  // seam raw 0..1, retargeted
    double sbs_width(const View& view) const;  // wider slanted canvas, else 1280
    void draw_game_page(const View& view, const std::vector<Stop>& stops);
    void draw_launcher_options(const View& view, const std::vector<Stop>& stops);
    void draw_boss_rush_page(const View& view, const std::vector<Stop>& stops);
    void draw_pc_rail(const View& view, const std::vector<Stop>& stops);
    float word_badge(const std::string& word, float x, float cy);  // the in-game menu's badge; gives its width
    float alpha_badge(float x, float cy) { return word_badge("ALPHA", x, cy); }
    bool ui_hot(const std::vector<Stop>& stops, int ui, int arg = 0) const;
    void pc_button(const SDL_FRect& r, const std::string& label, uint32_t accent, bool primary, bool hot,
                   bool enabled = true);
    // The player's own background, else the game's continue picture, whole,
    // when it is opted in and current (then true), else the game's painting.
    bool scene_card(const View& view, int game, const SDL_FRect& r, bool picture);
    // The game's logo (rom_art), or its name until there is one.
    void title_fit(const View& view, int game, const SDL_FRect& box, bool centre);
    std::vector<Stop> layout_suite(const View& view) const;
    std::vector<int> launcher_rows(const View& view) const;
    Action suite_key(View& view, int code);  // launcher_ux pages: one input vocabulary
    void draw_background(const View& view);
    void draw_splash(const View& view);
    // The text field over the page (Option::Kind::Text): while it is open, it has every key, click and button.
    void open_edit(const View& view, int option);
    void close_edit();
    bool edit_event(View& view, const SDL_Event& e, Action& out);  // true: taken
    void draw_edit(const View& view);
    SDL_Texture* ensure_file_texture(const std::string& path,int* w,int* h, bool chosen = false);
    void draw_sidebar(const View& view, const std::vector<Stop>& stops, uint32_t accent);
    void draw_hero(const View& view, const std::vector<Stop>& stops, uint32_t accent);
    void draw_settings(const View& view, const std::vector<Stop>& stops, uint32_t accent);
    void draw_about(const View& view, const std::vector<Stop>& stops, uint32_t accent);
    void draw_controller_map(const View& view, const std::vector<Stop>& stops, uint32_t accent);
    void draw_controls_extra(const View& view, const std::vector<Stop>& stops, const SDL_FRect& card,
                             float y, uint32_t accent);

    SDL_Texture* ensure_png_texture(const unsigned char* data, size_t size, int* w_out = nullptr, int* h_out = nullptr);
    void round_rect(const SDL_FRect& r, float radius, uint32_t rgb, int alpha = 255);
    void round_border(const SDL_FRect& r, float radius, uint32_t rgb, int alpha = 255);
    void gradient(const SDL_FRect& r, uint32_t top, int top_alpha, uint32_t bottom, int bottom_alpha);
    void glow(float cx, float cy, float radius, uint32_t rgb, int alpha);
    float text(float x, float y, const std::string& s, int size, uint32_t rgb, int alpha = 255);
    float text_width(const std::string& s, int size) const;
    std::string fit(const std::string& s, int size, float max_w) const;
    // In lines `line_h` apart, `max_lines` at most (the last cut to fit); returns the y after them.
    float text_lines(float x, float y, const std::string& s, int size, uint32_t rgb, float max_w, float line_h, size_t max_lines = 2);
    Action activate(View& view, const std::vector<Stop>& stops, int index);
    Action move(View& view, const std::vector<Stop>& stops, int dy, int dx);
    void focus_default(const std::vector<Stop>& stops);
    // The Settings card's scrolled rows (page 1): only the rows in view are stops, so scrolling changes which stop
    // an index names. These keep the focus on the row the player is on.
    bool body_stop(const Stop& s) const;
    void scroll_settings(View& view, float new_scroll, int dy);
    void show_focus(View& view);
    void fit_window();
    void pack_font(float scale);
    void pack_flat_font(const unsigned char* font, float scale);
    uint32_t active_accent(const View& view) const;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* disc_ = nullptr;
    SDL_Texture* soft_ = nullptr;
    std::vector<CoverTex> png_cache_;
    std::unique_ptr<Fonts> fonts_;
    const unsigned char* font_ = nullptr;
    size_t font_size_ = 0;
    float w_ = 960, h_ = 600;
    std::vector<SDL_Gamepad*> pads_;
    launcher_ux::PadEcho pad_echo_;  // one press, one action: a controller Windows shows twice (launcher_ux_logic.hpp)
    void open_pad(SDL_JoystickID id);
    int page_ = 0;       // 0 = Hero, 1 = Settings, 2 = About, 3 = Controller Mapping
    int category_ = 0;   // Category
    float scroll_y_ = 0; // the Settings or About card scroll offset
    float max_scroll_ = 0;
    int focus_ = -1, hover_ = -1;
    // A press on the Settings or About card's scrolled part (a finger or the mouse): dragged, it scrolls the card;
    // let go without moving, it acts on the row it went down on (so a drag that starts on a toggle never flips it).
    bool drag_on_ = false, drag_moved_ = false;
    float drag_y0_ = 0, drag_scroll0_ = 0;
    int drag_stop_ = -1;
    int slide_ = -1;  // the slider the mouse holds: its option (-1: none)
    int slide_from_ = 0;  // where it was when the mouse took it
    void slide_to(View& view, const std::vector<Stop>& stops, float x);
    int listening_ds_ = -1;
    int listening_extra_ = -1;  // 1 = lid_key, 2 = zelda_key
    bool listening_key_ = false;
    int controls_mode_ = 0;      // the mapping page shown: 0 On foot, 1 Train, 2 Boat, 3 Salvage (vehicle set + 1), 4 Items
    int listening_action_ = -1;  // a vehicle action (or an item) waiting for its button
    int edit_option_ = -1;       // the option whose text field is open
    ntr::launch_options::LineEdit edit_;
    int edit_hover_ = -1;        // the mouse over 0 Save, 1 Cancel
    std::string listen_note_;    // why the last button pressed for it was not taken
    // A vehicle action takes the DS button a pad button / key is; false (and a note) for one that is no DS button.
    // The shown vehicle page's buttons as they are now (the salvage arm's: the On foot map's until it has its own).
    void turn_map_page(const View& view, int by);  // the mapping page's chips, one on (LB / RB)
    ntr::VehicleBinds shown_binds(const View& view) const;
    bool bind_action_pad(View& view, int pad);
    bool bind_action_key(View& view, int scancode);
    int stick_dx_ = 0, stick_dy_ = 0;
    uint64_t stick_next_ms_ = 0;
    bool keys_ = false;
    uint64_t start_ = 0;
    launcher_ux::SplashClock splash_;
    bool splash_active_ = false;
    uint64_t splash_last_ = 0;
    struct PictureTex { launcher_ux::PictureStamp stamp; SDL_Texture* tex = nullptr; int w = 0, h = 0; };
    std::vector<PictureTex> pictures_;  // both games' continue pictures
    struct ArtTex { std::shared_ptr<const ArtPixels> of; SDL_Texture* tex = nullptr; };
    std::vector<ArtTex> art_;  // both games' pictures from the ROM
    SDL_Texture* art_texture(const std::shared_ptr<const ArtPixels>& p);
    uint64_t art_since_[2] = {}, art_fine_since_[2] = {};  // (0: not there) when each came: they fade in
    struct ArtNow { RomArtShown art; double in = 0, fine = 0; };  // in, fine: how far each has faded in
    ArtNow art_now(const View& view, int game, bool wanted = true);
    void title_art(const ArtNow& now, int kind, const SDL_FRect& box, bool centre);
    // The game's painting filling `r` (rounded), our own plain picture under it until it is there.
    void painting(const ArtNow& now, int kind, const SDL_FRect& r, float radius);
    std::shared_ptr<const ArtPixels> plain_[2], names_[2];  // (launcher_plain.hpp, drawn when first needed)
    const std::shared_ptr<const ArtPixels>& plain(int kind);
    const std::shared_ptr<const ArtPixels>& name_art(int kind);
    bool art_still_ = false;  // a screenshot: no fading
    bool art_fading_ = false;
    float smooth_build_pct_ = 0.0f;
    bool suite_canvas_ = false;  // 1280x720 design units, scaled whole
    int game_row_ = 0, opt_row_ = 0;
    // The launcher_ux::PageNav state beside page_, changed only by its methods: return_page_ is where Settings
    // and About go back to, options_from_ where Launcher options does (Home or a game's page, nothing else),
    // map_return_ the page that opened the controller map. Kept apart on purpose: sharing the map's with
    // Settings' left Settings going back to itself, with no way home by Esc or B.
    int return_page_ = 0, options_from_ = 0, map_return_ = 1;
    uint64_t stick_ready_ = 0;
    std::string note_;
    bool splash_swallow_ = false;  // the skip press, until released
    // The slanted seam's travel, kept across the view rebuild a selection
    // causes so it moves from where it actually was (mutable: layout is const).
    mutable double picker_from_ = 0, picker_to_ = -1;
    mutable uint64_t picker_start_ = 0;
};

}  // namespace ntr::launcher
