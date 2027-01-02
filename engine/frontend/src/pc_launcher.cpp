// The PC launcher (pc_launcher.hpp): SDL3 2D renderer, embedded Inter font (stb_truetype), embedded PNGs (SDL_LoadPNG_IO).
// Sidebar rail + Hero view + Unified Settings (7 categories + Game scope stepper) + Two-card About view.
#include "pc_launcher.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <utility>
#include <cstdio>
#include <initializer_list>

#include "launcher_plain.hpp"
#include "launcher_script.hpp"
#include "stb_truetype.h"
#ifdef NTR_SUITE_BUILD
#include "boss_rush_launcher.hpp"
#endif

// The controller illustrations (cmake/ControllerArt.cmake): Kenney's Input Prompts, CC0.
namespace ntr_controller_art {
extern const unsigned char kSwitchProData[];
extern const size_t kSwitchProDataSize;
extern const unsigned char kXboxSeriesData[];
extern const size_t kXboxSeriesDataSize;
}  // namespace ntr_controller_art

namespace ntr::launcher {
namespace {

constexpr float kBaseW = 960.0f, kBaseH = 600.0f;
constexpr float kSidebarW = 220.0f;
constexpr float kCatW = 156.0f;
constexpr float kFooterH = 52.0f;
constexpr float kRowH = 44.0f;
constexpr float kSectionH = 28.0f;  // a heading between settings rows

// Midnight slate palette
constexpr uint32_t kBg = 0x0B0F17;
constexpr uint32_t kRailBg = 0x0E131D;
constexpr uint32_t kCardBg = 0x131A27;
constexpr uint32_t kCardHover = 0x1A2334;
constexpr uint32_t kBorder = 0x222E42;
constexpr uint32_t kText = 0xF1F5F9;
constexpr uint32_t kMuted = 0x94A3B8;
constexpr uint32_t kDim = 0x475569;
constexpr uint32_t kInk = 0x0B0F17;
constexpr uint32_t kGood = 0x34D399;
constexpr uint32_t kWarn = 0xFBBF24;
constexpr uint32_t kAccentAll = 0x38BDF8;

constexpr float kSizes[] = {12, 13, 15, 18, 24, 34, 20, 22, 23, 26, 27, 32, 48};
enum { kSmall, kNote, kBody, kButton, kHeading, kTitle, kF20, kF22, kF23, kF26, kF27, kF32, kF48 };
// The suite pages' colours (1280x720 design units).
constexpr uint32_t kWhite = 0xF7F8F6, kSoft = 0xC4CCD6, kGoodS = 0x96E2AA, kBadS = 0xFFAA92;
constexpr uint32_t kGold = 0xFFE2A0, kInkS = 0x080C18, kMidnight = 0x0B0F17;
constexpr uint32_t kGameLight[2] = {0x8CDADE, 0xFFC46E};
constexpr uint32_t kGameGround[2] = {0x051020, 0x140B16};
enum { kUiSelect = 1, kUiPlay, kUiDetails, kUiOptions, kUiQuit, kUiMusic, kUiBack, kUiRow, kUiFlip,
       kUiSettings, kUiChangeRom, kUiOptRow, kUiOptLess, kUiOptMore, kUiHome, kUiAbout, kUiContinue,
       kUiInstall, kUiUpdate, kUiReport, kUiGitHub, kUiFolder, kUiTab, kUiRemap,
       kUiBossRush, kUiBrGame, kUiBrMode, kUiBrPreset, kUiBrOrder, kUiBrBoss, kUiBrLaunch,
       kUiFlatTab, kUiFlatRow, kUiFlatLink, kUiNone };
enum { kInLeft, kInRight, kInUp, kInDown, kInConfirm, kInCancel, kInDetails, kInOptions, kInMusic,
       kInFlip, kInSettings, kInChangeRom, kInQuit, kInContinue, kInUpdate, kInBossRush };
constexpr int kExtra[] = {0xB7, 0x2013, 0x2014, 0x2026};
constexpr int kGlyphs = 95 + 4;

const char* const kCatNames[] = {"Display", "Graphics", "Audio", "Controls", "Accessibility", "Gameplay", "Updates", "Files", "Advanced"};
const char* const kCatDescs[] = {
    "Screen layout, window mode, and on-screen overlays.",
    "Renderer backend, internal resolution, and 3D enhancements.",
    "How loud the game is, and which part of it.",
    "Gamepad presets, touch control, and button bindings.",
    "Help in the game, and text that is easier to read.",
    "Language, save states, and how each game plays.",
    "Application version and automatic GitHub updates.",
    "This game's ROM, built game, data folder and uninstall.",
    "Developer tools, test states and performance logs.",
};

constexpr float kSlideInset = 12.0f;  // a slider's bar inside its box: room for the knob at both ends

uint8_t R(uint32_t c) { return uint8_t(c >> 16); }
uint8_t G(uint32_t c) { return uint8_t(c >> 8); }
uint8_t B(uint32_t c) { return uint8_t(c); }
SDL_FColor fcolor(uint32_t c, int a) { return {R(c) / 255.0f, G(c) / 255.0f, B(c) / 255.0f, a / 255.0f}; }
bool inside(const SDL_FRect& f, float x, float y) { return x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h; }

int next_code(const std::string& s, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80) return c;
    int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n == 0) return '?';
    int code = c & (0x3F >> n);
    while (n-- > 0 && i < s.size()) code = (code << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
    return code;
}

int glyph_index(int code) {
    if (code >= 32 && code < 127) return code - 32;
    for (int i = 0; i < 4; i++)
        if (kExtra[i] == code) return 95 + i;
    return '?' - 32;
}

SDL_Texture* make_texture(SDL_Renderer* r, int size, bool soft) {
    std::vector<uint32_t> px(size_t(size * size));
    const float c = size / 2.0f;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const float d = std::hypot(x + 0.5f - c, y + 0.5f - c);
            float a = soft ? std::max(0.0f, 1.0f - d / c) : std::clamp(c - d + 0.5f, 0.0f, 1.0f);
            if (soft) a = a * a;
            px[size_t(y * size + x)] = (uint32_t(a * 255.0f + 0.5f) << 24) | 0xFFFFFF;
        }
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, size, size);
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, px.data(), size * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return t;
}

// Rounded boxes as one real path. The old border was four straight lines
// that stopped a few units into each corner, with no arc at all, so every
// panel showed notched corners; square textures drawn over rounded
// backdrops did the same. Fill, border and pictures now share this
// perimeter, with a short transparent fringe for anti-aliasing (the SDL
// software and GPU renderers do not anti-alias geometry edges).
std::vector<SDL_FPoint> rounded_path(const SDL_FRect& r, float radius, float inset, int seg) {
    const SDL_FRect q{r.x + inset, r.y + inset, std::max(0.0f, r.w - 2 * inset),
                      std::max(0.0f, r.h - 2 * inset)};
    const float rad = std::clamp(radius - inset, 0.0f, std::min(q.w, q.h) * 0.5f);
    const float cx[4] = {q.x + q.w - rad, q.x + q.w - rad, q.x + rad, q.x + rad};
    const float cy[4] = {q.y + rad, q.y + q.h - rad, q.y + q.h - rad, q.y + rad};
    constexpr float kPi = 3.14159265358979f;
    std::vector<SDL_FPoint> pts;
    for (int c = 0; c < 4; c++)
        for (int i = 0; i <= seg; i++) {
            const float a = -kPi / 2 + (c + float(i) / seg) * kPi / 2;
            pts.push_back({cx[c] + rad * std::cos(a), cy[c] + rad * std::sin(a)});
        }
    return pts;
}
int rounded_segments(float radius) { return int(std::clamp(radius * 0.75f, 6.0f, 24.0f)); }
// Rings of the same path at different insets, stitched into one geometry.
// uv_rect, when given, maps positions into that texture rectangle.
void render_rounded_rings(SDL_Renderer* ren, SDL_Texture* tex, const SDL_FRect& r, float radius,
                          const std::vector<std::pair<float, SDL_FColor>>& rings, bool fan,
                          const SDL_FRect* uv_rect = nullptr) {
    const int seg = rounded_segments(radius);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    auto uv = [&](SDL_FPoint pt) {
        if (!uv_rect) return SDL_FPoint{0, 0};
        const float u = std::clamp((pt.x - r.x) / r.w, 0.0f, 1.0f);
        const float w = std::clamp((pt.y - r.y) / r.h, 0.0f, 1.0f);
        return SDL_FPoint{uv_rect->x + u * uv_rect->w, uv_rect->y + w * uv_rect->h};
    };
    size_t n = 0;
    for (auto& [inset, colour] : rings) {
        auto pts = rounded_path(r, radius, inset, seg);
        n = pts.size();
        for (auto pt : pts) v.push_back({pt, colour, uv(pt)});
    }
    for (size_t ring = 0; ring + 1 < rings.size(); ring++)
        for (size_t i = 0; i < n; i++) {
            const int a = int(ring * n + i), b = int(ring * n + (i + 1) % n);
            idx.insert(idx.end(), {a, b, a + int(n), b, b + int(n), a + int(n)});
        }
    if (fan) {  // fill inside the last ring
        const SDL_FPoint centre{r.x + r.w / 2, r.y + r.h / 2};
        v.push_back({centre, rings.back().second, uv(centre)});
        const int c = int(v.size()) - 1, base = int((rings.size() - 1) * n);
        for (size_t i = 0; i < n; i++) idx.insert(idx.end(), {c, base + int(i), base + int((i + 1) % n)});
    }
    SDL_RenderGeometry(ren, tex, v.data(), int(v.size()), idx.data(), int(idx.size()));
}
void render_rounded_texture(SDL_Renderer* ren, SDL_Texture* tex, const SDL_FRect& src, float tex_w,
                            float tex_h, const SDL_FRect& dst, float radius, float alpha = 1) {
    if (!tex || dst.w <= 0 || dst.h <= 0 || tex_w <= 0 || tex_h <= 0) return;
    const SDL_FRect uv{src.x / tex_w, src.y / tex_h, src.w / tex_w, src.h / tex_h};
    const float rad = std::min({radius, dst.w * 0.5f, dst.h * 0.5f});
    render_rounded_rings(ren, tex, dst, rad,
                         {{-0.75f, {1, 1, 1, 0}}, {0.0f, {1, 1, 1, alpha}}}, true, &uv);
}

constexpr int kItemsPage = 1 + ntr::kVehicleSets;
constexpr int kMapPages = 1 + kItemsPage;  // the mapping page's chips: On foot, the vehicles', then the item keys
constexpr int kItemRows = ntr::kPhItemKeys + ntr::kStItemKeys;  // (the Items page's: Phantom Hourglass's, then Spirit Tracks's)
constexpr float kItemHead = 34.0f;  // (the line above Spirit Tracks's)
float item_row_h(float card_h) { return std::clamp((card_h - 52.0f - kItemHead) / float(kItemRows), 24.0f, 34.0f); }
float item_row_y(int row, float card_y, float card_h) {
    return card_y + 42.0f + float(row) * item_row_h(card_h) + (row >= ntr::kPhItemKeys ? kItemHead : 0.0f);
}

int map_sdl_pad(SDL_GamepadButton b) {
    switch (b) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return ntr::kPadSouth;
        case SDL_GAMEPAD_BUTTON_EAST: return ntr::kPadEast;
        case SDL_GAMEPAD_BUTTON_WEST: return ntr::kPadWest;
        case SDL_GAMEPAD_BUTTON_NORTH: return ntr::kPadNorth;
        case SDL_GAMEPAD_BUTTON_BACK: return ntr::kPadBack;
        case SDL_GAMEPAD_BUTTON_GUIDE: return ntr::kPadGuide;
        case SDL_GAMEPAD_BUTTON_START: return ntr::kPadStart;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: return ntr::kPadLeftStick;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return ntr::kPadRightStick;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return ntr::kPadLeftShoulder;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return ntr::kPadRightShoulder;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return ntr::kPadUp;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return ntr::kPadDown;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return ntr::kPadLeft;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return ntr::kPadRight;
        case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return ntr::kPadPaddle1;
        case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return ntr::kPadPaddle2;
        case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return ntr::kPadPaddle3;
        case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return ntr::kPadPaddle4;
        default: return ntr::kPadNone;
    }
}

std::string key_label(int sc) {
    if (sc <= 0) return "None";
    if (const char* mn = ntr::mouse_key_name(sc)) return mn;
    const char* n = sc < SDL_SCANCODE_COUNT ? SDL_GetScancodeName(static_cast<SDL_Scancode>(sc)) : nullptr;
    return (n && *n) ? std::string(n) : ("Key " + std::to_string(sc));
}

// The mapping page's controller: a full Kenney illustration (a Switch Pro pad for the Nintendo layout, an Xbox
// Series pad for the Xbox one), not a shell drawn from rounded rectangles. The art is a white silhouette on a
// 64 by 64 canvas with the sticks, the dpad and the face buttons cut out of it, and every centre below is read
// from the pack's own vector file, so the chips and the clickable spots sit on the illustrated controls rather
// than near them. The pack draws no shoulders and no Back or Start, so those four are pills where the real pad
// has them: the shoulders above the shell, Back and Start either side of the middle. One table feeds both the
// layout (the hit spots) and the drawing, so the two cannot drift apart.
struct PadArt {
    const unsigned char* png;
    size_t png_size;
    float lstick[2], rstick[2], dpad[2];
    float dpad_reach;  // the dpad's centre to one direction's centre (a cross on the Pro, a disc on the Xbox)
    float back[2], start[2];
    float north[2], south[2], west[2], east[2];
};
const PadArt kSwitchProArt{ntr_controller_art::kSwitchProData, ntr_controller_art::kSwitchProDataSize,
                           {19, 24}, {38, 32}, {25, 32}, 2.0f, {26.5f, 18.2f}, {37.5f, 18.2f},
                           {45, 22}, {45, 28}, {41, 25}, {49, 25}};
const PadArt kXboxSeriesArt{ntr_controller_art::kXboxSeriesData, ntr_controller_art::kXboxSeriesDataSize,
                            {20.5f, 23.5f}, {36, 32}, {25.5f, 32.5f}, 2.2f, {26.8f, 20}, {37.2f, 20},
                            {43, 21}, {43, 29}, {39, 25}, {47, 25}};

// Which pad to show. An exact preset shows its own; a custom map shows the preset it matches in more buttons
// (the Xbox one on a tie, as it is the default), and the chips on it always name the DS button really bound
// there, so a custom map never claims a button it does not have.
const PadArt& pad_art_for(const ntr::ButtonMap& m) {
    const ntr::ButtonMap nin = ntr::nintendo_button_map(), xbox = ntr::xbox_button_map();
    int nin_same = 0, xbox_same = 0;
    for (int ds = 0; ds < ntr::kDsButtons; ds++) {
        nin_same += m.pad[size_t(ds)] == nin.pad[size_t(ds)] ? 1 : 0;
        xbox_same += m.pad[size_t(ds)] == xbox.pad[size_t(ds)] ? 1 : 0;
    }
    return nin_same > xbox_same ? kSwitchProArt : kXboxSeriesArt;
}

struct PadSpot {
    SDL_FRect at;   // in the art's 64 by 64 canvas
    float radius;   // likewise
};
PadSpot pad_spot(const PadArt& a, int pad_b) {
    auto spot = [](float cx, float cy, float w, float h, float r) {
        return PadSpot{{cx - w * 0.5f, cy - h * 0.5f, w, h}, r};
    };
    const float d = a.dpad_reach;
    switch (pad_b) {
        case ntr::kPadLeftShoulder: return spot(17.5f, 12.2f, 8.5f, 2.7f, 1.2f);
        case ntr::kPadRightShoulder: return spot(46.5f, 12.2f, 8.5f, 2.7f, 1.2f);
        case ntr::kPadLeftStick: return spot(a.lstick[0], a.lstick[1], 5.0f, 2.8f, 1.2f);
        case ntr::kPadRightStick: return spot(a.rstick[0], a.rstick[1], 5.0f, 2.8f, 1.2f);
        case ntr::kPadBack: return spot(a.back[0], a.back[1], 3.6f, 2.2f, 1.1f);
        case ntr::kPadStart: return spot(a.start[0], a.start[1], 3.6f, 2.2f, 1.1f);
        case ntr::kPadUp: return spot(a.dpad[0], a.dpad[1] - d, 2.5f, 2.3f, 0.6f);
        case ntr::kPadDown: return spot(a.dpad[0], a.dpad[1] + d, 2.5f, 2.3f, 0.6f);
        case ntr::kPadLeft: return spot(a.dpad[0] - d, a.dpad[1], 2.3f, 2.5f, 0.6f);
        case ntr::kPadRight: return spot(a.dpad[0] + d, a.dpad[1], 2.3f, 2.5f, 0.6f);
        case ntr::kPadNorth: return spot(a.north[0], a.north[1], 3.9f, 3.9f, 1.95f);
        case ntr::kPadSouth: return spot(a.south[0], a.south[1], 3.9f, 3.9f, 1.95f);
        case ntr::kPadWest: return spot(a.west[0], a.west[1], 3.9f, 3.9f, 1.95f);
        case ntr::kPadEast: return spot(a.east[0], a.east[1], 3.9f, 3.9f, 1.95f);
        default: return spot(32, 32, 3, 3, 1.5f);
    }
}

// The art's canvas placed in the diagram's box: the shoulders at the top and the grips at the bottom both fit,
// with the pad as large as the box allows.
struct Diagram {
    float ox = 0, oy = 0, unit = 1;
    SDL_FRect rect(const SDL_FRect& art) const {
        return {ox + art.x * unit, oy + art.y * unit, art.w * unit, art.h * unit};
    }
    SDL_FRect canvas() const { return rect({0, 0, 64, 64}); }
};
Diagram controller_diagram(float x, float y, float w, float h) {
    const float unit = std::min(w / 51.0f, h / 41.0f);
    return {x + w * 0.5f - 32.0f * unit, y + h * 0.48f - 29.5f * unit, unit};
}

}  // namespace

struct Window::Fonts {
    SDL_Texture* atlas = nullptr;
    int aw = 2048, ah = 2048;
    float scale = 1.0f;
    std::array<std::array<stbtt_packedchar, kGlyphs>, std::size(kSizes)> chars{};
    std::array<float, std::size(kSizes)> ascent{};
};

Window::Window(const char* title, const unsigned char* font, size_t font_size) : font_(font), font_size_(font_size) {
    SDL_Rect usable{0, 0, 1280, 720};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0) scale = 1.0f;
    scale = std::min({scale, usable.w * 0.92f / kBaseW, usable.h * 0.90f / kBaseH});
    script_ = LauncherScript::from_env();
    window_ = script_ ? script_->window(title)
                      : SDL_CreateWindow(title, int(kBaseW * scale), int(kBaseH * scale),
                                         SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_MAXIMIZED);
    if (!window_) return;
    SDL_SetWindowMinimumSize(window_, 960, 540);  // suite design is 1280x720
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) return;
    SDL_SetRenderVSync(renderer_, 1);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    disc_ = make_texture(renderer_, 64, false);
    soft_ = make_texture(renderer_, 128, true);
    start_ = SDL_GetTicks();
    fonts_ = std::make_unique<Fonts>();
    fit_window();

    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; i++) open_pad(ids[i]);
        SDL_free(ids);
    }
    if (!pads_.empty()) keys_ = true;
}

// Opens a gamepad once (SDL also sends "added" for the ones open at the start) and names it in the log, so a bug
// report shows every controller the launcher saw: one PlayStation controller listed twice is a virtual copy.
void Window::open_pad(SDL_JoystickID id) {
    for (SDL_Gamepad* p : pads_)
        if (SDL_GetGamepadID(p) == id) return;
    SDL_Gamepad* pad = SDL_OpenGamepad(id);
    if (!pad) return;
    pads_.push_back(pad);
    const char* name = SDL_GetGamepadName(pad);
    std::fprintf(stderr, "launcher: controller %u: %s (vendor %04x, product %04x)\n", unsigned(id), name ? name : "?",
                 unsigned(SDL_GetGamepadVendor(pad)), unsigned(SDL_GetGamepadProduct(pad)));
}

Window::~Window() {
    for (SDL_Gamepad* pad : pads_) SDL_CloseGamepad(pad);
    for (auto& c : png_cache_)
        if (c.tex) SDL_DestroyTexture(c.tex);
    if (fonts_ && fonts_->atlas) SDL_DestroyTexture(fonts_->atlas);
    if (disc_) SDL_DestroyTexture(disc_);
    if (soft_) SDL_DestroyTexture(soft_);
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
}

// Back from a game. The launcher waited without reading its controllers the whole time the game ran, and on Windows
// it heard nothing from them after (remapping did nothing until it was restarted). So close them, restart SDL's
// controller support, drop what piled up meanwhile (the game's presses, its hidden window's keys), and open every
// controller again, as at the start.
void Window::reopen_pads() {
    for (SDL_Gamepad* pad : pads_) SDL_CloseGamepad(pad);
    pads_.clear();
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP);
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
    listening_ds_ = listening_extra_ = listening_action_ = -1;
    pad_echo_ = {};
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; i++) open_pad(ids[i]);
        SDL_free(ids);
    }
}

void Window::hide() {
    if (window_) SDL_HideWindow(window_);
}

void Window::show() {
    if (window_) {
        SDL_ShowWindow(window_);
        SDL_RaiseWindow(window_);
    }
}

uint32_t Window::active_accent(const View& view) const {
    if (page_ == 1 && view.suite_settings && category_ <= int(Category::Game)) {
        if (view.settings_scope == 0) return kAccentAll;
        const size_t gi = size_t(view.settings_scope - 1);
        if (gi < view.games.size()) return view.games[gi].accent;
    }
    return view.accent;
}

SDL_Texture* Window::ensure_png_texture(const unsigned char* data, size_t size, int* w_out, int* h_out) {
    if (!data || size == 0 || !renderer_) return nullptr;
    for (const auto& c : png_cache_) {
        if (c.ptr == data) {
            if (w_out) *w_out = c.w;
            if (h_out) *h_out = c.h;
            return c.tex;
        }
    }
    SDL_IOStream* io = SDL_IOFromConstMem(data, size);
    SDL_Surface* surf = io ? SDL_LoadPNG_IO(io, true) : nullptr;
    if (!surf) return nullptr;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer_, surf);
    const int tw = surf->w, th = surf->h;
    SDL_DestroySurface(surf);
    if (!tex) return nullptr;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    png_cache_.push_back({data, tex, tw, th});
    if (w_out) *w_out = tw;
    if (h_out) *h_out = th;
    return tex;
}

