#include "ph_bombchu_drive.hpp"
#include "ph_bombchu_drive_bridge.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define EXPECT_TRUE(cond)                                                            \
  do {                                                                               \
    if (!(cond)) {                                                                   \
      std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #cond "\n";      \
      ++g_failures;                                                                  \
    }                                                                                \
  } while (0)

#define EXPECT_EQ(a, b)                                                              \
  do {                                                                               \
    const auto _va = (a);                                                            \
    const auto _vb = (b);                                                            \
    if (!(_va == _vb)) {                                                             \
      std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << ": " #a " != " #b     \
                << "\n";                                                             \
      ++g_failures;                                                                  \
    }                                                                                \
  } while (0)

constexpr float kPi = 3.14159265358979323846f;

struct MockGame {
  int suppress_map_calls = 0;
  int start_calls = 0;
  int put_away_calls = 0;
  int detonate_calls = 0;
  int release_link_calls = 0;
  int write_calls = 0;
  int set_count_calls = 0;

  int32_t ammo = 5;
  bool actor_alive = false;
  uint32_t route_read_index = 0;
  uint32_t route_count = 0;
  std::vector<ph::TileCoord> route_buffer;
  std::vector<uint32_t> written_slots;
  std::set<std::pair<int32_t, int32_t>> blocked_tiles;

  explicit MockGame(size_t capacity = 64) : route_buffer(capacity) {}

  ph::BombchuGameBridge make_bridge() {
    ph::BombchuGameBridge b;
    b.suppress_map_open = [this]() { ++suppress_map_calls; };
    b.start_bombchu = [this](const ph::TileCoord&, float) {
      if (ammo <= 0) return false;
      ++start_calls;
      --ammo;
      actor_alive = true;
      route_read_index = 0;
      route_count = 0;
      return true;
    };
    b.put_away_bombchu = [this]() { ++put_away_calls; };
    b.is_tile_allowed = [this](const ph::TileCoord& t) {
      return blocked_tiles.find({t.x, t.z}) == blocked_tiles.end();
    };
    b.write_route_point = [this](uint32_t slot, const ph::TileCoord& t, const ph::Vec2f&) {
      if (slot >= route_buffer.size()) return false;
      route_buffer[slot] = t;
      written_slots.push_back(slot);
      ++write_calls;
      return true;
    };
    b.set_route_count = [this](uint32_t c) {
      route_count = c;
      ++set_count_calls;
    };
    b.trigger_detonate = [this]() {
      ++detonate_calls;
      actor_alive = false;
    };
    b.release_link_control = [this]() { ++release_link_calls; };
    return b;
  }

  ph::BombchuGameSnapshot snapshot(bool ready = true) const {
    ph::BombchuGameSnapshot s{};
    s.is_phantom_hourglass = true;
    s.bombchu_equipped_and_ready = ready;
    s.bombchu_actor_alive = actor_alive;
    s.bombchu_ammo_count = ammo;
    s.link_pos = {0.5f, 0.5f};  // Tile (0, 0)
    s.link_facing_rad = 0.0f;   // North (0, -1)
    s.route_read_index = route_read_index;
    s.route_write_count = route_count;
    s.room_id = 100;
    s.save_state_generation = 1;
    return s;
  }
};

