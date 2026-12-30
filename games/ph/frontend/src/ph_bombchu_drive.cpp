#include "ph_bombchu_drive.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ph {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 2.0f * kPi;

float wrap_angle_0_2pi(float rad) noexcept {
  float a = std::fmod(rad, kTwoPi);
  if (a < 0.0f) {
    a += kTwoPi;
  }
  return a;
}

float shortest_angular_distance(float a, float b) noexcept {
  float diff = std::fmod(b - a + kPi, kTwoPi);
  if (diff < 0.0f) {
    diff += kTwoPi;
  }
  return diff - kPi;
}

bool equals_ignore_case(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
    if (ca != cb) {
      return false;
    }
  }
  return true;
}

}  // namespace

BombchuControlMode parse_bombchu_mode(std::string_view value) noexcept {
  // Trim leading/trailing ASCII whitespace.
  while (!value.empty() && (value.front() == ' ' || value.front() == '\t' ||
                            value.front() == '\r' || value.front() == '\n')) {
    value.remove_prefix(1);
  }
  while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                            value.back() == '\r' || value.back() == '\n')) {
    value.remove_suffix(1);
  }

  if (equals_ignore_case(value, "drive") ||
      equals_ignore_case(value, "drive_it") ||
      equals_ignore_case(value, "drive it") ||
      value == "1") {
    return BombchuControlMode::DriveIt;
  }
  // Default (including empty, "draw", "draw_route", "0", or any unknown token).
  return BombchuControlMode::DrawRoute;
}

const char* bombchu_mode_to_ini(BombchuControlMode mode) noexcept {
  switch (mode) {
    case BombchuControlMode::DriveIt:
      return "drive";
    case BombchuControlMode::DrawRoute:
    default:
      return "draw";
  }
}

bool should_show_bombchu_row(bool is_phantom_hourglass) noexcept {
  return is_phantom_hourglass;
}

bool is_bombchu_row_enabled(bool is_phantom_hourglass,
                            const BombchuAddressTable& addresses) noexcept {
  return is_phantom_hourglass && addresses.has_required_addresses();
}

float stick_to_world_angle(float stick_x, float stick_y, float camera_yaw_rad) noexcept {
  // Screen-up (stick_x=0, stick_y=+1) maps to angle 0 (North / -Z).
  // Screen-right (stick_x=+1, stick_y=0) maps to +pi/2 (East / +X).
  // Rotating the free camera by camera_yaw_rad shifts world direction accordingly.
  const float screen_angle = std::atan2(stick_x, stick_y);
  return wrap_angle_0_2pi(screen_angle + camera_yaw_rad);
}

int angle_to_nearest_sector(float world_angle_rad, bool allow_diagonals) noexcept {
  const int sector_count = allow_diagonals ? 8 : 4;
  const float sector_width = kTwoPi / static_cast<float>(sector_count);
  const float wrapped = wrap_angle_0_2pi(world_angle_rad);
  const int sector = static_cast<int>(std::floor((wrapped + sector_width * 0.5f) / sector_width)) %
                     sector_count;
  return sector < 0 ? sector + sector_count : sector;
}

int quantize_direction_with_hysteresis(float world_angle_rad,
                                       int prev_sector,
                                       bool allow_diagonals,
                                       float hysteresis_rad) noexcept {
  const int sector_count = allow_diagonals ? 8 : 4;
  const float sector_width = kTwoPi / static_cast<float>(sector_count);
  const float clamped_hyst = std::clamp(hysteresis_rad, 0.0f, sector_width * 0.45f);
  const float wrapped = wrap_angle_0_2pi(world_angle_rad);

  if (prev_sector >= 0 && prev_sector < sector_count) {
    const float prev_center = static_cast<float>(prev_sector) * sector_width;
    const float dist = std::fabs(shortest_angular_distance(prev_center, wrapped));
    if (dist <= (sector_width * 0.5f) + clamped_hyst) {
      return prev_sector;
    }
  }
  return angle_to_nearest_sector(wrapped, allow_diagonals);
}

TileCoord sector_to_tile_delta(int sector, bool allow_diagonals) noexcept {
  if (allow_diagonals) {
    static constexpr std::array<TileCoord, 8> kDeltas8 = {{
        {0, -1},   // 0: N
        {1, -1},   // 1: NE
        {1, 0},    // 2: E
        {1, 1},    // 3: SE
        {0, 1},    // 4: S
        {-1, 1},   // 5: SW
        {-1, 0},   // 6: W
        {-1, -1},  // 7: NW
    }};
    const int idx = ((sector % 8) + 8) % 8;
    return kDeltas8[static_cast<size_t>(idx)];
  }
  static constexpr std::array<TileCoord, 4> kDeltas4 = {{
      {0, -1},  // 0: N
      {1, 0},   // 1: E
      {0, 1},   // 2: S
      {-1, 0},  // 3: W
  }};
  const int idx = ((sector % 4) + 4) % 4;
  return kDeltas4[static_cast<size_t>(idx)];
}