void Window::fit_window() {
    if (!renderer_) return;
    int pw = 0, ph = 0;
    SDL_GetRenderOutputSize(renderer_, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;
    if (suite_canvas_) {  // the whole 1280x720 composition, scaled, never reflowed
        w_ = 1280; h_ = 720;
        SDL_SetRenderLogicalPresentation(renderer_, 1280, 720, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        const float pixel_scale = std::clamp(std::min(pw / 1280.0f, ph / 720.0f), 1.0f, 3.0f);
        if (!fonts_->atlas || std::abs(pixel_scale - fonts_->scale) > 0.12f) pack_font(pixel_scale);
        return;
    }
    if (float(pw) / float(ph) >= kBaseW / kBaseH) {
        h_ = kBaseH;
        w_ = std::max(kBaseW, kBaseH * float(pw) / float(ph));
    } else {
        w_ = kBaseW;
        h_ = std::max(kBaseH, kBaseW * float(ph) / float(pw));
    }
    SDL_SetRenderLogicalPresentation(renderer_, int(std::lround(w_)), int(std::lround(h_)),
                                     SDL_LOGICAL_PRESENTATION_STRETCH);
    const float pixel_scale = std::clamp(float(pw) / w_, 1.0f, 3.0f);
    if (!fonts_->atlas || std::abs(pixel_scale - fonts_->scale) > 0.12f) pack_font(pixel_scale);
}

void Window::pack_font(float scale) {
    fonts_->scale = scale;
    const int aw = int(2048 * std::min(scale, 2.0f));
    const int ah = aw;
    fonts_->aw = aw;
    fonts_->ah = ah;
    std::vector<uint8_t> alpha(size_t(aw * ah), 0);
    stbtt_pack_context pc{};
    if (stbtt_PackBegin(&pc, alpha.data(), aw, ah, 0, 2, nullptr)) {
        stbtt_PackSetOversampling(&pc, 2, 2);
        std::vector<int> codes(kGlyphs);
        for (int i = 0; i < 95; i++) codes[size_t(i)] = 32 + i;
        for (int i = 0; i < 4; i++) codes[size_t(95 + i)] = kExtra[i];
        stbtt_fontinfo info{};
        stbtt_InitFont(&info, font_, 0);
        int a = 0, d = 0, g = 0;
        stbtt_GetFontVMetrics(&info, &a, &d, &g);
        for (size_t s = 0; s < std::size(kSizes); s++) {
            const float px = kSizes[s] * scale;
            stbtt_pack_range range{};
            range.font_size = px;
            range.array_of_unicode_codepoints = codes.data();
            range.num_chars = kGlyphs;
            range.chardata_for_range = fonts_->chars[s].data();
            stbtt_PackFontRanges(&pc, font_, 0, &range, 1);
            fonts_->ascent[s] = a * stbtt_ScaleForPixelHeight(&info, px) / scale;
        }
        stbtt_PackEnd(&pc);
    }
    std::vector<uint32_t> argb(size_t(aw * ah));
    for (size_t i = 0; i < argb.size(); i++) argb[i] = (uint32_t(alpha[i]) << 24) | 0xFFFFFF;
    if (fonts_->atlas) SDL_DestroyTexture(fonts_->atlas);
    fonts_->atlas = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, aw, ah);
    if (fonts_->atlas) {
        SDL_UpdateTexture(fonts_->atlas, nullptr, argb.data(), aw * 4);
        SDL_SetTextureBlendMode(fonts_->atlas, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(fonts_->atlas, SDL_SCALEMODE_LINEAR);
    }
}

// The trial pages' letters (RocknRoll One): only the sizes they use, by the em, so they are as large as they say.
void Window::pack_flat_font(const unsigned char* font, float scale) {
    flat_fonts_ = std::make_unique<Fonts>();
    Fonts& f = *flat_fonts_;
    f.scale = scale, f.aw = f.ah = int(1280 * scale);
    std::vector<uint8_t> alpha(size_t(f.aw) * size_t(f.ah), 0);
    stbtt_pack_context pc{};
    if (stbtt_PackBegin(&pc, alpha.data(), f.aw, f.ah, 0, 2, nullptr)) {
        stbtt_PackSetOversampling(&pc, 2, 2);
        std::vector<int> codes(kGlyphs);
        for (int i = 0; i < 95; i++) codes[size_t(i)] = 32 + i;
        for (int i = 0; i < 4; i++) codes[size_t(95 + i)] = kExtra[i];
        for (const int s : {int(kBody), int(kButton), int(kF20), int(kF26), int(kTitle)}) {
            stbtt_pack_range range{};
            range.font_size = STBTT_POINT_SIZE(kSizes[s] * scale);
            range.array_of_unicode_codepoints = codes.data();
            range.num_chars = kGlyphs;
            range.chardata_for_range = f.chars[size_t(s)].data();
            stbtt_PackFontRanges(&pc, font, 0, &range, 1);
            f.ascent[size_t(s)] = kSizes[s] * 0.82f;  // (as bl() has it: the baseline is where it is asked for)
        }
        stbtt_PackEnd(&pc);
    }
    std::vector<uint32_t> argb(alpha.size());
    for (size_t i = 0; i < argb.size(); i++) argb[i] = (uint32_t(alpha[i]) << 24) | 0xFFFFFF;
    f.atlas = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, f.aw, f.ah);
    if (!f.atlas) return;
    SDL_UpdateTexture(f.atlas, nullptr, argb.data(), f.aw * 4);
    SDL_SetTextureBlendMode(f.atlas, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(f.atlas, SDL_SCALEMODE_LINEAR);
}
void Window::flat_letters(const View& view, bool on) {
    if (!view.flat_font || !fonts_) return;
    if (on && (!flat_fonts_ || std::abs(flat_fonts_->scale - fonts_->scale) > 0.01f)) {
        if (flat_fonts_ && flat_fonts_->atlas) SDL_DestroyTexture(flat_fonts_->atlas);
        pack_flat_font(view.flat_font, fonts_->scale);
    }
    std::swap(fonts_, flat_fonts_);
}

void Window::round_rect(const SDL_FRect& r, float radius, uint32_t rgb, int alpha) {
    if (r.w <= 0 || r.h <= 0 || alpha <= 0) return;
    const float rad = std::min({radius, r.w * 0.5f, r.h * 0.5f});
    if (rad <= 0.5f) {
        SDL_SetRenderDrawColor(renderer_, R(rgb), G(rgb), B(rgb), Uint8(alpha));
        SDL_RenderFillRect(renderer_, &r);
        return;
    }
    render_rounded_rings(renderer_, nullptr, r, rad,
                         {{-0.75f, fcolor(rgb, 0)}, {0.0f, fcolor(rgb, alpha)}}, true);
}

void Window::round_border(const SDL_FRect& r, float radius, uint32_t rgb, int alpha) {
    if (r.w <= 2 || r.h <= 2 || alpha <= 0) return;
    // A 1-unit ring inside the same perimeter the fill used, arcs included,
    // anti-aliased on both edges. Never four straight lines.
    const float rad = std::min({radius, r.w * 0.5f, r.h * 0.5f});
    render_rounded_rings(renderer_, nullptr, r, rad,
                         {{-0.75f, fcolor(rgb, 0)},
                          {0.0f, fcolor(rgb, alpha)},
                          {1.0f, fcolor(rgb, alpha)},
                          {1.75f, fcolor(rgb, 0)}},
                         false);
}

void Window::gradient(const SDL_FRect& r, uint32_t top, int top_alpha, uint32_t bottom, int bottom_alpha) {
    const SDL_FColor tc = fcolor(top, top_alpha), bc = fcolor(bottom, bottom_alpha);
    const SDL_Vertex v[] = {
        {{r.x, r.y}, tc, {0, 0}},
        {{r.x + r.w, r.y}, tc, {0, 0}},
        {{r.x + r.w, r.y + r.h}, bc, {0, 0}},
        {{r.x, r.y + r.h}, bc, {0, 0}},
    };
    const int idx[] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(renderer_, nullptr, v, 4, idx, 6);
}

void Window::glow(float cx, float cy, float radius, uint32_t rgb, int alpha) {
    if (!soft_ || alpha <= 0) return;
    SDL_SetTextureColorMod(soft_, R(rgb), G(rgb), B(rgb));
    SDL_SetTextureAlphaMod(soft_, Uint8(alpha));
    const SDL_FRect dst{cx - radius, cy - radius, radius * 2, radius * 2};
    SDL_RenderTexture(renderer_, soft_, nullptr, &dst);
}

float Window::text_width(const std::string& s, int size) const {
    if (!fonts_) return 0;
    const float inv = 1.0f / fonts_->scale;
    float x = 0;
    for (size_t i = 0; i < s.size();) {
        const int g = glyph_index(next_code(s, i));
        x += fonts_->chars[size_t(size)][size_t(g)].xadvance * inv;
    }
    return x;
}

float Window::text(float x, float y, const std::string& s, int size, uint32_t rgb, int alpha) {
    if (!fonts_ || !fonts_->atlas || s.empty()) return x;
    SDL_SetTextureColorMod(fonts_->atlas, R(rgb), G(rgb), B(rgb));
    SDL_SetTextureAlphaMod(fonts_->atlas, Uint8(alpha));
    const float inv = 1.0f / fonts_->scale;
    const float base = y + fonts_->ascent[size_t(size)];
    float cx = x;
    for (size_t i = 0; i < s.size();) {
        const stbtt_packedchar& pc = fonts_->chars[size_t(size)][size_t(glyph_index(next_code(s, i)))];
        const SDL_FRect src{float(pc.x0), float(pc.y0), float(pc.x1 - pc.x0), float(pc.y1 - pc.y0)};
        const SDL_FRect dst{cx + pc.xoff * inv, base + pc.yoff * inv, (pc.xoff2 - pc.xoff) * inv,
                            (pc.yoff2 - pc.yoff) * inv};
        if (src.w > 0 && src.h > 0) SDL_RenderTexture(renderer_, fonts_->atlas, &src, &dst);
        cx += pc.xadvance * inv;
    }
    return cx;
}

std::string Window::fit(const std::string& s, int size, float max_w) const {
    if (max_w <= 0 || text_width(s, size) <= max_w) return s;
    auto cut = [](std::string v, bool front) {  // never split a UTF-8 character
        if (v.empty()) return v;
        if (front) { size_t i = 1; while (i < v.size() && (uint8_t(v[i]) & 0xC0) == 0x80) i++; return v.substr(i); }
        size_t i = v.size() - 1; while (i && (uint8_t(v[i]) & 0xC0) == 0x80) i--; return v.substr(0, i);
    };
    if (s.find_first_of("\\/") != std::string::npos) {  // a path: the filename is the useful part
        std::string tail = s;
        while (tail.size() > 1 && text_width("..." + tail, size) > max_w) tail = cut(tail, true);
        return "..." + tail;
    }
    std::string out = s;
    while (out.size() > 1 && text_width(out + "...", size) > max_w) out = cut(out, false);
    return out + "...";
}

float Window::text_lines(float x, float y, const std::string& s, int size, uint32_t rgb, float max_w, float line_h,
                         size_t max_lines) {
    for (const std::string& line : launcher_ux::wrap_lines(s, max_w, max_lines, [&](const std::string& t) { return text_width(t, size); })) {
        text(x, y, fit(line, size, max_w), size, rgb);
        y += line_h;
    }
    return y;
}

// ---- Layout -----------------------------------------------------------------------------------------------------

std::vector<Window::Stop> Window::layout(const View& view) const {
    if (suite(view))  // a wider canvas for the slanted home only; 1280 elsewhere
        SDL_SetRenderLogicalPresentation(renderer_, int(std::lround(sbs_width(view))), 720,
                                         SDL_LOGICAL_PRESENTATION_LETTERBOX);
    if (suite(view) && (page_ == 0 || page_ >= 4)) return layout_suite(view);
    std::vector<Stop> stops;
    const bool has_games = !view.games.empty();
    // Settings, About and the controller map get the same rail as the suite pages. Two different sidebars moved
    // every button under the cursor when going between Home and Settings, and the old one had no Home, Launcher
    // options or music. The rail goes first so Up and Down still start in it, as they did in the old sidebar.
    if (suite(view)) rail_stops(view, stops);
    else {
        // Sidebar stops
        float sy = 84.0f;
        if (has_games) {
            sy += 22.0f;  // "GAMES" label
            for (size_t i = 0; i < view.games.size(); i++) {
                stops.push_back({{12, sy, kSidebarW - 24, 48}, Action::SelectGame, 0, int(i)});
                sy += 54.0f;
            }
        } else {
            stops.push_back({{12, sy, kSidebarW - 24, 44}, Action::None, 0, -1});
            sy += 50.0f;
        }

        const float nav_y = std::max(sy + 18.0f, h_ - 196.0f);
        stops.push_back({{12, nav_y, kSidebarW - 24, 40}, Action::None, 1, -1});
        stops.push_back({{12, nav_y + 44, kSidebarW - 24, 40}, Action::None, 2, -1});
        stops.push_back({{12, nav_y + 88, kSidebarW - 24, 40}, Action::Quit, -1, -1});

        // Sidebar footer links
        stops.push_back({{12, h_ - 40, (kSidebarW - 28) * 0.5f, 28}, Action::OpenGitHub, -1, -1});
        stops.push_back({{16 + (kSidebarW - 28) * 0.5f, h_ - 40, (kSidebarW - 28) * 0.5f, 28}, Action::ReportBug, -1, -1});
    }

    const float cx = kSidebarW;

    if (page_ == 0) {
        // Hero view
        if (view.update_available || view.update_ready) {
            const Action ua = view.update_ready ? Action::ApplyUpdate : Action::DownloadUpdate;
            stops.push_back({{w_ - 268, 22, 240, 34}, ua, -1, -1, -1, 0, -1, 0, -1, -1, -1, -1, "", !view.update_downloading});
        }
        const float btn_h = 44.0f;
        const float btn_y = h_ - 76.0f;
        if (view.can_play) {
            if (!view.resume_time.empty()) {
                Stop s;
                s.at = {w_ - 208, btn_y, 176, btn_h};
                s.action = Action::Continue;
                s.primary = true;
                s.text = "Continue";
                stops.push_back(s);

                Stop s2;
                s2.at = {w_ - 352, btn_y, 132, btn_h};
                s2.action = Action::Play;
                s2.text = "New / Start";
                stops.push_back(s2);
            } else {
                Stop s;
                s.at = {w_ - 208, btn_y, 176, btn_h};
                s.action = Action::Play;
                s.primary = true;
                s.text = launcher_ux::play_label(true, view.old_build);
                stops.push_back(s);

                Stop s2;
                s2.at = {w_ - 352, btn_y, 132, btn_h};
                s2.action = Action::ChangeRom;
                s2.text = "Change ROM";
                stops.push_back(s2);
            }
        } else if (has_games && !view.games[size_t(std::clamp(view.selected_game, 0, int(view.games.size()) - 1))].installed) {
            Stop s;
            s.at = {w_ - 216, btn_y, 184, btn_h};
            s.action = Action::Install;
            s.primary = true;
            s.text = "Choose ROM";
            stops.push_back(s);
        } else {
            Stop s;
            s.at = {w_ - 216, btn_y, 184, btn_h};
            s.action = Action::Play;
            s.primary = true;
            s.text = !view.rom_line.empty() ? "Build & Play" : "Choose ROM";
            if (view.rom_line.empty()) s.action = Action::ChangeRom;
            stops.push_back(s);
        }
    } else if (page_ == 1) {
        // Settings view
        const int num_cats = view.suite_settings ? int(Category::Count) : 2;
        const float cat_x = cx + 24.0f;
        float cy = 104.0f;
        for (int c = 0; c < num_cats; c++) {
            if (view.suite_settings && c == int(Category::Launcher)) continue;  // updates live in Launcher options
            Stop s;
            s.at = {cat_x, cy, kCatW, 38};
            s.category = c;
            stops.push_back(s);
            cy += 44.0f;
        }

        const float card_x = cat_x + kCatW + 20.0f;
        const float card_y = 104.0f;
        const float card_w = w_ - card_x - 24.0f;
        const float card_h = h_ - card_y - 24.0f;
        const float body_top = card_y + 62.0f;
        const float body_bot = card_y + card_h - kFooterH;

        float ry = body_top + 8.0f - scroll_y_;
        const float ctrl_x = card_x + card_w - 224.0f;

        auto in_view = [&](const SDL_FRect& r) { return r.y + r.h > body_top && r.y < body_bot; };

        // Game scope stepper on game-scoped categories (up to Game)
        if (view.suite_settings && category_ <= int(Category::Game)) {
            const SDL_FRect prev_r{ctrl_x, ry + 4, 34, 34};
            const SDL_FRect next_r{ctrl_x + 170, ry + 4, 34, 34};
            if (in_view(prev_r)) {
                Stop sp;
                sp.at = prev_r;
                sp.action = Action::ChangeScope;
                sp.scope_delta = -1;
                stops.push_back(sp);
                Stop sn;
                sn.at = next_r;
                sn.action = Action::ChangeScope;
                sn.scope_delta = +1;
                stops.push_back(sn);
            }
            ry += kRowH + 4.0f;
        }

        // Options belonging to active category
        for (size_t i = 0; i < view.options.size(); i++) {
            const auto& opt = view.options[i];
            if (view.suite_settings && opt.category != category_) continue;
            if (!view.suite_settings && category_ == 1) continue;  // standalone Game files tab

            if (!opt.section.empty()) ry += kSectionH;
            if (opt.kind == Option::Kind::Toggle) {
                const SDL_FRect tog{card_x + card_w - 68.0f, ry + 9.0f, 48.0f, 26.0f};
                if (in_view(tog)) {
                    Stop s;
                    s.at = tog;
                    s.action = Action::Changed;
                    s.option = int(i);
                    s.option_delta = 1;
                    stops.push_back(s);
                }
            } else if (opt.kind == Option::Kind::Action || opt.kind == Option::Kind::Text) {
                const SDL_FRect btn{ctrl_x + 36.0f, ry + 5.0f, 168.0f, 32.0f};
                if (in_view(btn)) {
                    Stop s;
                    s.at = btn;
                    s.action = Action::Changed;
                    s.option = int(i);
                    s.option_delta = 1;
                    stops.push_back(s);
                }
            } else if (opt.kind == Option::Kind::Slider) {
                const SDL_FRect bar{ctrl_x, ry + 6.0f, 152.0f, 30.0f};
                if (in_view(bar)) {
                    Stop s;
                    s.at = bar;
                    s.option = int(i);
                    stops.push_back(s);
                }
            } else {
                const SDL_FRect prev_r{ctrl_x, ry + 4.0f, 34.0f, 34.0f};
                const SDL_FRect next_r{ctrl_x + 170.0f, ry + 4.0f, 34.0f, 34.0f};
                if (in_view(prev_r)) {
                    Stop sp;
                    sp.at = prev_r;
                    sp.action = Action::Changed;
                    sp.option = int(i);
                    sp.option_delta = -1;
                    stops.push_back(sp);
                    Stop sn;
                    sn.at = next_r;
                    sn.action = Action::Changed;
                    sn.option = int(i);
                    sn.option_delta = +1;
                    stops.push_back(sn);
                }
            }
            ry += kRowH;
        }

        // Controls extra: button to open the interactive Controller Mapping page
        if (view.has_controls && ((view.suite_settings && category_ == int(Category::Controls)) ||
                                  (!view.suite_settings && category_ == 0))) {
            const SDL_FRect btn{ctrl_x + 36.0f, ry + 5.0f, 168.0f, 32.0f};
            if (in_view(btn)) {
                Stop s;
                s.at = btn;
                s.action = Action::OpenControllerMap;
                stops.push_back(s);
            }
            ry += kRowH;
        }

        // Games category actions
        if ((view.suite_settings && category_ == int(Category::Games)) ||
            (!view.suite_settings && category_ == 1)) {
            const struct {
                Action act;
                bool enabled;
            } rows[] = {
                {Action::ChangeRom, true},
                {Action::Rebuild, !view.rom_line.empty()},
                {Action::OpenFolder, true},
                {Action::MakePortable, view.can_make_portable},
                {Action::Uninstall, !view.rom_line.empty()},
                {Action::ImportLegacy, has_games && view.games[size_t(std::clamp(view.selected_game, 0, int(view.games.size()) - 1))].can_import_legacy},
                {Action::Migrate, view.can_migrate},
            };
            for (const auto& row : rows) {
                if (row.act == Action::ImportLegacy && !row.enabled) continue;
                if (row.act == Action::Migrate && !row.enabled) continue;
                if (row.act == Action::MakePortable && !view.suite_settings) continue;  // (the suite's data only)
                const SDL_FRect btn{ctrl_x + 36.0f, ry + 5.0f, 168.0f, 32.0f};
                if (in_view(btn)) {
                    Stop s;
                    s.at = btn;
                    s.action = row.act;
                    s.enabled = row.enabled;
                    stops.push_back(s);
                }
                ry += kRowH;
            }
        }

        // Advanced category extra buttons (Open folder, Report bug, Test states)
        if (view.suite_settings && category_ == int(Category::Advanced)) {

            if (view.dev_enabled && !view.test_states.empty()) {
                ry += 28.0f;
                for (size_t t = 0; t < view.test_states.size(); t++) {
                    const SDL_FRect tbtn{ctrl_x + 36.0f, ry + 4.0f, 168.0f, 30.0f};
                    if (in_view(tbtn)) {
                        Stop s;
                        s.at = tbtn;
                        s.action = Action::LaunchTestState;
                        s.test_state = int(t);
                        stops.push_back(s);
                    }
                    ry += 38.0f;
                }
            }
        }

        // Restore defaults in pinned card footer
        if (view.suite_settings) {
            Stop rd;
            rd.at = {card_x + card_w - 172.0f, card_y + card_h - kFooterH + 10.0f, 152.0f, 32.0f};
            rd.action = Action::RestoreDefaults;
            stops.push_back(rd);
        }
    } else if (page_ == 3) {
        // Interactive Controller Mapping view
        const float px = cx + 24.0f;
        const float pw = w_ - px - 24.0f;
        stops.push_back({{w_ - 136.0f, 28.0f, 112.0f, 36.0f}, Action::CloseControllerMap});
        if (view.vehicle_pages) {  // On foot / Train / Boat / Salvage / Items, left of Back
            constexpr const char* names[kMapPages] = {"On foot", "Train", "Boat", "Salvage", "Items"};
            float mx = w_ - 136.0f - 12.0f - kMapPages * 92.0f;
            for (int m = 0; m < kMapPages; m++) {
                Stop s;
                s.at = {mx, 32.0f, 86.0f, 28.0f};
                s.control_mode = m;
                s.text = names[m];
                stops.push_back(s);
                mx += 92.0f;
            }
        }

        const float card_y = 104.0f;
        const float card_h = h_ - card_y - 24.0f;
        const float left_w = std::min(500.0f, (pw - 18.0f) * 0.52f);
        const float right_x = px + left_w + 18.0f;
        const float right_w = pw - left_w - 18.0f;

        // Diagram clickable hotspots for each mapped physical pad button, on the illustrated controls
        const float diag_x = px + 18.0f;
        const float diag_y = card_y + 46.0f;
        const float diag_w = left_w - 36.0f;
        const float diag_h = std::max(180.0f, card_h - 160.0f);
        const Diagram diag = controller_diagram(diag_x, diag_y, diag_w, diag_h);
        const PadArt& art = pad_art_for(view.buttons);

        if (view.vehicle_pages && controls_mode_ == kItemsPage) {  // the item keys: their reset, both games' items
            Stop rs;
            rs.at = {px + 18.0f, card_y + card_h - 46.0f, left_w - 36.0f, 30.0f};
            rs.control_preset = 4;
            stops.push_back(rs);
            const float btn_w = std::min(210.0f, right_w * 0.56f);
            for (int a = 0; a < kItemRows; a++) {
                Stop s;
                s.at = {right_x + right_w - btn_w - 18.0f, item_row_y(a, card_y, card_h) + 2.0f, btn_w, item_row_h(card_h) - 4.0f};
                s.control_action = a;
                stops.push_back(s);
            }
            return stops;
        }
        if (view.vehicle_pages && controls_mode_ > 0) {  // a vehicle's page: its reset, its actions down the right
            const ntr::VehicleSet set = ntr::VehicleSet(controls_mode_ - 1);
            Stop rs;
            rs.at = {px + 18.0f, card_y + card_h - 46.0f, left_w - 36.0f, 30.0f};
            rs.control_preset = 4;
            stops.push_back(rs);
            const float row_h = std::clamp((card_h - 52.0f) / 14.0f, 26.0f, 34.0f);
            const float btn_w = std::min(210.0f, right_w * 0.56f);
            const float btn_x = right_x + right_w - btn_w - 18.0f;
            float ry = card_y + 42.0f;
            for (int a = 0; a < ntr::vehicle_action_count(set); a++) {
                Stop s;
                s.at = {btn_x, ry + 2.0f, btn_w, row_h - 4.0f};
                s.control_action = a;
                stops.push_back(s);
                ry += row_h;
            }
            return stops;
        }
        for (const int pad_b : {ntr::kPadLeftStick, ntr::kPadRightStick, ntr::kPadLeftShoulder, ntr::kPadRightShoulder, ntr::kPadBack, ntr::kPadStart,
                                ntr::kPadUp, ntr::kPadDown, ntr::kPadLeft, ntr::kPadRight, ntr::kPadNorth,
                                ntr::kPadSouth, ntr::kPadWest, ntr::kPadEast}) {
            const int ds = ntr::slot_of_pad(view.buttons, pad_b);
            if (ds < 0) continue;
            Stop s;
            s.at = diag.rect(pad_spot(art, pad_b).at);
            s.control_ds = ds;
            stops.push_back(s);
        }

        // 4 preset buttons at the bottom of left card
        const float pbw = (left_w - 36.0f - 18.0f) / 4.0f;
        const float pby = card_y + card_h - 46.0f;
        for (int p = 0; p < 4; p++) {
            Stop s;
            s.at = {px + 18.0f + p * (pbw + 6.0f), pby, pbw, 30.0f};
            s.control_preset = p;
            stops.push_back(s);
        }

        // The DS's 12 buttons, the port's own (the lid's with its key) and the Phantom Zelda key, down the right card
        const float row_h = std::clamp((card_h - 52.0f) / float(ntr::kPadSlots + 1), 20.0f, 34.0f);
        float ry = card_y + 42.0f;
        const float btn_w = std::min(210.0f, right_w * 0.56f);
        const float btn_x = right_x + right_w - btn_w - 18.0f;
        for (int ds = 0; ds < ntr::kPadSlots; ds++) {
            Stop s;
            s.at = {btn_x, ry + 2.0f, btn_w, row_h - 4.0f};
            s.control_ds = ds;
            stops.push_back(s);
            ry += row_h;
        }
        for (int ex = 2; ex < 3; ex++) {
            Stop s;
            s.at = {btn_x, ry + 2.0f, btn_w, row_h - 4.0f};
            s.control_extra = ex;
            stops.push_back(s);
            ry += row_h;
        }
    }

    return stops;
}

// ---- Drawing ----------------------------------------------------------------------------------------------------


SDL_Texture* Window::ensure_file_texture(const std::string& path, int* w, int* h, bool chosen) {
    if (path.empty()) return nullptr;
    // Stat on every use and key the cache by path + mtime + size. The games
    // rewrite states/resume.png at the same path on every quit while this
    // window lives across the session, so the old path-only key kept showing
    // the picture from before the game ran (and cached a blank or corrupt
    // file as nothing forever). A changed stamp reloads; a missing file
    // drops the entry; a corrupt or blank file is remembered only for that
    // exact stamp, so the next quit's picture is tried again.
    launcher_ux::PictureStamp now;
    now.path = path;
    SDL_PathInfo info{};
    if (SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE) {
        now.present = true;
        now.mtime = int64_t(info.modify_time);
        now.size = uint64_t(info.size);
    }
    for (size_t i = 0; i < pictures_.size(); i++) {
        if (pictures_[i].stamp.path != path) continue;
        if (launcher_ux::picture_cache_current(pictures_[i].stamp, now)) {
            if (w) *w = pictures_[i].w;
            if (h) *h = pictures_[i].h;
            return pictures_[i].tex;
        }
        if (pictures_[i].tex) SDL_DestroyTexture(pictures_[i].tex);
        pictures_.erase(pictures_.begin() + int(i));
        break;
    }
    if (!now.present) return nullptr;
    PictureTex c;
    c.stamp = now;
    if (SDL_Surface* raw = SDL_LoadPNG(path.c_str())) {
        SDL_Surface* surf = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(raw);
        if (surf) {
            // Blank or near-uniform pictures fall back to the drawn scene.
            double sum = 0, sum2 = 0;
            int n = 0;
            for (int y = 0; y < surf->h; y += 8)
                for (int x = 0; x < surf->w; x += 8) {
                    auto* px = (uint8_t*)surf->pixels + y * surf->pitch + x * 4;
                    const double v = (px[0] + px[1] + px[2]) / 3.0;
                    sum += v; sum2 += v * v; n++;
                }
            const double mean = n ? sum / n : 0, var = n ? sum2 / n - mean * mean : 0;
            if (chosen || var >= 64.0) {  // (a picture the player chose is shown whatever is in it)
                c.tex = SDL_CreateTextureFromSurface(renderer_, surf);
                c.w = surf->w; c.h = surf->h;
                if (c.tex) {
                    SDL_SetTextureBlendMode(c.tex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(c.tex, SDL_SCALEMODE_LINEAR);
                }
            }
            SDL_DestroySurface(surf);
        }
    }
    pictures_.push_back(c);
    if (w) *w = c.w;
    if (h) *h = c.h;
    return c.tex;
}
SDL_Texture* Window::art_texture(const std::shared_ptr<const ArtPixels>& p) {
    if (!p || p->w <= 0 || p->h <= 0) return nullptr;
    for (const ArtTex& a : art_)
        if (a.of == p) return a.tex;
    std::erase_if(art_, [](const ArtTex& a) {  // nobody else has it any more: another one took its place
        if (a.of.use_count() > 1) return false;
        SDL_DestroyTexture(a.tex);
        return true;
    });
    SDL_Texture* tex = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, p->w, p->h);
    if (tex) {
        SDL_UpdateTexture(tex, nullptr, p->argb.data(), p->w * 4);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    }
    art_.push_back({p, tex});
    return tex;
}
const std::shared_ptr<const ArtPixels>& Window::plain(int kind) {
    auto& p = plain_[kind ? 1 : 0];
    if (!p) {
        auto s = launcher_plain::scene(kind ? "st" : "ph");
        p = std::make_shared<const ArtPixels>(ArtPixels{s.w, s.h, std::move(s.argb)});
    }
    return p;
}
const std::shared_ptr<const ArtPixels>& Window::name_art(int kind) {
    auto& p = names_[kind ? 1 : 0];
    if (!p) {
        auto s = launcher_plain::name(kind ? "st" : "ph");
        p = std::make_shared<const ArtPixels>(ArtPixels{s.w, s.h, std::move(s.argb)});
    }
    return p;
}
Window::ArtNow Window::art_now(const View& view, int game, bool wanted) {
    ArtNow n;
    if (wanted && view.rom_art) n.art = view.rom_art(game);
    const uint64_t now = SDL_GetTicks();
    const auto faded = [&](bool there, uint64_t& since) {
        if (!there) { since = 0; return 0.0; }
        if (!since) since = std::max<uint64_t>(now, 1);
        const double t = art_still_ || view.splash_fade ? 1 : std::min(1.0, double(now - since) / 450.0);
        art_fading_ = art_fading_ || t < 1;
        return launcher_ux::smooth(t);
    };
    n.in = faded(!n.art.empty(), art_since_[game]);
    n.fine = faded(n.art.fine != nullptr, art_fine_since_[game]);
    if (!n.art.plain) n.fine = n.art.fine ? 1 : 0;
    return n;
}
void Window::painting(const ArtNow& now, int kind, const SDL_FRect& r, float radius) {
    const auto draw = [&](const std::shared_ptr<const ArtPixels>& p, double alpha, float fx, float fy, float zoom) {
        SDL_Texture* tex = alpha > 0 ? art_texture(p) : nullptr;
        if (!tex) return;
        const auto d = launcher_ux::art_rect(p->w, p->h, r.x, r.x + r.w, r.y, r.y + r.h, r.w, fx, fy, zoom);
        const double sx = p->w / d.w, sy = p->h / d.h;
        render_rounded_texture(renderer_, tex, {float((r.x - d.x) * sx), float((r.y - d.y) * sy), float(r.w * sx), float(r.h * sy)},
                               float(p->w), float(p->h), r, radius, float(alpha));
    };
    const RomArtShown& a = now.art;
    if (now.in < 1) draw(plain(kind), 1, launcher_plain::kFocusX, launcher_plain::kFocusY, 1);
    if (now.fine < 1) draw(a.plain, now.in, a.focus_x, a.focus_y, a.zoom);
    draw(a.fine, now.in * now.fine, a.focus_x, a.focus_y, a.zoom);
}
// ---- The PC library, game page and launcher options -------------------------
// A Windows launcher in the existing chrome, PC-native in shape: the 220-unit sidebar Settings already uses, a spacious
// main pane for mouse and keyboard, the 2000x1440 scenes whole in panels of
// their own aspect (contain, never cover), real title art, and Play /
// Continue / ROM / update / settings where a PC player looks for them. No
// slanted seam, no split screen, no console hints. 1280x720 design units
// scaled whole to the window, so the framing cannot change with its shape.
using namespace launcher_ux;
namespace {
float bl(float baseline, int size) { return baseline - kSizes[size] * 0.82f; }  // baseline to text() top
int a255(double a) { return int(std::clamp(a, 0.0, 1.0) * 255 + .5); }
void thick_line(SDL_Renderer* r, float x0, float y0, float x1, float y1, float w, uint32_t c, int a) {
    if (a <= 0) return;
    const float dx = x1 - x0, dy = y1 - y0, n = std::hypot(dx, dy);
    if (n < .01f) return;
    const float px = -dy / n * w / 2, py = dx / n * w / 2;
    const SDL_FColor fc = fcolor(c, a);
    const SDL_Vertex v[] = {{{x0 + px, y0 + py}, fc, {0, 0}}, {{x1 + px, y1 + py}, fc, {0, 0}},
                            {{x1 - px, y1 - py}, fc, {0, 0}}, {{x0 - px, y0 - py}, fc, {0, 0}}};
    const int idx[] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(r, nullptr, v, 4, idx, 6);
}
std::pair<std::string, uint32_t> picker_status(const GameEntry& g) {
    if (!g.installed) return {"ROM required", kBadS};
    if (g.old_build) return {"Old build", kWarn};
    if (!g.can_play) return {"Needs build", kWarn};
    return {"Ready", kGoodS};
}
std::string install_label(const GameEntry& g) {
    if (!g.installed) return "Game settings";
    if (!g.can_play) return "Build game";
    return g.old_build ? "Update game build" : "Rebuild game";
}
// One geometry for drawing and for the mouse, so they cannot drift apart.
SDL_FRect rail_home() { return {14, 108, 192, 38}; }
SDL_FRect rail_game(int i) { return {14, 154.0f + 58 * i, 192, 52}; }
SDL_FRect rail_nav(int i) { return {14, 318.0f + 44 * i, 192, 38}; }  // Options, Settings, About, Music
SDL_FRect rail_boss_rush() { return {14, 534, 192, 38}; }
SDL_FRect br_game_btn(int i) { return {264.0f + float(i) * 252.0f, 114, 240, 40}; }
SDL_FRect br_left_btn(float y) { return {460, y + 2, 48, 36}; }
SDL_FRect br_right_btn(float y) { return {780, y + 2, 180, 36}; }
SDL_FRect br_launch_btn() { return {264, 560, 340, 48}; }
SDL_FRect rail_report() { return {14, 606, 120, 32}; }
SDL_FRect rail_github() { return {140, 606, 66, 32}; }
SDL_FRect rail_quit() { return {14, 656, 192, 38}; }
SDL_FRect update_rect() { return {932, 24, 320, 40}; }
SDL_FRect home_scene() { return {248, 92, float(kHomeSceneW), float(kHomeSceneH)}; }
SDL_FRect home_play() { return {954, 284, 276, 56}; }
SDL_FRect home_continue() { return {954, 352, 276, 50}; }
SDL_FRect home_details() { return {954, 414, 132, 44}; }
// With no ROM there is nothing to resume, so the resume button is left out and Details takes its place under Play.
SDL_FRect home_details_no_rom() { return {954, 352, 276, 44}; }
SDL_FRect home_rom() { return {1098, 414, 132, 44}; }
SDL_FRect home_switch() { return {748, 622, 140, 42}; }
SDL_FRect back_rect() { return {248, 22, 96, 40}; }
SDL_FRect game_row_rect(int i) { return {248, 392.0f + 54 * i, 400, 46}; }  // Play, Continue, Install
SDL_FRect game_folder_rect() { return {700, 634, 170, 40}; }
SDL_FRect game_bug_rect() { return {882, 634, 170, 40}; }
SDL_FRect opt_tab(int i) { return {248.0f + 252 * i, 72, 240, 38}; }
// Options rows: three sections in one PC settings card.
struct OptGeom { std::vector<float> row_y, section_y; };
OptGeom opt_geom(int rows) {
    OptGeom g; float y = 128;
    for (int i = 0; i < rows; i++) {
        if (i == launcher_section_row(rows, 0) || i == launcher_section_row(rows, 1) ||
            i == launcher_section_row(rows, 2)) { if (i) y += 8; g.section_y.push_back(y); y += 26; }
        g.row_y.push_back(y); y += rows > 12 ? 33 : rows > 10 ? 36 : 40;  // (every row stays inside the card)
    }
    return g;
}
SDL_FRect frect(const RectD& r) { return {float(r.x), float(r.y), float(r.w), float(r.h)}; }
// Side by side chrome geometry is in launcher_ux_logic.hpp (one top rail,
// actions inside the chosen panel), shared by drawing and the mouse. The
// updater sits under the rail at the left, clear of the seam either way.
SDL_FRect sbs_update() { return {20, 78, 264, 38}; }
}  // namespace

bool Window::suite(const View& view) const { return view.suite_settings && view.games.size() >= 2; }
std::vector<int> Window::launcher_rows(const View& view) const {
    std::vector<int> rows;
    for (size_t i = 0; i < view.options.size(); i++)
        if (view.options[i].category == 99) rows.push_back(int(i));
    return rows;
}
bool Window::side_page() const { return page_ == 1 || page_ == 2 || page_ == 3; }
launcher_ux::PageNav Window::page_nav() const { return {page_, return_page_, options_from_, map_return_}; }
void Window::set_page_nav(const launcher_ux::PageNav& nav) {
    page_ = nav.page;
    return_page_ = nav.return_page;
    options_from_ = nav.options_from;
    map_return_ = nav.map_return;
}
void Window::nav_home() { auto n = page_nav(); n.home(); set_page_nav(n); }
void Window::nav_game() { auto n = page_nav(); n.game(); set_page_nav(n); }
void Window::nav_options() { auto n = page_nav(); n.options(); set_page_nav(n); }
void Window::nav_side(int page) { auto n = page_nav(); n.side(page); set_page_nav(n); }
void Window::nav_map() { auto n = page_nav(); n.map(); set_page_nav(n); }
void Window::nav_back() { auto n = page_nav(); n.back(); set_page_nav(n); }
// Settings and About reached from one another, or from the controller map, keep going back where the user first
// came from (launcher_ux::PageNav), so Esc or B always ends at Home and never loops.
Action Window::to_side_page(int page) {
    nav_side(page);
    scroll_y_ = 0;
    listening_ds_ = listening_extra_ = listening_action_ = -1;
    return Action::None;
}
bool Window::ui_hot(const std::vector<Stop>& stops, int ui, int arg) const {
    for (size_t i = 0; i < stops.size(); i++)
        if (stops[i].ui == ui && stops[i].ui_arg == arg &&
            (int(i) == hover_ || (keys_ && (side_page() || page_ == 6) && int(i) == focus_)))
            return true;
    return false;
}
void Window::pc_button(const SDL_FRect& r, const std::string& label, uint32_t accent, bool primary, bool hot,
                       bool enabled) {
    if (primary && enabled) {
        round_rect(r, 10, accent, hot ? 255 : 228);
    } else {
        round_rect(r, 10, hot && enabled ? kCardHover : kCardBg, 255);
        round_border(r, 10, kBorder, 255);
    }
    int size = r.h >= 50 ? kF22 : r.h >= 40 ? kF20 : kBody;
    while (size != kBody && text_width(label, size) > r.w - 24) size = size == kF22 ? kF20 : size == kF20 ? kButton : kBody;
    const std::string shown = fit(label, size, r.w - 24);
    const uint32_t c = !enabled ? kDim : primary ? kInkS : kWhite;
    text(r.x + (r.w - text_width(shown, size)) / 2, bl(r.y + r.h / 2 + kSizes[size] * 0.36f, size), shown, size, c);
}
bool Window::scene_card(const View& view, int game, const SDL_FRect& r, bool picture) {
    const GameEntry& g = view.games[size_t(game)];
    round_rect({r.x - 1, r.y - 1, r.w + 2, r.h + 2}, 12, kBorder, 255);
    round_rect(r, 11, kGameGround[game], 255);  // the designed backdrop behind a contained picture
    if (!g.background.empty()) {  // the player's own fills the card, its edges cut to fit
        int bw = 0, bh = 0;
        if (SDL_Texture* tex = ensure_file_texture(g.background, &bw, &bh, true); tex && bw > 0 && bh > 0) {
            const float sc = std::max(r.w / bw, r.h / bh);
            render_rounded_texture(renderer_, tex, {(bw - r.w / sc) / 2, (bh - r.h / sc) / 2, r.w / sc, r.h / sc},
                                   float(bw), float(bh), r, r.h < 150 ? 7 : 11);
            return false;
        }
    }
    if (picture && g.continue_picture && !g.resume_picture.empty()) {
        int pw = 0, ph = 0;
        if (SDL_Texture* tex = ensure_file_texture(g.resume_picture, &pw, &ph); tex && pw > 0 && ph > 0) {
            const double sh = g.resume_bottom_half ? ph / 2.0 : ph, sy = g.resume_bottom_half ? ph / 2.0 : 0;
            const SDL_FRect src{0, float(sy), float(pw), float(sh)};
            const SDL_FRect dst = frect(contain_rect(pw, sh, {r.x, r.y, r.w, r.h}));
            render_rounded_texture(renderer_, tex, src, float(pw), float(ph), dst, r.h < 150 ? 7 : 11);
            const std::string tag = "Where you left off";
            round_rect({r.x + 14, r.y + 14, text_width(tag, kBody) + 24, 28}, 14, kInkS, 225);
            text(r.x + 26, bl(r.y + 33, kBody), tag, kBody, kWhite);
            return true;
        }
    }
    painting(art_now(view, game), game, r, r.h < 150 ? 7 : 11);
    return false;
}
void Window::title_fit(const View& view, int game, const SDL_FRect& box, bool centre) {
    title_art(art_now(view, game), game, box, centre);
}
void Window::title_art(const ArtNow& now, int kind, const SDL_FRect& box, bool centre) {
    const auto draw = [&](const std::shared_ptr<const ArtPixels>& p, double alpha) {
        SDL_Texture* t = alpha > 0 ? art_texture(p) : nullptr;
        if (!t) return;
        SDL_FRect dst = frect(contain_rect(p->w, p->h, {box.x, box.y, box.w, box.h}));
        if (!centre) dst.x = box.x;
        SDL_SetTextureAlphaMod(t, Uint8(a255(alpha)));
        SDL_RenderTexture(renderer_, t, nullptr, &dst);
    };
    if (now.in < 1) draw(name_art(kind), 1 - now.in);
    if (now.fine < 1) draw(now.art.plain_logo, now.in * (1 - now.fine));
    draw(now.art.fine_logo, now.in * now.fine);
}
// The sidebar, shared with Settings and About: same rail, same colours.
float Window::word_badge(const std::string& word, float x, float cy) {
    const float w = text_width(word, kSmall) + 14;
    round_border({x, cy - 10, w, 20}, 4, kMuted, 255);
    text(x + 7, bl(cy + kSizes[kSmall] * 0.36f, kSmall), word, kSmall, kMuted);
    return w;
}

void Window::draw_pc_rail(const View& view, const std::vector<Stop>& stops) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    round_rect({0, 0, kSidebarW, 720}, 0, kRailBg, 255);
    SDL_SetRenderDrawColor(renderer_, R(kBorder), G(kBorder), B(kBorder), 255);
    SDL_RenderLine(renderer_, kSidebarW - 1, 0, kSidebarW - 1, 720);
    int iw = 0, ih = 0;
    if (SDL_Texture* tex = ensure_png_texture(view.mark_png, view.mark_png_size, &iw, &ih); tex && ih > 0) {
        const SDL_FRect dst{18, 16, 44.0f * iw / ih, 44};
        SDL_RenderTexture(renderer_, tex, nullptr, &dst);
    }
    text(66, 20, "Phantom Tracks", kButton, kText);
    text(66, 44, fit(view.version, kSmall, 140), kSmall, kDim);
    auto row = [&](const SDL_FRect& r, const std::string& label, bool active, bool hot, uint32_t accent) {
        if (active) {
            round_rect(r, 8, kCardBg, 255);
            round_rect({r.x + 2, r.y + 8, 3, r.h - 16}, 2, accent, 255);
        } else if (hot) round_rect(r, 8, kCardHover, 200);
        text(r.x + 14, bl(r.y + r.h / 2 + 6, kBody), fit(label, kBody, r.w - 24), kBody, active ? kText : kMuted);
    };
    text(20, 82, "LIBRARY", kSmall, kDim);
    row(rail_home(), "Home", page_ == 0, ui_hot(stops, kUiHome), kGameLight[sel]);
    for (int i = 0; i < 2; i++) {
        const auto& g = view.games[size_t(i)];
        const SDL_FRect r = rail_game(i);
        if (i == sel) {
            round_rect(r, 8, kCardBg, 255);
            round_rect({r.x + 2, r.y + 8, 3, r.h - 16}, 2, kGameLight[i], 255);
        } else if (ui_hot(stops, kUiSelect, i)) round_rect(r, 8, kCardHover, 200);
        text(r.x + 14, r.y + 7, fit(g.title, kBody, r.w - 32), kBody, i == sel ? kText : kMuted);
        const bool ready = g.can_play && !g.old_build;
        round_rect({r.x + r.w - 15, r.y + 12, 7, 7}, 4, ready ? kGood : g.installed ? kWarn : kDim, 255);
        text(r.x + 14, r.y + 29,
             ready ? "Ready" : g.can_play ? "Old build" : g.installed ? "Needs build" : "ROM required", kSmall,
             ready ? kGood : kDim);
    }
    text(20, 292, "LAUNCHER", kSmall, kDim);
    row(rail_nav(0), "Launcher options", page_ == 5, ui_hot(stops, kUiOptions), kGameLight[sel]);
    row(rail_nav(1), "Settings", page_ == 1, ui_hot(stops, kUiSettings), kGameLight[sel]);
    row(rail_nav(2), "About", page_ == 2, ui_hot(stops, kUiAbout), kGameLight[sel]);
    const int music = view.music_hint ? view.music_hint() : 0;
    if (music)
        row(rail_nav(3), music == 2 ? "Unmute music" : music == 3 ? "Making music..." : "Mute music", false,
            ui_hot(stops, kUiMusic), kGameLight[sel]);
#ifdef NTR_SUITE_BUILD
    if (view.boss_rush) {
        text(20, 510, "MODES", kSmall, kDim);
        const SDL_FRect r = rail_boss_rush();
        row(r, "Boss Rush", page_ == 6, ui_hot(stops, kUiBossRush), 0xE8B968);
        alpha_badge(r.x + 14 + text_width("Boss Rush", kBody) + 10, r.y + r.h / 2);
    }
#endif
    pc_button(rail_report(), "Report a bug", kGameLight[sel], false, ui_hot(stops, kUiReport));
    pc_button(rail_github(), "GitHub", kGameLight[sel], false, ui_hot(stops, kUiGitHub));
    row(rail_quit(), "Quit", false, ui_hot(stops, kUiQuit), kGameLight[sel]);
    if (!note_.empty()) {  // one honest line, over the main pane's foot
        const float w = std::min(980.0f, text_width(note_, kBody) + 36);
        round_rect({248, 676, w, 34}, 8, kCardBg, 250);
        round_border({248, 676, w, 34}, 8, kGameLight[sel], 255);
        text(266, bl(698, kBody), fit(note_, kBody, w - 36), kBody, kWhite);
    }
}
namespace {
std::string update_label(const View& view) {
    return view.update_ready ? "Restart to update"
           : view.update_downloading ? "Downloading update..." : view.update_banner;
}
}  // namespace

bool Window::side_by_side_home(const View& view) const {
    return launcher_ux::side_by_side(view.launcher_layout, suite(view), int(view.games.size()));
}
bool Window::openings_home(const View& view) const { return view.openings > int(OpeningMode::Strip) && side_by_side_home(view); }
bool Window::strip(const View& view) const { return view.openings == int(OpeningMode::Strip) && suite(view); }
double Window::sbs_width(const View& view) const {
    if (!strip_up(view) && (page_ != 0 || !side_by_side_home(view))) return 1280;
    int pw = 0, ph = 0;
    SDL_GetRenderOutputSize(renderer_, &pw, &ph);
    return picker_canvas_w(pw, ph);
}
double Window::picker_travel(const View& view) const {
    const double target = std::clamp(view.selected_game, 0, 1);
    const uint64_t now = SDL_GetTicks();
    if (picker_to_ < 0 || view.splash_fade) {  // first open, or reduced motion: already there
        picker_from_ = picker_to_ = target;
        picker_start_ = now;
        return target;
    }
    if (target != picker_to_) {  // retarget from the actual seam, never from an end
        picker_from_ = launcher_ux::picker_raw(picker_from_, picker_to_,
                                               double(now - picker_start_) / 1000.0, false);
        picker_to_ = target;
        picker_start_ = now;
    }
    return launcher_ux::picker_raw(picker_from_, picker_to_, double(now - picker_start_) / 1000.0, false);
}

// Side by side: the slanted two-game picker as an opt-in home, on the current
// seams only. The intro parts over it (draw_splash is last), music follows
// the real selection route, the continue picture is the current per-game one
// (stamp cache, stale and blank gates in ensure_file_texture), every pill
// uses the shared rounded perimeter, and Settings, About, Launcher options,
// music, Quit and the updater are the same stops the rail uses, so Esc, B and
// the returns behave exactly as in Original. Clicking the other game selects
// it and never launches; clicking the chosen scene does nothing.
void Window::draw_side_by_side(const View& view, const std::vector<Stop>& stops) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    const double raw = picker_travel(view);
    const float W = float(sbs_width(view)), ox = float(picker_offset(W));
    const float seam_mid = float(picker_seam_mid(raw)) + ox;
    round_rect({0, 0, W, 720}, 0, kInkS, 255);
    RomArtShown art[2];
    double art_in[2] = {}, fine_in[2] = {};  // how far each has faded in
    for (int i = 0; i < 2; i++) {
        const auto& g = view.games[size_t(i)];
        const double on = picker_on(raw, i);
        const float centre = i == 0 ? seam_mid / 2 : (seam_mid + W) / 2;
        // The player's own picture, else a current continue picture when
        // opted in, else the game's own painting, else our plain one.
        SDL_Texture* tex = nullptr;
        int iw = 0, ih = 0;
        SDL_FRect src{};
        bool picture = false;
        if (!g.background.empty()) {
            tex = ensure_file_texture(g.background, &iw, &ih, true);
            if (iw <= 0 || ih <= 0) tex = nullptr;
            src = {0, 0, float(iw), float(ih)};
        }
        if (!tex && g.continue_picture && !g.resume_picture.empty()) {
            tex = ensure_file_texture(g.resume_picture, &iw, &ih);
            if (tex && iw > 0 && ih > 0) {
                const double sh = g.resume_bottom_half ? ih / 2.0 : ih;
                src = {0, float(g.resume_bottom_half ? ih / 2.0 : 0), float(iw), float(sh)};
                picture = true;
            } else tex = nullptr;
        }
        const bool own = tex != nullptr;
        const ArtNow now = art_now(view, i, !own);
        art[i] = now.art, art_in[i] = now.in, fine_in[i] = now.fine;
        // Drawn in thin clipped bands along the seam, not as two huge textured
        // triangles: the software renderer drops those (the first
        // screenshots came back with whole triangles missing), and the
        // gold seam covers the bands' 0.8-unit steps.
        const auto behind_seam = [&](SDL_Texture* t, const SDL_FRect& from, const SDL_FRect& dst, double light, double alpha) {
            const Uint8 l = Uint8(a255(light));
            SDL_SetTextureColorMod(t, l, l, l);
            SDL_SetTextureAlphaMod(t, Uint8(a255(alpha)));
            for (int band = 0; band < 144; band++) {
                const float y = band * 5.0f, seam = float(picker_seam_x(raw, y + 2.5)) + ox;
                const SDL_Rect clip = i == 0 ? SDL_Rect{0, int(y), int(seam + .5f), 5}
                                             : SDL_Rect{int(seam + .5f), int(y), int(W) - int(seam + .5f), 5};
                SDL_SetRenderClipRect(renderer_, &clip);
                SDL_RenderTexture(renderer_, t, &from, &dst);
            }
            SDL_SetRenderClipRect(renderer_, nullptr);
            SDL_SetTextureColorMod(t, 255, 255, 255);
            SDL_SetTextureAlphaMod(t, 255);
        };
        if (tex && iw > 0 && ih > 0 && src.w > 0 && src.h > 0) {
            // Fixed scale for the whole travel, centred on the moving side:
            // the seam reveals the scene, it never zooms it.
            const float scale = std::max({720.0f / src.h, 1280 * .80f / src.w, W * .60f / src.w});
            const SDL_FRect dst{centre - src.w * scale / 2, (720 - src.h * scale) / 2,
                                src.w * scale, src.h * scale};
            behind_seam(tex, src, dst, picker_light(on, picture), 1);
        }
        if (!own) {  // the game's own painting, over our plain picture until it is there
            const double top = picker_seam_x(raw, kPickerRailH) + ox, foot = picker_seam_x(raw, kDesignH) + ox;
            const double widest = kPickerChosen + ox + (kDesignH / 2 - kPickerRailH) * kPickerSlant;
            const auto behind = [&](const std::shared_ptr<const ArtPixels>& p, double alpha, float fx, float fy, float zoom) {
                SDL_Texture* t = alpha > 0 ? art_texture(p) : nullptr;
                if (!t) return;
                const SDL_FRect dst = frect(art_rect(p->w, p->h, i == 0 ? 0 : std::min(top, foot), i == 0 ? std::max(top, foot) : W,
                                                     kPickerRailH, kDesignH, widest, fx, fy, zoom));
                behind_seam(t, {0, 0, float(p->w), float(p->h)}, dst, picker_light(on, false, true), alpha);
            };
            if (art_in[i] < 1) behind(plain(i), 1, launcher_plain::kFocusX, launcher_plain::kFocusY, 1);
            if (fine_in[i] < 1) behind(art[i].plain, art_in[i], art[i].focus_x, art[i].focus_y, art[i].zoom);
            behind(art[i].fine, art_in[i] * fine_in[i], art[i].focus_x, art[i].focus_y, art[i].zoom);
        }
        if (picture && i == sel) {
            const std::string tag = "Where you left off";
            const float tw = text_width(tag, kBody) + 24;
            round_rect({centre - tw / 2, 78, tw, 28}, 14, kInkS, 225);
            text(centre - tw / 2 + 12, bl(97, kBody), tag, kBody, kWhite);
        }
    }
    gradient({0, 470, W, 250}, kInkS, 0, kInkS, 205);  // ink shade under the titles
    // The seam runs under the rail, never through it.
    thick_line(renderer_, float(picker_seam_x(raw, kPickerRailH)) + ox, float(kPickerRailH),
               float(picker_seam_x(raw, 720)) + ox, 720, 5, kGold, 255);
    for (int i = 0; i < 2; i++) {
        const auto& g = view.games[size_t(i)];
        const double on = picker_on(raw, i);
        const float centre = i == 0 ? seam_mid / 2 : (seam_mid + W) / 2;
        const float side_w = i == 0 ? seam_mid : W - seam_mid;
        const float tw = std::min(side_w - 88, float(300 + 90 * on));  // clear of the slant at the title's foot
        if (art_in[i] < 1)
            if (SDL_Texture* t = art_texture(name_art(i))) {
                const SDL_FRect dst = frect(contain_rect(name_art(i)->w, name_art(i)->h, {centre - tw / 2, 486, tw, 72}));
                SDL_SetTextureAlphaMod(t, Uint8(a255(1 - art_in[i])));
                SDL_RenderTexture(renderer_, t, nullptr, &dst);
            }
        if (!art[i].empty()) {
            const bool lower = !note_.empty() || (i == 0 && (view.update_available || view.update_ready));
            const auto logo = [&](const std::shared_ptr<const ArtPixels>& p, double alpha) {
                SDL_Texture* t = alpha > 0 ? art_texture(p) : nullptr;
                if (!t) return;
                const SDL_FRect dst = frect(art_logo(p->w, p->h, centre, side_w, on, art[i].logo_top, lower));
                const Uint8 light = Uint8(a255(.8 + .2 * on));
                SDL_SetTextureColorMod(t, light, light, light);
                SDL_SetTextureAlphaMod(t, Uint8(a255(alpha)));
                SDL_RenderTexture(renderer_, t, nullptr, &dst);
            };
            if (fine_in[i] < 1) logo(art[i].plain_logo, art_in[i] * (1 - fine_in[i]));
            logo(art[i].fine_logo, art_in[i] * fine_in[i]);
        }
        const auto [status, colour] = picker_status(g);
        const float pw = text_width(status, kBody) + 34;
        round_rect({centre - pw / 2, 570, pw, 28}, 14, kInkS, a255(.55 + .45 * on));
        round_rect({centre - pw / 2 + 12, 580, 8, 8}, 4, colour, 255);
        text(centre - pw / 2 + 26, bl(589, kBody), status, kBody, colour);
    }
    const auto& g = view.games[size_t(sel)];
    // The chosen game's line and actions, in its own panel at their own y.
    const std::string line = !g.installed ? "Bring your own dump, or drop a .nds ROM here."
                             : !g.resume_time.empty() ? "Resume point " + g.resume_time : "";
    if (!line.empty()) {
        const SpanD safe = picker_safe(sel, raw, 604, 628, W);
        const std::string shown = fit(line, kNote, float(safe.w()));
        text(float(safe.mid()) - text_width(shown, kNote) / 2, 608, shown, kNote, kSoft);
    }
    const auto acts = home_actions(g.installed, !g.resume_time.empty());
    const PickerActions at = picker_actions(sel, raw, acts.resume, W);
    pc_button(frect(at.play), play_label(g.installed, g.old_build), kGameLight[sel], true, ui_hot(stops, kUiPlay));
    if (acts.resume)
        pc_button(frect(at.resume), "Resume", kGameLight[sel], false, ui_hot(stops, kUiContinue));
    pc_button(frect(at.details), "Details", kGameLight[sel], false, ui_hot(stops, kUiDetails));
    // One opaque top rail, as a PC window has one: the name at the left, the
    // destinations as a single right-aligned group. Nothing floats over a
    // scene and the seam cannot reach a label.
    round_rect({0, 0, W, float(kPickerRailH)}, 0, kRailBg, 255);
    SDL_SetRenderDrawColor(renderer_, R(kBorder), G(kBorder), B(kBorder), 255);
    SDL_RenderLine(renderer_, 0, float(kPickerRailH) - 1, W, float(kPickerRailH) - 1);
    int miw = 0, mih = 0;
    float bx = 20;
    if (SDL_Texture* tex = ensure_png_texture(view.mark_png, view.mark_png_size, &miw, &mih); tex && mih > 0) {
        const SDL_FRect dst{20, 12, 40.0f * miw / mih, 40};
        SDL_RenderTexture(renderer_, tex, nullptr, &dst);
        bx = 20 + dst.w + 12;
    }
    text(bx, 14, "Phantom Tracks", kButton, kText);
    if (!view.version.empty()) text(bx, 40, fit(view.version, kSmall, 180), kSmall, kDim);
    const int music = view.music_hint ? view.music_hint() : 0;
    const PickerRail rail = picker_rail(W, music != 0);
    auto nav = [&](const RectD& rd, const std::string& label, int ui) {
        const SDL_FRect r = frect(rd);
        if (ui_hot(stops, ui)) round_rect(r, 8, kCardHover, 255);
        const std::string shown = fit(label, kButton, r.w - 16);
        text(r.x + (r.w - text_width(shown, kButton)) / 2, bl(r.y + r.h / 2 + 7, kButton), shown, kButton,
             ui_hot(stops, ui) ? kText : kMuted);
    };
    nav(rail.options, "Launcher options", kUiOptions);
    nav(rail.settings, "Settings", kUiSettings);
    nav(rail.about, "About", kUiAbout);
    if (music)
        nav(rail.music, music == 2 ? "Unmute music" : music == 3 ? "Making music..." : "Mute music", kUiMusic);
    nav(rail.quit, "Quit", kUiQuit);
    if (view.update_available || view.update_ready) {
        pc_button(sbs_update(), update_label(view), kGold, false, ui_hot(stops, kUiUpdate), !view.update_downloading);
        if (view.update_downloading)
            round_rect({24, 120, 256 * std::clamp(view.update_progress, 0.0f, 1.0f), 3}, 2, kGold, 255);
    }
    if (!note_.empty()) {
        const float w = std::min(980.0f, text_width(note_, kBody) + 36);
        const float y = (view.update_available || view.update_ready) ? 130.0f : 78.0f;
        round_rect({W / 2 - w / 2, y, w, 34}, 8, kCardBg, 250);
        round_border({W / 2 - w / 2, y, w, 34}, 8, kGameLight[sel], 255);
        text(W / 2 - w / 2 + 18, bl(y + 22, kBody), fit(note_, kBody, w - 36), kBody, kWhite);
    }
}

