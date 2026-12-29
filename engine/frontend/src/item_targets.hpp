#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ntr {

// Aiming mode setting ("Item aiming" / aim_mode).
// Order is persisted in settings.ini and Android prefs:
//   0 = Item-aware (default)
//   1 = Classic pointer
//   2 = Targets (added at the end)
enum class AimMode : int {
    ItemAware = 0,
    ClassicPointer = 1,
    Targets = 2,
};

constexpr int kAimModeCount = 3;

// Parse/serialize AimMode for settings.ini (handles missing/unknown strings safely).
AimMode parse_aim_mode(std::string_view text);
const char* aim_mode_to_ini(AimMode mode);
AimMode clamp_aim_mode(int raw);

// Shared item categories for targeting behavior.
// Items with no targetable behavior (Shovel, Sand, Bombchu, None) always use free aim.
enum class TargetItemKind : uint8_t {
    None = 0,
    Boomerang,     // Tap = single target; Hold + flick = 1..5 path; B = pop last
    Bow,           // Aim/turn toward target; fire on release
    Bomb,          // Throw to target if within reach
    GrappleHook,   // Tap = single target; Hold + flick + release = rope between 2 posts
    Hammer,        // Single target strike
    Whip,          // Tap = single target; Hold + flick + release = swing/rope if 2 posts
    Whirlwind,     // Single target blow
    Shovel,        // No targets (free aim only)
    Sand,          // No targets (free aim only)
    Bombchu,       // No targets (free aim only)
};

// Broad category of a world candidate, used for priority rules and HUD shapes.
enum class TargetKind : uint8_t {
    Unknown = 0,     // Never targeted; filtered out
    Enemy,           // Living hostile actor
    Switch,          // Lever, crystal, eye, pressure, or strike switch
    Torch,           // Torch (lit or unlit)
    Post,            // Grapple/whip post or peg
    Chest,           // Unopened chest
    Fetchable,       // Collectible / key / item fetchable at range
    Breakable,       // Visibly cracked wall or breakable rock
    Windmill,        // Wind-driven object / pinwheel
    Pullable,        // Handle, shield, or pullable prop
    Blowable,        // Wind-movable object
};

// A single candidate target projected onto DS screen space.
struct TargetCandidate {
    uint64_t id = 0;            // Stable per-actor / per-object identifier for tracking
    float screen_x = 0.0f;      // DS screen X (may exceed [0,256] when wide_extra > 0)
    float screen_y = 0.0f;      // DS screen Y in [0,192]
    float world_dx = 0.0f;      // World X delta from player (game units)
    float world_dz = 0.0f;      // World Z delta from player (game units)
    float dist = 0.0f;          // Horizontal distance from player (game units)
    float radius_px = 12.0f;    // Approximate screen-space radius for HUD brackets
    TargetKind kind = TargetKind::Unknown;
    bool on_screen = true;      // False if outside visible screen bounds
    bool in_reach = true;       // False if beyond item's effective range
    bool hidden = false;        // True for secrets / invisible / unrevealed objects (no spoilers)
    bool done = false;          // True if already completed (pressed switch, opened chest, etc.)
    bool free_aim_only = false; // True for bosses/large enemies without verified weak-point offset
    bool can_link_pair = false; // True for posts that support two-point rope/swing chaining
    bool is_lock_target = false;// True if externally locked on (e.g. enemy lock-on active)
};

constexpr int kMaxTargets = 32;
constexpr int kMaxBoomerangQueue = 5;

// Plain list of candidates populated by the active game layer each frame.
struct TargetList {
    TargetCandidate items[kMaxTargets]{};
    int count = 0;

    void clear() { count = 0; }
    bool push(const TargetCandidate& c) {
        if (count >= kMaxTargets) return false;
        items[count++] = c;
        return true;
    }
};

// Per-frame input state consumed by ItemTargetEngine.
struct TargetInput {
    AimMode mode = AimMode::ItemAware;
    TargetItemKind item = TargetItemKind::None;
    bool release_supported = true; // False for ROM revisions without verified addresses

    bool item_ready = false;       // Player is holding/toggling an item ready
    bool use_held = false;         // RT or A currently held
    bool cancel_pressed = false;   // B rising edge (pops boomerang point or cancels)
    bool pointer_active = false;   // Mouse or finger touch active (bypass targeting)
    bool ui_blocked = false;       // Menu, dialogue, or cutscene open (suppress HUD & targeting)

    // Right stick normalized [-1, 1] and optional keyboard direction keys.
    float stick_x = 0.0f;
    float stick_y = 0.0f;
    bool key_left = false;
    bool key_right = false;
    bool key_up = false;
    bool key_down = false;

    // Player screen position and facing unit vector in world XZ plane.
    float player_screen_x = 128.0f;
    float player_screen_y = 96.0f;
    float facing_x = 0.0f;
    float facing_z = 1.0f;

    // Frame delta time in seconds.
    float dt = 1.0f / 60.0f;

