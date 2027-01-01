#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "throw_way.hpp"

namespace ntr {

// Aiming mode setting ("Item aiming" / aim_mode).
// Order is persisted in settings.ini and Android prefs:
//   0 = Item-aware (default)
//   1 = Classic pointer
//   2 = Targets (added at the end)
//   3 = One button (the same marks, one button: one_button.hpp)
enum class AimMode : int {
    ItemAware = 0,
    ClassicPointer = 1,
    Targets = 2,
    OneButton = 3,
};
// The marks and what goes to them (this file) are both modes'.
constexpr bool aims_at_targets(int mode) { return mode == int(AimMode::Targets) || mode == int(AimMode::OneButton); }

constexpr int kAimModeCount = 4;

// settings.ini: written as its number, so an older version reads it too; read as a number or as one of the words a test
// build wrote ("item_aware", "classic", "targets", "one_button"). Anything else is Item-aware.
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
    bool has_aim = false;       // The pen goes to (aim_x, aim_y) for it, not to its middle
    float aim_x = 0.0f;
    float aim_y = 0.0f;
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
    bool boss_part = false;     // One of a boss's parts: a direction key takes the one most nearly that way
    bool is_lock_target = false;// True if externally locked on (e.g. enemy lock-on active)
    bool at_edge = false;       // An orb a little off the picture: marked at its edge, and the camera goes there with the pen
};

constexpr float kOffPicture = 44.0f;  // pixels: the camera follows a boomerang's path at least so far (TargetCandidate::at_edge)
constexpr int kMaxTargets = 32;
constexpr int kMaxBoomerangQueue = 5;

// Plain list of candidates populated by the active game layer each frame.
struct TargetList {
    TargetCandidate items[kMaxTargets]{};
    int count = 0;
    float facing_x = 0.0f, facing_z = 1.0f;  // the way Link faces in the world

    // The ground at the height Link throws from, for the boomerang's way: where a place in the world is on the touch screen
    // (false: nowhere), and where Link stands. Not set: its way is straight and measured on the screen.
    std::function<bool(float x, float z, float& sx, float& sy)> ground;
    float link_x = 0.0f, link_z = 0.0f;
    // The orbs, which the boomerang would strike on its way, meant or not, marked or not: from Link on.
    WayBlock in_way[kMaxTargets]{};
    int in_way_count = 0;
    void push_in_way(uint64_t id, float dx, float dz) {
        if (in_way_count < kMaxTargets) in_way[in_way_count++] = WayBlock{dx, dz, id};
    }
    bool is_orb(uint64_t id) const {
        for (int i = 0; i < in_way_count; i++)
            if (in_way[i].id == id) return true;
        return false;
    }

    void clear() { count = in_way_count = 0; }
    bool push(const TargetCandidate& c) {
        if (count >= kMaxTargets) return false;
        items[count++] = c;
        return true;
    }
    // This one alone (the view is on its way to it).
    void only(uint64_t id) {
        int n = 0;
        for (int i = 0; i < count; i++)
            if (items[i].id == id) items[n++] = items[i];
        count = n;
    }
    bool has(uint64_t id) const {
        for (int i = 0; i < count; i++)
            if (items[i].id == id) return true;
        return false;
    }
    // Locked on to an enemy that cannot be marked (too far, or on a wide picture's side, where the pen does not reach):
    // no other is taken for it. Without a target the item goes towards the enemy (AimCtx::lock).
    void only_locked(uint64_t lock) {
        if (lock == 0) return;
        for (int i = 0; i < count; i++)
            if (items[i].is_lock_target) return;
        clear();
    }
};

// Per-frame input state consumed by ItemTargetEngine.
struct TargetInput {
    AimMode mode = AimMode::ItemAware;
    TargetItemKind item = TargetItemKind::None;
    bool release_supported = true; // False for ROM revisions without verified addresses

    bool item_ready = false;       // Player is holding/toggling an item ready
    bool use_held = false;         // RT or A currently held
    bool one_button = false;       // the one button is held (one_button.hpp): free aim stays until B, a stick kept out goes
                                   // on adding a boomerang's targets, a flick leaves what Link is locked on to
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
    float max_boomerang_path_px = 420.0f;  // Max total screen-space path length for multi-point throw, without the ground
    float max_boomerang_way = kLongestThrow;  // ... with it (TargetList::ground), along the ground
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
    bool bend = false;              // no target: the boomerang's way turns there, at this place in the world
    float world_x = 0.0f, world_z = 0.0f;
};

struct TargetOutput {
    TargetActionKind action = TargetActionKind::PassThrough;
    float x = 128.0f;
    float y = 96.0f;

    // Used for DragTwoPoints (start -> end) and PolylineStroke (player -> points[0..point_count-1]).
    TargetPoint points[kMaxWayPoints + 1]{};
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

    // Boomerang path preview (player -> queued targets, and the bends between them): the very way the pen will draw.
    TargetPoint path_points[kMaxWayPoints + 1]{};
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
    bool missed() const { return miss_; }
    int boomerang_queue_count() const { return boom_count_; }
    uint64_t boomerang_queue_id(int i) const { return i >= 0 && i < boom_count_ ? boom_ids_[i] : 0; }
    bool has_rope_anchor() const { return rope_active_; }

    // Pure helper: returns true if this item kind participates in targeting at all.
    static bool item_uses_targets(TargetItemKind item);

private:
    static bool is_valid_candidate(const TargetCandidate& c);
    static float score_candidate(const TargetCandidate& c, const TargetInput& in, bool is_current);
    int find_by_id(const TargetCandidate* valid, int count, uint64_t id) const;
    int pick_best(const TargetCandidate* valid, int count, const TargetInput& in) const;
    int pick_flick(const TargetCandidate* valid, int count, int current_idx,
                   float dir_x, float dir_y, const uint64_t* skip = nullptr, int skips = 0, bool keys = false) const;