// The opening's picture of now behind its side, cut along the seam. False: none, the paintings stay.
bool Window::opening_video(const View& view, int game, double raw, double light) {
    const OpeningShown shown = view.opening ? view.opening(game) : OpeningShown{};
    SDL_Texture* tex = shown.frame ? video_texture(shown, game) : nullptr;
    if (!tex) { video_since_[game] = 0; return false; }
    const VideoFrame& f = *shown.frame;
    const uint64_t now = SDL_GetTicks();
    if (!video_since_[game]) video_since_[game] = std::max<uint64_t>(now, 1);
    const double in = view.splash_fade ? 1 : std::min(1.0, double(now - video_since_[game]) / 450.0);
    art_fading_ = art_fading_ || in < 1;
    const double W = sbs_width(view), ox = picker_offset(W);
    const double top = picker_seam_x(raw, 0) + ox, foot = picker_seam_x(raw, kDesignH) + ox;
    const double widest = kPickerChosen + ox + kDesignH / 2 * kPickerSlant;
    const RectD d = art_rect(f.w, f.h, game == 0 ? 0 : std::min(top, foot), game == 0 ? std::max(top, foot) : W, 0, kDesignH,
                             widest, .5, .5, 1);
    const SDL_FPoint at[4] = {{game == 0 ? 0.0f : float(top), 0}, {game == 0 ? float(top) : float(W), 0},
                              {game == 0 ? float(foot) : float(W), float(kDesignH)}, {game == 0 ? 0.0f : float(foot), float(kDesignH)}};
    const SDL_FColor c{float(light), float(light), float(light), float(smooth(in))};
    SDL_Vertex vx[4];
    for (int i = 0; i < 4; i++) vx[i] = {at[i], c, {float((at[i].x - d.x) / d.w), float((at[i].y - d.y) / d.h)}};
    const int idx[6] = {0, 1, 2, 0, 2, 3};
    if (!SDL_RenderGeometry(renderer_, tex, vx, 4, idx, 6)) { videos_[game].failed = true; return false; }
    return in >= 1;
}
SDL_Texture* Window::video_texture(const OpeningShown& shown, int game) {
    VideoTex& v = videos_[game];
    if (v.failed) return nullptr;
    if (!shown.frame) return v.tex;  // (its player is closed: the last picture, while the scene fades)
    const VideoFrame& f = *shown.frame;
    if (!v.tex || v.w != f.w || v.h != f.h) {
        if (v.tex) SDL_DestroyTexture(v.tex);
        const SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_NV12);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, SDL_COLORSPACE_JPEG);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STREAMING);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, f.w);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, f.h);
        v.tex = SDL_CreateTextureWithProperties(renderer_, p);
        SDL_DestroyProperties(p);
        v.w = f.w, v.h = f.h, v.serial = 0;
        if (!v.tex) { v.failed = true; return nullptr; }
        SDL_SetTextureBlendMode(v.tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(v.tex, SDL_SCALEMODE_LINEAR);
    }
    if (v.serial != shown.serial) {
        if (!SDL_UpdateNVTexture(v.tex, nullptr, f.nv12.data(), f.w, f.nv12.data() + size_t(f.w) * size_t(f.h), f.w)) {
            v.failed = true;
            return nullptr;
        }
        v.serial = shown.serial;
    }
    return v.tex;
}
#include "pc_launcher_strip.inc"
// A trial: the home page with the games' openings (Launcher options > Play the openings). Nothing is drawn by us but
// flat buttons: the pictures, the videos and the logos are the player's ROM's.
void Window::draw_openings(const View& view, const std::vector<Stop>& stops) {
    constexpr uint32_t kCream = 0xF5ECD7, kBar = 0x2A2018, kBarHot = 0x45372A;
    const int sel = std::clamp(view.selected_game, 0, 1);
    const double raw = picker_travel(view);
    const float W = float(sbs_width(view)), ox = float(picker_offset(W));
    round_rect({0, 0, W, 720}, 0, kInkS, 255);
    const auto side = [&](int i, SDL_Texture* t, double iw, double ih, double fx, double fy, double zoom, double light, double alpha) {
        if (!t || alpha <= 0) return;
        const double top = picker_seam_x(raw, 0) + ox, foot = picker_seam_x(raw, kDesignH) + ox;
        const SDL_FRect dst = frect(art_rect(iw, ih, i == 0 ? 0 : std::min(top, foot), i == 0 ? std::max(top, foot) : W, 0, kDesignH,
                                             kPickerChosen + ox + kDesignH / 2 * kPickerSlant, fx, fy, zoom));
        const Uint8 l = Uint8(a255(light));
        SDL_SetTextureColorMod(t, l, l, l);
        SDL_SetTextureAlphaMod(t, Uint8(a255(alpha)));
        for (int band = 0; band < 144; band++) {  // (as draw_side_by_side)
            const int y = band * 5, seam = int(float(picker_seam_x(raw, y + 2.5)) + ox + .5f);
            const SDL_Rect clip = i == 0 ? SDL_Rect{0, y, seam, 5} : SDL_Rect{seam, y, int(W) - seam, 5};
            SDL_SetRenderClipRect(renderer_, &clip);
            SDL_RenderTexture(renderer_, t, nullptr, &dst);
        }
        SDL_SetRenderClipRect(renderer_, nullptr);
        SDL_SetTextureColorMod(t, 255, 255, 255);
        SDL_SetTextureAlphaMod(t, 255);
    };
    for (int i = 0; i < 2; i++) {
        const double on = picker_on(raw, i), light = picker_light(on, false, true);
        const GameEntry& g = view.games[size_t(i)];
        const bool own = !g.background.empty();
        const ArtNow now = art_now(view, i, true);
        int iw = 0, ih = 0;
        SDL_Texture* mine = own ? ensure_file_texture(g.background, &iw, &ih, true) : nullptr;
        if (mine && iw > 0 && ih > 0) side(i, mine, iw, ih, .5, .5, 1, light, 1);
        else if (!(video_since_[i] && SDL_GetTicks() - video_since_[i] > 600) || !view.opening || !view.opening(i).frame) {  // (under a whole video: not drawn)
            const auto art = [&](const std::shared_ptr<const ArtPixels>& p, double a, float fx, float fy, float zoom) {
                if (p) side(i, art_texture(p), p->w, p->h, fx, fy, zoom, light, a);
            };
            if (now.in < 1) art(plain(i), 1, launcher_plain::kFocusX, launcher_plain::kFocusY, 1);
            if (now.fine < 1) art(now.art.plain, now.in, now.art.focus_x, now.art.focus_y, now.art.zoom);
            art(now.art.fine, now.in * now.fine, now.art.focus_x, now.art.focus_y, now.art.zoom);
        }
        if (!mine) opening_video(view, i, raw, light);
        const SDL_FRect box = i == 0 ? SDL_FRect{40, 30, 236, 124} : SDL_FRect{W - 276, 30, 236, 124};
        title_art(now, i, box, true);
        if (view.opening && view.opening(i).making) {
            const std::string s = "Making the opening from your game...";
            const float tw = text_width(s, kBody) + 24, x = i == 0 ? 40 : W - 40 - tw;
            round_rect({x, 166, tw, 28}, 0, kBar, 235);
            text(x + 12, bl(185, kBody), s, kBody, kCream);
        }
    }
    thick_line(renderer_, float(picker_seam_x(raw, -8)) + ox, -8, float(picker_seam_x(raw, 728)) + ox, 728, 7, kCream, 255);
    const GameEntry& g = view.games[size_t(sel)];
    const bool resume = home_actions(g.installed, !g.resume_time.empty()).resume;
    const int music = view.music_hint ? view.music_hint() : 0;
    const OpeningPage at = opening_page(sel, raw, resume, music != 0, W);
    const auto flat = [&](const RectD& rd, const std::string& label, int ui, bool primary, int size) {
        const SDL_FRect r = frect(rd);
        const bool hot = ui_hot(stops, ui);
        round_rect(r, 0, primary ? (hot ? 0xFFFFFF : kCream) : hot ? kBarHot : kBar, 255);
        const std::string s = fit(label, size, r.w - 8);
        text(r.x + (r.w - text_width(s, size)) / 2, bl(r.y + r.h / 2 + kSizes[size] * .36f, size), s, size, primary ? kBar : kCream);
    };
    const std::string line = !g.installed ? "Bring your own dump, or drop a .nds ROM here." : resume ? g.resume_time : "";
    if (!line.empty()) {
        const float tw = std::min(text_width(line, kButton) + 24, float(g.installed ? at.line.w : 420));
        round_rect({float(at.line.x), float(at.line.y), tw, float(at.line.h)}, 0, kBar, 255);
        text(float(at.line.x) + 12, bl(float(at.line.y) + 24, kButton), fit(line, kButton, tw - 24), kButton, kCream);
    }
    if (resume) flat(at.resume, "Continue", kUiContinue, true, kHeading);
    flat(at.play, play_label(g.installed, g.old_build), kUiPlay, !resume, g.old_build || !g.installed ? kF20 : kHeading);
    flat(at.details, "Details", kUiDetails, false, kHeading);
    flat(at.options, "Launcher options", kUiOptions, false, kButton);
    flat(at.settings, "Settings", kUiSettings, false, kButton);
    if (music) flat(at.music, music == 2 ? "Unmute" : music == 3 ? "Making music" : "Mute", kUiMusic, false, kButton);
    flat(at.quit, "Quit", kUiQuit, false, kButton);
    if (view.update_available || view.update_ready)
        pc_button({40, 208, 264, 38}, update_label(view), kGold, false, ui_hot(stops, kUiUpdate), !view.update_downloading);
    if (!note_.empty()) {
        const float w = std::min(980.0f, text_width(note_, kBody) + 36);
        round_rect({W / 2 - w / 2, 250, w, 34}, 0, kBar, 250);
        text(W / 2 - w / 2 + 18, bl(272, kBody), fit(note_, kBody, w - 36), kBody, kCream);
    }
}
void Window::draw_picker(const View& view, const std::vector<Stop>& stops) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    const auto& g = view.games[size_t(sel)];
    const auto& other = view.games[size_t(1 - sel)];
    glow(578, 300, 420, kGameLight[sel], 26);
    text(248, 24, "Library", kF32, kText);
    if (view.update_available || view.update_ready) {
        pc_button(update_rect(), update_label(view), kGold, false, ui_hot(stops, kUiUpdate), !view.update_downloading);
        if (view.update_downloading)
            round_rect({936, 60, 312 * std::clamp(view.update_progress, 0.0f, 1.0f), 3}, 2, kGold, 255);
    }
    scene_card(view, sel, home_scene(), true);
    // The game panel: title art, honest status, and the actions.
    const SDL_FRect panel{932, 92, 320, float(kHomeSceneH)};
    round_rect(panel, 12, kCardBg, 255);
    round_border(panel, 12, kBorder, 255);
    title_fit(view, sel, {954, 100, 276, 86}, true);
    const auto [status, colour] = picker_status(g);
    const float pw = text_width(status, kBody) + 34;
    round_rect({1092 - pw / 2, 192, pw, 28}, 14, kInkS, 255);
    round_rect({1092 - pw / 2 + 12, 202, 8, 8}, 4, colour, 255);
    text(1092 - pw / 2 + 26, bl(211, kBody), status, kBody, colour);
    const std::string line = !g.installed ? "Bring your own dump of the game."
                             : g.old_build ? "The game build is updated first."
                             : !g.can_play ? "Play builds it from your ROM first."
                             : !g.resume_time.empty() ? "Resume point " + g.resume_time
                             : g.has_save ? "Save found. No resume point yet." : "No save yet.";
    text(1092 - text_width(fit(line, kNote, 276), kNote) / 2, 234, fit(line, kNote, 276), kNote, kMuted);
    pc_button(home_play(), play_label(g.installed, g.old_build), kGameLight[sel], true, ui_hot(stops, kUiPlay));
    if (g.installed) {
        pc_button(home_continue(), g.resume_time.empty() ? "No resume point" : "Resume where you quit", kGameLight[sel],
                  false, ui_hot(stops, kUiContinue), !g.resume_time.empty());
        pc_button(home_details(), "Details", kGameLight[sel], false, ui_hot(stops, kUiDetails));
        pc_button(home_rom(), "Change ROM", kGameLight[sel], false, ui_hot(stops, kUiChangeRom));
    } else pc_button(home_details_no_rom(), "Details", kGameLight[sel], false, ui_hot(stops, kUiDetails));
    SDL_SetRenderDrawColor(renderer_, R(kBorder), G(kBorder), B(kBorder), 255);
    SDL_RenderLine(renderer_, 954, 482, 1230, 482);
    const float under_rom = text_lines(954, 492, g.installed ? g.rom_line : "No ROM installed", kNote, kMuted, 276, 16);
    if (!g.rom_note.empty()) text_lines(954, under_rom + 5, g.rom_note, kSmall, kWarn, 276, 15);
    if (!g.installed) text(954, 540, "Or drop a .nds ROM anywhere here.", kSmall, kDim);
    // The other game, one click away, its scene whole too.
    const SDL_FRect card{248, 591, 660, 101};
    round_rect(card, 12, kCardBg, 255);
    round_border(card, 12, kBorder, 255);
    scene_card(view, 1 - sel, {260, 599, 118, 85}, false);
    text(398, 606, "ALSO IN YOUR LIBRARY", kSmall, kDim);
    text(398, 626, fit(other.title, kF22, 330), kF22, kText);
    text(398, 656, picker_status(other).first, kNote, picker_status(other).second);
    pc_button(home_switch(), "Switch game", kGameLight[1 - sel], false, ui_hot(stops, kUiSelect, 1 - sel));
    const SDL_FRect keys{932, 591, 320, 101};
    round_rect(keys, 12, kCardBg, 255);
    round_border(keys, 12, kBorder, 255);
    text(954, 606, "KEYBOARD AND PAD", kSmall, kDim);
    text(954, 626, "Arrows switch   Enter play   R resume", kNote, kMuted);
    text(954, 646, "D details   O launcher   S settings", kNote, kMuted);
