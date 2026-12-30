#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace ph {

// Player-facing setting: "Bombchu" -> "Draw a route" (default) / "Drive it".
// Stored at the END of MenuState (first fields are filled by position).
enum class BombchuControlMode : uint8_t {
  DrawRoute = 0,
  DriveIt = 1,
};

enum class BombchuRegion : uint8_t {
  Unknown = 0,
  USA_AZEE = 1,
  EUR_AZEP = 2,
};

enum class BombchuDriveState : uint8_t {
  Idle = 0,
  Ready = 1,    // Link holds Bombchu; no map opened.
  Running = 2,  // Bombchu is active and steered by stick/keyboard.
};

enum class BombchuEndReason : uint8_t {
  None = 0,
  ManualDetonate = 1,
  CancelledBeforeStart = 2,
  MapFallbackRequested = 3,
  ActorFinishedOrDead = 4,
  RouteBlocked = 5,
  RouteLengthLimit = 6,
  RouteBufferFull = 7,
  RoomChanged = 8,
  CutsceneStarted = 9,
  ConversationStarted = 10,
  MenuOpened = 11,
  LinkHurtOrFalling = 12,
  SaveStateLoaded = 13,
  SettingDisabled = 14,
  TouchOrMouseInput = 15,
};

struct Vec2f {
  float x = 0.0f;
  float z = 0.0f;
};

struct TileCoord {
  int32_t x = 0;
  int32_t z = 0;

  bool operator==(const TileCoord& other) const = default;
};

// Verified per-region addresses populated ONLY from Step 1 code inspection.
// Never guess addresses or derive EUR by adding a constant offset to USA.
// Any zero required address disables the feature and greys out the menu row.
struct BombchuAddressTable {
  uint32_t touch_mode_addr = 0;           // e.g. 0x027E077C on azee (verify in Step 1)
  uint32_t equip_bombchu_start_fn = 0;    // Overlay 58 function that spawns Bombchu & consumes 1
  uint32_t equip_bombchu_tile_test_fn = 0;// Overlay 58 floor tile validation function
  uint32_t equip_bombchu_route_ptr = 0;   // Route storage base / EquipBombchu member
  uint32_t equip_bombchu_detonate_fn = 0; // Optional explicit detonate / end-route function
  uint32_t item_count_addr = 0;           // kBombchuBag (item 7) count in item manager

  bool has_required_addresses() const noexcept {
    return touch_mode_addr != 0 &&
           equip_bombchu_start_fn != 0 &&
           equip_bombchu_tile_test_fn != 0 &&
           equip_bombchu_route_ptr != 0;
  }
};

struct BombchuDriveConfig {
  // Minimum world distance between consecutive route points (ph_aim.cpp >= 1.0).
  float min_point_spacing = 1.0f;
  // Tile size in world units (verify against TilePos conversion in Step 1).
  float tile_world_size = 1.0f;
  // How many unvisited points to keep queued ahead of the Bombchu.
  uint32_t lookahead_points = 3;
  // Maximum route entries that fit in the game's route buffer (from Step 1).
  uint32_t route_capacity = 64;
  // Maximum total steps/points allowed in one Bombchu run (game's own longest route).
  uint32_t max_route_steps = 64;
  // ONLY set true if Step 1 proves the game safely reads a ring buffer over passed points.
  bool ring_overwrite_safe = false;
  // Set false if Step 1 proves the game's tile route only allows 4-way cardinal steps.
  bool allow_diagonals = true;
  // Stick deadzone magnitude [0..1]. Below this, Bombchu continues straight.
  float stick_deadzone = 0.20f;
  // Angular hysteresis in radians (~8 deg) to prevent oscillation near tile borders.
  float sector_hysteresis_rad = 0.14f;
  // Initial short route points seeded in front of Link on launch.
  uint32_t initial_seed_points = 2;
};

struct BombchuInputFrame {
  // Left stick (or keyboard WASD/arrows mapped to [-1, 1]).
  // +x = screen right, +y = screen up.
  float stick_x = 0.0f;
  float stick_y = 0.0f;
  // Active camera yaw in radians (0 = default camera; free camera rotation adds yaw).
  float camera_yaw_rad = 0.0f;

  // Edge-triggered button presses for this frame.
  bool use_pressed = false;         // RT or A
  bool cancel_pressed = false;      // B
  bool map_override_pressed = false;// Optional button to open classic map for blind-hole puzzles

  // Any finger/stylus/mouse interaction forces classic map mode.
  bool touch_or_mouse_active = false;
};

struct BombchuGameSnapshot {
  bool is_phantom_hourglass = true;
  bool bombchu_equipped_and_ready = false; // Link has item 7 out/ready
  bool bombchu_actor_alive = false;
  int32_t bombchu_ammo_count = 0;

  // World positions / Link facing angle (radians, 0 = screen-up / -Z, +CW toward +X).
  Vec2f link_pos{};
  float link_facing_rad = 0.0f;
  Vec2f bombchu_pos{};

  // Current game route read index (points <= this index are passed or currently used).
  uint32_t route_read_index = 0;
  // Current total written points in the game's route buffer.
  uint32_t route_write_count = 0;