    // The boomerang's way through its targets, and `extra` after them: its points on the touch screen into `out` (kMaxWayPoints
    // of them at most), their number. `fits`: it is no longer than the game allows.
    int boomerang_way(const TargetInput& in, const TargetList& list, const TargetCandidate* valid, int valid_count,
                      const TargetCandidate* extra, TargetPoint* out, bool& fits) const;
    // B takes the last target off the way; was it an orb, the next flick from the one before goes past it, to the one behind.
    void take_off(const TargetList& list);

    uint64_t selected_id_ = 0;
    bool free_aim_ = false;

    // Stick / directional input tracking.
    bool stick_deflected_prev_ = false;
    bool flick_consumed_ = false;
    float stick_hold_sec_ = 0.0f;
    float stick_rest_sec_ = 0.0f;
    // One button's:
    float repeat_at_ = 0.0f;   // the stick kept out this long adds the next target that way
    bool flicked_ = false;     // the player has chosen for himself during this hold
    bool miss_ = false;        // this push found nothing that way: kept out, the boomerang's path is drawn freely
    bool key_dir_prev_ = false;

    // Use button edge tracking.
    bool use_held_prev_ = false;
    TargetItemKind active_item_ = TargetItemKind::None;

    // Boomerang multi-target queue (1..5 target IDs).
    uint64_t boom_ids_[kMaxBoomerangQueue]{};
    int boom_count_ = 0;
    static constexpr int kMaxTakenOff = 8;
    uint64_t off_ids_[kMaxBoomerangQueue + 1][kMaxTakenOff]{};  // taken off again behind so many targets
    int off_count_[kMaxBoomerangQueue + 1]{};
    bool boom_holding_ = false;
    float path_warn_timer_ = 0.0f;

    // Grapple / whip two-post rope state.
    bool rope_active_ = false;
    uint64_t rope_anchor_id_ = 0;
    float rope_anchor_x_ = 0.0f;
    float rope_anchor_y_ = 0.0f;
};

struct AimCtx;   // item_aim.hpp
struct AimRaw;
struct AimTuning;

// Aiming ahead of what moves: how long what the item sends takes to get there, `start` frames and `per_unit` more for each
// unit of the way. All 0: aimed at where the target is.
struct TargetLead {
    float start = 0, per_unit = 0;
};
// How fast each thing goes, from where it was in the frames before (units a frame, on the ground).
class TargetMotion {
public:
    static constexpr int kMax = 32;
    static constexpr float kFarthest = 2.0f;  // units ahead at most: it may turn round
    void begin();  // once a frame, before the things
    // Where it will be when the item is there: (x, z), moved on.
    void ahead(uint64_t id, float dist, const TargetLead& lead, float& x, float& z);

private:
    struct Thing {
        uint64_t id = 0;
        float x = 0, z = 0, vx = 0, vz = 0;
        int frames = 0;
        bool seen = false;
    };
    Thing things_[kMax];
};

// Targets between the player's input and the item-aware aiming (item_aim.hpp): with a target chosen, step() makes the
// item's own way of aiming go to it (AimCtx::target, route) and takes the input that chose it; with none in reach, in free
// aim, or with the mouse or a finger, `ctx` and `raw` are left alone, so ItemAim does just what Item-aware does.
class TargetAim {
public:
    // One frame, before ItemAim::step. `routing`, `pen_down`: ItemAim's, after its last step. `touching`: a finger or the
    // mouse plays the touch screen itself. True: a target is aimed at.
    bool step(TargetItemKind item, const TargetList& now, bool touching, bool routing, bool pen_down, const AimTuning& tune,
              AimCtx& ctx, AimRaw& raw);
    void reset() { *this = TargetAim(); }
    // Before step(): the one button (one_button.hpp) is what `raw` comes from.
    void set_one_button(bool on) { one_ = on; }
    // B takes something back: the last of a boomerang's targets, or the free aim. With nothing, it puts the item away.
    bool takes_back() const { return one_ && !throwing() && (engine_.is_free_aim() || engine_.boomerang_queue_count() > 0); }
    bool free_aim() const { return !hud_.visible; }
    bool by_hand() const { return one_ && engine_.is_free_aim(); }  // the stick has left the marks, until B
    const TargetHudState& hud() const { return hud_; }
    bool throwing() const { return points_ > 0; }  // a boomerang's path is being drawn, by itself
    bool chaining() const { return hud_.visible && !throwing() && engine_.boomerang_queue_count() > 0; }  // its targets are being chosen
    bool by_keys() const { return keys_; }           // the direction keys choose: they do not walk Link
    uint64_t selected() const { return engine_.selected_id(); }

private:
    static constexpr int kUnseen = 12;  // frames
    TargetCandidate last_;
    int unseen_ = 0;
    static constexpr int kUnseenInPath = 40;  // (of a boomerang's path)
    struct Kept {
        TargetCandidate target;
        int unseen = 0;
    };
    Kept kept_[kMaxBoomerangQueue];
    bool keys_ = false;
    ItemTargetEngine engine_;
    TargetHudState hud_;
    bool one_ = false, one_use_ = false;  // the one button; its use, last frame
    bool use_ = false, use_blocked_ = false;  // the use button held, and since before a target took it (it is ItemAim's)
    bool mouse_ = false, mouse_seen_ = false;
    float mouse_x_ = 0, mouse_y_ = 0;
    TargetPoint route_[kMaxWayPoints]{};
    int points_ = 0;
    bool route_on_ = false;
    bool route_orbs_ = false;  // ... it goes to an orb or round one
};

} // namespace ntr