#ifdef NTR_SUITE_BUILD
    if (view.boss_rush) text(954, 666, "B or right stick press: Boss Rush", kNote, kMuted);
#endif
    draw_pc_rail(view, stops);
}

void Window::draw_game_page(const View& view, const std::vector<Stop>& stops) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    const auto& g = view.games[size_t(sel)];
    glow(448, 240, 340, kGameLight[sel], 22);
    pc_button(back_rect(), "<  Back", kGameLight[sel], false, ui_hot(stops, kUiBack) || game_row_ == 3);
    text(368, 26, "Game details", kHeading, kText);
    if (view.update_available || view.update_ready)
        pc_button(update_rect(), update_label(view), kGold, false, ui_hot(stops, kUiUpdate), !view.update_downloading);
    scene_card(view, sel, {248, 84, 400, 288}, true);
    const std::string rows[3] = {play_label(g.installed, g.old_build),
                                 g.resume_time.empty() ? "No resume point" : "Resume where you quit",
                                 install_label(g)};
    for (int i = 0; i < 3; i++)
        pc_button(game_row_rect(i), rows[i], kGameLight[sel], i == 0,
                  ui_hot(stops, kUiRow, i) || game_row_ == i, i != 1 || (g.installed && !g.resume_time.empty()));
    // Launcher options is not a per-game action: it lives once, in the rail.
    if (g.installed) pc_button({248, 554, 400, 44}, "Change ROM", kGameLight[sel], false, ui_hot(stops, kUiChangeRom));
    text(248, 642, "Saves and settings are kept when a game is rebuilt.", kNote, kDim);
    title_fit(view, sel, {676, 74, 400, 78}, false);
    text(676, 156, fit(picker_status(g).first + (g.resume_time.empty() ? "" : "  ·  Resume point " + g.resume_time), kBody, 576), kBody, kMuted);
    pc_button({1082, 144, 170, 36}, "Remap controls", kGameLight[sel], false, ui_hot(stops, kUiRemap));
    const SDL_FRect card{676, 188, 576, 308};
    round_rect(card, 12, kCardBg, 255);
    round_border(card, 12, kBorder, 255);
    text(700, 202, "CONTROLS", kSmall, kDim);
    const auto& b = view.buttons;
    auto keys = [&](std::initializer_list<int> ds) {
        std::string s;
        for (int d : ds) { if (!s.empty()) s += " / "; s += key_label(b.key[size_t(d)]); }
        return s;
    };
    const std::pair<std::string, std::string> controls[8] = {
        {"Move", "Left stick, " + keys({kDsUp, kDsDown, kDsLeft, kDsRight})},
        {"A / B", keys({kDsA, kDsB}) + "  (face buttons on a pad)"},
        {"X / Y", keys({kDsX, kDsY})},
        {"L / R", keys({kDsL, kDsR}) + "  (shoulders on a pad)"},
        {"Start / Select", keys({kDsStart, kDsSelect})},
        {"Touch screen", "Mouse; a controller gets a pointer where needed"},
        {sel == 0 ? "Blow, swap screen" : "Blow, Zelda, swap",
         key_label(b.blow_key) + (sel == 0 ? std::string(" key / ") + ntr::pad_short(b.blow_pad) + "; " + ntr::pad_short(b.swap_pad) + " swaps screens"
                                           : " / " + key_label(b.zelda_key) + " keys; " + ntr::pad_short(b.blow_pad) + " blows, " +
                                                 ntr::pad_short(b.swap_pad) + " swaps")},
        {"The port's menu", "F1 or Esc; Select + Start on a pad"},
    };
    for (int i = 0; i < 8; i++) {
        const float y = 236 + 32.0f * i;
        text(700, y, fit(controls[i].first, kBody, 168), kBody, kGameLight[sel]);
        text(880, y, fit(controls[i].second, kBody, 348), kBody, kWhite);
    }
    const SDL_FRect files{676, 512, 576, 180};
    round_rect(files, 12, kCardBg, 255);
    round_border(files, 12, kBorder, 255);
    text(700, 526, "FILES", kSmall, kDim);
    text(700, 552, "ROM", kBody, kMuted);
    if (g.installed) {
        text(776, 552, fit(g.rom_path, kNote, 452), kNote, kGoodS);
        if (!g.rom_note.empty()) text_lines(776, 572, g.rom_note, kSmall, kBadS, 452, 14);
        else if (!g.rom_line.empty()) text(776, 576, fit(g.rom_line, kNote, 452), kNote, kMuted);
    } else {
        text(776, 552, "Not found. Put your own dump at", kBody, kBadS);
        text(776, 576, fit(g.rom_path, kNote, 452), kNote, kWhite);
    }
    text(700, 604, "Saves", kBody, kMuted);
    text(776, 604, fit(g.saves_path, kNote, 452), kNote, kWhite);
    pc_button({700, 634, 352, 40}, "Open data folder", kGameLight[sel], false, ui_hot(stops, kUiFolder));

    draw_pc_rail(view, stops);
}

void Window::draw_boss_rush_page(const View& view, const std::vector<Stop>& stops) {
    draw_pc_rail(view, stops);
#ifdef NTR_SUITE_BUILD
    auto* br = view.boss_rush;
    if (!br) return;
    const auto& slot = br->selected_slot();
    const uint32_t accent = br->selected_game_index() == 0 ? 0x22B8CF : 0x40C057;
    pc_button(back_rect(), "Back", accent, false, ui_hot(stops, kUiBack));
    text(264, 72, "BOSS RUSH MODE", kHeading, kText);
    const float alpha_x = 264 + text_width("BOSS RUSH MODE", kHeading) + 12;
    text(alpha_x + alpha_badge(alpha_x, 88) + 14, 82, "Played on a copy of your save. Your own save is not touched.", kSmall, kMuted);

    // Game selector pills
    pc_button(br_game_btn(0), "Phantom Hourglass", 0x22B8CF, br->selected_game_index() == 0,
              ui_hot(stops, kUiBrGame, 0), true);
    pc_button(br_game_btn(1), "Spirit Tracks (Coming soon)", 0x40C057, br->selected_game_index() == 1,
              ui_hot(stops, kUiBrGame, 1), true);

    // Last Attempt banner
    round_rect({264, 174, 696, 52}, 10, kCardBg, 245);
    round_border({264, 174, 696, 52}, 10, slot.last_attempt.died_on_boss_name.empty() ? accent : 0xE06C75, 220);
    text(282, 184, "LAST ATTEMPT", kSmall, kDim);
    text(282, 202, fit(br->last_attempt_text(), kBody, 660), kBody, kText);

    // Personal Best banner
    round_rect({264, 238, 696, 52}, 10, kCardBg, 245);
    round_border({264, 238, 696, 52}, 10, 0xE8B968, 220);
    text(282, 248, "BEST TIME", kSmall, kDim);
    text(282, 266, fit(br->personal_best_text(), kBody, 660), kBody, 0xE8B968);

    // Config selectors from BossRushMenuState
    const auto rows = br->menu().rows();
    auto find_val = [&](const char* key) -> std::string {
        for (const auto& r : rows) {
            if (r.key == key) return r.value_text;
        }
        return "-";
    };
    auto draw_sel = [&](float y, const char* label, const std::string& val, int ui) {
        round_rect({264, y, 696, 40}, 8, kCardBg, 220);
        text(280, y + 11, label, kBody, kMuted);
        if (keys_ && focus_ >= 0 && size_t(focus_) < stops.size() && stops[size_t(focus_)].ui == ui)
            round_border({264, y, 696, 40}, 8, accent, 255);  // (the row Left and Right change)
        pc_button(br_left_btn(y), "<", accent, false, ui_hot(stops, ui, -1));
        text(520, y + 11, fit(val, kBody, 240), kBody, kText);
        pc_button(br_right_btn(y), "Next >", accent, false, ui_hot(stops, ui, 1));
    };
    draw_sel(314, "Mode", find_val("boss_rush.mode"), kUiBrMode);
    draw_sel(370, "Difficulty", find_val("boss_rush.preset"), kUiBrPreset);
    draw_sel(426, "Boss Order", find_val("boss_rush.order"), kUiBrOrder);
    draw_sel(482, "Practice Boss", find_val("boss_rush.practice_boss"), kUiBrBoss);

    // Recent attempts panel (last 5 attempts)
    round_rect({976, 174, 276, 348}, 10, kCardBg, 245);
    round_border({976, 174, 276, 348}, 10, kBorder, 220);
    text(992, 188, "RECENT ATTEMPTS", kSmall, kDim);
    const auto recent = br->recent_attempts_lines(5);
    if (recent.empty()) {
        text(992, 220, "No attempts yet.", kSmall, kMuted);
    } else {
        float ry = 220;
        for (const auto& line : recent) {
            text(992, ry, fit(line, kSmall, 244), kSmall, kText);
            ry += 32;
        }
    }

    const char* launch_txt = slot.coming_later ? "Coming soon"
                                               : (slot.playable ? "Launch Boss Rush" : "Install & Build Game First");
    pc_button(br_launch_btn(), launch_txt,
              0xE8B968, slot.playable && !slot.coming_later, ui_hot(stops, kUiBrLaunch, 0),
              slot.playable && !slot.coming_later);
#else
    (void)stops;
#endif
}

void Window::draw_launcher_options(const View& view, const std::vector<Stop>& stops) {
    const int sel = std::clamp(view.selected_game, 0, 1);
    const auto& g = view.games[size_t(sel)];
    pc_button(back_rect(), "<  Back", kGameLight[sel], false, ui_hot(stops, kUiBack));
    text(368, 26, "Launcher options", kHeading, kText);
    for (int i = 0; i < 2; i++) {  // per-game tabs, as a PC settings page has them
        const SDL_FRect r = opt_tab(i);
        round_rect(r, 9, i == sel ? kCardHover : kCardBg, 255);
        round_border(r, 9, i == sel ? kGameLight[i] : kBorder, 255);
        if (i == sel) round_rect({r.x + 12, r.y + r.h - 3, r.w - 24, 3}, 2, kGameLight[i], 255);
        const std::string label = fit(view.games[size_t(i)].title, kBody, r.w - 24);
        text(r.x + (r.w - text_width(label, kBody)) / 2, bl(r.y + 25, kBody), label, kBody,
             i == sel ? kText : kMuted);
    }
    const SDL_FRect card{248, 122, 1004, 524};
    round_rect(card, 12, kCardBg, 255);
    round_border(card, 12, kBorder, 255);
    const auto rows = launcher_rows(view);
    const auto geom = opt_geom(int(rows.size()));
    const std::string sections[3] = {"BOTH GAMES", "THIS GAME", "UPDATES"};
    for (size_t i = 0; i < geom.section_y.size() && i < 3; i++)
        text(276, geom.section_y[i] + 4, i == 1 ? fit("THIS GAME: " + g.title, kSmall, 500) : sections[i], kSmall, kGameLight[sel]);
    opt_row_ = std::clamp(opt_row_, 0, std::max(0, int(rows.size()) - 1));
    for (size_t i = 0; i < rows.size(); i++) {
        const auto& o = view.options[size_t(rows[i])];
        const float y = geom.row_y[i];
        const bool on = int(i) == opt_row_;
        if (on) round_rect({264, y, 972, 32}, 8, kCardHover, 255);
        if (on) round_rect({264, y + 6, 3, 20}, 2, kGameLight[sel], 255);
        text(284, bl(y + 22, kF20), o.label, kF20, on ? kText : kSoft);
        if (!o.badge.empty()) word_badge(o.badge, 284 + text_width(o.label, kF20) + 10, y + 16);
        const std::string value = o.choices.empty() ? "" : o.choices[size_t(std::clamp(o.chosen, 0, int(o.choices.size()) - 1))];
        const std::string shown = fit(value, kF20, 270);
        round_rect({880, y + 2, 340, 28}, 7, kInkS, 255);
        text(1050 - text_width(shown, kF20) / 2, bl(y + 22, kF20), shown, kF20, kWhite);
        const bool volume = o.key == "volume";
        const bool action = o.kind == Option::Kind::Action;
        if (!action && (!volume || o.chosen > 0)) text(896, bl(y + 23, kF22), "<", kF22, kMuted);
        if (!action && (!volume || o.chosen < int(o.choices.size()) - 1)) text(1192, bl(y + 23, kF22), ">", kF22, kMuted);
    }
    if (!rows.empty())
        text(248, 662, fit(view.options[size_t(rows[size_t(opt_row_)])].sublabel, kNote, 1004), kNote, kMuted);
    draw_pc_rail(view, stops);
}

std::vector<Window::Stop> Window::layout_suite(const View& view) const {
    std::vector<Stop> stops;
    auto add = [&](SDL_FRect at, int ui, int arg = 0) { Stop s; s.at = at; s.ui = ui; s.ui_arg = arg; stops.push_back(s); };
    const int sel = std::clamp(view.selected_game, 0, 1);
    const auto& g = view.games[size_t(sel)];
    // The page first, then the rail: nothing overlaps, and the page's own
    // controls would win a hit test if it ever did.
    if (strip_up(view)) { layout_strip(view, stops); return stops; }
    const bool sbs = page_ == 0 && side_by_side_home(view);
    if (page_ != 5 && (view.update_available || view.update_ready))
        add(sbs && view.openings ? SDL_FRect{40, 208, 264, 38} : sbs ? sbs_update() : update_rect(), kUiUpdate);  // options has Game settings there; update rows are on that page
    if (sbs) {
        const double W = sbs_width(view), raw = picker_travel(view);
        const auto acts = home_actions(g.installed, !g.resume_time.empty());
        const bool music = view.music_hint && view.music_hint();
        if (view.openings) {
            const OpeningPage at = opening_page(sel, raw, acts.resume, music, W);
            add(frect(at.play), kUiPlay);
            if (acts.resume) add(frect(at.resume), kUiContinue);
            add(frect(at.details), kUiDetails);
            add(frect(at.options), kUiOptions);
            add(frect(at.settings), kUiSettings);
            if (music) add(frect(at.music), kUiMusic);
            add(frect(at.quit), kUiQuit);
        } else {
            const PickerActions at = picker_actions(sel, raw, acts.resume, W);
            add(frect(at.play), kUiPlay);
            if (acts.resume) add(frect(at.resume), kUiContinue);
            add(frect(at.details), kUiDetails);
            const PickerRail rail = picker_rail(W, music);
            add(frect(rail.options), kUiOptions);
            add(frect(rail.settings), kUiSettings);
            add(frect(rail.about), kUiAbout);
            if (music) add(frect(rail.music), kUiMusic);
            add(frect(rail.quit), kUiQuit);
        }
        // The other game's side under the rail, in bands along the actual
        // seam (the controls above win a hit test). Selecting is all a
        // click there can do.
        const float ox = float(picker_offset(W));
        const float from = view.openings ? 0 : float(kPickerRailH);
        for (int band = 0; from + band * 30.0f < 720; band++) {
            const float y = from + band * 30.0f;
            const float h = std::min(30.0f, 720 - y);
            const float seam = float(picker_seam_x(raw, y + h / 2)) + ox;
            add(sel == 0 ? SDL_FRect{seam, y, float(W) - seam, h} : SDL_FRect{0, y, seam, h},
                kUiSelect, 1 - sel);
        }
        return stops;  // full-bleed: no second, inconsistent sidebar
    }
    if (page_ == 0) {
        add(home_play(), kUiPlay);
        if (g.installed && !g.resume_time.empty()) add(home_continue(), kUiContinue);
        add(g.installed ? home_details() : home_details_no_rom(), kUiDetails);
        if (g.installed) add(home_rom(), kUiChangeRom);
        add(home_switch(), kUiSelect, 1 - sel);
        add({248, 591, 500, 101}, kUiSelect, 1 - sel);  // the other game's card itself
    } else if (page_ == 4) {
        add(back_rect(), kUiBack);
        for (int i = 0; i < 3; i++) add(game_row_rect(i), kUiRow, i);
        if (g.installed) add(SDL_FRect{248, 554, 400, 44}, kUiChangeRom);
        add({700, 634, 352, 40}, kUiFolder);
        add({1082, 144, 170, 36}, kUiRemap);
    } else if (page_ == 6) {
        add(back_rect(), kUiBack);
        add(br_game_btn(0), kUiBrGame, 0);
        add(br_game_btn(1), kUiBrGame, 1);
        add(br_left_btn(314), kUiBrMode, -1);
        add(br_right_btn(314), kUiBrMode, 1);
        add(br_left_btn(370), kUiBrPreset, -1);
        add(br_right_btn(370), kUiBrPreset, 1);
        add(br_left_btn(426), kUiBrOrder, -1);
        add(br_right_btn(426), kUiBrOrder, 1);
        add(br_left_btn(482), kUiBrBoss, -1);
        add(br_right_btn(482), kUiBrBoss, 1);
        add(br_launch_btn(), kUiBrLaunch, 0);
    } else {
        add(back_rect(), kUiBack);
        for (int i = 0; i < 2; i++) add(opt_tab(i), kUiTab, i);
        const auto rows = launcher_rows(view);
        const auto geom = opt_geom(int(rows.size()));
        for (size_t i = 0; i < rows.size(); i++) {
            add({880, geom.row_y[i], 48, 32}, kUiOptLess, int(i));
            add({1172, geom.row_y[i], 48, 32}, kUiOptMore, int(i));
            add({928, geom.row_y[i], 244, 32}, kUiOptMore, int(i));  // value/action itself
            add({264, geom.row_y[i], 616, 32}, kUiOptRow, int(i));
        }
    }
    rail_stops(view, stops);
    return stops;
}

void Window::rail_stops(const View& view, std::vector<Stop>& stops) const {
    auto add = [&](SDL_FRect at, int ui, int arg = 0) { Stop s; s.at = at; s.ui = ui; s.ui_arg = arg; stops.push_back(s); };
    add(rail_home(), kUiHome);
    for (int i = 0; i < 2; i++) add(rail_game(i), kUiSelect, i);
    add(rail_nav(0), kUiOptions);
    add(rail_nav(1), kUiSettings);
    add(rail_nav(2), kUiAbout);
    if (view.music_hint && view.music_hint()) add(rail_nav(3), kUiMusic);
#ifdef NTR_SUITE_BUILD
    if (view.boss_rush) add(rail_boss_rush(), kUiBossRush);
#endif
    add(rail_report(), kUiReport);
    add(rail_github(), kUiGitHub);
    add(rail_quit(), kUiQuit);
}

// One input vocabulary for keyboard, gamepad and stick on the suite pages.
Action Window::suite_key(View& view, int code) {
    note_.clear();
    if (strip_up(view)) return strip_key(view, code);
    const int sel = std::clamp(view.selected_game, 0, 1);
    const auto& g = view.games[size_t(sel)];
    auto select = [&](int game) {
        if (game == sel) return Action::None;
        view.selected_game = game; return Action::SelectGame;
    };
    if (code == kInMusic && page_ != 5) return Action::ToggleMusic;
    if (page_ == 0) {
        if (code == kInLeft || code == kInUp) return select(0);
        if (code == kInRight || code == kInDown) return select(1);
        if (code == kInFlip) return select(1 - sel);
        if (code == kInConfirm && openings_home(view) && home_actions(g.installed, !g.resume_time.empty()).resume)
            return Action::Continue;  // (its light button; Play is beside it)
        if (code == kInConfirm) return g.installed ? Action::Play : Action::Install;
        if (code == kInDetails) { nav_game(); game_row_ = 0; }
        if (code == kInOptions) { nav_options(); }
        if (code == kInSettings) { nav_side(1); }
#ifdef NTR_SUITE_BUILD
        if (code == kInBossRush && view.boss_rush) { 
            page_ = 6;
            scroll_y_ = 0;
            focus_ = 0;
            const auto on_page = layout(view);
            for (size_t i = 0; i < on_page.size(); i++)
                if (on_page[i].ui == kUiBrLaunch) focus_ = int(i);
        }
#endif
        if (code == kInQuit) return Action::Quit;
        if (code == kInContinue && g.installed && !g.resume_time.empty()) return Action::Continue;
        if (code == kInChangeRom && g.installed) return Action::ChangeRom;
        if (code == kInUpdate && (view.update_available || view.update_ready) && !view.update_downloading)
            return view.update_ready ? Action::ApplyUpdate : Action::DownloadUpdate;
    } else if (page_ == 4) {
        if (code == kInUp || code == kInDown) {
            game_row_ = (game_row_ + (code == kInDown ? 1 : 3)) % 4;
        } else if (code == kInConfirm) {
            if (game_row_ == 0) return g.installed ? Action::Play : Action::Install;
            if (game_row_ == 1) {
                if (!g.installed || g.resume_time.empty()) { note_ = "Nothing to continue from"; return Action::None; }
                return Action::Continue;
            }
            if (game_row_ == 2) { if (g.installed) return Action::Rebuild; nav_side(1); return Action::None; }
            nav_back();
        } else if (code == kInCancel) { nav_back(); }
        else if (code == kInFlip) return select(1 - sel);
        else if (code == kInOptions) { nav_options(); }
        else if (code == kInSettings) { nav_side(1); }
        else if (code == kInChangeRom) return Action::ChangeRom;
        else if (code == kInQuit) return Action::Quit;
    } else if (page_ == 5) {
        const auto rows = launcher_rows(view);
        if (rows.empty()) { nav_back(); return Action::None; }
        if (code == kInUp || code == kInDown) {
            opt_row_ = (opt_row_ + (code == kInDown ? 1 : int(rows.size()) - 1)) % int(rows.size());
        } else if (code == kInLeft || code == kInRight || code == kInConfirm) {
            const int idx = rows[size_t(std::clamp(opt_row_, 0, int(rows.size()) - 1))];
            auto& o = view.options[size_t(idx)];
            const int delta = code == kInLeft ? -1 : 1;
            if (o.key == "volume" && ((delta < 0 && o.chosen <= 0) || (delta > 0 && o.chosen >= int(o.choices.size()) - 1)))
                return Action::None;  // clamped, never wraps
            Stop s; s.option = idx; s.option_delta = delta; s.action = Action::Changed;
            std::vector<Stop> one{s};
            return activate(view, one, 0);
        } else if (code == kInFlip) return select(1 - sel);
        else if (code == kInCancel || code == kInOptions) { nav_back(); }
        else if (code == kInSettings) { nav_side(1); }
        else if (code == kInQuit) return Action::Quit;
    } else if (page_ == 6) {  // (Boss Rush: its Back button and the sidebar; its keys are in move())
        if (code == kInCancel) { nav_back(); }
        else if (code == kInOptions) { nav_options(); }
        else if (code == kInSettings) { nav_side(1); }
    }
    return Action::None;
}