BombchuDriveController::BombchuDriveController(BombchuDriveConfig config,
                                               BombchuGameBridge bridge)
    : config_(config), bridge_(std::move(bridge)) {
  if (config_.tile_world_size <= 0.0f) {
    config_.tile_world_size = 1.0f;
  }
  if (config_.min_point_spacing < 1.0f) {
    config_.min_point_spacing = 1.0f;
  }
}

void BombchuDriveController::reset(BombchuEndReason reason, bool release_link) {
  const bool was_active = (state_ != BombchuDriveState::Idle);
  state_ = BombchuDriveState::Idle;
  if (reason != BombchuEndReason::None) {
    last_end_reason_ = reason;
  }
  start_room_id_ = 0;
  start_save_state_gen_ = 0;
  current_sector_ = 0;
  tail_tile_ = {};
  tail_world_ = {};
  written_count_ = 0;
  next_write_slot_ = 0;
  total_steps_fed_ = 0;
  route_exhausted_ = false;

  if (was_active && release_link && bridge_.release_link_control) {
    bridge_.release_link_control();
  }
}

void BombchuDriveController::finish_run(BombchuEndReason reason,
                                        bool detonate,
                                        bool release_link) {
  if (detonate && bridge_.trigger_detonate) {
    bridge_.trigger_detonate();
  }
  reset(reason, release_link);
}

float BombchuDriveController::remaining_fraction() const noexcept {
  if (state_ != BombchuDriveState::Running || config_.max_route_steps == 0) {
    return 0.0f;
  }
  if (total_steps_fed_ >= config_.max_route_steps) {
    return 0.0f;
  }
  const float used = static_cast<float>(total_steps_fed_) /
                     static_cast<float>(config_.max_route_steps);
  return std::clamp(1.0f - used, 0.0f, 1.0f);
}

TileCoord BombchuDriveController::world_to_tile(const Vec2f& pos) const noexcept {
  return {
      static_cast<int32_t>(std::floor(pos.x / config_.tile_world_size)),
      static_cast<int32_t>(std::floor(pos.z / config_.tile_world_size)),
  };
}

Vec2f BombchuDriveController::tile_to_world(const TileCoord& tile) const noexcept {
  return {
      (static_cast<float>(tile.x) + 0.5f) * config_.tile_world_size,
      (static_cast<float>(tile.z) + 0.5f) * config_.tile_world_size,
  };
}

bool BombchuDriveController::try_commit_tile(const TileCoord& candidate,
                                             const BombchuGameSnapshot& snapshot) {
  if (config_.route_capacity == 0 || !bridge_.is_tile_allowed || !bridge_.write_route_point) {
    return false;
  }
  if (total_steps_fed_ >= config_.max_route_steps) {
    route_exhausted_ = true;
    last_end_reason_ = BombchuEndReason::RouteLengthLimit;
    return false;
  }

  // Enforce route memory bounds and never overwrite active or unvisited points.
  uint32_t target_slot = next_write_slot_;
  if (!config_.ring_overwrite_safe) {
    if (target_slot >= config_.route_capacity) {
      route_exhausted_ = true;
      last_end_reason_ = BombchuEndReason::RouteBufferFull;
      return false;
    }
    if (target_slot <= snapshot.route_read_index && written_count_ > 0) {
      // Never write to a passed or currently-active slot in linear mode.
      target_slot = snapshot.route_read_index + 1;
      if (target_slot >= config_.route_capacity) {
        route_exhausted_ = true;
        last_end_reason_ = BombchuEndReason::RouteBufferFull;
        return false;
      }
    }
  } else {
    target_slot = next_write_slot_ % config_.route_capacity;
    const uint32_t active_slot = snapshot.route_read_index % config_.route_capacity;
    const uint32_t unvisited = (written_count_ > snapshot.route_read_index)
                                   ? (written_count_ - snapshot.route_read_index)
                                   : 0;
    // In ring mode, never overwrite the active slot or any unvisited slot.
    if (unvisited >= config_.route_capacity - 1 ||
        (written_count_ > 0 && target_slot == active_slot)) {
      route_exhausted_ = true;
      last_end_reason_ = BombchuEndReason::RouteBufferFull;
      return false;
    }
  }

  // Enforce minimum world-unit spacing (ph_aim.cpp: points >= 1 unit apart).
  const Vec2f candidate_world = tile_to_world(candidate);
  const float dx = candidate_world.x - tail_world_.x;
  const float dz = candidate_world.z - tail_world_.z;
  const float dist = std::hypot(dx, dz);
  if (dist < config_.min_point_spacing) {
    return false;
  }

  // Mandatory Way A gate: every new point passes the game's own tile validator.
  if (!bridge_.is_tile_allowed(candidate)) {
    return false;
  }

  if (!bridge_.write_route_point(target_slot, candidate, candidate_world)) {
    return false;
  }

  tail_tile_ = candidate;
  tail_world_ = candidate_world;
  ++written_count_;
  ++total_steps_fed_;
  next_write_slot_ = config_.ring_overwrite_safe
                         ? ((target_slot + 1) % config_.route_capacity)
                         : (target_slot + 1);

  if (bridge_.set_route_count) {
    const uint32_t reported_count =
        config_.ring_overwrite_safe ? std::min(written_count_, config_.route_capacity)
                                    : written_count_;
    bridge_.set_route_count(reported_count);
  }
  return true;
}