// 1. Direction: 8 directions + 4-way cardinal mode, camera straight & turned, rest, hysteresis.
void test_directions_camera_and_hysteresis() {
  struct DirCase {
    float sx;
    float sy;
    int expected_sector;
  };
  const DirCase cases[8] = {
      {0.0f, 1.0f, 0},    // N
      {0.7f, 0.7f, 1},    // NE
      {1.0f, 0.0f, 2},    // E
      {0.7f, -0.7f, 3},   // SE
      {0.0f, -1.0f, 4},   // S
      {-0.7f, -0.7f, 5},  // SW
      {-1.0f, 0.0f, 6},   // W
      {-0.7f, 0.7f, 7},   // NW
  };

  for (const auto& c : cases) {
    const float ang = ph::stick_to_world_angle(c.sx, c.sy, 0.0f);
    EXPECT_EQ(ph::angle_to_nearest_sector(ang, true), c.expected_sector);
  }

  // 4-way cardinal mode: diagonal NE (40 deg) snaps to N (0), 50 deg snaps to E (1).
  EXPECT_EQ(ph::angle_to_nearest_sector(40.0f * kPi / 180.0f, false), 0);
  EXPECT_EQ(ph::angle_to_nearest_sector(50.0f * kPi / 180.0f, false), 1);

  // Camera turned +90 degrees (+pi/2): pushing up on stick -> East (sector 2).
  const float turned90 = ph::stick_to_world_angle(0.0f, 1.0f, kPi * 0.5f);
  EXPECT_EQ(ph::angle_to_nearest_sector(turned90, true), 2);

  // Camera turned 180 degrees: pushing up on stick -> South (sector 4).
  const float turned180 = ph::stick_to_world_angle(0.0f, 1.0f, kPi);
  EXPECT_EQ(ph::angle_to_nearest_sector(turned180, true), 4);

  // Hysteresis near the 22.5-degree border between N (0) and NE (1):
  const float border = kPi / 8.0f;
  int sec = 0;
  for (int i = 0; i < 10; ++i) {
    const float jitter = (i % 2 == 0) ? (border + 0.04f) : (border - 0.04f);
    sec = ph::quantize_direction_with_hysteresis(jitter, sec, true, 0.14f);
    EXPECT_EQ(sec, 0);
  }
  sec = ph::quantize_direction_with_hysteresis(border + 0.20f, sec, true, 0.14f);
  EXPECT_EQ(sec, 1);

  // Stick at rest keeps going straight on.
  MockGame mock;
  ph::BombchuDriveConfig cfg;
  cfg.initial_seed_points = 1;
  cfg.lookahead_points = 2;
  ph::BombchuDriveController ctrl(cfg, mock.make_bridge());

  ph::BombchuInputFrame in{};
  ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
  in.use_pressed = true;
  ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
  EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Running);
  EXPECT_EQ(ctrl.current_sector(), 0);

  in.use_pressed = false;
  in.stick_x = 0.05f;
  in.stick_y = -0.05f;
  mock.route_read_index = 1;
  ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
  EXPECT_EQ(ctrl.current_sector(), 0);
  EXPECT_EQ(ctrl.last_tail_tile().x, 0);
  EXPECT_TRUE(ctrl.last_tail_tile().z <= -2);
}

// 2. Route feeding: allowed, adjacent fallback, all blocked, linear full, ring wrap, max length.
void test_route_feeding_and_limits() {
  // Case A: Primary blocked, adjacent free.
  {
    MockGame mock;
    mock.blocked_tiles.insert({0, -2});
    mock.blocked_tiles.insert({1, -2});
    ph::BombchuDriveConfig cfg;
    cfg.initial_seed_points = 1;
    cfg.lookahead_points = 2;
    ph::BombchuDriveController ctrl(cfg, mock.make_bridge());

    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    EXPECT_EQ(mock.route_buffer[0].x, 0);
    EXPECT_EQ(mock.route_buffer[0].z, -1);

    in.use_pressed = false;
    in.stick_x = 0.0f;
    in.stick_y = 1.0f;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
    EXPECT_EQ(mock.route_buffer[1].x, -1);
    EXPECT_EQ(mock.route_buffer[1].z, -2);
  }

  // Case B: All three candidate tiles blocked -> stops feeding cleanly.
  {
    MockGame mock;
    mock.blocked_tiles.insert({0, -2});
    mock.blocked_tiles.insert({1, -2});
    mock.blocked_tiles.insert({-1, -2});
    ph::BombchuDriveConfig cfg;
    cfg.initial_seed_points = 1;
    cfg.lookahead_points = 2;
    ph::BombchuDriveController ctrl(cfg, mock.make_bridge());

    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    const int writes_after_seed = mock.write_calls;

    in.use_pressed = false;
    in.stick_y = 1.0f;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
    EXPECT_EQ(mock.write_calls, writes_after_seed);
    EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::RouteBlocked);
  }

  // Case C: Linear buffer full (ring_overwrite_safe = false) -> never writes >= capacity.
  {
    MockGame mock(4);
    ph::BombchuDriveConfig cfg;
    cfg.route_capacity = 4;
    cfg.max_route_steps = 10;
    cfg.ring_overwrite_safe = false;
    cfg.initial_seed_points = 2;
    cfg.lookahead_points = 3;
    ph::BombchuDriveController ctrl(cfg, mock.make_bridge());

    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = false;
    for (uint32_t i = 0; i < 6; ++i) {
      mock.route_read_index = i;
      ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
    }
    EXPECT_EQ(mock.write_calls, 4);
    EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::RouteBufferFull);
  }

  // Case D: Ring overwrite mode (only when Step 1 proves safe) overwrites strictly passed slots
  // and stops at max_route_steps without touching the active slot.
  {
    MockGame mock(4);
    ph::BombchuDriveConfig cfg;
    cfg.route_capacity = 4;
    cfg.max_route_steps = 7;
    cfg.ring_overwrite_safe = true;
    cfg.initial_seed_points = 2;
    cfg.lookahead_points = 2;
    ph::BombchuDriveController ctrl(cfg, mock.make_bridge());

    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = false;
    for (uint32_t read_idx = 1; read_idx <= 7; ++read_idx) {
      mock.route_read_index = read_idx;
      ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
    }
    EXPECT_EQ(ctrl.steps_fed(), 7u);
    EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::RouteLengthLimit);
  }

  // Case E: Longest way reached (max_route_steps < capacity) + remaining gauge hits 0.
  {
    MockGame mock(32);
    ph::BombchuDriveConfig cfg;
    cfg.route_capacity = 32;
    cfg.max_route_steps = 5;
    cfg.initial_seed_points = 2;
    cfg.lookahead_points = 3;
    ph::BombchuDriveController ctrl(cfg, mock.make_bridge());

    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    EXPECT_TRUE(ctrl.remaining_fraction() > 0.5f && ctrl.remaining_fraction() < 0.7f);

    in.use_pressed = false;
    for (uint32_t i = 0; i < 6; ++i) {
      mock.route_read_index = i;
      ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
    }
    EXPECT_EQ(ctrl.steps_fed(), 5u);
    EXPECT_EQ(ctrl.remaining_fraction(), 0.0f);
    EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::RouteLengthLimit);
  }
}