// Round 2, A turns and B arrives, drawn over the real first screen already
// composed underneath (draw() calls this last). Underneath is the live PC
// home; the midnight parts from the centre to reveal it, and the home
// itself never slides, zooms or pushes. No press-any-button text.
void Window::draw_splash(const View& view) {
    if (!splash_active_) return;
    const double t = splash_.shown_t();
    const double whole = splash_.alpha();
    const auto s = splash_state(t, splash_.fade_only);
    auto A = [&](double a) { return a255(a * whole); };
    const float cx = w_ / 2;  // 640 in the design, centred on a wider slanted canvas
    // Midnight halves (stars and teal glow travel with them as they part).
    const float off = float(cx * s.part_p);
    for (int half = 0; half < 2; half++) {
        const float x = half == 0 ? -off : cx + off;
        if (s.midnight_alpha <= 0) break;
        round_rect({x, 0, cx, 720}, 0, kMidnight, A(s.midnight_alpha));
        const SDL_Rect clip{int(x), 0, int(cx + .5f), 720};
        SDL_SetRenderClipRect(renderer_, &clip);
        glow(cx + (half == 0 ? -off : off), 300, 380, 0x146E7D, int(90 * s.midnight_alpha * whole));
        for (int i = 0; i < 90; i++) {
            const float sx = float((i * 613 + 97) % 1280) + (cx - 640) + (half == 0 ? -off : off);
            const float sy = float((i * 389 + 53) % 520);
            const float r = 1.0f + (i % 3 == 0 ? 1.0f : 0.0f);
            const int v = int((70 + (i * 37) % 150) * s.stars_alpha * s.midnight_alpha * whole);
            if (v > 0) round_rect({sx - r, sy - r, r * 2, r * 2}, r, 0xDCE8F5, std::min(255, v));
        }
        SDL_SetRenderClipRect(renderer_, nullptr);
        if (off > 0 && off < cx)  // lit edges of the parting midnight
            thick_line(renderer_, half == 0 ? cx - off : cx + off, 0, half == 0 ? cx - off : cx + off, 720, 3,
                       0xF0BE5C, A(.8));
    }
    if (s.seam_p > 0 && s.part_p < .05) {  // gold seam drawing out from the mark
        const float e = float(360 * s.seam_p);
        thick_line(renderer_, cx, 360 - e, cx, 360 + e, 4, 0xF0BE5C, A(1));
        thick_line(renderer_, cx, 360 - e, cx, 360 + e, 1, 0xFFE8BE, A(1));
    }
    // Rails and sleepers under the mark.
    if (s.rails_p > 0 && s.rails_alpha > 0) {
        const double p = smooth(s.rails_p);
        const float y = 478, ex = float(235 * p), ey = float(y + 54 * p);
        for (int side = -1; side <= 1; side += 2)
            thick_line(renderer_, cx + side * 54.0f, y, cx + side * (54 + ex * .62f), ey, 5, 0x96B2C4,
                       A(s.rails_alpha));
        for (int i = 0; i < 5; i++) {
            const double u = (i + 1) / 5.0;
            if (u > p + .08) continue;
            const float yy = float(y + 54 * u * u), half = float(66 + 235 * .66 * u * u);
            thick_line(renderer_, cx - half, yy, cx + half, yy, float(4 + 3 * u), 0x708A9E, A(s.rails_alpha));
        }
    }
    // The mark: one real 180 degree rotation of the shape-drawn sprite, the
    // sand settling upright as it lands (caps and glass are symmetric).
    if (s.bloom > 0) glow(cx, 300, 260, 0xF0BE5C, int(130 * s.bloom * whole));
    int iw = 0, ih = 0;
    if (SDL_Texture* tex = ensure_png_texture(view.mark_png, view.mark_png_size, &iw, &ih)) {
        const float w = float(330 * s.mark_scale), h = float(393 * s.mark_scale);
        const SDL_FRect dst{cx - w / 2, float(s.mark_cy) - h / 2, w, h};
        SDL_SetTextureAlphaMod(tex, Uint8(A(s.mark_alpha)));
        SDL_RenderTextureRotated(renderer_, tex, nullptr, &dst, s.angle_deg, nullptr, SDL_FLIP_NONE);
        if (s.settle > 0) {
            SDL_SetTextureAlphaMod(tex, Uint8(A(s.mark_alpha * s.settle)));
            SDL_RenderTextureRotated(renderer_, tex, nullptr, &dst, s.angle_deg - 180, nullptr, SDL_FLIP_NONE);
        }
        SDL_SetTextureAlphaMod(tex, 255);
    }
    // Title, tracked, with the teal and gold rule.
    if (s.title_alpha > 0) {
        const std::string title = "PHANTOM TRACKS";
        const float tracking = 8;
        float total = tracking * (title.size() - 1);
        for (char c : title) total += text_width(std::string(1, c), kF48);
        const float y = 578 + float(s.title_rise);
        float x = cx - total / 2;
        for (char c : title) {
            const std::string one(1, c);
            text(x + 2, y + 3, one, kF48, 0x000000, A(s.title_alpha * .75));
            text(x, y, one, kF48, 0xF1F5F9, A(s.title_alpha));
            x += text_width(one, kF48) + tracking;
        }
        const float ry = y + 76;
        thick_line(renderer_, cx - 150, ry, cx - 18, ry, 3, 0x40B8B7, A(s.title_alpha));
        thick_line(renderer_, cx + 18, ry, cx + 150, ry, 3, 0xF0BE5C, A(s.title_alpha));
        const SDL_FColor fc = fcolor(0xF0BE5C, A(s.title_alpha));
        const SDL_Vertex v[] = {{{cx, ry - 8}, fc, {0, 0}}, {{cx + 8, ry}, fc, {0, 0}},
                                {{cx, ry + 8}, fc, {0, 0}}, {{cx - 8, ry}, fc, {0, 0}}};
        const int idx[] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer_, nullptr, v, 4, idx, 6);
    }
}

bool Window::capture(View& view, int page, const std::string& path, double splash_t, bool fade_only, int category, int window_w, int controls_mode,
                     int edit_option, int window_h) {
    if (!renderer_) return false;
    suite_canvas_ = suite(view);
    SDL_SetWindowSize(window_, window_w, window_h);
    fit_window();
    page_ = page;
    picker_from_ = picker_to_ = std::clamp(view.selected_game, 0, 1);  // a settled seam in a still
    if (category >= 0) { category_ = category; scroll_y_ = 0; }
    if (controls_mode >= 0) controls_mode_ = controls_mode;  // the mapping page: On foot, Train or Boat
    hover_ = -1;
    splash_active_ = splash_t >= 0;
    if (splash_active_) {
        splash_ = launcher_ux::SplashClock{};
        splash_.fade_only = fade_only;
        splash_.t = splash_t;
        splash_.released = true;
    }
    if (edit_option >= 0 && size_t(edit_option) < view.options.size())
        edit_option_ = edit_option, edit_.set(view.options[size_t(edit_option)].value);
    auto stops = layout(view);
    art_still_ = true;
    draw(view, stops, false);
    art_still_ = false;
    edit_option_ = -1;
    SDL_Surface* shot = SDL_RenderReadPixels(renderer_, nullptr);
    splash_active_ = false;
    if (!shot) return false;
    const bool ok = SDL_SavePNG(shot, path.c_str());
    SDL_DestroySurface(shot);
    return ok;
}

void Window::draw_background(const View& view) {
    SDL_SetRenderDrawColor(renderer_, R(kBg), G(kBg), B(kBg), 255);
    SDL_RenderClear(renderer_);
    const uint32_t acc = active_accent(view);
    gradient({kSidebarW, 0, w_ - kSidebarW, h_}, acc, 16, kBg, 0);
    if (page_ == 0) {
        glow(kSidebarW + (w_ - kSidebarW) * 0.5f, h_ * 0.42f, 300.0f, acc, 36);
    }
}

void Window::draw_sidebar(const View& view, const std::vector<Stop>& stops, uint32_t accent) {
    const SDL_FRect rail{0, 0, kSidebarW, h_};
    round_rect(rail, 0, kRailBg, 255);
    SDL_SetRenderDrawColor(renderer_, R(kBorder), G(kBorder), B(kBorder), 255);
    SDL_RenderLine(renderer_, kSidebarW - 1, 0, kSidebarW - 1, h_);

    // Brand header (the suite mark, as on the PC home, when there is one)
    float bx = 18.0f;
    int miw = 0, mih = 0;
    if (SDL_Texture* mark = ensure_png_texture(view.mark_png, view.mark_png_size, &miw, &mih); mark && mih > 0) {
        const SDL_FRect dst{18.0f, 16.0f, 44.0f * miw / mih, 44.0f};
        SDL_RenderTexture(renderer_, mark, nullptr, &dst);
        bx = 66.0f;
    } else if (SDL_Texture* ico = ensure_png_texture(view.suite_icon_png, view.suite_icon_png_size)) {
        const SDL_FRect dst{18.0f, 20.0f, 30.0f, 30.0f};
        SDL_RenderTexture(renderer_, ico, nullptr, &dst);
        bx = 56.0f;
    }
    text(bx, 20.0f, view.app_name.empty() ? "Phantom Tracks" : view.app_name, kButton, kText);
    if (!view.version.empty()) text(bx, 44.0f, fit(view.version, kSmall, 140), kSmall, kDim);

    if (!view.games.empty()) {
        text(20.0f, 84.0f, "GAMES", kSmall, kDim);
    }

    for (size_t i = 0; i < stops.size(); i++) {
        const auto& s = stops[i];
        if (s.at.x >= kSidebarW) continue;
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        const bool is_game = s.rail_game >= 0 && size_t(s.rail_game) < view.games.size();
        const bool is_nav = s.rail_page >= 0 && !is_game;
        const bool active = (is_game && page_ == 0 && s.rail_game == view.selected_game) ||
                            (is_nav && page_ == s.rail_page);

        if (s.action == Action::OpenGitHub || s.action == Action::ReportBug) {
            if (hot) round_rect(s.at, 6, kCardHover, 255);
            const char* lbl = s.action == Action::OpenGitHub ? "GitHub" : "Report a bug";
            const float tw = text_width(lbl, kNote);
            text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + 6.0f, lbl, kNote, hot ? kText : kMuted);
            continue;
        }

        if (active) {
            round_rect(s.at, 8, kCardBg, 255);
            const uint32_t bar_c = is_game ? view.games[size_t(s.rail_game)].accent : accent;
            round_rect({s.at.x + 2, s.at.y + 8, 3, s.at.h - 16}, 2, bar_c, 255);
        } else if (hot) {
            round_rect(s.at, 8, kCardHover, 200);
        }

        if (is_game) {
            const auto& g = view.games[size_t(s.rail_game)];
            text(s.at.x + 14.0f, s.at.y + 8.0f, fit(g.title, kBody, s.at.w - 30.0f), kBody,
                 active ? kText : kMuted);
            const bool ready = g.can_play && !g.old_build;
            const uint32_t dot = ready ? kGood : g.installed ? kWarn : kDim;
            round_rect({s.at.x + s.at.w - 14.0f, s.at.y + 19.0f, 7.0f, 7.0f}, 4, dot, 255);
            text(s.at.x + 14.0f, s.at.y + 27.0f, ready ? "Ready" : g.can_play ? "Old build" : g.installed ? "Needs build" : "ROM required",
                 kSmall, ready ? kGood : kDim);
        } else if (s.rail_page == 0) {
            text(s.at.x + 14.0f, s.at.y + 13.0f, fit(view.title, kBody, s.at.w - 24.0f), kBody, active ? kText : kMuted);
        } else if (s.rail_page == 1) {
            text(s.at.x + 14.0f, s.at.y + 11.0f, "Settings", kBody, active ? kText : kMuted);
        } else if (s.rail_page == 2) {
            text(s.at.x + 14.0f, s.at.y + 11.0f, "About", kBody, active ? kText : kMuted);
        } else if (s.action == Action::Quit) {
            text(s.at.x + 14.0f, s.at.y + 11.0f, "Quit", kBody, hot ? kText : kMuted);
        }
    }
}

void Window::draw_hero(const View& view, const std::vector<Stop>& stops, uint32_t accent) {
    const float cx = kSidebarW;
    const float cw = w_ - kSidebarW;

    // The game's own painting (our plain picture without a ROM), its logo or name at the foot, the opt-in faded
    // continue picture over it, opaque plates below for all text and buttons.
    const GameEntry* ge=nullptr;
    if(!view.games.empty()) ge=&view.games[size_t(std::clamp(view.selected_game,0,int(view.games.size())-1))];
    const int which=ge?std::clamp(view.selected_game,0,1):0, kind=ge?(ge->id=="st"):view.art;
    SDL_FRect hero{cx+24,24,cw-48,h_-190};
    const ArtNow now=art_now(view,which);
    painting(now,kind,hero,14);
    const float logo_h=std::min(130.0f,hero.h*.34f);
    title_art(now,kind,{hero.x+20,now.art.logo_top&&now.in>0?hero.y+12:hero.y+hero.h-logo_h-14,hero.w-40,logo_h},true);
    if(view.continue_picture&&ge&&!ge->resume_picture.empty()){
        int pw=0,ph=0;
        if(SDL_Texture* pic=ensure_file_texture(ge->resume_picture,&pw,&ph); pic&&pw>0&&ph>0){
            SDL_FRect src{0,ge->resume_bottom_half?ph/2.0f:0,float(pw),ge->resume_bottom_half?ph/2.0f:float(ph)};
            SDL_SetTextureAlphaMod(pic,150); render_rounded_texture(renderer_,pic,src,float(pw),float(ph),hero,14); SDL_SetTextureAlphaMod(pic,255);
        }
    }
    round_rect({cx+16,h_-168,cw-32,152},14,kCardBg,255);
    round_border({cx+16,h_-168,cw-32,152},14,kBorder,255);
    // Top-right update pill
    for (size_t i = 0; i < stops.size(); i++) {
        const auto& s = stops[i];
        if (s.action == Action::DownloadUpdate || s.action == Action::ApplyUpdate) {
            const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
            round_rect(s.at, 17, kCardBg, 240);
            round_border(s.at, 17, accent, hot ? 255 : 160);
            if (view.update_downloading) {
                round_rect({s.at.x + 2, s.at.y + s.at.h - 4, (s.at.w - 4) * std::clamp(view.update_progress, 0.0f, 1.0f), 3},
                           2, accent, 255);
            }
            const std::string lbl = view.update_ready ? "Restart to Update"
                                  : view.update_downloading ? "Downloading update..."
                                                            : fit(view.update_banner, kNote, s.at.w - 24.0f);
            text(s.at.x + 14.0f, s.at.y + 9.0f, lbl, kNote, accent);
        }
    }

    // Bottom-left status pill + title + subtitle
    const float lx = cx + 32.0f;
    const bool old_build = view.can_play && view.old_build;
    const std::string status_txt = old_build ? "Old build: updated before you play" : view.can_play ? "Ready" : !view.rom_line.empty() ? "Needs build" : "ROM required";
    const uint32_t status_c = old_build ? kWarn : view.can_play ? kGood : !view.rom_line.empty() ? kWarn : kMuted;
    const float pill_w = text_width(status_txt, kSmall) + 28.0f;
    const SDL_FRect pill{lx, h_ - 156.0f, pill_w, 24.0f};
    round_rect(pill, 12, kCardBg, 235);
    round_border(pill, 12, kBorder, 255);
    round_rect({pill.x + 10.0f, pill.y + 8.0f, 8.0f, 8.0f}, 4, status_c, 255);
    text(pill.x + 22.0f, pill.y + 5.0f, status_txt, kSmall, status_c);

    text(lx, h_ - 124.0f, fit(view.title, kHeading, cw - 410.0f), kHeading, kText);
    const std::string desc = !view.subtitle.empty() ? view.subtitle : view.series;
    text(lx, h_ - 90.0f, fit(desc, kNote, cw - 410.0f), kNote, kMuted);
    const std::string foot = !view.resume_time.empty()
                                 ? ("Last played " + view.resume_time)
                                 : (!view.rom_line.empty() ? view.rom_line : "Drop a .nds ROM here or click Choose ROM");
    text(lx, h_ - 68.0f, fit(foot, kSmall, cw - 410.0f), kSmall, kDim);
    if (!view.rom_note.empty()) text_lines(lx, h_ - 50.0f, view.rom_note, kSmall, kWarn, cw - 410.0f, 15.0f);

    // Bottom-right CTAs
    for (size_t i = 0; i < stops.size(); i++) {
        const auto& s = stops[i];
        if (s.at.x < cx || s.at.y < h_ - 100.0f) continue;
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        if (s.primary) {
            round_rect(s.at, 10, accent, hot ? 255 : 230);
            const float tw = text_width(s.text, kButton);
            text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + 11.0f, s.text, kButton, kInk);
        } else {
            round_rect(s.at, 10, hot ? kCardHover : kCardBg, 240);
            round_border(s.at, 10, kBorder, 255);
            const float tw = text_width(s.text, kBody);
            text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + 13.0f, s.text, kBody, kText);
        }
    }
}

void Window::draw_controls_extra(const View& view, const std::vector<Stop>& stops, const SDL_FRect& card,
                                 float y, uint32_t accent) {
    const float lx = card.x + 20.0f;
    const auto pl = ntr::pad_layout(view.buttons);
    const auto kl = ntr::key_layout(view.buttons);
    const char* p_str = pl == ntr::PadLayout::Nintendo ? "Nintendo Pad" : (pl == ntr::PadLayout::Xbox ? "Xbox Pad" : "Custom Pad");
    const char* k_str = kl == ntr::KeyLayout::Default ? "Default Keys" : (kl == ntr::KeyLayout::Wasd ? "WASD Keys" : "Custom Keys");
    text(lx, y + 5.0f, "Controller mapping", kBody, kText);
    text(lx, y + 24.0f, std::string(p_str) + "  ·  " + k_str + (view.vehicle_pages ? "  ·  On foot, train, boat (cannon), salvage arm and items" : "  ·  Visual pad & key mapper"), kSmall, kMuted);
    for (size_t i = 0; i < stops.size(); i++) {
        if (stops[i].action != Action::OpenControllerMap) continue;
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        round_rect(stops[i].at, 6, hot ? kCardHover : kBg, 255);
        round_border(stops[i].at, 6, accent, hot ? 255 : 160);
        const float tw = text_width("Configure...", kNote);
        text(stops[i].at.x + (stops[i].at.w - tw) * 0.5f, stops[i].at.y + 8.0f, "Configure...", kNote, accent);
    }
}

void Window::draw_controller_map(const View& view, const std::vector<Stop>& stops, uint32_t accent) {
    const float px = kSidebarW + 24.0f;
    const float pw = w_ - px - 24.0f;
    text(px, 26.0f, "Controller Mapping", kHeading, kText);

    const bool items = view.vehicle_pages && controls_mode_ == kItemsPage;
    const bool vehicle = view.vehicle_pages && controls_mode_ > 0 && !items;
    // (On foot: one map for every game; a vehicle's page: its own game's)
    std::string scope_name = view.suite_settings ? "On foot, both games" : view.title;
    if (vehicle)
        scope_name = std::string(ntr::vehicle_set_game(ntr::VehicleSet(controls_mode_ - 1))) + "'s " +
                     (controls_mode_ == 1 ? "train" : controls_mode_ == 2 ? "ship" : "salvage arm");
    text(px, 62.0f,
         items ? std::string("Items, on foot  ·  Click one, then press a key or a mouse button (Esc to cancel)")
               : scope_name + "  ·  Click a button or binding, then press any gamepad button or key (Esc to cancel)",
         kNote, kMuted);
    if (items)
        text(px, 80.0f, "The key puts the item in Link's hand, if he has it. Its own key again: none.", kNote, kMuted);
    if (view.vehicle_pages && !vehicle && !items)
        text(px, 80.0f, "The cannon's Fire, the whistle and the rest: the other pages, top right (LB / RB)", kNote, kMuted);

    const ntr::VehicleSet vset = ntr::VehicleSet(vehicle ? controls_mode_ - 1 : 0);
    const ntr::VehicleBinds vbinds = shown_binds(view);
    // The page chips: On foot, Train, Boat, Salvage, Items
    for (size_t i = 0; i < stops.size(); i++) {
        const auto& s = stops[i];
        if (s.control_mode < 0) continue;
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        const bool on = s.control_mode == controls_mode_;
        round_rect(s.at, 14, on ? accent : (hot ? kCardHover : kCardBg), on ? 60 : 255);
        round_border(s.at, 14, on || hot ? accent : kBorder, 255);
        const float tw = text_width(s.text, kSmall);
        text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + 7.0f, s.text, kSmall, on ? accent : (hot ? kText : kMuted));
    }

    // Back button
    for (size_t i = 0; i < stops.size(); i++) {
        if (stops[i].action != Action::CloseControllerMap) continue;
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        round_rect(stops[i].at, 8, hot ? kCardHover : kCardBg, 255);
        round_border(stops[i].at, 8, hot ? accent : kBorder, 255);
        const float tw = text_width("Back", kBody);
        text(stops[i].at.x + (stops[i].at.w - tw) * 0.5f, stops[i].at.y + 8.0f, "Back", kBody, kText);
    }

    const float card_y = 104.0f;
    const float card_h = h_ - card_y - 24.0f;
    const float left_w = std::min(500.0f, (pw - 18.0f) * 0.52f);
    const float right_x = px + left_w + 18.0f;
    const float right_w = pw - left_w - 18.0f;

    // Left card: Interactive controller diagram + presets
    round_rect({px, card_y, left_w, card_h}, 12, kCardBg, 255);
    round_border({px, card_y, left_w, card_h}, 12, kBorder, 255);
    text(px + 18.0f, card_y + 14.0f, "INTERACTIVE GAMEPAD", kSmall, kDim);

    const auto pl = ntr::pad_layout(view.buttons);
    const auto kl = ntr::key_layout(view.buttons);
    const char* badge = pl == ntr::PadLayout::Nintendo ? "Nintendo" : (pl == ntr::PadLayout::Xbox ? "Xbox" : "Custom");
    const float btw = text_width(badge, kSmall);
    text(px + left_w - 18.0f - btw, card_y + 14.0f, badge, kSmall, accent);

    // Determine highlighted DS button (listening, hovered, or focused)
    int active_ds = listening_ds_;
    int active_pad = ntr::kPadNone;  // (a vehicle's page: the action's own controller button)
    if (active_ds < 0) {
        const int idx = (hover_ >= 0 && size_t(hover_) < stops.size()) ? hover_
                      : (keys_ && focus_ >= 0 && size_t(focus_) < stops.size()) ? focus_ : -1;
        if (idx >= 0 && stops[size_t(idx)].control_ds >= 0) active_ds = stops[size_t(idx)].control_ds;
    }
    if (vehicle) {  // (a vehicle's page: the action listening, hovered or focused)
        int act = listening_action_;
        const int idx = (hover_ >= 0 && size_t(hover_) < stops.size()) ? hover_
                      : (keys_ && focus_ >= 0 && size_t(focus_) < stops.size()) ? focus_ : -1;
        if (act < 0 && idx >= 0) act = stops[size_t(idx)].control_action;
        active_ds = -1;
        active_pad = act >= 0 ? vbinds.pad[size_t(act)] : ntr::kPadNone;
    }

    // The controller itself: Kenney's illustration for the layout in use, tinted down from its white so it
    // sits in the card, with a chip on every bindable control naming what is bound there.
    const float diag_x = px + 18.0f;
    const float diag_y = card_y + 46.0f;
    const float diag_w = left_w - 36.0f;
    const float diag_h = std::max(180.0f, card_h - 160.0f);
    const Diagram diag = controller_diagram(diag_x, diag_y, diag_w, diag_h);
    const PadArt& art = pad_art_for(view.buttons);
    if (SDL_Texture* tex = ensure_png_texture(art.png, art.png_size)) {
        SDL_SetTextureColorMod(tex, R(0xC9D4E3), G(0xC9D4E3), B(0xC9D4E3));
        SDL_SetTextureAlphaMod(tex, 255);
        const SDL_FRect dst = diag.canvas();
        SDL_RenderTexture(renderer_, tex, nullptr, &dst);
    } else {  // no picture: a plain shell under the same controls, so the page still works
        const SDL_FRect shell = diag.rect({8, 15, 48, 24});
        round_rect(shell, 8 * diag.unit, kBg, 255);
        round_border(shell, 8 * diag.unit, kBorder, 255);
    }

    auto ds_short = [](int ds) -> const char* {
        static const char* const kShort[ntr::kPadSlots] = {"A", "B", "X", "Y", "L", "R", "St", "Se", "^", "v", "<", ">", "Sw", "Bl", "Mc", "Sv", "Ld", "Lid", "Sh", "Ce"};
        return (ds >= 0 && ds < ntr::kPadSlots) ? kShort[ds] : "";
    };
    // One dark chip with its label centred in it. The highlight is an accent ring grown out of the chip plus
    // the label in the accent, which reads at a glance on the pale pad and on the dark card alike.
    auto chip = [&](const SDL_FRect& r, float rad, const char* lbl, bool hi, bool lit, int size) {
        if (hi) round_rect({r.x - 3, r.y - 3, r.w + 6, r.h + 6}, rad + 3, accent, 255);
        round_rect(r, rad, kBg, 255);
        round_border(r, rad, hi ? accent : (lit ? kDim : kBorder), 255);
        if (!*lbl) return;
        text(r.x + (r.w - text_width(lbl, size)) * 0.5f, r.y + (r.h - kSizes[size]) * 0.5f, lbl, size,
             hi ? accent : (lit ? kText : kDim));
    };
    const int face_size = diag.unit >= 7.5f ? kBody : kSmall;

    // The sticks are cut out of the art already; they only need naming (On foot: what a click on them is, below).
    if (vehicle)
        for (const auto& stick : {std::pair<int, const char*>{ntr::kPadLeftStick, "L3"}, {ntr::kPadRightStick, "R3"}}) {
            const SDL_FRect r = diag.rect(pad_spot(art, stick.first).at);
            text(r.x + (r.w - text_width(stick.second, kSmall)) * 0.5f, r.y + (r.h - kSizes[kSmall]) * 0.5f,
                 stick.second, kSmall, kMuted);
        }

    const struct {
        int pad;
        const char* fallback;
    } kControls[] = {{ntr::kPadLeftStick, "L3"},     {ntr::kPadRightStick, "R3"},
                     {ntr::kPadLeftShoulder, "LB"}, {ntr::kPadRightShoulder, "RB"}, {ntr::kPadBack, "-"},
                     {ntr::kPadStart, "+"},          {ntr::kPadUp, "^"},             {ntr::kPadDown, "v"},
                     {ntr::kPadLeft, "<"},           {ntr::kPadRight, ">"},          {ntr::kPadNorth, "N"},
                     {ntr::kPadSouth, "S"},          {ntr::kPadWest, "W"},           {ntr::kPadEast, "E"}};
    for (const auto& c : kControls) {
        const PadSpot spot = pad_spot(art, c.pad);
        const SDL_FRect r = diag.rect(spot.at);
        const float rad = spot.radius * diag.unit;
        const bool face = c.pad >= ntr::kPadSouth && c.pad <= ntr::kPadNorth;
        if (!vehicle) {
            const int ds = ntr::slot_of_pad(view.buttons, c.pad);
            const bool stick = c.pad == ntr::kPadLeftStick || c.pad == ntr::kPadRightStick;
            chip(r, rad, stick && ds == ntr::kSlotSwap ? "Swap" : stick && ds == ntr::kSlotBlow ? "Blow" : ds >= 0 ? ds_short(ds) : c.fallback, ds >= 0 && ds == active_ds, ds >= 0,
                 face ? face_size : kSmall);
            continue;
        }
        // A vehicle's page: only the buttons its actions are on, marked where they are. An action's name is
        // a word, far wider than a dpad arm, so the word sits clear of the cluster on a short leader line
        // instead of covering the buttons beside it. The rows on the right are the clickable part, as before.
        const int act = ntr::vehicle_action_of_pad(vbinds, vset, c.pad);
        if (act < 0) continue;
        const bool hi = c.pad == active_pad;
        chip(r, rad, "", hi, true, kSmall);
        const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
        round_rect({cx - 3, cy - 3, 6, 6}, 3, accent, 255);
        float dx = 0, dy = 0;  // out of the cluster the button belongs to, in the art's units
        switch (c.pad) {
            case ntr::kPadUp: dy = -5.0f; break;
            case ntr::kPadDown: dy = 5.0f; break;
            case ntr::kPadLeft: dx = -6.5f; break;
            case ntr::kPadRight: dx = 5.2f; break;  // (clear of the right stick's name)
            case ntr::kPadNorth: dy = -4.8f; break;
            case ntr::kPadSouth: dy = 4.8f; break;
            case ntr::kPadWest: dx = -5.5f; break;
            case ntr::kPadEast: dx = 5.5f; break;
            default: break;  // a shoulder, Back or Start: the word goes on the pill itself
        }
        const char* lbl = ntr::vehicle_action(vset, act).short_label;
        const float w = std::max(r.w, text_width(lbl, kSmall) + 14.0f), h = 20.0f;
        SDL_FRect tag{cx + dx * diag.unit - w * 0.5f, cy + dy * diag.unit - h * 0.5f, w, h};
        tag.x = std::clamp(tag.x, px + 8.0f, px + left_w - 8.0f - w);
        if (dx != 0 || dy != 0) {
            SDL_SetRenderDrawColor(renderer_, R(accent), G(accent), B(accent), hi ? 255 : 150);
            SDL_RenderLine(renderer_, cx, cy, tag.x + tag.w * 0.5f, tag.y + tag.h * 0.5f);
        }
        chip(tag, 6, lbl, hi, true, kSmall);
    }

    // Legend & Presets at bottom of left card
    const char* stick_note = items ? "With a controller: hold D-pad Right for the item wheel"
                             : !vehicle ? "Swap screens (hold: minimap)  ·  Swap + Blow together: Shout"
                             : vset == ntr::VehicleSet::Salvage ? "L stick: Left / Right   ·   RT / LT, R stick: Faster / Slower"
                             : vset == ntr::VehicleSet::Train ? "LT / RT: Lever   ·   L stick / Mouse: Aim   ·   R stick / RMB: Look"
                                                              : "LT / RT: Stop / Go   ·   L stick / Mouse: Aim   ·   R stick / RMB: Look";
    text(px + (left_w - text_width(stick_note, kSmall)) * 0.5f, card_y + card_h - 76.0f, stick_note, kSmall, kDim);

    const char* preset_lbls[4] = {"Nintendo Pad", "Xbox Pad", "Default Keys", "WASD Keys"};
    const bool preset_active[4] = {
        pl == ntr::PadLayout::Nintendo,
        pl == ntr::PadLayout::Xbox,
        kl == ntr::KeyLayout::Default,
        kl == ntr::KeyLayout::Wasd,
    };
    for (size_t i = 0; i < stops.size(); i++) {
        const auto& s = stops[i];
        if (s.control_preset < 0) continue;
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        if (s.control_preset == 4) {  // (a vehicle's page: its defaults)
            const char* rl = items ? "Clear the item keys" : "Reset buttons and keys";
            round_rect(s.at, 6, hot ? kCardHover : kBg, 255);
            round_border(s.at, 6, hot ? accent : kBorder, 255);
            text(s.at.x + (s.at.w - text_width(rl, kSmall)) * 0.5f, s.at.y + 8.0f, rl, kSmall, hot ? kText : kMuted);
            continue;
        }
        const bool act = preset_active[s.control_preset];
        round_rect(s.at, 6, act ? accent : (hot ? kCardHover : kBg), act ? 35 : 255);
        round_border(s.at, 6, act ? accent : kBorder, 255);
        const char* lbl = preset_lbls[s.control_preset];
        const float tw = text_width(lbl, kSmall);
        text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + 8.0f, lbl, kSmall, act ? accent : (hot ? kText : kMuted));
    }

    if (items) {  // Right card: both games' items, each with its key
        round_rect({right_x, card_y, right_w, card_h}, 12, kCardBg, 255);
        round_border({right_x, card_y, right_w, card_h}, 12, kBorder, 255);
        const float row_h = item_row_h(card_h);
        text(right_x + 18.0f, card_y + 14.0f, "PHANTOM HOURGLASS", kSmall, kDim);
        text(right_x + 18.0f, item_row_y(ntr::kPhItemKeys, card_y, card_h) - 24.0f, "SPIRIT TRACKS  ·  USA RELEASE", kSmall, kDim);
        for (size_t i = 0; i < stops.size(); i++) {
            const auto& s = stops[i];
            const int a = s.control_action;
            if (a < 0 || a >= kItemRows) continue;
            const bool st = a >= ntr::kPhItemKeys, listening = listening_action_ == a;
            const int slot = st ? a - ntr::kPhItemKeys : a;
            text(right_x + 18.0f, item_row_y(a, card_y, card_h) + (row_h - 15.0f) * 0.5f,
                 st ? ntr::kStItemNames[slot] : ntr::kPhItemNames[slot], kBody, listening ? accent : kText);
            const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
            round_rect(s.at, 6, listening ? accent : (hot ? kCardHover : kBg), listening ? 40 : 255);
            round_border(s.at, 6, listening ? accent : kBorder, 255);
            const std::string lbl = fit(!listening ? key_label(view.item_keys[size_t(st)][size_t(slot)])
                                        : listen_note_.empty() ? std::string("Press a key...") : listen_note_, kNote, s.at.w - 12.0f);
            text(s.at.x + (s.at.w - text_width(lbl, kNote)) * 0.5f, s.at.y + (s.at.h - 14.0f) * 0.5f, lbl, kNote,
                 listening ? accent : kText);
        }
        return;
    }

    if (vehicle) {  // Right card: the vehicle's actions, each a DS button (its controller button and key)
        round_rect({right_x, card_y, right_w, card_h}, 12, kCardBg, 255);
        round_border({right_x, card_y, right_w, card_h}, 12, kBorder, 255);
        text(right_x + 18.0f, card_y + 14.0f,
             vset == ntr::VehicleSet::Train  ? "SPIRIT TRACKS  ·  ON THE TRAIN"
             : vset == ntr::VehicleSet::Boat ? "PHANTOM HOURGLASS  ·  ON THE SHIP"
                                             : "PHANTOM HOURGLASS  ·  THE SALVAGE ARM",
             kSmall, kDim);
        const float row_h = std::clamp((card_h - 52.0f) / 14.0f, 26.0f, 34.0f);
        float ry = card_y + 42.0f;
        for (int a = 0; a < ntr::vehicle_action_count(vset); a++) {
            const bool listening = listening_action_ == a;
            text(right_x + 18.0f, ry + (row_h - 15.0f) * 0.5f, ntr::vehicle_action(vset, a).label, kBody,
                 listening ? accent : kText);
            for (size_t i = 0; i < stops.size(); i++) {
                const auto& s = stops[i];
                if (s.control_action != a) continue;
                const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
                round_rect(s.at, 6, listening ? accent : (hot ? kCardHover : kBg), listening ? 40 : 255);
                round_border(s.at, 6, listening ? accent : kBorder, 255);
                const std::string lbl =
                    listening ? (listen_note_.empty() ? std::string("Press button or key...") : listen_note_)
                              : ntr::vehicle_pad_text(vbinds, vset, a) + "  /  " +
                                    key_label(vbinds.key[size_t(a)]);
                const std::string flbl = fit(lbl, kNote, s.at.w - 12.0f);
                const float tw = text_width(flbl, kNote);
                text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + (s.at.h - 14.0f) * 0.5f, flbl, kNote,
                     listening ? accent : kText);
            }
            ry += row_h;
        }
        ry += 8.0f;
        const bool arm = vset == ntr::VehicleSet::Salvage;
        const char* notes[] = {arm ? "The arm follows the On foot map until you change" : "The vehicle's own buttons and keys, apart from",
                               arm ? "one here; from then on these are its own, while" : "On foot: while it runs they are its",
                               arm ? "it is down. Reset: it follows On foot again." : "actions, and every other button works as on foot."};
        for (const char* n : notes) {
            text(right_x + 18.0f, ry, fit(n, kSmall, right_w - 36.0f), kSmall, kMuted);
            ry += 18.0f;
        }
        return;
    }

    // Right card: the DS's 12 buttons, the port's own (the lid's with its key) and the Phantom Zelda key
    round_rect({right_x, card_y, right_w, card_h}, 12, kCardBg, 255);
    round_border({right_x, card_y, right_w, card_h}, 12, kBorder, 255);
    text(right_x + 18.0f, card_y + 14.0f, "BUTTON & KEY BINDINGS", kSmall, kDim);

    const float row_h = std::clamp((card_h - 52.0f) / float(ntr::kPadSlots + 1), 20.0f, 34.0f);
    float ry = card_y + 42.0f;
    for (int ds = 0; ds < ntr::kPadSlots; ds++) {
        const bool listening = (listening_ds_ == ds);
        text(right_x + 18.0f, ry + (row_h - 15.0f) * 0.5f, ntr::kPadSlotNames[ds], kBody, listening ? accent : kText);
        for (size_t i = 0; i < stops.size(); i++) {
            const auto& s = stops[i];
            if (s.control_ds != ds || s.at.x < right_x) continue;
            const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
            round_rect(s.at, 6, listening ? accent : (hot ? kCardHover : kBg), listening ? 40 : 255);
            round_border(s.at, 6, listening ? accent : kBorder, 255);
            const std::string lbl = listening
                                        ? (listen_note_.empty() ? std::string("Press button or key...") : listen_note_)
                                        : (std::string(ntr::pad_short(ntr::slot_pad(view.buttons, ds))) + "  /  " +
                                           (ds == ntr::kSlotSwap   ? std::string("Tab")
                                            : ds == ntr::kSlotBlow ? key_label(view.buttons.blow_key)
                                            : ds == ntr::kSlotCursor ? (view.buttons.cursor_key ? key_label(view.buttons.cursor_key) : std::string("-"))
                                            : ds == ntr::kSlotCenter ? (view.buttons.center_key ? key_label(view.buttons.center_key) : std::string("-"))
                                            : ds == ntr::kSlotSave ? std::string("F5")
                                            : ds == ntr::kSlotLoad ? std::string("F8")
                                            : ds == ntr::kSlotLid ? key_label(view.buttons.lid_key)
                                            : ds == ntr::kSlotShout ? std::string("N")
                                                                   : key_label(view.buttons.key[size_t(ds)])) +
                                           (ds == ntr::kDsSelect && view.buttons.select_key2 > 0
                                                ? ", " + key_label(view.buttons.select_key2) : std::string()));
            const std::string flbl = fit(lbl, kNote, s.at.w - 12.0f);
            const float tw = text_width(flbl, kNote);
            text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + (s.at.h - 14.0f) * 0.5f, flbl, kNote,
                 listening ? accent : kText);
        }
        ry += row_h;
    }

    const char* extra_names[3] = {"", "", "Phantom Zelda key (ST)"};
    const int extra_vals[3] = {0, 0, view.buttons.zelda_key};
    for (int ex = 2; ex < 3; ex++) {
        const bool listening = (listening_extra_ == ex);
        text(right_x + 18.0f, ry + (row_h - 15.0f) * 0.5f, extra_names[ex], kBody, listening ? accent : kText);
        for (size_t i = 0; i < stops.size(); i++) {
            const auto& s = stops[i];
            if (s.control_extra != ex) continue;
            const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
            round_rect(s.at, 6, listening ? accent : (hot ? kCardHover : kBg), listening ? 40 : 255);
            round_border(s.at, 6, listening ? accent : kBorder, 255);
            // (keyboard only: a controller press here only cancels or says so)
            const std::string lbl = listening ? (listen_note_.empty() ? std::string("Press a key (keyboard)") : listen_note_)
                                              : key_label(extra_vals[ex]);
            const float tw = text_width(lbl, kNote);
            text(s.at.x + (s.at.w - tw) * 0.5f, s.at.y + (s.at.h - 14.0f) * 0.5f, lbl, kNote,
                 listening ? accent : kText);
        }
        ry += row_h;
    }
}