bool BombchuDriveController::try_append_next_step(const BombchuGameSnapshot& snapshot,
                                                  float desired_angle_rad,
                                                  bool has_stick_input) {
  const int sector_count = config_.allow_diagonals ? 8 : 4;
  int primary_sector = current_sector_;
  if (has_stick_input) {
    primary_sector = quantize_direction_with_hysteresis(
        desired_angle_rad, current_sector_, config_.allow_diagonals, config_.sector_hysteresis_rad);
  }

  // Build candidate order: primary, then the two adjacent sectors (closer side first).
  const float sector_width = kTwoPi / static_cast<float>(sector_count);
  const float primary_center = static_cast<float>(primary_sector) * sector_width;
  const float offset = has_stick_input
                           ? shortest_angular_distance(primary_center, desired_angle_rad)
                           : 0.0f;
  const int left_sector = (primary_sector - 1 + sector_count) % sector_count;
  const int right_sector = (primary_sector + 1) % sector_count;
  const int second_sector = (offset >= 0.0f) ? right_sector : left_sector;
  const int third_sector = (offset >= 0.0f) ? left_sector : right_sector;

  const std::array<int, 3> candidates = {primary_sector, second_sector, third_sector};
  for (int sec : candidates) {
    const TileCoord delta = sector_to_tile_delta(sec, config_.allow_diagonals);
    const TileCoord next_tile{tail_tile_.x + delta.x, tail_tile_.z + delta.z};
    if (try_commit_tile(next_tile, snapshot)) {
      current_sector_ = sec;
      return true;
    }
    if (route_exhausted_) {
      return false;
    }
  }

  // None of the 3 tiles is allowed: stop feeding so the game's Bombchu naturally
  // ends its route and explodes as normal.
  route_exhausted_ = true;
  last_end_reason_ = BombchuEndReason::RouteBlocked;
  return false;
}