    // Tuning thresholds.
    float close_enemy_dist = 4.5f;         // Living enemy within this distance beats switches
    float hysteresis_bonus = 0.22f;        // Prevents oscillation between similar-score targets
    float hold_for_free_aim_sec = 0.20f;   // Holding stick longer than this enters free aim
    float rest_return_sec = 0.25f;         // Stick at rest this long returns from free aim
    float max_boomerang_path_px = 420.0f;  // Max total screen-space path length for multi-point throw
};

// Action emitted by ItemTargetEngine for the aiming / StrokeEmitter layer.
enum class TargetActionKind : uint8_t {
    None = 0,          // No touch command emitted this frame
    PassThrough,       // Use existing Item-aware / Classic pointer behavior unchanged
    AimAtPoint,        // Continuous aim toward (x, y) (e.g. bow turning, held aim)
    TapPoint,          // Single tap at (x, y)
    ThrowPoint,        // Single-point throw/release at (x, y) (bow release, bomb, single boomerang)
    PolylineStroke,    // Multi-point stylus stroke (boomerang 1..5 points)
    DragTwoPoints,     // Two-point hold-drag-release (grapple hook / whip rope between posts)
};

struct TargetPoint {
    float x = 0.0f;
    float y = 0.0f;
    uint64_t id = 0;
};

struct TargetOutput {
    TargetActionKind action = TargetActionKind::PassThrough;
    float x = 128.0f;
    float y = 96.0f;

    // Used for DragTwoPoints (start -> end) and PolylineStroke (player -> points[0..point_count-1]).
    TargetPoint points[kMaxBoomerangQueue + 1]{};
    int point_count = 0;

    bool in_free_aim = false;       // True when stick-hold free aim or no valid targets
    bool path_too_long = false;     // True on the frame a boomerang point was rejected for length
};

// Read-only snapshot consumed by the HUD renderer (GlPresenter).
struct TargetHudMarker {
    uint64_t id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float radius_px = 12.0f;
    TargetKind kind = TargetKind::Unknown;
    bool is_selected = false;       // Primary target -> 4 corner brackets
    int queue_number = 0;           // 1..5 if queued for boomerang, 0 otherwise
};

struct TargetHudState {
    bool visible = false;           // False when mode != Targets, !item_ready, ui_blocked, or free aim
    TargetHudMarker markers[kMaxTargets]{};
    int marker_count = 0;

    // Boomerang path preview (player -> queued targets).
    TargetPoint path_points[kMaxBoomerangQueue + 1]{};
    int path_count = 0;
    bool path_too_long_flash = false;

    // Two-post rope preview (anchor post -> current target post).
    bool rope_preview = false;
    float rope_x0 = 0.0f;
    float rope_y0 = 0.0f;
    float rope_x1 = 0.0f;
    float rope_y1 = 0.0f;
};

// Pure, game-agnostic targeting state machine.
class ItemTargetEngine {
public:
    void reset();

    // Advance one frame: filters targets, updates selection/flick/free-aim/queues,
    // and emits the action + HUD snapshot.
    TargetOutput update(const TargetInput& in, const TargetList& candidates, TargetHudState& hud);

    // Query helpers for diagnostics/tests.
    uint64_t selected_id() const { return selected_id_; }
    bool is_free_aim() const { return free_aim_; }
    int boomerang_queue_count() const { return boom_count_; }
    bool has_rope_anchor() const { return rope_active_; }

    // Pure helper: returns true if this item kind participates in targeting at all.
    static bool item_uses_targets(TargetItemKind item);

private:
    static bool is_valid_candidate(const TargetCandidate& c);
    static float score_candidate(const TargetCandidate& c, const TargetInput& in, bool is_current);
    int find_by_id(const TargetCandidate* valid, int count, uint64_t id) const;
    int pick_best(const TargetCandidate* valid, int count, const TargetInput& in) const;
    int pick_flick(const TargetCandidate* valid, int count, int current_idx,
                   float dir_x, float dir_y) const;

    float compute_boomerang_length(float player_x, float player_y,
                                   const TargetCandidate* valid, int valid_count,
                                   const TargetCandidate* extra) const;

    uint64_t selected_id_ = 0;
    bool free_aim_ = false;

    // Stick / directional input tracking.
    bool stick_deflected_prev_ = false;
    bool flick_consumed_ = false;
    float stick_hold_sec_ = 0.0f;
    float stick_rest_sec_ = 0.0f;
    bool key_dir_prev_ = false;

    // Use button edge tracking.
    bool use_held_prev_ = false;
    TargetItemKind active_item_ = TargetItemKind::None;

    // Boomerang multi-target queue (1..5 target IDs).
    uint64_t boom_ids_[kMaxBoomerangQueue]{};
    int boom_count_ = 0;
    bool boom_holding_ = false;
    float path_warn_timer_ = 0.0f;

    // Grapple / whip two-post rope state.
    bool rope_active_ = false;
    uint64_t rope_anchor_id_ = 0;
    float rope_anchor_x_ = 0.0f;
    float rope_anchor_y_ = 0.0f;
};

} // namespace ntr