void Window::draw_settings(const View& view, const std::vector<Stop>& stops, uint32_t accent) {
    const float cx = kSidebarW + 24.0f;
    text(cx, 26.0f, "Settings", kHeading, kText);

    std::string scope_name = "All games (shared)";
    if (view.suite_settings && category_ <= int(Category::Game) && view.settings_scope > 0 &&
        size_t(view.settings_scope - 1) < view.games.size()) {
        scope_name = view.games[size_t(view.settings_scope - 1)].title;
    } else if (!view.suite_settings || category_ > int(Category::Game)) {
        scope_name = (category_ == int(Category::Launcher)) ? "Launcher preferences"
                   : (category_ == int(Category::Games) || category_ == int(Category::Advanced))
                       ? view.title
                       : "All games (shared)";
    }
    text(cx, 62.0f, "Applies to " + scope_name + ". Changes are saved automatically.", kNote, kMuted);

    // Left category rail
    const int num_cats = view.suite_settings ? int(Category::Count) : 2;
    for (size_t i = 0; i < stops.size(); i++) {
        const auto& s = stops[i];
        if (s.category < 0 || s.category >= num_cats) continue;
        const bool active = (s.category == category_);
        const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
        if (active) {
            round_rect(s.at, 8, kCardBg, 255);
            round_rect({s.at.x + 2, s.at.y + 8, 3, s.at.h - 16}, 2, accent, 255);
        } else if (hot) {
            round_rect(s.at, 8, kCardHover, 200);
        }
        const char* cname = view.suite_settings ? kCatNames[s.category] : (s.category == 0 ? "Display" : "Game files");
        text(s.at.x + 14.0f, s.at.y + 10.0f, cname, kBody, active ? kText : kMuted);
    }

    // Right rounded settings card
    const float card_x = cx + kCatW + 20.0f;
    const float card_y = 104.0f;
    const float card_w = w_ - card_x - 24.0f;
    const float card_h = h_ - card_y - 24.0f;
    const SDL_FRect card{card_x, card_y, card_w, card_h};
    round_rect(card, 12, kCardBg, 255);
    round_border(card, 12, kBorder, 255);

    const char* hdr_name = view.suite_settings ? kCatNames[category_] : (category_ == 0 ? "Display" : "Game files");
    const char* hdr_desc = view.suite_settings ? kCatDescs[category_] : "Game settings and ROM management.";
    text(card_x + 20.0f, card_y + 14.0f, hdr_name, kButton, kText);
    text(card_x + 20.0f, card_y + 38.0f, fit(hdr_desc, kSmall, card_w - 40.0f), kSmall, kMuted);

    const float body_top = card_y + 62.0f;
    const float body_bot = card_y + card_h - kFooterH;
    SDL_SetRenderDrawColor(renderer_, R(kBorder), G(kBorder), B(kBorder), 255);
    SDL_RenderLine(renderer_, card_x, body_top, card_x + card_w, body_top);
    SDL_RenderLine(renderer_, card_x, body_bot, card_x + card_w, body_bot);

    // Clip scrollable body
    const SDL_Rect clip{int(card_x + 1), int(body_top + 1), int(card_w - 2), int(body_bot - body_top - 2)};
    SDL_SetRenderClipRect(renderer_, &clip);

    float ry = body_top + 8.0f - scroll_y_;
    const float ctrl_x = card_x + card_w - 224.0f;

    auto draw_stepper = [&](const std::string& val, int dots, int active_dot, int opt_idx, int scope_mode) {
        for (size_t i = 0; i < stops.size(); i++) {
            const auto& s = stops[i];
            const bool match = scope_mode ? (s.action == Action::ChangeScope) : (s.option == opt_idx);
            if (!match) continue;
            const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
            if (hot) round_rect(s.at, 6, kCardHover, 255);
            const char* arrow = (s.scope_delta < 0 || s.option_delta < 0) ? "<" : ">";
            const float aw = text_width(arrow, kButton);
            text(s.at.x + (s.at.w - aw) * 0.5f, s.at.y + 6.0f, arrow, kButton, hot ? accent : kMuted);
        }
        const std::string fval = fit(val, kBody, 128.0f);
        const float vw = text_width(fval, kBody);
        text(ctrl_x + 36.0f + (132.0f - vw) * 0.5f, ry + 8.0f, fval, kBody, kText);
        if (dots > 1 && dots <= 8) {
            const float total_w = dots * 8.0f - 3.0f;
            const float dx0 = ctrl_x + 36.0f + (132.0f - total_w) * 0.5f;
            for (int d = 0; d < dots; d++) {
                round_rect({dx0 + d * 8.0f, ry + 32.0f, 5.0f, 5.0f}, 3, d == active_dot ? accent : kDim, 255);
            }
        }
    };

    if (view.suite_settings && category_ <= int(Category::Game)) {
        text(card_x + 20.0f, ry + 11.0f, "Settings for", kBody, kText);
        draw_stepper(scope_name, int(view.games.size()) + 1, view.settings_scope, -1, 1);
        ry += kRowH + 4.0f;
    }

    for (size_t i = 0; i < view.options.size(); i++) {
        const auto& opt = view.options[i];
        if (view.suite_settings && opt.category != category_) continue;
        if (!view.suite_settings && category_ == 1) continue;

        if (!opt.section.empty()) {
            text(card_x + 20.0f, ry + 10.0f, opt.section, kSmall, kDim);
            ry += kSectionH;
        }
        text(card_x + 20.0f, ry + (opt.sublabel.empty() ? 11.0f : 5.0f), opt.label, kBody, kText);
        if (!opt.badge.empty())
            word_badge(opt.badge, card_x + 30.0f + text_width(opt.label, kBody), ry + (opt.sublabel.empty() ? 20.0f : 13.0f));
        if (!opt.sublabel.empty()) {
            text(card_x + 20.0f, ry + 24.0f, fit(opt.sublabel, kSmall, ctrl_x - card_x - 32.0f), kSmall, kMuted);
        }

        if (opt.kind == Option::Kind::Toggle) {
            const bool on = (opt.chosen != 0);
            for (size_t si = 0; si < stops.size(); si++) {
                if (stops[si].option != int(i)) continue;
                const bool hot = int(si) == hover_ || (keys_ && int(si) == focus_);
                round_rect(stops[si].at, 13, on ? accent : kBorder, hot ? 255 : 220);
                const float kx = on ? (stops[si].at.x + stops[si].at.w - 22.0f) : (stops[si].at.x + 4.0f);
                round_rect({kx, stops[si].at.y + 4.0f, 18.0f, 18.0f}, 9, kText, 255);
            }
        } else if (opt.kind == Option::Kind::Action || opt.kind == Option::Kind::Text) {
            for (size_t si = 0; si < stops.size(); si++) {
                if (stops[si].option != int(i)) continue;
                const bool hot = int(si) == hover_ || (keys_ && int(si) == focus_);
                round_rect(stops[si].at, 6, hot ? kCardHover : kBg, 255);
                round_border(stops[si].at, 6, accent, hot ? 255 : 160);
                const std::string lbl = opt.choices.empty() ? "Run" : opt.choices[0];
                const float tw = text_width(lbl, kNote);
                text(stops[si].at.x + (stops[si].at.w - tw) * 0.5f, stops[si].at.y + 8.0f, lbl, kNote, accent);
            }
        } else if (opt.kind == Option::Kind::Slider) {
            for (size_t si = 0; si < stops.size(); si++) {
                if (stops[si].option != int(i)) continue;
                const SDL_FRect& at = stops[si].at;
                const bool hot = int(si) == hover_ || (keys_ && int(si) == focus_) || slide_ == int(i);
                const float x0 = at.x + kSlideInset, len = at.w - 2 * kSlideInset, cy = at.y + at.h * 0.5f;
                const float part = float(std::max(opt.chosen, 0)) / float(std::max<size_t>(opt.choices.size(), 2) - 1);
                if (hot) round_rect(at, 6, kCardHover, 255);
                round_rect({x0, cy - 3.0f, len, 6.0f}, 3, kBorder, 255);
                if (part > 0) round_rect({x0, cy - 3.0f, std::max(6.0f, len * part), 6.0f}, 3, accent, 255);
                round_rect({x0 + len * part - 9.0f, cy - 9.0f, 18.0f, 18.0f}, 9, hot ? accent : kText, 255);
                if (hot) round_rect({x0 + len * part - 6.0f, cy - 6.0f, 12.0f, 12.0f}, 6, kText, 255);
                const std::string val = opt.chosen >= 0 && size_t(opt.chosen) < opt.choices.size() ? opt.choices[size_t(opt.chosen)] : "";
                text(ctrl_x + 204.0f - text_width(val, kBody), ry + 13.0f, val, kBody, kText);
            }
        } else {
            const std::string val = (opt.chosen >= 0 && size_t(opt.chosen) < opt.choices.size())
                                        ? opt.choices[size_t(opt.chosen)]
                                        : "";
            draw_stepper(val, int(opt.choices.size()), opt.chosen, int(i), 0);
        }
        ry += kRowH;
    }

    if (view.has_controls && ((view.suite_settings && category_ == int(Category::Controls)) ||
                              (!view.suite_settings && category_ == 0))) {
        draw_controls_extra(view, stops, card, ry, accent);
        ry += kRowH;
    }

    if ((view.suite_settings && category_ == int(Category::Games)) ||
        (!view.suite_settings && category_ == 1)) {
        auto draw_action_row = [&](const char* lbl, const std::string& sub, Action act, const char* btn_txt) {
            // (two lines of it, a long ROM name with its note or a long folder, stand closer)
            const float sub_w = ctrl_x - card_x - 32.0f, up = text_width(sub, kSmall) > sub_w ? 5.0f : 0.0f;
            text(card_x + 20.0f, ry + (sub.empty() ? 11.0f : 5.0f - up), lbl, kBody, kText);
            text_lines(card_x + 20.0f, ry + 24.0f - up, sub, kSmall, kMuted, sub_w, 13.0f);
            for (size_t si = 0; si < stops.size(); si++) {
                if (stops[si].action != act) continue;
                const bool hot = int(si) == hover_ || (keys_ && int(si) == focus_);
                round_rect(stops[si].at, 6, hot ? kCardHover : kBg, 255);
                round_border(stops[si].at, 6, stops[si].enabled ? kBorder : kDim, 255);
                const float tw = text_width(btn_txt, kNote);
                text(stops[si].at.x + (stops[si].at.w - tw) * 0.5f, stops[si].at.y + 8.0f, btn_txt, kNote,
                     stops[si].enabled ? kText : kDim);
            }
            ry += kRowH;
        };
        const bool has_rom = !view.rom_line.empty();
        const std::string rom_row = !has_rom                 ? std::string("No ROM installed yet")
                                    : view.rom_note.empty() ? view.rom_line
                                                            : view.rom_line + ". " + view.rom_note;
        draw_action_row("Game ROM", rom_row, Action::ChangeRom, has_rom ? "Change ROM..." : "Choose ROM...");
        draw_action_row("Built game", view.game_line, Action::Rebuild, "Rebuild");
        draw_action_row("Data folder", view.data_dir, Action::OpenFolder, "Open folder");
        // (drawn even when the button is off: its line says where the data is)
        if (view.suite_settings) draw_action_row("Portable copy", view.portable_line, Action::MakePortable, view.portable_button.c_str());
        draw_action_row("Uninstall game", "Removes ROM and compiled binary; keeps saves", Action::Uninstall, "Uninstall");
        if (!view.games.empty() &&
            view.games[size_t(std::clamp(view.selected_game, 0, int(view.games.size()) - 1))].can_import_legacy) {
            draw_action_row("Import legacy saves",
                            view.games[size_t(std::clamp(view.selected_game, 0, int(view.games.size()) - 1))].legacy_import_line,
                            Action::ImportLegacy, "Import");
        }
        if (view.can_migrate) {
            draw_action_row("Migrate old save states", view.migrate_line, Action::Migrate, "Migrate");
        }
    }

    if (view.suite_settings && category_ == int(Category::Advanced)) {
        auto draw_adv_btn = [&](const char* lbl, const std::string& sub, Action act, const char* btn_txt) {
            text(card_x + 20.0f, ry + 5.0f, lbl, kBody, kText);
            text(card_x + 20.0f, ry + 24.0f, fit(sub, kSmall, ctrl_x - card_x - 32.0f), kSmall, kMuted);
            for (size_t si = 0; si < stops.size(); si++) {
                if (stops[si].action != act) continue;
                const bool hot = int(si) == hover_ || (keys_ && int(si) == focus_);
                round_rect(stops[si].at, 6, hot ? kCardHover : kBg, 255);
                round_border(stops[si].at, 6, kBorder, 255);
                const float tw = text_width(btn_txt, kNote);
                text(stops[si].at.x + (stops[si].at.w - tw) * 0.5f, stops[si].at.y + 8.0f, btn_txt, kNote, kText);
            }
            ry += kRowH;
        };
        (void)draw_adv_btn;  // folder is in Files, bug report in the rail: once each

        if (view.dev_enabled && !view.test_states.empty()) {
            text(card_x + 20.0f, ry + 6.0f, "TEST STATES (LAUNCH WITH --DEV --LOAD-STATE)", kSmall, kDim);
            ry += 28.0f;
            for (size_t t = 0; t < view.test_states.size(); t++) {
                text(card_x + 20.0f, ry + 8.0f, fit(view.test_states[t], kNote, ctrl_x - card_x - 32.0f), kNote, kText);
                for (size_t si = 0; si < stops.size(); si++) {
                    if (stops[si].action == Action::LaunchTestState && stops[si].test_state == int(t)) {
                        const bool hot = int(si) == hover_ || (keys_ && int(si) == focus_);
                        round_rect(stops[si].at, 6, hot ? kCardHover : kBg, 255);
                        round_border(stops[si].at, 6, accent, hot ? 255 : 160);
                        const float tw = text_width("Launch", kNote);
                        text(stops[si].at.x + (stops[si].at.w - tw) * 0.5f, stops[si].at.y + 7.0f, "Launch", kNote, accent);
                    }
                }
                ry += 38.0f;
            }
        }
    }

    const float content_h = (ry + scroll_y_) - (body_top + 8.0f);
    const float view_h = body_bot - body_top - 12.0f;
    const_cast<Window*>(this)->max_scroll_ = std::max(0.0f, content_h - view_h);

    SDL_SetRenderClipRect(renderer_, nullptr);

    // Scrollbar indicator
    if (max_scroll_ > 1.0f) {
        const float bar_h = std::max(24.0f, view_h * (view_h / content_h));
        const float bar_y = body_top + 6.0f + (view_h - bar_h) * (scroll_y_ / max_scroll_);
        round_rect({card_x + card_w - 10.0f, bar_y, 6.0f, bar_h}, 3, kDim, 220);
    }

    // Pinned footer: Restore defaults
    if (view.suite_settings) {
        if (!view.launcher_update_status.empty() && category_ == int(Category::Launcher)) {
            text(card_x + 20.0f, body_bot + 17.0f, fit(view.launcher_update_status, kSmall, card_w - 210.0f), kSmall, kMuted);
        }
        for (size_t i = 0; i < stops.size(); i++) {
            if (stops[i].action != Action::RestoreDefaults) continue;
            const bool hot = int(i) == hover_ || (keys_ && int(i) == focus_);
            round_rect(stops[i].at, 6, hot ? kCardHover : kBg, 255);
            round_border(stops[i].at, 6, kBorder, 255);
            const char* lbl = "Restore defaults";
            const float tw = text_width(lbl, kNote);
            text(stops[i].at.x + (stops[i].at.w - tw) * 0.5f, stops[i].at.y + 8.0f, lbl, kNote, hot ? kText : kMuted);
        }
    }
}

void Window::draw_about(const View& view, const std::vector<Stop>& stops, uint32_t accent) {
    const float cx = kSidebarW + 28.0f;
    const float cw = w_ - kSidebarW - 56.0f;
    text(cx, 26.0f, "About", kHeading, kText);
    text(cx, 60.0f, "Phantom Tracks unified DS static recompilation suite.", kNote, kMuted);

    const float col_w = (cw - 20.0f) * 0.5f;
    const float card_y = 104.0f;
    const float card_h = h_ - card_y - 28.0f;
    const SDL_FRect left{cx, card_y, col_w, card_h};
    const SDL_FRect right{cx + col_w + 20.0f, card_y, col_w, card_h};

    round_rect(left, 12, kCardBg, 255);
    round_border(left, 12, kBorder, 255);
    round_rect(right, 12, kCardBg, 255);
    round_border(right, 12, kBorder, 255);

    // Left card: Brand & ROM-free notice & Links
    float lx = left.x + 24.0f;
    float ly = left.y + 24.0f;
    if (SDL_Texture* ico = ensure_png_texture(view.suite_icon_png, view.suite_icon_png_size)) {
        const SDL_FRect dst{lx, ly, 48.0f, 48.0f};
        SDL_RenderTexture(renderer_, ico, nullptr, &dst);
        text(lx + 62.0f, ly + 4.0f, "Phantom Tracks", kHeading, kText);
        text(lx + 62.0f, ly + 32.0f, "Build " + view.version, kNote, accent);
    } else {
        text(lx, ly + 4.0f, "Phantom Tracks", kHeading, kText);
        text(lx, ly + 34.0f, "Build " + view.version, kNote, accent);
    }
    ly += 74.0f;
    text(lx, ly, "Native PC and Android port suite for Phantom", kNote, kMuted);
    text(lx, ly + 20.0f, "Hourglass and Spirit Tracks.", kNote, kMuted);
    text(lx, ly + 48.0f, "Includes no original Nintendo game data.", kNote, kText);
    text(lx, ly + 68.0f, "Plays exclusively from your own dumped .nds ROMs.", kNote, kMuted);
    text(lx, ly + 96.0f, "Unofficial fan project, not made by,", kNote, kMuted);
    text(lx, ly + 116.0f, "affiliated with or endorsed by Nintendo.", kNote, kMuted);
    text(lx, ly + 152.0f, "The credits scroll with the mouse wheel,", kSmall, kDim);
    text(lx, ly + 170.0f, "Page Up and Page Down, or the shoulders.", kSmall, kDim);

    // GitHub and Report a bug are not repeated here: the sidebar has them on every page, About included.

    // Right card: the credits, scrolled in place. CREDITS.md in the
    // repository carries the same words with links, and the LICENSE and
    // NOTICE files stay the detailed list of where every part came from.
    // The version and the links stay on the left card, so updating the
    // credits never touches them.
    const float rx = right.x + 24.0f;
    text(rx, right.y + 24.0f, "Credits & Open Source", kButton, kText);
    const float body_top = right.y + 62.0f;
    const float body_bot = right.y + right.h - 18.0f;
    const SDL_Rect clip{int(right.x + 1), int(body_top), int(right.w - 2), int(body_bot - body_top)};
    SDL_SetRenderClipRect(renderer_, &clip);

    float ry = body_top - scroll_y_;
    const float text_w = right.w - 62.0f;  // room for the scrollbar
    auto wrapped = [&](const char* words, int size, uint32_t colour, float line_h) {
        const std::string all = words;
        std::string line;
        size_t at = 0;
        while (at < all.size()) {
            const size_t sp = all.find(' ', at);
            const std::string word = all.substr(at, sp == std::string::npos ? sp : sp - at);
            const std::string next = line.empty() ? word : line + " " + word;
            if (!line.empty() && text_width(next, size) > text_w) {
                text(rx, ry, line, size, colour);
                ry += line_h;
                line = word;
            } else {
                line = next;
            }
            if (sp == std::string::npos) break;
            at = sp + 1;
        }
        if (!line.empty()) {
            text(rx, ry, line, size, colour);
            ry += line_h;
        }
    };
    auto heading = [&](const char* name, bool first = false) {
        if (!first) ry += 14.0f;
        text(rx, ry, name, kBody, accent);
        ry += 26.0f;
    };
    auto entry = [&](const char* name, const char* what) {
        wrapped(name, kBody, kText, 20.0f);
        wrapped(what, kNote, kMuted, 18.0f);
        ry += 8.0f;
    };

    heading("Project and main development", true);
    entry("dguillot-gh",
          "Creator and maintainer, the shared engine, both games, and most of everything else.");
    heading("Contributors");
    entry("Eladerino",
          "Performance work, controller and touch controls, menus, the launcher features, "
          "and the Switch port.");
    entry("chouette-cc",
          "Language selection, European release support, HD dialogue text, and achievements.");
    entry("Krutonium", "Linux and Nix builds, and button-controls ROM support.");
    entry("CyrosX", "macOS support and the unified build workflows.");
    entry("Juevan", "Brazilian Portuguese release support, subtitles, and HD text fixes.");
    entry("alvarosanes",
          "Smooth 3D at a real 120 Hz on Android, picture fixes in both games, "
          "and European release improvements.");
    entry("LinkFarore",
          "The controller's shop selector, pushing and pulling blocks, action prompts, "
          "and Phantom Zelda's targets.");
    entry("jeremie84tr",
          "Smoother 3D motion, cinema bars and depth of field, steadier textures, "
          "and Intel Mac support.");
    entry("Vizpok", "A lot of PC improvement work, still being ported over.");
    heading("Playtesters");
    entry("Crasben and Funky Monky", "Played test builds and told us what was wrong.");
    heading("Built on earlier work");
    entry("JonathanDC64's FFCCEOT-Recomp",
          "The game-agnostic recompiler and DS runtime this engine grew from.");
    entry("Shabbypenguin's Four Swords Recomp",
          "The origin of our recompiled ARM7 (the DS's second processor), and of our own event "
          "scheduler and SPI bus.");
    entry("LinkFarore's PH-PC-Recomp and ST-PC-Recomp",
          "An inspiration for this project, and the origin of a long list of features and methods, "
          "credited part by part in the NOTICE files.");
    entry("zeldaret/ph and zeldaret/st", "The decompilation projects, for names and other facts.");
    entry("melonDS", "For the parts of the DS that are not recompiled.");
    heading("Open source parts");
    wrapped("TinyCC, LLVM clang and lld, SDL, stb, font8x8, hqx, Hyllian's xBR work, waifu2x, the Inter and RocknRoll One fonts, "
            "and Kenney's Input Prompts. Android and Windows compiler builds also use work from Termux "
            "and llvm-mingw, with libxml2, zlib, Zstandard, libffi and GNU libiconv.",
            kNote, kMuted, 18.0f);
    ry += 10.0f;
    wrapped("Phantom Tracks is free software under GPL-3.0. The LICENSE and NOTICE files in the "
            "repository list every part, where it came from, and its licence.",
            kNote, kMuted, 18.0f);
    ry += 10.0f;
    wrapped("Thank you to everyone who tested builds, reported bugs, and told us plainly when "
            "something felt wrong.",
            kNote, kMuted, 18.0f);

    const float content_h = (ry + scroll_y_) - body_top;
    const float view_h = body_bot - body_top;
    max_scroll_ = std::max(0.0f, content_h - view_h);
    SDL_SetRenderClipRect(renderer_, nullptr);
    if (max_scroll_ > 1.0f) {
        const float bar_h = std::max(24.0f, view_h * (view_h / content_h));
        const float bar_y = body_top + (view_h - bar_h) * (scroll_y_ / max_scroll_);
        round_rect({right.x + right.w - 10.0f, bar_y, 6.0f, bar_h}, 3, kDim, 220);
    }
}