void BombchuDriveController::update(BombchuControlMode mode,
                                    bool addresses_valid,
                                    const BombchuInputFrame& input,
                                    const BombchuGameSnapshot& snapshot) {
  // Spirit Tracks has no Bombchus; never activate.
  if (!snapshot.is_phantom_hourglass) {
    if (state_ != BombchuDriveState::Idle) {
      reset(BombchuEndReason::SettingDisabled, true);
    }
    return;
  }

  // Setting on default (DrawRoute) or missing region addresses:
  // If we were running, terminate cleanly; otherwise do NOTHING (0 memory writes).
  if (mode != BombchuControlMode::DriveIt || !addresses_valid) {
    if (state_ == BombchuDriveState::Running) {
      finish_run(BombchuEndReason::SettingDisabled, /*detonate=*/false, /*release_link=*/true);
    } else if (state_ == BombchuDriveState::Ready) {
      reset(BombchuEndReason::SettingDisabled, /*release_link=*/false);
    }
    return;
  }

  // Save state loaded mid-run: immediately discard all old points and reset.
  if (state_ != BombchuDriveState::Idle &&
      snapshot.save_state_generation != start_save_state_gen_) {
    reset(BombchuEndReason::SaveStateLoaded, /*release_link=*/false);
    return;
  }

  // Finger, stylus, or mouse ALWAYS gets the classic map.
  if (input.touch_or_mouse_active) {
    if (state_ == BombchuDriveState::Ready) {
      reset(BombchuEndReason::TouchOrMouseInput, /*release_link=*/false);
    }
    return;
  }

  // Global interruption checks when Ready or Running.
  if (state_ != BombchuDriveState::Idle) {
    if (snapshot.room_id != start_room_id_) {
      finish_run(BombchuEndReason::RoomChanged, false, true);
      return;
    }
    if (snapshot.in_cutscene) {
      finish_run(BombchuEndReason::CutsceneStarted, false, true);
      return;
    }
    if (snapshot.in_conversation) {
      finish_run(BombchuEndReason::ConversationStarted, false, true);
      return;
    }
    if (snapshot.in_menu) {
      finish_run(BombchuEndReason::MenuOpened, false, true);
      return;
    }
    if (snapshot.link_hurt_or_falling) {
      finish_run(BombchuEndReason::LinkHurtOrFalling, false, true);
      return;
    }
  }

  switch (state_) {
    case BombchuDriveState::Idle: {
      if (snapshot.bombchu_equipped_and_ready && !snapshot.in_cutscene &&
          !snapshot.in_conversation && !snapshot.in_menu && !snapshot.link_hurt_or_falling) {
        if (input.map_override_pressed) {
          last_end_reason_ = BombchuEndReason::MapFallbackRequested;
          return;
        }
        state_ = BombchuDriveState::Ready;
        start_room_id_ = snapshot.room_id;
        start_save_state_gen_ = snapshot.save_state_generation;
        if (bridge_.suppress_map_open) {
          bridge_.suppress_map_open();
        }
      }
      return;
    }

    case BombchuDriveState::Ready: {
      if (!snapshot.bombchu_equipped_and_ready) {
        reset(BombchuEndReason::CancelledBeforeStart, false);
        return;
      }
      if (input.map_override_pressed) {
        reset(BombchuEndReason::MapFallbackRequested, false);
        return;
      }
      if (input.cancel_pressed) {
        if (bridge_.put_away_bombchu) {
          bridge_.put_away_bombchu();
        }
        reset(BombchuEndReason::CancelledBeforeStart, false);
        return;
      }
      if (bridge_.suppress_map_open) {
        bridge_.suppress_map_open();
      }
      if (input.use_pressed) {
        if (snapshot.bombchu_ammo_count <= 0 || !bridge_.start_bombchu) {
          return;
        }
        const TileCoord start_tile = world_to_tile(snapshot.link_pos);
        if (!bridge_.start_bombchu(start_tile, snapshot.link_facing_rad)) {
          return;
        }
        state_ = BombchuDriveState::Running;
        last_end_reason_ = BombchuEndReason::None;
        current_sector_ = angle_to_nearest_sector(snapshot.link_facing_rad, config_.allow_diagonals);
        tail_tile_ = start_tile;
        tail_world_ = tile_to_world(start_tile);
        written_count_ = 0;
        next_write_slot_ = 0;
        total_steps_fed_ = 0;
        route_exhausted_ = false;

        // Seed initial short piece ahead of Link through the game's tile test.
        for (uint32_t i = 0; i < config_.initial_seed_points && !route_exhausted_; ++i) {
          try_append_next_step(snapshot, snapshot.link_facing_rad, /*has_stick_input=*/false);
        }
      }
      return;
    }

    case BombchuDriveState::Running: {
      if (!snapshot.bombchu_actor_alive) {
        finish_run(BombchuEndReason::ActorFinishedOrDead, false, true);
        return;
      }
      if (input.use_pressed) {
        finish_run(BombchuEndReason::ManualDetonate, /*detonate=*/true, /*release_link=*/true);
        return;
      }
      if (route_exhausted_) {
        return;
      }

      const float stick_mag = std::hypot(input.stick_x, input.stick_y);
      const bool has_stick = (stick_mag >= config_.stick_deadzone);
      const float desired_angle =
          has_stick ? stick_to_world_angle(input.stick_x, input.stick_y, input.camera_yaw_rad)
                    : 0.0f;

      const uint32_t unvisited = (written_count_ > snapshot.route_read_index)
                                     ? (written_count_ - snapshot.route_read_index)
                                     : 0;
      uint32_t to_add =
          (unvisited < config_.lookahead_points) ? (config_.lookahead_points - unvisited) : 0;

      while (to_add > 0 && !route_exhausted_) {
        if (!try_append_next_step(snapshot, desired_angle, has_stick)) {
          break;
        }
        --to_add;
      }
      return;
    }
  }
}

}  // namespace ph