// 3. Start, manual explode, B cancel before start, ammo count decrements once or 0.
void test_lifecycle_and_ammo() {
  {
    MockGame mock;
    ph::BombchuDriveController ctrl({}, mock.make_bridge());
    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Ready);

    in.cancel_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
    EXPECT_EQ(mock.put_away_calls, 1);
    EXPECT_EQ(mock.start_calls, 0);
    EXPECT_EQ(mock.ammo, 5);
  }

  {
    MockGame mock;
    ph::BombchuDriveController ctrl({}, mock.make_bridge());
    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));

    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Running);
    EXPECT_EQ(mock.start_calls, 1);
    EXPECT_EQ(mock.ammo, 4);

    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(false));
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
    EXPECT_EQ(mock.detonate_calls, 1);
    EXPECT_EQ(mock.release_link_calls, 1);
    EXPECT_EQ(mock.ammo, 4);
    EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::ManualDetonate);
  }
}

// 4. Every clean termination condition + save state load discards old points.
void test_all_termination_conditions() {
  auto run_interrupt = [](auto mutate_snapshot, ph::BombchuEndReason expected, bool expect_release) {
    MockGame mock;
    ph::BombchuDriveController ctrl({}, mock.make_bridge());
    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Running);

    in.use_pressed = false;
    auto snap = mock.snapshot(false);
    mutate_snapshot(snap);
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, snap);
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
    EXPECT_EQ(ctrl.last_end_reason(), expected);
    if (expect_release) {
      EXPECT_EQ(mock.release_link_calls, 1);
    }
  };

  run_interrupt([](auto& s) { s.room_id = 999; }, ph::BombchuEndReason::RoomChanged, true);
  run_interrupt([](auto& s) { s.in_cutscene = true; }, ph::BombchuEndReason::CutsceneStarted, true);
  run_interrupt([](auto& s) { s.in_conversation = true; },
                ph::BombchuEndReason::ConversationStarted, true);
  run_interrupt([](auto& s) { s.in_menu = true; }, ph::BombchuEndReason::MenuOpened, true);
  run_interrupt([](auto& s) { s.link_hurt_or_falling = true; },
                ph::BombchuEndReason::LinkHurtOrFalling, true);
  run_interrupt([](auto& s) { s.bombchu_actor_alive = false; },
                ph::BombchuEndReason::ActorFinishedOrDead, true);
  run_interrupt([](auto& s) { s.save_state_generation = 2; },
                ph::BombchuEndReason::SaveStateLoaded, false);

  {
    MockGame mock;
    ph::BombchuDriveController ctrl({}, mock.make_bridge());
    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = false;
    ctrl.update(ph::BombchuControlMode::DrawRoute, true, in, mock.snapshot(false));
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
    EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::SettingDisabled);
    EXPECT_EQ(mock.release_link_calls, 1);
  }

  {
    MockGame mock;
    ph::BombchuDriveController ctrl({}, mock.make_bridge());
    ph::BombchuInputFrame in{};
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    in.use_pressed = true;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
    const int writes_before_load = mock.write_calls;

    in.use_pressed = false;
    auto snap = mock.snapshot(false);
    snap.save_state_generation = 42;
    ctrl.update(ph::BombchuControlMode::DriveIt, true, in, snap);
    EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
    EXPECT_EQ(ctrl.steps_fed(), 0u);
    EXPECT_EQ(mock.write_calls, writes_before_load);
  }
}