void Window::draw(const View& view, const std::vector<Stop>& stops, bool present) {
    if (suite(view)) { w_ = float(sbs_width(view)); h_ = 720; }
    art_fading_ = false;
    const uint32_t accent = active_accent(view);
    if (suite(view) && (page_ == 0 || page_ >= 4)) {
        SDL_SetRenderDrawColor(renderer_, R(kMidnight), G(kMidnight), B(kMidnight), 255);
        SDL_RenderClear(renderer_);
        if (strip_up(view)) draw_strip(view, stops);
        else if (page_ == 0 && openings_home(view)) draw_openings(view, stops);
        else if (page_ == 0 && side_by_side_home(view)) draw_side_by_side(view, stops);
        else if (page_ == 0) draw_picker(view, stops);
        else if (page_ == 4) draw_game_page(view, stops);
        else if (page_ == 6) draw_boss_rush_page(view, stops);
        else draw_launcher_options(view, stops);
    } else {
        draw_background(view);
        if (suite(view)) draw_pc_rail(view, stops);
        else draw_sidebar(view, stops, accent);
        if (page_ == 0) draw_hero(view, stops, accent);
        else if (page_ == 1) draw_settings(view, stops, accent);
        else if (page_ == 2) draw_about(view, stops, accent);
        else draw_controller_map(view, stops, accent);
    }

    if (!view.toast.empty()) {
        const float tw = std::min(w_ - kSidebarW - 80.0f, text_width(view.toast, kNote) + 32.0f);
        const size_t lines = launcher_ux::wrap_lines(view.toast, tw - 32.0f, 3, [&](const std::string& t) { return text_width(t, kNote); }).size();
        const SDL_FRect tr{kSidebarW + (w_ - kSidebarW - tw) * 0.5f, 18.0f, tw, 16.0f + 16.0f * float(lines)};
        round_rect(tr, 8, kCardBg, 245);
        round_border(tr, 8, accent, 255);
        text_lines(tr.x + 16.0f, tr.y + 8.0f, view.toast, kNote, kText, tw - 32.0f, 16.0f, 3);
    }
    if (edit_option_ >= 0) draw_edit(view);
    draw_splash(view);
    if (script_ && present) script_->drawn(renderer_);
    if (present) SDL_RenderPresent(renderer_);
}

// ---- The one-line text field (Option::Kind::Text): Save and Cancel, or Enter and Esc, or a controller's A and B.
namespace {
constexpr float kEditW = 720, kEditH = 236;
SDL_FRect edit_panel(float w, float h) { return {(w - kEditW) / 2, (h - kEditH) / 2, kEditW, kEditH}; }
SDL_FRect edit_button(float w, float h, int i) {  // 0 Save, 1 Cancel
    const SDL_FRect p = edit_panel(w, h);
    return {p.x + p.w - 24 - 120 - (i == 0 ? 0.0f : 132.0f), p.y + p.h - 52, 120, 34};
}
}  // namespace

void Window::open_edit(const View& view, int option) {
    if (option < 0 || size_t(option) >= view.options.size()) return;
    edit_option_ = option;
    edit_.set(view.options[size_t(option)].value);
    edit_hover_ = -1;
    drag_on_ = false;
    SDL_StartTextInput(window_);  // (the on-screen keyboard too, where the system has one: a Steam Deck)
}

void Window::close_edit() {
    if (edit_option_ < 0) return;
    edit_option_ = -1;
    SDL_StopTextInput(window_);
}

bool Window::edit_event(View& view, const SDL_Event& e, Action& out) {
    const auto finish = [&](bool save) {
        const int option = edit_option_;
        close_edit();
        if (!save || option < 0 || size_t(option) >= view.options.size()) return;
        view.options[size_t(option)].value = ntr::launch_options::clean(edit_.text);
        changed_option = option;
        out = Action::Changed;
    };
    const auto button_at = [&](float wx, float wy) {
        float x = wx, y = wy;
        SDL_RenderCoordinatesFromWindow(renderer_, wx, wy, &x, &y);
        for (int i = 0; i < 2; i++)
            if (inside(edit_button(w_, h_, i), x, y)) return i;
        return -1;
    };
    switch (e.type) {
        case SDL_EVENT_TEXT_INPUT:
            if (e.text.text) edit_.insert(e.text.text);
            return true;
        case SDL_EVENT_KEY_DOWN: {
            const bool command = (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
            switch (e.key.key) {
                case SDLK_RETURN:
                case SDLK_KP_ENTER: finish(true); break;
                case SDLK_ESCAPE: finish(false); break;
                case SDLK_BACKSPACE: edit_.backspace(); break;
                case SDLK_DELETE: edit_.del(); break;
                case SDLK_LEFT: edit_.left(); break;
                case SDLK_RIGHT: edit_.right(); break;
                case SDLK_HOME: edit_.home(); break;
                case SDLK_END: edit_.end(); break;
                case SDLK_V:
                    if (command)
                        if (char* clip = SDL_GetClipboardText()) {
                            edit_.insert(clip);
                            SDL_free(clip);
                        }
                    break;
                default: break;
            }
            return true;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
            if (!pad_echo_.accept(e.gbutton.button, uint32_t(e.gbutton.which), SDL_GetTicks())) return true;
            const int b = map_sdl_pad(static_cast<SDL_GamepadButton>(e.gbutton.button));
            if (b == ntr::kPadSouth || b == ntr::kPadStart) finish(true);
            else if (b == ntr::kPadEast) finish(false);
            else if (b == ntr::kPadLeft) edit_.left();
            else if (b == ntr::kPadRight) edit_.right();
            return true;
        }
        case SDL_EVENT_MOUSE_MOTION: edit_hover_ = button_at(e.motion.x, e.motion.y); return true;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button == SDL_BUTTON_LEFT)
                if (const int hit = button_at(e.button.x, e.button.y); hit >= 0) finish(hit == 0);
            return true;
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL:
        case SDL_EVENT_DROP_FILE:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: return true;
        default: return false;  // (quit, the window's size, a controller plugged in: as ever)
    }
}

void Window::draw_edit(const View& view) {
    if (size_t(edit_option_) >= view.options.size()) return;
    const Option& opt = view.options[size_t(edit_option_)];
    const uint32_t accent = active_accent(view);
    round_rect({0, 0, w_, h_}, 0, kBg, 190);
    const SDL_FRect p = edit_panel(w_, h_);
    round_rect(p, 12, kCardBg, 255);
    round_border(p, 12, kBorder, 255);
    text(p.x + 24, p.y + 18, opt.label + " - " + view.title, kButton, kText);

    const SDL_FRect box{p.x + 24, p.y + 56, p.w - 48, 38};
    round_rect(box, 6, kBg, 255);
    round_border(box, 6, accent, 255);
    const float room = box.w - 24;
    // Longer than the field: from the first character that leaves the caret in view.
    size_t from = 0;
    const auto width = [&](size_t a, size_t b) { return text_width(edit_.text.substr(a, b - a), kBody); };
    while (from < edit_.caret && width(from, edit_.caret) > room) {
        from++;
        while (from < edit_.caret && (static_cast<unsigned char>(edit_.text[from]) & 0xC0) == 0x80) from++;
    }
    const SDL_Rect clip{int(box.x + 10), int(box.y), int(box.w - 20), int(box.h)};
    SDL_SetRenderClipRect(renderer_, &clip);
    text(box.x + 12, box.y + 11, edit_.text.substr(from), kBody, kText);
    round_rect({box.x + 12 + width(from, edit_.caret), box.y + 9, 2, 20}, 0, accent, 255);
    SDL_SetRenderClipRect(renderer_, nullptr);

    float y = box.y + box.h + 12;
    for (size_t at = 0; at < opt.help.size();) {
        const size_t nl = std::min(opt.help.find('\n', at), opt.help.size());
        text(p.x + 24, y, fit(opt.help.substr(at, nl - at), kSmall, p.w - 48), kSmall, kMuted);
        y += 20, at = nl + 1;
    }
    for (int i = 0; i < 2; i++) {
        const SDL_FRect b = edit_button(w_, h_, i);
        const bool hot = edit_hover_ == i;
        const char* label = i == 0 ? "Save" : "Cancel";
        round_rect(b, 6, hot ? kCardHover : kBg, 255);
        round_border(b, 6, i == 0 ? accent : kBorder, 255);
        text(b.x + (b.w - text_width(label, kNote)) / 2, b.y + 9, label, kNote, i == 0 ? accent : kText);
    }
}

void Window::render_build_progress(const View& view, const BuildProgress& bp) {
    if (!renderer_) return;
    const uint32_t acc = bp.accent ? bp.accent : active_accent(view);

    // Background + dark modal scrim + soft accent glow
    draw_background(view);
    round_rect({0, 0, w_, h_}, 0, 0x05080F, 190);
    glow(w_ * 0.5f, h_ * 0.48f, 320.0f, acc, 42);

    const float cw = std::min(560.0f, w_ - 64.0f);
    const float ch = 286.0f;
    const float cx = (w_ - cw) * 0.5f;
    const float cy = (h_ - ch) * 0.5f;

    // Subtle drop shadow + rounded modal card
    round_rect({cx - 2.0f, cy + 8.0f, cw + 4.0f, ch + 4.0f}, 18, 0x000000, 120);
    round_rect({cx, cy, cw, ch}, 16, kCardBg, 255);
    round_border({cx, cy, cw, ch}, 16, kBorder, 255);

    const float pad = 26.0f;
    const float inner_w = cw - pad * 2.0f;
    float y = cy + pad;

    // Header: optional cover thumbnail + title + right-aligned compiler pill
    float title_x = cx + pad;
    int img_w = 0, img_h = 0;
    if (bp.game >= 0) {
        art_still_ = true;  // (this page is not redrawn by the launcher's own loop)
        painting(art_now(view, view.games.size() > 1 ? bp.game : 0), bp.game, {title_x, y, 44, 44}, 8);
        art_still_ = false;
        title_x += 58.0f;
    } else if (SDL_Texture* cov = ensure_png_texture(bp.cover_png, bp.cover_png_size, &img_w, &img_h);
        cov && img_w > 0 && img_h > 0) {
        const float thumb = 44.0f;
        const float sc = std::min(thumb / float(img_w), thumb / float(img_h));
        const float dw = img_w * sc, dh = img_h * sc;
        const SDL_FRect dst{title_x + (thumb - dw) * 0.5f, y + (thumb - dh) * 0.5f, dw, dh};
        round_rect({title_x, y, thumb, thumb}, 10, kRailBg, 255);
        render_rounded_texture(renderer_, cov, {0, 0, float(img_w), float(img_h)}, float(img_w), float(img_h), dst, 8);
        title_x += thumb + 14.0f;
    } else {
        round_rect({title_x, y + 6.0f, 32.0f, 32.0f}, 9, acc, 40);
        round_border({title_x, y + 6.0f, 32.0f, 32.0f}, 9, acc, 160);
        round_rect({title_x + 11.0f, y + 17.0f, 10.0f, 10.0f}, 5, acc, 255);
        title_x += 46.0f;
    }

    float tag_w = 0.0f;
    if (!bp.compiler_tag.empty()) {
        tag_w = text_width(bp.compiler_tag, kSmall) + 22.0f;
        const SDL_FRect tag_r{cx + cw - pad - tag_w, y + 8.0f, tag_w, 26.0f};
        round_rect(tag_r, 13, kRailBg, 255);
        round_border(tag_r, 13, acc, 120);
        text(tag_r.x + 11.0f, tag_r.y + 6.0f, bp.compiler_tag, kSmall, acc);
    }

    const float title_max_w = (cx + cw - pad - (tag_w > 0 ? tag_w + 12.0f : 0.0f)) - title_x;
    text(title_x, y + 8.0f, fit(bp.title, kHeading, title_max_w), kHeading, kText);
    y += 64.0f;

    // 4-stage pill stepper: Unpack -> Recompile -> Compile -> Link
    static constexpr const char* kStages[] = {"Unpack", "Recompile", "Compile", "Link"};
    const float gap = 8.0f;
    const float pill_w = (inner_w - gap * 3.0f) / 4.0f;
    const uint64_t ticks = SDL_GetTicks();
    const float pulse = 0.55f + 0.45f * std::sin(float(ticks) * 0.006f);

    for (int i = 0; i < 4; i++) {
        const SDL_FRect pr{cx + pad + float(i) * (pill_w + gap), y, pill_w, 30.0f};
        const bool is_done = i < bp.stage_index;
        const bool is_active = i == bp.stage_index;
        if (is_active) {
            round_rect(pr, 8, acc, 34);
            round_border(pr, 8, acc, 140);
        } else {
            round_rect(pr, 8, kRailBg, 220);
            round_border(pr, 8, kBorder, 255);
        }
        const uint32_t dot_c = is_done ? kGood : is_active ? acc : kDim;
        const int dot_a = is_active ? int(150 + 105 * pulse) : 255;
        round_rect({pr.x + 10.0f, pr.y + 11.0f, 8.0f, 8.0f}, 4, dot_c, dot_a);
        const uint32_t lbl_c = (is_done || is_active) ? kText : kDim;
        text(pr.x + 23.0f, pr.y + 8.0f, fit(kStages[i], kSmall, pill_w - 30.0f), kSmall, lbl_c);
    }
    y += 50.0f;

    // Stage label + percentage & elapsed timer row
    const int pct = std::clamp(bp.percent, 0, 100);
    if (bp.percent == 0 && bp.elapsed_sec == 0) smooth_build_pct_ = 0.0f;
    const float target = float(pct);
    if (target < smooth_build_pct_ - 5.0f) {
        smooth_build_pct_ = target;
    } else if (std::abs(target - smooth_build_pct_) <= 0.15f) {
        smooth_build_pct_ = target;
    } else {
        smooth_build_pct_ += (target - smooth_build_pct_) * 0.14f;
    }

    char pct_buf[16];
    std::snprintf(pct_buf, sizeof(pct_buf), "%d%%", pct);
    char time_buf[24];
    std::snprintf(time_buf, sizeof(time_buf), "%llu:%02llu",
                  static_cast<unsigned long long>(bp.elapsed_sec / 60),
                  static_cast<unsigned long long>(bp.elapsed_sec % 60));

    const float time_w = text_width(time_buf, kNote);
    const float pct_w = text_width(pct_buf, kButton);
    const float right_x = cx + cw - pad;
    text(right_x - time_w, y + 3.0f, time_buf, kNote, kMuted);
    text(right_x - time_w - 10.0f - pct_w, y - 1.0f, pct_buf, kButton, acc);
    const float lbl_max_w = (right_x - time_w - 10.0f - pct_w - 14.0f) - (cx + pad);
    text(cx + pad, y + 1.0f, fit(bp.stage_label, kBody, lbl_max_w), kBody, kText);
    y += 32.0f;

    // Sleek pill progress bar with animated shimmer & leading-edge glow
    const SDL_FRect track{cx + pad, y, inner_w, 14.0f};
    round_rect(track, 7, kBg, 255);
    round_border(track, 7, kBorder, 255);

    if (smooth_build_pct_ < 1.5f) {
        // Indeterminate startup pill
        const float seg_w = track.w * 0.26f;
        const float t = 0.5f - 0.5f * std::cos(float(ticks) * 0.0042f);
        const float sx = track.x + t * (track.w - seg_w);
        round_rect({sx, track.y + 1.0f, seg_w, track.h - 2.0f}, 6, acc, 235);
    } else {
        const float fill_w = std::min(track.w, std::max(14.0f, track.w * smooth_build_pct_ / 100.0f));
        const SDL_FRect fill{track.x, track.y, fill_w, track.h};
        round_rect(fill, 7, acc, 255);

        // Animated shimmer sweep clipped to filled bar
        const SDL_Rect clip{int(fill.x), int(fill.y), int(std::ceil(fill.w)), int(std::ceil(fill.h))};
        SDL_SetRenderClipRect(renderer_, &clip);
        const float phase = std::fmod(float(ticks) / 1600.0f, 1.0f);
        const float sheen_w = 72.0f;
        const float sheen_x = track.x - sheen_w + phase * (fill_w + sheen_w * 2.0f);
        round_rect({sheen_x, track.y, sheen_w, track.h}, 6, 0xFFFFFF, 55);
        SDL_SetRenderClipRect(renderer_, nullptr);

        // Subtle glow at leading edge
        if (fill_w < track.w - 4.0f) {
            glow(track.x + fill_w, track.y + track.h * 0.5f, 18.0f, acc, 70);
        }
    }

    // Footer note
    if (!bp.footer_note.empty()) {
        text(cx + pad, cy + ch - pad - 14.0f, fit(bp.footer_note, kSmall, inner_w), kSmall, kMuted);
    }

    SDL_RenderPresent(renderer_);
}

// ---- Interaction ------------------------------------------------------------------------------------------------

ntr::VehicleBinds Window::shown_binds(const View& view) const {
    const ntr::VehicleSet set = ntr::VehicleSet(controls_mode_ > 0 && controls_mode_ < kItemsPage ? controls_mode_ - 1 : 0);
    const ntr::VehicleBinds& b = view.vehicle_binds[size_t(set)];
    return set == ntr::VehicleSet::Salvage ? ntr::salvage_binds(b, view.buttons) : b;
}

bool Window::bind_action_pad(View& view, int pad) {
    if (controls_mode_ <= 0) return false;
    if (controls_mode_ == kItemsPage) {  // (the keyboard's alone: B cancels, as on the other key rows)
        if (pad == ntr::kPadEast) listening_action_ = -1, listen_note_.clear();
        else listen_note_ = "Keyboard key only - B cancels";
        return false;
    }
    const ntr::VehicleSet set = ntr::VehicleSet(controls_mode_ - 1);
    ntr::VehicleBinds b = shown_binds(view);
    if (ntr::bind_vehicle_pad(b, set, listening_action_, pad)) {
        view.vehicle_binds[size_t(set)].pad = b.pad;
        return true;
    }
    listen_note_ = ntr::pad_is_trigger(pad) ? "LT and RT stay the lever" : "Home keeps its own use";
    return false;
}

bool Window::bind_action_key(View& view, int scancode) {
    if (controls_mode_ <= 0) return false;
    if (controls_mode_ == kItemsPage) {
        const bool st = listening_action_ >= ntr::kPhItemKeys;
        ntr::ButtonMap m = view.buttons;
        m.item_key = view.item_keys[size_t(st)];
        if (const char* no = ntr::bind_item_key(m, st ? listening_action_ - ntr::kPhItemKeys : listening_action_, scancode)) {
            listen_note_ = no;  // (still waiting)
            return false;
        }
        view.item_keys[size_t(st)] = m.item_key;
        return true;
    }
    const ntr::VehicleSet set = ntr::VehicleSet(controls_mode_ - 1);
    ntr::VehicleBinds b = shown_binds(view);
    if (!ntr::bind_vehicle_key(b, set, listening_action_, scancode)) return false;
    view.vehicle_binds[size_t(set)].key = b.key;
    return true;
}

void Window::turn_map_page(const View& view, int by) {
    controls_mode_ = (controls_mode_ + by + kMapPages) % kMapPages;
    const auto stops = layout(view);
    for (size_t i = 0; i < stops.size(); i++)
        if (stops[i].control_mode == controls_mode_) focus_ = int(i);  // (its chip)
    listening_ds_ = listening_extra_ = listening_action_ = -1;
}

Action Window::activate(View& view, const std::vector<Stop>& stops, int index) {
    if (index < 0 || size_t(index) >= stops.size()) return Action::None;
    const auto& s = stops[size_t(index)];
    if (!s.enabled) return Action::None;
    if (s.ui >= 0) {
        note_.clear();
        switch (s.ui) {
            case kUiSelect:  // the sidebar and the other game's card: select, go home, never launch
                nav_home();
                if (s.ui_arg == std::clamp(view.selected_game, 0, 1)) return Action::None;
                view.selected_game = s.ui_arg; return Action::SelectGame;
            case kUiTab:  // the options tabs: select and stay
                if (s.ui_arg == std::clamp(view.selected_game, 0, 1)) return Action::None;
                view.selected_game = s.ui_arg; return Action::SelectGame;
            case kUiHome: nav_home(); return Action::None;
            case kUiAbout: if (side_page()) return to_side_page(2); nav_side(2); scroll_y_ = 0; return Action::None;
            case kUiContinue: return Action::Continue;
            case kUiInstall: return Action::Install;
            case kUiUpdate: return view.update_downloading ? Action::None
                                   : view.update_ready ? Action::ApplyUpdate : Action::DownloadUpdate;
            case kUiReport: return Action::ReportBug;
            case kUiGitHub: return Action::OpenGitHub;
            case kUiFolder: return Action::OpenFolder;
            case kUiRemap: nav_map(); focus_ = 0; return Action::None;
            case kUiNone: return Action::None;
            case kUiFlatTab: flat_tab_ = s.ui_arg, flat_row_ = 0, flat_first_ = 0; return Action::None;
            case kUiFlatRow: flat_row_ = s.ui_arg; return strip_key(view, kInConfirm);
            case kUiFlatLink: flat_row_ = int(flat_options(view).size()) + s.ui_arg; return strip_key(view, kInConfirm);
            case kUiPlay:
                if (page_ == 0 && (openings_home(view) || strip(view)))
                    return view.games[size_t(std::clamp(view.selected_game, 0, 1))].installed ? Action::Play : Action::Install;
                return suite_key(view, kInConfirm);
            case kUiDetails: return suite_key(view, kInDetails);
            case kUiOptions:
                if (side_page()) { nav_options(); return Action::None; }
                return page_ == 5 ? Action::None : suite_key(view, kInOptions);
            case kUiQuit: return Action::Quit;
            case kUiMusic: return Action::ToggleMusic;
            case kUiBack: return suite_key(view, kInCancel);
            case kUiSettings: if (side_page()) return to_side_page(1); return suite_key(view, kInSettings);
            case kUiChangeRom: return Action::ChangeRom;
            case kUiFlip: return suite_key(view, kInFlip);
            case kUiRow: game_row_ = s.ui_arg; return suite_key(view, kInConfirm);
            case kUiOptRow: if (opt_row_ != s.ui_arg) { opt_row_ = s.ui_arg; } return Action::None;
            case kUiOptLess: opt_row_ = s.ui_arg; return suite_key(view, kInLeft);
            case kUiOptMore: opt_row_ = s.ui_arg; return suite_key(view, kInRight);
            case kUiBossRush:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush) { page_ = 6; scroll_y_ = 0; }
#endif
                return Action::None;
            case kUiBrGame:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush) view.boss_rush->select_game(s.ui_arg);
#endif
                return Action::None;
            case kUiBrMode:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush) view.boss_rush->menu().cycle_mode(s.ui_arg);
#endif
                return Action::None;
            case kUiBrPreset:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush) view.boss_rush->menu().cycle_preset(s.ui_arg);
#endif
                return Action::None;
            case kUiBrOrder:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush) view.boss_rush->menu().cycle_order();
#endif
                return Action::None;
            case kUiBrBoss:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush) view.boss_rush->menu().cycle_practice_boss(s.ui_arg);
#endif
                return Action::None;
            case kUiBrLaunch:
#ifdef NTR_SUITE_BUILD
                if (view.boss_rush && view.boss_rush->selected_slot().playable && !view.boss_rush->selected_slot().coming_later) {
                    return Action::LaunchBossRush;
                }
#endif
                return Action::None;
        }
        return Action::None;
    }
    if (s.rail_game >= 0) {
        view.selected_game = s.rail_game;
        nav_home();
        return Action::SelectGame;
    }
    if (s.rail_page >= 0) {
        page_ = s.rail_page;
        scroll_y_ = 0;
        listening_ds_ = -1;
        listening_extra_ = -1;
        listening_action_ = -1;
        return Action::None;
    }
    if (s.category >= 0) {
        category_ = s.category;
        scroll_y_ = 0;
        listening_ds_ = -1;
        listening_extra_ = -1;
        listening_action_ = -1;
        return Action::None;
    }
    if (s.action == Action::ChangeScope) {
        const int count = int(view.games.size()) + 1;
        view.settings_scope = (view.settings_scope + s.scope_delta + count) % count;
        return Action::ChangeScope;
    }
    if (s.option >= 0 && size_t(s.option) < view.options.size()) {
        auto& opt = view.options[size_t(s.option)];
        if (opt.kind == Option::Kind::Toggle) {
            opt.chosen = opt.chosen ? 0 : 1;
            changed_option = s.option;
            return Action::Changed;
        }
        if (opt.kind == Option::Kind::Text) {
            open_edit(view, s.option);
            return Action::None;
        }
        if (opt.kind == Option::Kind::Action) {
            changed_option = s.option;
            return Action::Changed;
        }
        if (opt.kind == Option::Kind::Slider) return Action::None;  // (Left / Right, or the mouse on its bar)
        const int n = int(opt.choices.size());
        if (n > 0) {
            for (int step = 1; step <= n; step++) {
                const int cand = ((opt.chosen + s.option_delta * step) % n + n) % n;
                if (opt.enabled.empty() || size_t(cand) >= opt.enabled.size() || opt.enabled[size_t(cand)]) {
                    if (cand == opt.chosen) return Action::None;  // never erase a saved choice
                    opt.chosen = cand;
                    changed_option = s.option;
                    return Action::Changed;
                }
            }
        }
        return Action::None;
    }
    if (s.control_mode >= 0) {
        controls_mode_ = s.control_mode;
        listening_ds_ = listening_extra_ = listening_action_ = -1;
        return Action::None;
    }
    if (s.control_preset == 4) {
        if (controls_mode_ == kItemsPage)
            view.item_keys = {};
        else if (controls_mode_ > 0)
            view.vehicle_binds[size_t(controls_mode_ - 1)] = ntr::default_vehicle_binds(ntr::VehicleSet(controls_mode_ - 1));
        listening_action_ = -1;
        return Action::ControlsChanged;
    }
    if (s.control_action >= 0) {
        listening_action_ = s.control_action;
        listen_note_.clear();
        listening_ds_ = listening_extra_ = -1;
        return Action::None;
    }
    if (s.control_preset >= 0) {
        if (s.control_preset == 0) {
            ntr::apply_pad_layout(view.buttons, ntr::PadLayout::Nintendo);
        } else if (s.control_preset == 1) {
            ntr::apply_pad_layout(view.buttons, ntr::PadLayout::Xbox);
        } else if (s.control_preset == 2) {
            ntr::apply_default_keys(view.buttons);
        } else if (s.control_preset == 3) {
            ntr::apply_wasd_keys(view.buttons);
        }
        return Action::ControlsChanged;
    }
    if (s.control_ds >= 0) {
        listening_ds_ = s.control_ds;
        listen_note_.clear();
        listening_extra_ = -1;
        listening_action_ = -1;
        return Action::None;
    }
    if (s.control_extra >= 0) {
        listening_extra_ = s.control_extra;
        listen_note_.clear();
        listening_ds_ = -1;
        return Action::None;
    }
    if (s.action == Action::OpenControllerMap) {
        nav_map();
        listening_ds_ = -1;
        listening_extra_ = -1;
        listening_action_ = -1;
        focus_ = 0;
        return Action::None;
    }
    if (s.action == Action::CloseControllerMap) {
        nav_back();
        listening_ds_ = -1;
        listening_extra_ = -1;
        listening_action_ = -1;
        focus_ = 0;
        return Action::None;
    }
    if (s.action == Action::LaunchTestState) {
        view.selected_test_state = s.test_state;
        return Action::LaunchTestState;
    }
    return s.action;
}

// A held slider follows the mouse at `x`.
void Window::slide_to(View& view, const std::vector<Stop>& stops, float x) {
    for (const Stop& s : stops) {
        if (s.option != slide_ || size_t(slide_) >= view.options.size()) continue;
        auto& opt = view.options[size_t(slide_)];
        const int last = std::max(int(opt.choices.size()) - 1, 0);
        const float part = (x - s.at.x - kSlideInset) / (s.at.w - 2 * kSlideInset);
        opt.chosen = std::clamp(int(std::lround(part * float(last))), 0, last);
        return;
    }
}

Action Window::move(View& view, const std::vector<Stop>& stops, int dy, int dx) {
    if (stops.empty()) return Action::None;
    if (focus_ < 0 || size_t(focus_) >= stops.size()) {
        focus_ = 0;
        return Action::None;
    }
    const auto& cur = stops[size_t(focus_)];
    if (dx != 0 && cur.option >= 0 && size_t(cur.option) < view.options.size()) {
        auto& opt = view.options[size_t(cur.option)];
        if (opt.kind == Option::Kind::Slider) {  // (no way round from one end to the other)
            const int to = std::clamp(opt.chosen + (dx > 0 ? 1 : -1), 0, std::max(int(opt.choices.size()) - 1, 0));
            if (to == opt.chosen) return Action::None;
            opt.chosen = to;
            changed_option = cur.option;
            return Action::Changed;
        }
        // Left/Right on a stepper changes its value directly
        for (size_t i = 0; i < stops.size(); i++) {
            if (stops[i].option == cur.option && stops[i].option_delta == (dx > 0 ? 1 : -1)) {
                return activate(view, stops, int(i));
            }
        }
    }
    // Settings: Up / Down past the rows in view scrolls the card (the rows out of view are no stops), and the row
    // landed on is scrolled fully into view.
    if (page_ == 1 && dy != 0 && body_stop(cur)) {
        const int next = focus_ + dy;
        const bool next_body = next >= 0 && size_t(next) < stops.size() && body_stop(stops[size_t(next)]);
        if (!next_body) {
            const float want = std::clamp(scroll_y_ + float(dy) * 40.0f, 0.0f, max_scroll_);
            if (want != scroll_y_) {
                scroll_settings(view, want, dy);
                show_focus(view);  // (the row that came in may still be cut by the card's edge)
                return Action::None;
            }
        }
    }
    // Boss Rush: Up / Down go from row to row, Left / Right change the row's value (or the game).
    if (page_ == 6) {
        auto pair = [](int ui) { return ui == kUiBrMode || ui == kUiBrPreset || ui == kUiBrOrder || ui == kUiBrBoss; };
        if (dx != 0 && (pair(cur.ui) || cur.ui == kUiBrGame)) {
            const int want = cur.ui == kUiBrGame ? (dx > 0 ? 1 : 0) : (dx > 0 ? 1 : -1);
            for (size_t i = 0; i < stops.size(); i++)
                if (stops[i].ui == cur.ui && stops[i].ui_arg == want) {
                    focus_ = int(i);
                    return activate(view, stops, focus_);
                }
        }
        if (dy != 0) {
            const int n = int(stops.size());
            int to = focus_;
            do to = (to + dy + n) % n;
            while (to != focus_ && stops[size_t(to)].at.y == cur.at.y);
            // (on a row's "Next", so that Enter goes forward)
            for (int i = 0; pair(stops[size_t(to)].ui) && i < n; i++)
                if (stops[size_t(i)].ui == stops[size_t(to)].ui && stops[size_t(i)].ui_arg == 1) { to = i; break; }
            focus_ = to;
            return Action::None;
        }
    }
    const int delta = (dy != 0) ? dy : dx;
    focus_ = (focus_ + delta + int(stops.size())) % int(stops.size());
    if (page_ == 1 && dy != 0) show_focus(view);
    return Action::None;
}