  // Termination / safety signals.
  uint32_t room_id = 0;
  uint64_t save_state_generation = 0;
  bool in_cutscene = false;
  bool in_conversation = false;
  bool in_menu = false;
  bool link_hurt_or_falling = false;
};

// Bridge callbacks implemented by the PH frontend adapter once Step 1 verifies addresses.
// Every mutating callback is guarded so nothing is ever called when mode == DrawRoute.
struct BombchuGameBridge {
  // Suppress opening the touch map while Link holds Bombchu in DriveIt mode.
  std::function<void()> suppress_map_open;
  // Launch Bombchu at Link's feet via the game's own start function (decrements count once).
  // Returns true if launch succeeded.
  std::function<bool(const TileCoord& start_tile, float facing_rad)> start_bombchu;
  // Put Bombchu away cleanly before launch without consuming ammo.
  std::function<void()> put_away_bombchu;
  // Test a single floor tile using the game's own Overlay 58 tile validator.
  std::function<bool(const TileCoord& tile)> is_tile_allowed;
  // Append or write a validated route point at slot_index (strictly < route_capacity,
  // never touching passed/active slots). Returns true on success.
  std::function<bool(uint32_t slot_index, const TileCoord& tile, const Vec2f& world_pos)>
      write_route_point;
  // Update the game's route length / tail count after writing a point.
  std::function<void(uint32_t new_count)> set_route_count;
  // Trigger detonation at current position (or finalize route immediately).
  std::function<void()> trigger_detonate;
  // Ensure Link exits waiting state and regains control cleanly.
  std::function<void()> release_link_control;
};

// Settings serialization & menu availability helpers.
BombchuControlMode parse_bombchu_mode(std::string_view value) noexcept;
const char* bombchu_mode_to_ini(BombchuControlMode mode) noexcept;

// Menu visibility & grey-out policy:
// - Spirit Tracks: row is not shown at all.
// - Phantom Hourglass: row shown, enabled only when region has verified addresses.
bool should_show_bombchu_row(bool is_phantom_hourglass) noexcept;
bool is_bombchu_row_enabled(bool is_phantom_hourglass,
                            const BombchuAddressTable& addresses) noexcept;

// Direction math helpers (exposed for direct unit testing).
// Maps stick (x, y) + camera_yaw_rad to a discrete sector index:
// - 8-way: 0..7 (0=N, 1=NE, 2=E, 3=SE, 4=S, 5=SW, 6=W, 7=NW)
// - 4-way: 0..3 (0=N, 1=E, 2=S, 3=W)
int quantize_direction_with_hysteresis(float world_angle_rad,
                                       int prev_sector,
                                       bool allow_diagonals,
                                       float hysteresis_rad) noexcept;

TileCoord sector_to_tile_delta(int sector, bool allow_diagonals) noexcept;
float stick_to_world_angle(float stick_x, float stick_y, float camera_yaw_rad) noexcept;
int angle_to_nearest_sector(float world_angle_rad, bool allow_diagonals) noexcept;

class BombchuDriveController {
 public:
  BombchuDriveController(BombchuDriveConfig config, BombchuGameBridge bridge);

  // Main per-frame update. Safe to call every frame:
  // when mode == DrawRoute or !addresses_valid or touch_or_mouse_active,
  // performs ZERO writes and leaves classic map behavior untouched.
  void update(BombchuControlMode mode,
              bool addresses_valid,
              const BombchuInputFrame& input,
              const BombchuGameSnapshot& snapshot);

  // Force clean reset (e.g. ROM unload, hard reset, save state load hook).
  void reset(BombchuEndReason reason = BombchuEndReason::None, bool release_link = false);

  BombchuDriveState state() const noexcept { return state_; }
  BombchuEndReason last_end_reason() const noexcept { return last_end_reason_; }

  // Remaining route budget in [0.0f, 1.0f] for HUD bar / fading mark.
  float remaining_fraction() const noexcept;
  uint32_t steps_fed() const noexcept { return total_steps_fed_; }
  int current_sector() const noexcept { return current_sector_; }
  TileCoord last_tail_tile() const noexcept { return tail_tile_; }

 private:
  void finish_run(BombchuEndReason reason, bool detonate, bool release_link);
  bool try_append_next_step(const BombchuGameSnapshot& snapshot,
                            float desired_angle_rad,
                            bool has_stick_input);
  bool try_commit_tile(const TileCoord& candidate, const BombchuGameSnapshot& snapshot);
  TileCoord world_to_tile(const Vec2f& pos) const noexcept;
  Vec2f tile_to_world(const TileCoord& tile) const noexcept;

  BombchuDriveConfig config_;
  BombchuGameBridge bridge_;

  BombchuDriveState state_ = BombchuDriveState::Idle;
  BombchuEndReason last_end_reason_ = BombchuEndReason::None;

  uint32_t start_room_id_ = 0;
  uint64_t start_save_state_gen_ = 0;
  int current_sector_ = 0;
  TileCoord tail_tile_{};
  Vec2f tail_world_{};
  uint32_t written_count_ = 0;     // logical count of points written in this run
  uint32_t next_write_slot_ = 0;   // physical index into game's route buffer
  uint32_t total_steps_fed_ = 0;   // monotonic count toward max_route_steps
  bool route_exhausted_ = false;
};

}  // namespace ph