// 5. Default setting (DrawRoute) and touch/mouse input: zero writes, classic parity.
void test_default_parity_and_touch_fallback() {
  MockGame mock;
  ph::BombchuDriveController ctrl({}, mock.make_bridge());
  ph::BombchuInputFrame in{};
  in.use_pressed = true;
  in.stick_x = 1.0f;
  ctrl.update(ph::BombchuControlMode::DrawRoute, true, in, mock.snapshot(true));
  EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
  EXPECT_EQ(mock.suppress_map_calls, 0);
  EXPECT_EQ(mock.start_calls, 0);
  EXPECT_EQ(mock.write_calls, 0);
  EXPECT_EQ(mock.set_count_calls, 0);

  in.use_pressed = false;
  ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
  EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Ready);
  in.touch_or_mouse_active = true;
  ctrl.update(ph::BombchuControlMode::DriveIt, true, in, mock.snapshot(true));
  EXPECT_EQ(ctrl.state(), ph::BombchuDriveState::Idle);
  EXPECT_EQ(ctrl.last_end_reason(), ph::BombchuEndReason::TouchOrMouseInput);
}

// 6. Settings parsing, round-trip, Europe grey-out, Spirit Tracks hidden row, HUD gauge.
void test_settings_and_region_gating() {
  EXPECT_EQ(ph::parse_bombchu_mode(""), ph::BombchuControlMode::DrawRoute);
  EXPECT_EQ(ph::parse_bombchu_mode("unknown_word"), ph::BombchuControlMode::DrawRoute);
  EXPECT_EQ(ph::parse_bombchu_mode("draw"), ph::BombchuControlMode::DrawRoute);
  EXPECT_EQ(ph::parse_bombchu_mode("drive"), ph::BombchuControlMode::DriveIt);
  EXPECT_EQ(ph::parse_bombchu_mode("  DRIVE  "), ph::BombchuControlMode::DriveIt);

  EXPECT_EQ(std::string(ph::bombchu_mode_to_ini(ph::BombchuControlMode::DrawRoute)), "draw");
  EXPECT_EQ(std::string(ph::bombchu_mode_to_ini(ph::BombchuControlMode::DriveIt)), "drive");
  EXPECT_EQ(ph::parse_bombchu_mode(ph::bombchu_mode_to_ini(ph::BombchuControlMode::DriveIt)),
            ph::BombchuControlMode::DriveIt);

  EXPECT_TRUE(!ph::should_show_bombchu_row(/*is_phantom_hourglass=*/false));
  EXPECT_TRUE(ph::should_show_bombchu_row(/*is_phantom_hourglass=*/true));

  ph::BombchuAddressTable missing{};
  EXPECT_TRUE(!ph::is_bombchu_row_enabled(true, missing));

  ph::BombchuAddressTable valid{};
  valid.touch_mode_addr = 0x027E077C;
  valid.equip_bombchu_start_fn = 0x02199000;
  valid.equip_bombchu_tile_test_fn = 0x02199EF0;
  valid.equip_bombchu_route_ptr = 0x02198D00;
  EXPECT_TRUE(ph::is_bombchu_row_enabled(true, valid));
  EXPECT_TRUE(!ph::is_bombchu_row_enabled(false, valid));

  // HUD gauge visibility & clamping.
  const auto hidden = ph::compute_bombchu_gauge_rect(1280.0f, 720.0f, ph::BombchuDriveState::Idle, 0.5f);
  EXPECT_TRUE(!hidden.visible);
  const auto shown = ph::compute_bombchu_gauge_rect(1280.0f, 720.0f, ph::BombchuDriveState::Running, 0.75f);
  EXPECT_TRUE(shown.visible);
  EXPECT_TRUE(shown.fill_fraction > 0.74f && shown.fill_fraction < 0.76f);
}

}  // namespace

int main() {
  test_directions_camera_and_hysteresis();
  test_route_feeding_and_limits();
  test_lifecycle_and_ammo();
  test_all_termination_conditions();
  test_default_parity_and_touch_fallback();
  test_settings_and_region_gating();

  if (g_failures == 0) {
    std::cout << "ALL BOMBCHU DRIVE TESTS PASSED (6 suites)\n";
    return 0;
  }
  std::cerr << g_failures << " test assertion(s) failed.\n";
  return 1;
}