// Settings: the focused row, if it is one of the card's rows, scrolled fully into view (found again in the new layout
// by its place, as its index may change with the scroll).
void Window::show_focus(View& view) {
    const auto now = layout(view);
    if (focus_ < 0 || size_t(focus_) >= now.size() || !body_stop(now[size_t(focus_)])) return;
    const float card_y = 104.0f, card_h = h_ - card_y - 24.0f;
    const float body_top = card_y + 62.0f, body_bot = card_y + card_h - kFooterH;
    const SDL_FRect r = now[size_t(focus_)].at;
    float want = scroll_y_;
    if (r.y + r.h > body_bot - 4.0f) {
        want += (r.y + r.h) - (body_bot - 4.0f);
        if (max_scroll_ - want < 24.0f) want = max_scroll_;  // (near the end: all the way, the card's padding too)
    } else if (r.y < body_top + 4.0f) {
        want -= (body_top + 4.0f) - r.y;
        if (want < 24.0f) want = 0.0f;  // (near the top: all the way)
    }
    want = std::clamp(want, 0.0f, max_scroll_);
    if (want == scroll_y_) return;
    const float x = r.x, y = r.y - (want - scroll_y_);
    scroll_y_ = want;
    const auto again = layout(view);
    for (size_t i = 0; i < again.size(); i++) {
        if (body_stop(again[i]) && std::fabs(again[i].at.x - x) < 1.0f && std::fabs(again[i].at.y - y) < 1.0f) {
            focus_ = int(i);
            break;
        }
    }
}

bool Window::body_stop(const Stop& s) const {
    if (page_ != 1 || s.category >= 0 || s.rail_page >= 0 || s.rail_game >= 0 || s.ui >= 0 ||
        s.action == Action::RestoreDefaults)
        return false;
    const float card_y = 104.0f, card_h = h_ - card_y - 24.0f;
    const float body_top = card_y + 62.0f, body_bot = card_y + card_h - kFooterH;
    return s.at.y + s.at.h > body_top && s.at.y < body_bot;
}

// Scrolls the Settings card to `new_scroll`. With the focus on one of its rows, the focus goes to the row next in
// the way the card moved (dy: +1 down, -1 up; 0: the first row in view), found in the new layout by its place.
void Window::scroll_settings(View& view, float new_scroll, int dy) {
    new_scroll = std::clamp(new_scroll, 0.0f, max_scroll_);
    const auto before = layout(view);
    const bool focused_row = focus_ >= 0 && size_t(focus_) < before.size() && body_stop(before[size_t(focus_)]);
    const float moved = new_scroll - scroll_y_;
    const float cur_y = focused_row ? before[size_t(focus_)].at.y - moved : 0.0f;
    scroll_y_ = new_scroll;
    if (!focused_row) return;
    const auto again = layout(view);
    int pick = -1;
    if (dy > 0) {
        for (size_t i = 0; i < again.size() && pick < 0; i++)
            if (body_stop(again[i]) && again[i].at.y > cur_y + 1.0f) pick = int(i);
    } else if (dy < 0) {
        for (size_t i = again.size(); i-- > 0 && pick < 0;)
            if (body_stop(again[i]) && again[i].at.y < cur_y - 1.0f) pick = int(i);
    }
    if (pick < 0 && dy == 0) {  // (a page: the first row wholly in view, else the first one showing at all)
        const float card_y = 104.0f, card_h = h_ - card_y - 24.0f;
        const float body_top = card_y + 62.0f, body_bot = card_y + card_h - kFooterH;
        for (size_t i = 0; i < again.size() && pick < 0; i++)
            if (body_stop(again[i]) && again[i].at.y >= body_top && again[i].at.y + again[i].at.h <= body_bot)
                pick = int(i);
        for (size_t i = 0; i < again.size() && pick < 0; i++)
            if (body_stop(again[i])) pick = int(i);
    }
    if (pick < 0) {  // (no row in view further that way yet: the row the focus was on, where it went)
        float best = 1e9f;
        for (size_t i = 0; i < again.size(); i++) {
            if (!body_stop(again[i])) continue;
            const float d = std::fabs(again[i].at.y - cur_y);
            if (d < best) best = d, pick = int(i);
        }
    }
    if (pick >= 0) focus_ = pick;
}

void Window::focus_default(const std::vector<Stop>& stops) {
    focus_ = 0;
    for (size_t i = 0; i < stops.size(); i++) {
        if (stops[i].primary) {
            focus_ = int(i);
            return;
        }
    }
}

Action Window::run(View& view) {
    if (!renderer_) return Action::Quit;
    close_edit();
    changed_option = -1;
    view.dropped_rom_path.clear();
    if (suite(view) && !suite_canvas_) { suite_canvas_ = true; fit_window(); }
    if (page_ == 7 && !strip(view)) page_ = 0;  // (the trial was turned off)
    if(view.splash_pending){ view.splash_pending=false; splash_=launcher_ux::SplashClock{}; splash_.fade_only=view.splash_fade; splash_active_=true; splash_last_=SDL_GetTicks(); }

    hover_ = -1;  // a rebuilt view: old index may point elsewhere
    const uint64_t toast_until = SDL_GetTicks() + 5000;
    auto stops = layout(view);
    if (focus_ < 0 || size_t(focus_) >= stops.size()) focus_default(stops);

    for (;;) {
        if(splash_active_){
            uint64_t now=SDL_GetTicks(); double dt=double(now-splash_last_)/1000.0; splash_last_=now;
            int nk=0; const bool* ks=SDL_GetKeyboardState(&nk); bool held=false;
            for(int i=0;i<nk;i++) held=held||ks[i];
            held=held||(SDL_GetMouseState(nullptr,nullptr)!=0);
            for(SDL_Gamepad* pad:pads_) for(int i=0;i<SDL_GAMEPAD_BUTTON_COUNT;i++)
                held=held||SDL_GetGamepadButton(pad,SDL_GamepadButton(i));
            if(splash_.step(dt,held)){ splash_active_=false; splash_swallow_=splash_.skip_at>=0; if(view.on_splash_done) view.on_splash_done(); }
        }
        if (view.refresh_update) view.refresh_update(view);
        if (script_) script_->events(renderer_, window_);
        if (view.openings_play) {
            const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
            const bool in_use = script_ ? script_->in_use()
                                        : (flags & SDL_WINDOW_INPUT_FOCUS) && !(flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN));
            const bool seen = !splash_active_ || splash_.skip_at >= 0 || splash_.t >= (splash_.fade_only ? 1.40 : 2.48);  // (it parts)
            view.openings_play((page_ == 0 && openings_home(view)) || strip_up(view), in_use, seen);
        }
        if (rest_game_ >= 0 && (page_ != 0 || !openings_home(view) || rest_game_ == view.selected_game)) rest_game_ = -1;
        if (rest_game_ >= 0 && SDL_GetTicks() - rest_since_ >= kOpeningRestMs && !splash_active_ && !splash_swallow_) {
            view.selected_game = std::exchange(rest_game_, -1);
            return Action::SelectGame;
        }
        if (SDL_GetTicks() > toast_until) view.toast.clear();
        stops = layout(view);
        scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
        draw(view, stops);
        if(splash_active_||splash_swallow_){
            if(splash_swallow_&&!splash_active_){ int nk=0; const bool* ks=SDL_GetKeyboardState(&nk); bool held=SDL_GetMouseState(nullptr,nullptr)!=0;
                for(int i=0;i<nk;i++) held=held||ks[i];
                for(SDL_Gamepad* pad:pads_) for(int i=0;i<SDL_GAMEPAD_BUTTON_COUNT;i++) held=held||SDL_GetGamepadButton(pad,SDL_GamepadButton(i));
                if(!held) splash_swallow_=false; }
            SDL_Event e; while(SDL_PollEvent(&e)){ if(e.type==SDL_EVENT_QUIT) return Action::Quit; if(e.type==SDL_EVENT_WINDOW_RESIZED) fit_window();
                if(e.type==SDL_EVENT_GAMEPAD_ADDED) open_pad(e.gdevice.which); }  // (one connected meanwhile)
            if(splash_active_||splash_swallow_){ SDL_Delay(8); continue; } }

        if (suite(view) && (page_ == 0 || page_ == 4 || page_ == 5 || page_ == 7) && SDL_GetTicks() >= stick_ready_) {
            for (SDL_Gamepad* pad : pads_) {  // left stick, deadzone + repeat; drift is not a press
                const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
                const int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
                int code = -1;
                if (std::abs(x) > 16000 && std::abs(x) >= std::abs(y)) code = x < 0 ? kInLeft : kInRight;
                else if (std::abs(y) > 16000) code = y < 0 ? kInUp : kInDown;
                if (code >= 0) {
                    keys_ = true; stick_ready_ = SDL_GetTicks() + 260;
                    const Action a = suite_key(view, code);
                    if (a != Action::None) return a;
                    break;
                }
            }
        }
        SDL_Event e;
        const bool seam_moving = page_ == 0 && side_by_side_home(view) && !view.splash_fade &&
                                 SDL_GetTicks() - picker_start_ < 300;
        if (!SDL_WaitEventTimeout(&e, seam_moving || art_fading_ ? 16 : 50)) continue;
        do {
            if (edit_option_ >= 0) {
                Action a = Action::None;
                if (edit_event(view, e, a)) {
                    if (a != Action::None) return a;
                    continue;
                }
            }
            if (e.type == SDL_EVENT_QUIT) return Action::Quit;
            if (e.type == SDL_EVENT_WINDOW_RESIZED || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
                fit_window();
                continue;
            }
            if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {
                view.dropped_rom_path = e.drop.data;
                return Action::Install;
            }
            if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                const size_t before = pads_.size();
                open_pad(e.gdevice.which);
                if (pads_.size() > before) keys_ = true;
                continue;
            }
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                for (auto it = pads_.begin(); it != pads_.end(); ++it) {
                    if (SDL_GetGamepadID(*it) == e.gdevice.which) {
                        SDL_CloseGamepad(*it);
                        pads_.erase(it);
                        break;
                    }
                }
                continue;
            }
            if (e.type == SDL_EVENT_MOUSE_WHEEL && page_ == 7) {
                flat_first_ = flat_scroll(flat_first_ + (e.wheel.y < 0 ? 1 : -1), -1, int(flat_options(view).size()));
                continue;
            }
            if (e.type == SDL_EVENT_MOUSE_WHEEL && slide_ >= 0) continue;
            if (e.type == SDL_EVENT_MOUSE_WHEEL && (page_ == 1 || page_ == 2)) {
                scroll_y_ = std::clamp(scroll_y_ - e.wheel.y * 34.0f, 0.0f, max_scroll_);
                continue;
            }
            if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT && slide_ >= 0) {
                float lx = e.button.x, ly = e.button.y;
                SDL_RenderCoordinatesFromWindow(renderer_, e.button.x, e.button.y, &lx, &ly);
                slide_to(view, stops, lx);
                const int option = std::exchange(slide_, -1);
                if (size_t(option) >= view.options.size() || view.options[size_t(option)].chosen == slide_from_) continue;
                changed_option = option;  // (stored once, now)
                return Action::Changed;
            }
            if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT && drag_on_) {
                // The end of a press on the card's scrolled part: not dragged, it was a tap on the row it went down on.
                drag_on_ = false;
                if (drag_moved_ || drag_stop_ < 0) continue;
                float lx = e.button.x, ly = e.button.y;
                SDL_RenderCoordinatesFromWindow(renderer_, e.button.x, e.button.y, &lx, &ly);
                if (size_t(drag_stop_) < stops.size() && inside(stops[size_t(drag_stop_)].at, lx, ly)) {
                    const Action a = activate(view, stops, drag_stop_);
                    if (a != Action::None) return a;
                }
                continue;
            }
            if (e.type == SDL_EVENT_MOUSE_MOTION) {
                keys_ = false;
                float lx = e.motion.x, ly = e.motion.y;
                SDL_RenderCoordinatesFromWindow(renderer_, e.motion.x, e.motion.y, &lx, &ly);
                if (slide_ >= 0) {
                    slide_to(view, stops, lx);
                    continue;
                }
                if (drag_on_ && (page_ == 1 || page_ == 2)) {  // (a finger or the mouse dragging the card)
                    if (!drag_moved_ && std::fabs(ly - drag_y0_) > 10.0f) drag_moved_ = true;
                    if (drag_moved_) {
                        scroll_y_ = std::clamp(drag_scroll0_ - (ly - drag_y0_), 0.0f, max_scroll_);
                        hover_ = -1;
                        continue;
                    }
                }
                hover_ = -1;
                for (size_t i = 0; i < stops.size(); i++) {
                    if (inside(stops[i].at, lx, ly)) {
                        hover_ = int(i);
                        break;
                    }
                }
                if (page_ == 0 && openings_home(view)) {  // (resting on the other side chooses it)
                    const int other = hover_ >= 0 && stops[size_t(hover_)].ui == kUiSelect ? stops[size_t(hover_)].ui_arg : -1;
                    if (other != rest_game_) rest_game_ = other, rest_since_ = SDL_GetTicks();
                }
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button != SDL_BUTTON_LEFT) {
                if (const int mcode = ntr::mouse_key_of_sdl_button(e.button.button);
                    mcode && (listening_ds_ >= 0 || listening_extra_ >= 0 || listening_action_ >= 0)) {
                    if (listening_action_ >= 0) {
                        if (bind_action_key(view, mcode)) {
                            listening_action_ = -1;
                            return Action::ControlsChanged;
                        }
                    } else if (listening_ds_ >= 0) {
                        if (const char* fixed = listening_ds_ == ntr::kSlotSwap    ? "Tab on a keyboard: press a button"
                                                : listening_ds_ == ntr::kSlotSave  ? "F5 on a keyboard: press a button"
                                                : listening_ds_ == ntr::kSlotLoad  ? "F8 on a keyboard: press a button"
                                                : listening_ds_ == ntr::kSlotShout ? "N on a keyboard: press a button" : nullptr) {
                            listen_note_ = fixed;
                        } else {
                            if (listening_ds_ == ntr::kSlotBlow) ntr::bind_extra_key(view.buttons.blow_key, view.buttons, mcode);
                            else if (listening_ds_ == ntr::kSlotCursor) ntr::bind_extra_key(view.buttons.cursor_key, view.buttons, mcode);
                            else if (listening_ds_ == ntr::kSlotCenter) ntr::bind_extra_key(view.buttons.center_key, view.buttons, mcode);
                            else if (listening_ds_ == ntr::kSlotLid) ntr::bind_extra_key(view.buttons.lid_key, view.buttons, mcode);
                            else ntr::bind_key(view.buttons, listening_ds_, mcode);
                            listening_ds_ = -1;
                            return Action::ControlsChanged;
                        }
                    } else if (listening_extra_ >= 0) {
                        ntr::bind_extra_key(view.buttons.zelda_key, view.buttons, mcode);
                        listening_extra_ = -1;
                        listening_action_ = -1;
                        return Action::ControlsChanged;
                    }
                }
            } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
                keys_ = false;
                float lx = e.button.x, ly = e.button.y;
                SDL_RenderCoordinatesFromWindow(renderer_, e.button.x, e.button.y, &lx, &ly);
                if (listening_ds_ >= 0 || listening_extra_ >= 0 || listening_action_ >= 0) {
                    listening_ds_ = -1;
                    listening_extra_ = -1;
                    listening_action_ = -1;
                    continue;
                }
                int hit = -1;
                for (size_t i = 0; i < stops.size(); i++) {
                    if (inside(stops[i].at, lx, ly)) {
                        hit = int(i);
                        break;
                    }
                }
                if (hit >= 0 && stops[size_t(hit)].option >= 0 && size_t(stops[size_t(hit)].option) < view.options.size() &&
                    view.options[size_t(stops[size_t(hit)].option)].kind == Option::Kind::Slider) {
                    slide_ = stops[size_t(hit)].option, slide_from_ = view.options[size_t(slide_)].chosen;
                    focus_ = hit;
                    slide_to(view, stops, lx);
                    continue;
                }
                // On the Settings card's rows (or on About's empty space, the credits): the press may be a drag
                // that scrolls, so a row acts when it is let go without moving (MOUSE_BUTTON_UP above).
                const float card_y = 104.0f, card_h = h_ - card_y - 24.0f;
                const bool in_body = ly > card_y + 62.0f && ly < card_y + card_h - kFooterH;
                const bool scrollable = (page_ == 1 && in_body && (hit < 0 || body_stop(stops[size_t(hit)]))) ||
                                        (page_ == 2 && hit < 0);
                if (scrollable) {
                    drag_on_ = true, drag_moved_ = false;
                    drag_y0_ = ly, drag_scroll0_ = scroll_y_, drag_stop_ = hit;
                    continue;
                }
                if (hit >= 0) {
                    const Action a = activate(view, stops, hit);
                    if (a != Action::None) return a;
                }
            } else if (e.type == SDL_EVENT_KEY_DOWN) {
                keys_ = true;
                const SDL_Scancode sc = e.key.scancode;
                if (listening_action_ >= 0) {
                    if (sc == SDL_SCANCODE_ESCAPE) {
                        listening_action_ = -1;
                    } else if (bind_action_key(view, int(sc))) {
                        listening_action_ = -1;
                        return Action::ControlsChanged;
                    }
                    continue;
                }
                if (listening_ds_ >= 0) {
                    if (const char* fixed = listening_ds_ == ntr::kSlotSwap    ? "Tab on a keyboard: press a button"
                                            : listening_ds_ == ntr::kSlotSave  ? "F5 on a keyboard: press a button"
                                            : listening_ds_ == ntr::kSlotLoad  ? "F8 on a keyboard: press a button"
                                            : listening_ds_ == ntr::kSlotShout ? "N on a keyboard: press a button" : nullptr;
                        fixed && sc != SDL_SCANCODE_ESCAPE) {
                        listen_note_ = fixed;  // (still waiting)
                        continue;
                    }
                    if (sc != SDL_SCANCODE_ESCAPE) {
                        if (listening_ds_ == ntr::kSlotBlow) ntr::bind_extra_key(view.buttons.blow_key, view.buttons, int(sc));
                        else if (listening_ds_ == ntr::kSlotCursor) ntr::bind_extra_key(view.buttons.cursor_key, view.buttons, int(sc));
                        else if (listening_ds_ == ntr::kSlotCenter) ntr::bind_extra_key(view.buttons.center_key, view.buttons, int(sc));
                        else if (listening_ds_ == ntr::kSlotLid) ntr::bind_extra_key(view.buttons.lid_key, view.buttons, int(sc));
                        else ntr::bind_key(view.buttons, listening_ds_, int(sc));
                        listening_ds_ = -1;
                        return Action::ControlsChanged;
                    }
                    listening_ds_ = -1;
                    continue;
                }
                if (listening_extra_ >= 0) {
                    if (sc != SDL_SCANCODE_ESCAPE) {
                        ntr::bind_extra_key(view.buttons.zelda_key, view.buttons, int(sc));
                        listening_extra_ = -1;
                        listening_action_ = -1;
                        return Action::ControlsChanged;
                    }
                    listening_extra_ = -1;
                    listening_action_ = -1;
                    continue;
                }
                if (suite(view) && (page_ == 0 || page_ == 4 || page_ == 5 || page_ == 7)) {
                    int code = -1;
                    if (sc == SDL_SCANCODE_LEFT) code = kInLeft;
                    else if (sc == SDL_SCANCODE_RIGHT) code = kInRight;
                    else if (sc == SDL_SCANCODE_UP) code = kInUp;
                    else if (sc == SDL_SCANCODE_DOWN) code = kInDown;
                    else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE) code = kInConfirm;
                    else if (sc == SDL_SCANCODE_ESCAPE) code = page_ == 0 ? -1 : kInCancel;
                    else if (sc == SDL_SCANCODE_D) code = kInDetails;
                    else if (sc == SDL_SCANCODE_O) code = kInOptions;
                    else if (sc == SDL_SCANCODE_M) code = kInMusic;
                    else if (sc == SDL_SCANCODE_TAB) code = kInFlip;
                    else if (sc == SDL_SCANCODE_S) code = kInSettings;
                    else if (sc == SDL_SCANCODE_C) code = kInChangeRom;
                    else if (sc == SDL_SCANCODE_Q) code = kInQuit;
                    else if (sc == SDL_SCANCODE_R) code = kInContinue;
                    else if (sc == SDL_SCANCODE_U) code = kInUpdate;
                    else if (sc == SDL_SCANCODE_B) code = kInBossRush;
                    if (code >= 0) { const Action a = suite_key(view, code); if (a != Action::None) return a; }
                    continue;
                }
                if (sc == SDL_SCANCODE_ESCAPE && page_ != 0) {
                    if (suite(view)) nav_back();
                    else page_ = page_ == 3 ? map_return_ : 0;
                    continue;
                }
                if (page_ == 3 && view.vehicle_pages && (sc == SDL_SCANCODE_PAGEDOWN || sc == SDL_SCANCODE_PAGEUP))
                    turn_map_page(view, sc == SDL_SCANCODE_PAGEDOWN ? 1 : -1);  // (as LB / RB)
                else if (page_ == 1 && (sc == SDL_SCANCODE_PAGEDOWN || sc == SDL_SCANCODE_PAGEUP))
                    scroll_settings(view, scroll_y_ + (sc == SDL_SCANCODE_PAGEDOWN ? 220.0f : -220.0f), 0);
                else if (page_ == 2 && (sc == SDL_SCANCODE_PAGEDOWN || sc == SDL_SCANCODE_PAGEUP))
                    scroll_y_ = std::clamp(scroll_y_ + (sc == SDL_SCANCODE_PAGEDOWN ? 220.0f : -220.0f), 0.0f, max_scroll_);
                else if (sc == SDL_SCANCODE_UP) move(view, stops, -1, 0);
                else if (sc == SDL_SCANCODE_DOWN) move(view, stops, 1, 0);
                else if (sc == SDL_SCANCODE_LEFT) {
                    const Action a = move(view, stops, 0, -1);
                    if (a != Action::None) return a;
                } else if (sc == SDL_SCANCODE_RIGHT) {
                    const Action a = move(view, stops, 0, 1);
                    if (a != Action::None) return a;
                } else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_SPACE) {
                    const Action a = activate(view, stops, focus_);
                    if (a != Action::None) return a;
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                // (the same button from a second gamepad at once: the same press, from a controller shown twice)
                if (!pad_echo_.accept(e.gbutton.button, uint32_t(e.gbutton.which), SDL_GetTicks())) continue;
                const bool from_mouse = !keys_;
                keys_ = true;
                const int pad_b = map_sdl_pad(static_cast<SDL_GamepadButton>(e.gbutton.button));
                // The mapping page's On foot / Train / Boat / Salvage / Items, round and round (a mouse used before or not).
                if (page_ == 3 && view.vehicle_pages && listening_ds_ < 0 && listening_extra_ < 0 && listening_action_ < 0 &&
                    (pad_b == ntr::kPadLeftShoulder || pad_b == ntr::kPadRightShoulder)) {
                    turn_map_page(view, pad_b == ntr::kPadRightShoulder ? 1 : -1);
                    continue;
                }
                // From the mouse to the controller: the controller's selection picks up where the mouse is, so A
                // presses what looks selected (it used to press the page's first control: Back on Controller
                // Mapping). With the mouse over nothing, the first press only shows the selection. (Home, a game's
                // page and Launcher options keep their own selection: suite_key.)
                if (from_mouse && listening_ds_ < 0 && listening_extra_ < 0 && listening_action_ < 0 &&
                    !(suite(view) && (page_ == 0 || page_ == 4 || page_ == 5 || page_ == 7))) {
                    if (hover_ >= 0 && size_t(hover_) < stops.size()) focus_ = hover_;
                    else continue;
                }
                if (listening_action_ >= 0 && pad_b != ntr::kPadNone) {
                    if (bind_action_pad(view, pad_b)) {
                        listening_action_ = -1;
                        return Action::ControlsChanged;
                    }
                    continue;
                }
                if (listening_ds_ >= 0 && pad_b != ntr::kPadNone) {
                    if (ntr::bind_pad(view.buttons, listening_ds_, pad_b)) {
                        listening_ds_ = -1;
                        return Action::ControlsChanged;
                    }
                    if (ntr::slot_optional(listening_ds_) && ntr::ds_of_pad(view.buttons, pad_b) == ntr::kDsB) {
                        listening_ds_ = -1;  // (it cannot be B: back)
                        continue;
                    }
                    listen_note_ = pad_b == ntr::kPadGuide ? "Home keeps its own use" : "The menus need that one";  // (still waiting)
                    continue;
                }
                // A keyboard-only row waiting (Phantom Zelda): a controller press never navigates
                // (B used to leave the page). B cancels, as in the in-game menu's key rows; anything else says so.
                if (listening_extra_ >= 0) {
                    if (pad_b == ntr::kPadEast) listening_extra_ = -1, listen_note_.clear();
                    else listen_note_ = "Keyboard key only - B cancels";
                    continue;
                }
                if (suite(view) && (page_ == 0 || page_ == 4 || page_ == 5 || page_ == 7)) {
                    int code = -1;  // South confirms, East cancels here (not both-confirm)
                    if (pad_b == ntr::kPadLeft) code = kInLeft;
                    else if (pad_b == ntr::kPadRight) code = kInRight;
                    else if (pad_b == ntr::kPadUp) code = kInUp;
                    else if (pad_b == ntr::kPadDown) code = kInDown;
                    else if (pad_b == ntr::kPadSouth) code = kInConfirm;
                    else if (pad_b == ntr::kPadEast) code = page_ == 0 ? -1 : kInCancel;
                    else if (pad_b == ntr::kPadWest) code = kInDetails;
                    else if (pad_b == ntr::kPadNorth) code = kInMusic;
                    else if (pad_b == ntr::kPadBack) code = kInOptions;
                    else if (pad_b == ntr::kPadRightStick) code = kInBossRush;
                    else if (pad_b == ntr::kPadStart) code = kInConfirm;  // Start never quits
                    else if (pad_b == ntr::kPadLeftShoulder || pad_b == ntr::kPadRightShoulder) code = kInFlip;
                    if (code >= 0) { const Action a = suite_key(view, code); if (a != Action::None) return a; }
                    continue;
                }
                if (page_ == 1 && (pad_b == ntr::kPadLeftShoulder || pad_b == ntr::kPadRightShoulder))
                    scroll_settings(view, scroll_y_ + (pad_b == ntr::kPadRightShoulder ? 220.0f : -220.0f), 0);
                else if (page_ == 2 && (pad_b == ntr::kPadLeftShoulder || pad_b == ntr::kPadRightShoulder))
                    scroll_y_ = std::clamp(scroll_y_ + (pad_b == ntr::kPadRightShoulder ? 220.0f : -220.0f),
                                           0.0f, max_scroll_);
                else if (pad_b == ntr::kPadUp) move(view, stops, -1, 0);
                else if (pad_b == ntr::kPadDown) move(view, stops, 1, 0);
                else if (pad_b == ntr::kPadLeft) {
                    const Action a = move(view, stops, 0, -1);
                    if (a != Action::None) return a;
                } else if (pad_b == ntr::kPadRight) {
                    const Action a = move(view, stops, 0, 1);
                    if (a != Action::None) return a;
                } else if (pad_b == ntr::kPadSouth) {
                    const Action a = activate(view, stops, focus_);
                    if (a != Action::None) return a;
                } else if ((pad_b == ntr::kPadEast || pad_b == ntr::kPadWest) && page_ != 0) {
                    if (suite(view)) nav_back();
                    else page_ = page_ == 3 ? map_return_ : 0;
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
                       (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
                        e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) &&
                       e.gaxis.value > 16384) {
                const int pad_b = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? ntr::kPadLeftTrigger
                                                                                : ntr::kPadRightTrigger;
                if (listening_action_ >= 0) {
                    if (bind_action_pad(view, pad_b)) {
                        listening_action_ = -1;
                        return Action::ControlsChanged;
                    }
                } else if (listening_ds_ >= 0) {
                    if (ntr::bind_pad(view.buttons, listening_ds_, pad_b)) {
                        listening_ds_ = -1;
                        return Action::ControlsChanged;
                    }
                    listen_note_ = "Not LT or RT: a button";  // (the screen swap or the blow: still waiting)
                }
            }
        } while (SDL_PollEvent(&e));
        // Left-stick navigation (with repeat) when not listening for a button bind.
        // (not on Home, a game's page and Launcher options: those read it at the top of the loop, and one push moved two steps)
        if (edit_option_ < 0 && listening_ds_ < 0 && listening_extra_ < 0 && listening_action_ < 0 && !pads_.empty() &&
            !(suite(view) && (page_ == 0 || page_ == 4 || page_ == 5 || page_ == 7))) {
            int dx = 0, dy = 0;
            constexpr int kDead = 16000;
            for (SDL_Gamepad* pad : pads_) {
                const int lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
                const int ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
                if (std::abs(lx) > kDead || std::abs(ly) > kDead) {
                    if (std::abs(lx) >= std::abs(ly)) dx = lx < 0 ? -1 : 1;
                    else dy = ly < 0 ? -1 : 1;
                    break;
                }
            }
            const uint64_t now_ms = SDL_GetTicks();
            if (dx == 0 && dy == 0) {
                stick_dx_ = stick_dy_ = 0;
                stick_next_ms_ = 0;
            } else if (dx != stick_dx_ || dy != stick_dy_ || now_ms >= stick_next_ms_) {
                const bool first = (dx != stick_dx_ || dy != stick_dy_);
                stick_dx_ = dx, stick_dy_ = dy;
                stick_next_ms_ = now_ms + (first ? 300u : 130u);
                keys_ = true;
                const Action a = move(view, stops, dy, dx);
                if (a != Action::None) return a;
            }
        }
    }
}

}  // namespace ntr::launcher
