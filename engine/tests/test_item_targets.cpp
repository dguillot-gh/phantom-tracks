#include "aim_hint.hpp"
#include "item_aim.hpp"
#include "item_targets.hpp"
#include "last_input.hpp"
#include "one_button.hpp"
#include "target_hud.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

ntr::TargetCandidate make_cand(uint64_t id, float sx, float sy,
                               float dx, float dz,
                               ntr::TargetKind kind = ntr::TargetKind::Enemy) {
    ntr::TargetCandidate c{};
    c.id = id;
    c.screen_x = sx;
    c.screen_y = sy;
    c.world_dx = dx;
    c.world_dz = dz;
    c.dist = std::sqrt(dx * dx + dz * dz);
    c.kind = kind;
    c.on_screen = true;
    c.in_reach = true;
    return c;
}

ntr::TargetInput base_input(ntr::TargetItemKind item = ntr::TargetItemKind::Bow) {
    ntr::TargetInput in{};
    in.mode = ntr::AimMode::Targets;
    in.item = item;
    in.release_supported = true;
    in.item_ready = true;
    in.player_screen_x = 128.0f;
    in.player_screen_y = 96.0f;
    in.facing_x = 0.0f;
    in.facing_z = 1.0f;
    in.dt = 1.0f / 60.0f;
    return in;
}

void test_choosing_nearest_and_ahead() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;

    // Candidate 1: ahead, far (dist 8). Candidate 2: ahead, near (dist 4). Candidate 3: behind, near (dist 3).
    list.push(make_cand(1, 128, 40, 0.0f, 8.0f, ntr::TargetKind::Switch));
    list.push(make_cand(2, 128, 60, 0.0f, 4.0f, ntr::TargetKind::Switch));
    list.push(make_cand(3, 128, 140, 0.0f, -3.0f, ntr::TargetKind::Switch));

    auto in = base_input(ntr::TargetItemKind::Bow);
    eng.update(in, list, hud);
    assert(eng.selected_id() == 2); // Ahead & nearer wins over ahead & far and behind & near.
    assert(hud.visible);
    assert(hud.marker_count == 3);

    // Close living enemy beats nearby switch.
    eng.reset();
    list.clear();
    list.push(make_cand(10, 128, 60, 0.0f, 3.0f, ntr::TargetKind::Switch));
    list.push(make_cand(11, 150, 70, 2.0f, 2.5f, ntr::TargetKind::Enemy));
    eng.update(in, list, hud);
    assert(eng.selected_id() == 11);
}

void test_choosing_sticky_and_disappear_and_none() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;

    // Two nearly equal targets ahead.
    list.push(make_cand(1, 110, 60, -1.0f, 5.0f, ntr::TargetKind::Switch));
    list.push(make_cand(2, 146, 60, 1.0f, 5.05f, ntr::TargetKind::Switch));

    auto in = base_input(ntr::TargetItemKind::Bow);
    eng.update(in, list, hud);
    assert(eng.selected_id() == 1);

    // Slightly swap distances: mark must NOT jump to 2 while 1 is still valid.
    list.items[0].dist = 5.10f;
    list.items[1].dist = 4.95f;
    eng.update(in, list, hud);
    assert(eng.selected_id() == 1);

    // Target 1 disappears -> cleanly selects 2.
    list.clear();
    list.push(make_cand(2, 146, 60, 1.0f, 4.95f, ntr::TargetKind::Switch));
    eng.update(in, list, hud);
    assert(eng.selected_id() == 2);

    // No targets at all -> free aim PassThrough, HUD hidden.
    list.clear();
    auto out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::PassThrough);
    assert(out.in_free_aim);
    assert(!hud.visible);
    assert(eng.selected_id() == 0);
}

void test_hidden_done_unknown_boss_and_lockon() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;

    auto hidden_sw = make_cand(1, 128, 50, 0.0f, 3.0f, ntr::TargetKind::Switch);
    hidden_sw.hidden = true;
    auto done_sw = make_cand(2, 128, 55, 0.0f, 3.0f, ntr::TargetKind::Switch);
    done_sw.done = true;
    auto unknown_obj = make_cand(3, 128, 60, 0.0f, 3.0f, ntr::TargetKind::Unknown);
    auto boss_free = make_cand(4, 128, 65, 0.0f, 3.0f, ntr::TargetKind::Enemy);
    boss_free.free_aim_only = true;
    auto valid_sw = make_cand(5, 160, 80, 4.0f, 4.0f, ntr::TargetKind::Switch);

    list.push(hidden_sw);
    list.push(done_sw);
    list.push(unknown_obj);
    list.push(boss_free);
    list.push(valid_sw);

    auto in = base_input(ntr::TargetItemKind::Bow);
    eng.update(in, list, hud);
    assert(eng.selected_id() == 5);
    assert(hud.marker_count == 1);

    // Lock-on target overrides normal priority.
    auto locked = make_cand(99, 60, 150, -5.0f, -6.0f, ntr::TargetKind::Enemy);
    locked.is_lock_target = true;
    list.push(locked);
    eng.update(in, list, hud);
    assert(eng.selected_id() == 99);

    // Locked on to one that is not among them: no other in its place. Not locked on, or it is there: they all stay.
    const int all = list.count;
    list.only_locked(99);
    assert(list.count == all);
    list.count--;  // (the locked one, put in last)
    list.only_locked(0);
    assert(list.count == all - 1);
    list.only_locked(99);
    assert(list.count == 0);
}

void test_stick_flicks_all_directions_and_hold_free_aim() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;

    // Cross layout: Center(1), Right(2), Left(3), Up(4), Down(5)
    list.push(make_cand(1, 128, 96, 0.0f, 4.0f, ntr::TargetKind::Switch));
    list.push(make_cand(2, 200, 96, 5.0f, 4.0f, ntr::TargetKind::Switch));
    list.push(make_cand(3,  56, 96, -5.0f, 4.0f, ntr::TargetKind::Switch));
    list.push(make_cand(4, 128, 36, 0.0f, 9.0f, ntr::TargetKind::Switch));
    list.push(make_cand(5, 128, 156, 0.0f, -4.0f, ntr::TargetKind::Switch));

    auto in = base_input(ntr::TargetItemKind::Bow);
    eng.update(in, list, hud);
    assert(eng.selected_id() == 1);

    auto flick = [&](float sx, float sy) {
        in.stick_x = sx;
        in.stick_y = sy;
        eng.update(in, list, hud);
        in.stick_x = 0.0f;
        in.stick_y = 0.0f;
        eng.update(in, list, hud);
    };

    flick(1.0f, 0.0f);  assert(eng.selected_id() == 2); // Right
    flick(1.0f, 0.0f);  assert(eng.selected_id() == 2); // Nothing further right -> stays
    flick(-1.0f, 0.0f); assert(eng.selected_id() == 1); // Left back to center
    flick(-1.0f, 0.0f); assert(eng.selected_id() == 3); // Left
    flick(1.0f, 0.0f);  assert(eng.selected_id() == 1); // Center
    flick(0.0f, -1.0f); assert(eng.selected_id() == 4); // Up
    flick(0.0f, 1.0f);  assert(eng.selected_id() == 1); // Down to center
    flick(0.0f, 1.0f);  assert(eng.selected_id() == 5); // Down

    // Keyboard direction key flicks too.
    in.key_up = true;
    eng.update(in, list, hud);
    in.key_up = false;
    eng.update(in, list, hud);
    assert(eng.selected_id() == 1);

    // Holding stick > 0.2s enters free aim, then resting > 0.25s returns.
    in.stick_x = 0.9f;
    in.stick_y = 0.0f;
    in.dt = 0.05f;
    ntr::TargetOutput out{};
    for (int i = 0; i < 6; ++i) { // 0.30s held
        out = eng.update(in, list, hud);
    }
    assert(eng.is_free_aim());
    assert(out.action == ntr::TargetActionKind::PassThrough);
    assert(!hud.visible);

    // Release stick and rest 0.30s -> exits free aim.
    in.stick_x = 0.0f;
    for (int i = 0; i < 6; ++i) {
        out = eng.update(in, list, hud);
    }
    assert(!eng.is_free_aim());
    assert(hud.visible);
}

void test_boomerang_multi_target_and_edge_cases() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;

    // 6 targets laid out left-to-right at y=70 (close enough for 5 targets within 420px).
    for (int i = 1; i <= 6; ++i) {
        list.push(make_cand(static_cast<uint64_t>(i),
                            40.0f + static_cast<float>(i - 1) * 35.0f,
                            70.0f,
                            static_cast<float>(i - 3),
                            4.0f,
                            ntr::TargetKind::Torch));
    }

    auto in = base_input(ntr::TargetItemKind::Boomerang);
    in.max_boomerang_path_px = 500.0f;

    // 1) Single-target tap (press + release).
    eng.update(in, list, hud);
    const uint64_t first_id = eng.selected_id();
    in.use_held = true;
    eng.update(in, list, hud);
    assert(eng.boomerang_queue_count() == 1);
    in.use_held = false;
    auto out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::PolylineStroke);
    assert(out.point_count == 2); // player + 1 target
    assert(out.points[1].id == first_id);

    // 2) Queue 5 targets, attempt 6th (rejected), press B to pop last, release -> 4 targets.
    eng.reset();
    // Move selection to target 1 first.
    list.clear();
    list.push(make_cand(1, 50, 70, 0.0f, 3.0f, ntr::TargetKind::Torch));
    list.push(make_cand(2, 85, 70, 2.0f, 4.0f, ntr::TargetKind::Torch));
    list.push(make_cand(3, 120, 70, 4.0f, 5.0f, ntr::TargetKind::Torch));
    list.push(make_cand(4, 155, 70, 6.0f, 6.0f, ntr::TargetKind::Torch));
    list.push(make_cand(5, 190, 70, 8.0f, 7.0f, ntr::TargetKind::Torch));
    list.push(make_cand(6, 225, 70, 10.0f, 8.0f, ntr::TargetKind::Torch));

    eng.update(in, list, hud);
    assert(eng.selected_id() == 1);

    in.use_held = true;
    eng.update(in, list, hud);
    assert(eng.boomerang_queue_count() == 1);

    auto flick_right = [&]() {
        in.stick_x = 1.0f;
        eng.update(in, list, hud);
        in.stick_x = 0.0f;
        eng.update(in, list, hud);
    };

    flick_right(); assert(eng.boomerang_queue_count() == 2); // 1, 2
    flick_right(); assert(eng.boomerang_queue_count() == 3); // 1, 2, 3
    flick_right(); assert(eng.boomerang_queue_count() == 4); // 1, 2, 3, 4
    flick_right(); assert(eng.boomerang_queue_count() == 5); // 1, 2, 3, 4, 5
    flick_right(); assert(eng.boomerang_queue_count() == 5); // 6th rejected!

    // Same target twice in a row (flick where nothing is) does not duplicate.
    flick_right(); assert(eng.boomerang_queue_count() == 5);

    // B pops last target (5 -> 4).
    in.cancel_pressed = true;
    eng.update(in, list, hud);
    in.cancel_pressed = false;
    assert(eng.boomerang_queue_count() == 4);

    // Target 3 dies while button is held -> pruned cleanly (4 -> 3).
    ntr::TargetList pruned;
    for (int i = 0; i < list.count; ++i) {
        if (list.items[i].id != 3) pruned.push(list.items[i]);
    }
    eng.update(in, pruned, hud);
    assert(eng.boomerang_queue_count() == 3);

    // Release throws through remaining 3 targets in order (1, 2, 4).
    in.use_held = false;
    out = eng.update(in, pruned, hud);
    assert(out.action == ntr::TargetActionKind::PolylineStroke);
    assert(out.point_count == 4); // player + 1 + 2 + 4
    assert(out.points[1].id == 1);
    assert(out.points[2].id == 2);
    assert(out.points[3].id == 4);

    // 3) Path too long rejects next target and flags warning.
    eng.reset();
    in.max_boomerang_path_px = 100.0f;
    in.use_held = false;
    eng.update(in, list, hud); // selects 1 at (50, 70), dist from (128,96) ~ 82.2px <= 100
    in.use_held = true;
    eng.update(in, list, hud);
    assert(eng.boomerang_queue_count() == 1);
    in.stick_x = 1.0f; // flick to 2 at (85, 70): +35px = 117.2px > 100px!
    out = eng.update(in, list, hud);
    assert(out.path_too_long);
    assert(hud.path_too_long_flash);
    assert(eng.boomerang_queue_count() == 1);
}

// The way back over a target in the path goes on to the next one: 1 in the middle, 2 on its left, then 3 on its right.
void test_boomerang_flick_passes_what_is_chosen() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;
    list.push(make_cand(1, 110, 70, 0.0f, 3.0f, ntr::TargetKind::Enemy));
    list.push(make_cand(2, 60, 75, -2.0f, 4.0f, ntr::TargetKind::Enemy));
    list.push(make_cand(3, 200, 65, 5.0f, 5.0f, ntr::TargetKind::Enemy));
    auto in = base_input(ntr::TargetItemKind::Boomerang);
    in.max_boomerang_path_px = 500.0f;
    eng.update(in, list, hud);
    assert(eng.selected_id() == 1);
    in.use_held = true;
    eng.update(in, list, hud);
    for (const float way : {-1.0f, 1.0f}) {
        in.stick_x = way;
        eng.update(in, list, hud);
        in.stick_x = 0.0f;
        eng.update(in, list, hud);
    }
    in.use_held = false;
    const auto out = eng.update(in, list, hud);
    assert(out.point_count == 4);
    assert(out.points[1].id == 1 && out.points[2].id == 2 && out.points[3].id == 3);
}

// Three parts of a boss by direction key: left takes the one most nearly left though another is nearer, left and up the
// other. The stick, and targets that are no boss's, keep the plain rule.
void test_keys_reach_each_boss_part() {
    for (const bool boss : {true, false})
        for (const bool keys : {true, false})
            for (const bool up : {false, true}) {
                ntr::ItemTargetEngine eng;
                ntr::TargetHudState hud;
                ntr::TargetList list;
                list.push(make_cand(1, 199, 103, 0.0f, 3.0f));
                list.push(make_cand(2, 69, 60, -6.0f, 6.0f));
                list.push(make_cand(3, 125, 44, -3.0f, 8.0f));
                for (int i = 0; i < list.count; i++) list.items[i].boss_part = boss;
                auto in = base_input(ntr::TargetItemKind::Boomerang);
                in.max_boomerang_path_px = 500.0f;
                eng.update(in, list, hud);
                assert(eng.selected_id() == 1);
                in.use_held = true;
                eng.update(in, list, hud);
                if (keys) in.key_left = true, in.key_up = up;
                else in.stick_x = -1.0f, in.stick_y = up ? -1.0f : 0.0f;
                eng.update(in, list, hud);
                assert(eng.selected_id() == (boss && keys && !up ? 2u : 3u));
            }
}

// With nothing left that way a flick goes back to one already in the path, as a third visit; a boss's part is in it once.
void test_boomerang_back_to_one_in_the_path() {
    for (const bool boss : {false, true}) {
        ntr::ItemTargetEngine eng;
        ntr::TargetHudState hud;
        ntr::TargetList list;
        list.push(make_cand(1, 110, 70, 0.0f, 3.0f));
        list.push(make_cand(2, 160, 75, 2.0f, 4.0f));
        for (int i = 0; i < list.count; i++) list.items[i].boss_part = boss;
        auto in = base_input(ntr::TargetItemKind::Boomerang);
        in.max_boomerang_path_px = 500.0f;
        eng.update(in, list, hud);
        assert(eng.selected_id() == 1);
        in.use_held = true;
        eng.update(in, list, hud);
        for (const float way : {1.0f, -1.0f}) {
            in.stick_x = way;
            eng.update(in, list, hud);
            in.stick_x = 0.0f;
            eng.update(in, list, hud);
        }
        assert(eng.boomerang_queue_count() == (boss ? 2 : 3));
    }
}

void test_hook_two_posts_and_single_tap() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;

    auto p1 = make_cand(10, 90, 80, -1.0f, 4.0f, ntr::TargetKind::Post);
    p1.can_link_pair = true;
    auto p2 = make_cand(20, 170, 80, 3.0f, 5.0f, ntr::TargetKind::Post);
    p2.can_link_pair = true;
    list.push(p1);
    list.push(p2);

    auto in = base_input(ntr::TargetItemKind::GrappleHook);
    eng.update(in, list, hud);
    assert(eng.selected_id() == 10);

    // Hold use on post 1, flick right to post 2, release -> DragTwoPoints (10 -> 20).
    in.use_held = true;
    eng.update(in, list, hud);
    assert(eng.has_rope_anchor());
    assert(hud.rope_preview);

    in.stick_x = 1.0f;
    eng.update(in, list, hud);
    in.stick_x = 0.0f;
    in.use_held = false;
    auto out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::DragTwoPoints);
    assert(out.point_count == 2);
    assert(out.points[0].id == 10);
    assert(out.points[1].id == 20);

    // Tap on single post (press + release without flicking) -> TapPoint.
    in.use_held = true;
    eng.update(in, list, hud);
    in.use_held = false;
    out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::TapPoint);
    assert(std::fabs(out.x - 170.0f) < 0.01f);
}

void test_passthrough_modes_pointer_and_non_target_items() {
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetList list;
    list.push(make_cand(1, 128, 60, 0.0f, 4.0f, ntr::TargetKind::Enemy));

    // Item-aware -> PassThrough
    auto in = base_input(ntr::TargetItemKind::Bow);
    in.mode = ntr::AimMode::ItemAware;
    auto out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::PassThrough);
    assert(!hud.visible);

    // Classic pointer -> PassThrough
    in.mode = ntr::AimMode::ClassicPointer;
    out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::PassThrough);
    assert(!hud.visible);

    // Mouse / finger active -> PassThrough
    in.mode = ntr::AimMode::Targets;
    in.pointer_active = true;
    out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::PassThrough);
    assert(!hud.visible);
    in.pointer_active = false;

    // Unsupported ROM release -> PassThrough (plays like Item-aware)
    in.release_supported = false;
    out = eng.update(in, list, hud);
    assert(out.action == ntr::TargetActionKind::PassThrough);
    in.release_supported = true;

    // Shovel, Sand, Bombchu -> never target
    for (auto item : {ntr::TargetItemKind::Shovel, ntr::TargetItemKind::Sand, ntr::TargetItemKind::Bombchu}) {
        in.item = item;
        out = eng.update(in, list, hud);
        assert(out.action == ntr::TargetActionKind::PassThrough);
        assert(!hud.visible);
    }

    // Menu/dialogue/cutscene -> HUD suppressed
    in.item = ntr::TargetItemKind::Bow;
    in.ui_blocked = true;
    out = eng.update(in, list, hud);
    assert(!hud.visible);
}

void test_setting_parsing_and_persistence() {
    assert(ntr::parse_aim_mode("") == ntr::AimMode::ItemAware);
    assert(ntr::parse_aim_mode("bogus_value") == ntr::AimMode::ItemAware);
    assert(ntr::parse_aim_mode("item_aware") == ntr::AimMode::ItemAware);
    assert(ntr::parse_aim_mode("classic") == ntr::AimMode::ClassicPointer);
    assert(ntr::parse_aim_mode("targets") == ntr::AimMode::Targets);
    assert(ntr::parse_aim_mode("TARGETS") == ntr::AimMode::Targets);
    assert(ntr::parse_aim_mode("2") == ntr::AimMode::Targets);

    assert(ntr::parse_aim_mode("0") == ntr::AimMode::ItemAware);
    assert(ntr::parse_aim_mode("1") == ntr::AimMode::ClassicPointer);

    // Written as its number, as every version before it did.
    assert(std::string(ntr::aim_mode_to_ini(ntr::AimMode::ItemAware)) == "0");
    assert(std::string(ntr::aim_mode_to_ini(ntr::AimMode::ClassicPointer)) == "1");
    assert(std::string(ntr::aim_mode_to_ini(ntr::AimMode::Targets)) == "2");

    // Round-trip save and load.
    for (auto mode : {ntr::AimMode::ItemAware, ntr::AimMode::ClassicPointer, ntr::AimMode::Targets, ntr::AimMode::OneButton}) {
        const std::string saved = ntr::aim_mode_to_ini(mode);
        assert(ntr::parse_aim_mode(saved) == mode);
        assert(ntr::clamp_aim_mode(static_cast<int>(mode)) == mode);
    }
    assert(ntr::clamp_aim_mode(-1) == ntr::AimMode::ItemAware);
    assert(ntr::clamp_aim_mode(99) == ntr::AimMode::ItemAware);
}

void test_hud_geometry_and_aspect_ratios() {
    ntr::TargetHudState hud{};
    hud.visible = true;
    hud.marker_count = 2;
    hud.markers[0] = {1, 128.0f, 96.0f, 12.0f, ntr::TargetKind::Enemy, true, 1};
    hud.markers[1] = {2, 200.0f, 80.0f, 10.0f, ntr::TargetKind::Switch, false, 0};

    // 4:3, 16:9 (wide_extra=42), 21:9 (wide_extra=96), Portrait (1080x2280 bottom half)
    const ntr::TargetHudViewport vps[] = {
        {0, 0, 800, 600, 0},
        {0, 0, 1920, 1080, 42},
        {0, 0, 2560, 1080, 96},
        {0, 1140, 1080, 810, 0},
    };

    for (const auto& vp : vps) {
        float cx = 0, cy = 0;
        ntr::target_ds_to_window(vp, 128.0f, 96.0f, cx, cy);
        assert(std::fabs(cx - (vp.x + vp.w * 0.5f)) < 1.0f);
        assert(std::fabs(cy - (vp.y + vp.h * 0.5f)) < 1.0f);

        ntr::TargetHudDrawList draw;
        ntr::build_target_hud(hud, vp, draw);
        // 8 quads for 4 corner brackets and 8 for their dark edge + 1 for faint dot + 1 badge bg + >=1 digit quad.
        assert(draw.quads.size() >= 19);
    }

    // Suppressed HUD draws nothing.
    hud.visible = false;
    ntr::TargetHudDrawList empty_draw;
    ntr::build_target_hud(hud, vps[0], empty_draw);
    assert(empty_draw.empty());
}

// ItemAim behind TargetAim, as the games run them.
struct Rig {
    ntr::ItemAim aim;
    ntr::TargetAim targets;
    ntr::AimTuning tune;
    bool aimed = false;

    ntr::AimOut step(ntr::TargetItemKind item, const ntr::TargetList& list, ntr::AimCtx ctx, ntr::AimRaw raw) {
        aimed = targets.step(item, list, false, aim.routing(), aim.pen_down(), tune, ctx, raw);
        return aim.step(ctx, raw, tune);
    }
};

struct ItemRow {
    ntr::TargetItemKind item;
    ntr::AimProfile profile;
    bool throws, needs_mic, hold_charges;
};
constexpr ItemRow kItems[] = {
    {ntr::TargetItemKind::Bow, ntr::AimProfile::Radial, false, false, false},
    {ntr::TargetItemKind::Bomb, ntr::AimProfile::Radial, true, false, false},
    {ntr::TargetItemKind::Whirlwind, ntr::AimProfile::Radial, false, true, false},
    {ntr::TargetItemKind::Boomerang, ntr::AimProfile::Path, false, false, false},
    {ntr::TargetItemKind::Bombchu, ntr::AimProfile::Path, false, false, false},
    {ntr::TargetItemKind::GrappleHook, ntr::AimProfile::Reticle, false, false, false},
    {ntr::TargetItemKind::Whip, ntr::AimProfile::Reticle, false, false, false},
    {ntr::TargetItemKind::Hammer, ntr::AimProfile::Reticle, false, false, true},
    {ntr::TargetItemKind::Shovel, ntr::AimProfile::Reticle, false, false, false},
    {ntr::TargetItemKind::Sand, ntr::AimProfile::Brush, false, false, false},
};

ntr::AimCtx ctx_for(const ItemRow& r) {
    ntr::AimCtx c;
    c.profile = r.profile, c.item = 1, c.item_out = true, c.anchor_valid = true;
    c.throws = r.throws, c.needs_mic = r.needs_mic, c.hold_charges = r.hold_charges;
    return c;
}

void assert_same(const ntr::AimOut& a, const ntr::AimOut& b) {
    assert(a.touch == b.touch && a.blow == b.blow && a.suppress_move == b.suppress_move);
    assert(a.hud.shown == b.hud.shown && a.hud.down == b.hud.down && a.hud.x == b.hud.x && a.hud.y == b.hud.y);
    assert(a.hud.trail == b.hud.trail && a.hud.line == b.hud.line && a.hud.ring == b.hud.ring && a.hud.mark == b.hud.mark);
}

// With no target in reach, and with the items that have none, Targets plays exactly like Item-aware, whatever the input.
void test_no_target_is_item_aware() {
    ntr::TargetList none, one;
    one.push(make_cand(1, 160, 60, 1.0f, 2.0f));
    for (const ItemRow& r : kItems) {
        for (unsigned seed = 1; seed <= 20; seed++) {
            const bool own = ntr::ItemTargetEngine::item_uses_targets(r.item);
            ntr::ItemAim plain;
            Rig rig;
            std::srand(seed);
            ntr::AimRaw raw;
            int pressed = 0;
            for (int f = 0; f < 600; f++) {
                if (std::rand() % 12 == 0) raw.rx = float(std::rand() % 201 - 100) / 100, raw.ry = float(std::rand() % 201 - 100) / 100;
                if (std::rand() % 12 == 0) raw.rx = raw.ry = 0;
                if (std::rand() % 20 == 0) raw.lx = float(std::rand() % 201 - 100) / 100, raw.ly = 0;
                if (std::rand() % 15 == 0) raw.rt = raw.rt > 0 ? 0.0f : 1.0f;
                if (std::rand() % 25 == 0) raw.a_held = !raw.a_held;
                if (std::rand() % 40 == 0) raw.kx = float(std::rand() % 3 - 1), raw.ky = float(std::rand() % 3 - 1);
                if (std::rand() % 50 == 0) raw.lt = raw.lt > 0 ? 0.0f : 1.0f;
                if (std::rand() % 60 == 0) raw.mouse_valid = !raw.mouse_valid;
                raw.b_pressed = std::rand() % 45 == 0;
                raw.mouse_x = float(std::rand() % 256), raw.mouse_y = float(std::rand() % 192);
                raw.mouse_left = raw.mouse_valid && std::rand() % 3 == 0;
                const ntr::AimOut a = plain.step(ctx_for(r), raw, rig.tune);
                const ntr::AimOut b = rig.step(r.item, own ? none : one, ctx_for(r), raw);
                assert(!rig.aimed && !rig.targets.hud().visible);
                assert_same(a, b);
                pressed += a.touch.on;
            }
            assert(pressed > 0);
        }
    }
}

// With one, the pen goes to it: a bow's and a bomb's to the place the game takes for it, not its middle.
void test_the_pen_goes_to_the_target() {
    ntr::TargetList list;
    ntr::TargetCandidate c = make_cand(7, 170, 50, 1.5f, -1.5f);
    c.has_aim = true, c.aim_x = 172, c.aim_y = 60;
    list.push(c);
    for (const ItemRow& r : kItems) {
        if (!ntr::ItemTargetEngine::item_uses_targets(r.item)) continue;
        Rig rig;
        ntr::AimRaw raw;
        for (int f = 0; f < 10; f++) assert(!rig.step(r.item, list, ctx_for(r), raw).touch.on);
        assert(rig.aimed && rig.targets.selected() == 7 && rig.targets.hud().visible);
        raw.a_held = true;
        bool down = false;
        int x = 0, y = 0;
        for (int f = 0; f < 200; f++) {
            if (f == 30) raw.a_held = false;
            const ntr::AimOut o = rig.step(r.item, list, ctx_for(r), raw);
            if (o.touch.on) down = true, x = o.touch.x, y = o.touch.y;
        }
        assert(down && std::abs(x - 172) <= 1 && std::abs(y - 60) <= 1);  // (where it was lifted, or last held)
        assert(!rig.aim.pen_down() && !rig.aim.routing());
    }
}

// One of a boomerang's path that leaves the picture for a moment is still in it; gone for long, it is not.
void test_boomerang_path_keeps_what_hides() {
    for (const int hidden : {25, 80}) {
        ntr::TargetList all, less;
        all.push(make_cand(1, 128, 50, 0.0f, 2.0f));
        all.push(make_cand(2, 200, 50, 3.0f, 2.0f));
        less.push(make_cand(2, 200, 50, 3.0f, 2.0f));
        Rig rig;
        const ItemRow& r = kItems[3];
        ntr::AimRaw raw;
        for (int f = 0; f < 5; f++) rig.step(r.item, all, ctx_for(r), raw);
        assert(rig.targets.selected() == 1);
        raw.rt = 1;
        for (int f = 0; f < 5; f++) rig.step(r.item, all, ctx_for(r), raw);
        for (const float way : {1.0f, -1.0f, 1.0f}) {
            raw.rx = way;
            for (int f = 0; f < 4; f++) rig.step(r.item, all, ctx_for(r), raw);
            raw.rx = 0;
            for (int f = 0; f < 5; f++) rig.step(r.item, all, ctx_for(r), raw);
        }
        for (int f = 0; f < hidden; f++) rig.step(r.item, less, ctx_for(r), raw);
        int marks = 0;
        for (int i = 0; i < rig.targets.hud().marker_count; i++) marks += rig.targets.hud().markers[i].queue_number > 0;
        assert(marks == (hidden < 40 ? 2 : 1));
        raw.rt = 0;
        bool past_first = false, at_second = false;
        for (int f = 0; f < 300; f++) {
            const ntr::AimOut o = rig.step(r.item, less, ctx_for(r), raw);
            if (!o.touch.on) continue;
            past_first |= std::abs(o.touch.x - 128) <= 2 && std::abs(o.touch.y - 50) <= 2;
            at_second |= std::abs(o.touch.x - 200) <= 2 && std::abs(o.touch.y - 50) <= 2;
        }
        assert(at_second && past_first == (hidden < 40));
    }
}

// A boomerang through several: held, flicked to the next, let go; the path begins at Link and passes each in order.
void test_boomerang_path_through_targets() {
    ntr::TargetList list;
    list.push(make_cand(1, 128, 50, 0.0f, 2.0f));
    list.push(make_cand(2, 200, 50, 3.0f, 2.0f));
    Rig rig;
    const ItemRow& r = kItems[3];
    ntr::AimRaw raw;
    for (int f = 0; f < 5; f++) rig.step(r.item, list, ctx_for(r), raw);
    assert(rig.targets.selected() == 1);
    raw.rt = 1;
    for (int f = 0; f < 5; f++) rig.step(r.item, list, ctx_for(r), raw);
    raw.rx = 1;
    for (int f = 0; f < 4; f++) rig.step(r.item, list, ctx_for(r), raw);
    raw.rx = 0;
    for (int f = 0; f < 5; f++) rig.step(r.item, list, ctx_for(r), raw);
    raw.rt = 0;
    int order = 0, last_x = -1, last_y = -1;
    bool first = true;
    for (int f = 0; f < 300; f++) {
        const ntr::AimOut o = rig.step(r.item, list, ctx_for(r), raw);
        if (!o.touch.on) continue;
        if (first) assert(std::abs(o.touch.x - 128) <= 1 && std::abs(o.touch.y - 96) <= 1), first = false;
        if (order == 0 && std::abs(o.touch.x - 128) <= 2 && std::abs(o.touch.y - 50) <= 2) order = 1;
        last_x = o.touch.x, last_y = o.touch.y;
    }
    assert(order == 1 && std::abs(last_x - 200) <= 1 && std::abs(last_y - 50) <= 1);
    assert(!rig.targets.throwing() && !rig.aim.pen_down());
}

// Orbs on the ground, seen from above: 25 pixels to a unit, Link in the middle of the picture. The boomerang's way goes round
// those that are not its next mark, the line shown is the way the pen draws, and no part of it comes near them.
struct Orbs {
    static constexpr float kPx = 25.0f, kLinkX = 40.0f, kLinkZ = -7.0f;  // (where he stands in the world)
    ntr::TargetList list;
    ntr::ItemTargetEngine eng;
    ntr::TargetHudState hud;
    ntr::TargetInput in = base_input(ntr::TargetItemKind::Boomerang);
    ntr::TargetOutput out;
    float link_y;  // on the screen

    explicit Orbs(float at = 150.0f) : link_y(at) {
        in.player_screen_x = 128, in.player_screen_y = link_y, in.facing_z = -1;
        list.link_x = kLinkX, list.link_z = kLinkZ;
        list.ground = [at](float x, float z, float& sx, float& sy) { return sx = 128 + (x - kLinkX) * kPx, sy = at + (z - kLinkZ) * kPx, true; };
    }
    void orb(uint64_t id, float dx, float dz, bool marked = true) {
        ntr::TargetCandidate c = make_cand(id, 128 + dx * kPx, link_y + dz * kPx - 6, dx, dz, ntr::TargetKind::Switch);
        c.has_aim = true, c.aim_x = 128 + dx * kPx, c.aim_y = link_y + dz * kPx;  // (its mark sits higher than the pen goes)
        if (marked) list.push(c);
        list.push_in_way(id, dx, dz);
    }
    void step() { out = eng.update(in, list, hud); }
    void hold() { step(), in.use_held = true, step(); }
    void flick(float x, float y = 0) { in.stick_x = x, in.stick_y = y, step(), in.stick_x = in.stick_y = 0, step(); }
    void back() { in.cancel_pressed = true, step(), in.cancel_pressed = false, step(); }
    // The line shown, then let go: the pen's way is the very same.
    void let_go(std::initializer_list<uint64_t> marks) {
        const ntr::TargetHudState shown = hud;
        in.use_held = false, step();
        assert(out.action == ntr::TargetActionKind::PolylineStroke && out.point_count == shown.path_count);
        std::vector<uint64_t> met;
        for (int i = 0; i < out.point_count; i++) {
            const ntr::TargetPoint &a = out.points[i], &b = shown.path_points[i];
            assert(a.x == b.x && a.y == b.y && a.id == b.id && a.x >= 2 && a.x <= 253 && a.y >= 2 && a.y <= 189);
            if (a.id) met.push_back(a.id);
        }
        assert(met == std::vector<uint64_t>(marks));
    }
    float nearest(uint64_t id) const {  // (units) to any part of the way that does not end there
        float x = 0, y = 0, best = 1e9f;
        for (int i = 0; i < list.in_way_count; i++)
            if (list.in_way[i].id == id) x = 128 + list.in_way[i].x * kPx, y = link_y + list.in_way[i].z * kPx;
        for (int i = 0; i + 1 < out.point_count; i++)
            if (out.points[i].id != id && out.points[i + 1].id != id)
                best = std::min(best, ntr::throw_way::to_segment(x, y, out.points[i].x, out.points[i].y, out.points[i + 1].x, out.points[i + 1].y) / kPx);
        return best;
    }
};
constexpr float kClearOf = 0.84f;  // units: the boomerang and an orb strike each other at 0.65

void test_boomerang_way_round_orbs() {
    const auto row = [](Orbs& o) { for (int i = 0; i < 5; i++) o.orb(uint64_t(i + 1), float(i - 2) * 2, -4); };
    {  // the row as in the game: the 2nd, the 4th, the 1st, the 3rd and the 5th
        Orbs o;
        row(o);
        o.hold();  // (the one in front of him)
        assert(o.eng.selected_id() == 3);
        o.eng.reset(), o.in.use_held = false;
        o.step(), o.flick(-1), o.in.use_held = true, o.step();
        assert(o.eng.selected_id() == 2);
        o.flick(1);
        assert(o.eng.selected_id() == 3 && o.eng.boomerang_queue_count() == 2 && o.hud.path_count == 3);
        o.back();
        assert(o.eng.selected_id() == 2 && o.eng.boomerang_queue_count() == 1);
        o.flick(1);  // (past the one taken off, and round it)
        assert(o.eng.selected_id() == 4 && o.eng.boomerang_queue_count() == 2 && o.hud.path_count > 3);
        o.flick(-1);
        assert(o.eng.selected_id() == 3);
        o.back(), o.flick(-1);  // (past the 2nd as well: it is marked already)
        assert(o.eng.selected_id() == 1 && o.eng.boomerang_queue_count() == 3);
        o.flick(1);
        assert(o.eng.selected_id() == 3 && o.eng.boomerang_queue_count() == 4);
        o.flick(1);
        assert(o.eng.selected_id() == 5 && o.eng.boomerang_queue_count() == 5 && !o.hud.path_too_long_flash);
        o.let_go({2, 4, 1, 3, 5});
        for (uint64_t id = 1; id <= 5; id++) assert(o.nearest(id) >= kClearOf);
        for (int i = 1; i < o.out.point_count; i++) assert(o.out.points[i].y > o.link_y - 4 * Orbs::kPx - 1);  // (on his side)
    }
    {  // nothing in between: straight, as ever
        Orbs o;
        row(o);
        o.hold(), o.flick(1), o.flick(1);
        assert(o.hud.path_count == 4);
        o.let_go({3, 4, 5});
    }
    {  // two in between; one of them off the picture or lit already, no mark on it
        Orbs o;
        for (const float x : {-3.0f, 3.0f}) o.orb(x < 0 ? 1 : 4, x, -4);
        o.orb(2, -1, -4, false), o.orb(3, 1, -4, false);
        o.step(), o.flick(-1), o.in.use_held = true, o.step(), o.flick(1);
        assert(o.eng.boomerang_queue_count() == 2 && o.hud.path_count > 3);
        o.let_go({o.hud.path_points[1].id, o.hud.path_points[o.hud.path_count - 1].id});
        assert(o.nearest(2) >= kClearOf && o.nearest(3) >= kClearOf);
    }
    {  // close together, side by side: passed as far off as its neighbour, the mark itself, allows
        Orbs o;
        o.orb(1, -1, -4), o.orb(2, 0, -4), o.orb(3, 1, -4);
        o.hold();
        assert(o.eng.selected_id() == 2);
        o.flick(-1), o.back(), o.back();
        o.eng.reset(), o.in.use_held = false, o.step(), o.flick(-1), o.in.use_held = true, o.step(), o.flick(1), o.back(), o.flick(1);
        assert(o.hud.path_count > 3);
        o.let_go({1, 3});
        assert(o.nearest(2) >= kClearOf);
    }
    {  // one between Link and the mark
        Orbs o;
        o.orb(1, 0, -2, false), o.orb(2, 0, -4);
        o.hold();
        assert(o.hud.path_count > 2);
        o.let_go({2});
        assert(o.nearest(1) >= kClearOf);
    }
    {  // a row at the picture's lower edge, no room on that side: round the other one, and never off the picture
        Orbs o(180);
        o.orb(1, -4, 0), o.orb(2, -2, 0, false), o.orb(3, 2, 0);
        o.in.player_screen_y = 180;
        o.step(), o.flick(-1), o.in.use_held = true, o.step();
        o.let_go({1});
        assert(o.nearest(2) >= kClearOf);
        for (int i = 1; i < o.out.point_count; i++) assert(o.out.points[i].y <= 187 && (o.out.points[i].id || o.out.points[i].y < 170));
    }
    for (int turn = 0; turn < 12; turn++) {  // no way round (a whole ring of them, however it lies): straight, and shown so
        Orbs o;
        const float by = float(turn) * 0.0436f;
        o.orb(1, 0, -4);
        for (int i = 0; i < 12; i++) o.orb(uint64_t(10 + i), 1.6f * std::cos(float(i) * 0.5236f + by), -4 + 1.6f * std::sin(float(i) * 0.5236f + by), false);
        o.hold();
        assert(o.hud.path_count == 2);
        o.let_go({1});
    }
    {  // longer than the game keeps: the next mark is not taken, and the line says so
        Orbs o;
        for (int i = 0; i < 2; i++) o.orb(uint64_t(i + 1), i ? 4.8f : -4.8f, -5);
        o.step(), o.flick(-1), o.in.use_held = true, o.step();
        o.flick(1), o.flick(-1);
        assert(o.eng.boomerang_queue_count() == 3 && !o.hud.path_too_long_flash);  // (26 units, 650 pixels)
        o.flick(1);
        assert(o.eng.boomerang_queue_count() == 3 && o.hud.path_too_long_flash);
        o.let_go({o.hud.path_points[1].id, o.hud.path_points[2].id, o.hud.path_points[3].id});
    }
    {  // any row of orbs, any two of them: never near another, or straight
        for (int gap = 4; gap <= 12; gap++)
            for (int a = 0; a < 5; a++)
                for (int b = 0; b < 5; b++) {
                    ntr::WayBlock w[5];
                    for (int i = 0; i < 5; i++) w[i] = {float(i - 2) * float(gap) * 0.25f, -4, uint64_t(i + 1)};
                    const ntr::WayPoint t[2] = {{w[a].x, w[a].z, w[a].id}, {w[b].x, w[b].z, w[b].id}};
                    if (a == b) continue;
                    const ntr::ThrowWay way = ntr::throw_way::plan(t, 2, w, 5, [](float, float) { return true; });
                    assert(way.clear && way.count >= 2 && way.count < 10 && way.p[way.count - 1].id == t[1].id);
                    float x = 0, z = 0;
                    uint64_t from = 0, leg = t[0].id;
                    for (int i = 0; i < way.count; i++) {
                        for (const ntr::WayBlock& k : w)
                            if (k.id != from && k.id != leg) assert(ntr::throw_way::to_segment(k.x, k.z, x, z, way.p[i].x, way.p[i].z) >= 0.84f);
                        x = way.p[i].x, z = way.p[i].z;
                        if (way.p[i].id) from = way.p[i].id, leg = t[1].id;
                    }
                }
    }
}

// A throw with no orb in it, meant or in the way, is what it was: the same points, no longer than before, and B takes a mark off
// without the next flick going past it. Orbs elsewhere in the room change nothing.
void test_boomerang_without_orbs_as_ever() {
    for (const bool room_has_orbs : {false, true}) {
        Orbs a, b;
        b.list.ground = nullptr;  // (the way as it was: straight, measured on the screen)
        for (Orbs* o : {&a, &b}) {
            for (int i = 0; i < 4; i++) {
                const float dx = float(i) * 1.2f - 1.8f;
                ntr::TargetCandidate c = make_cand(uint64_t(i + 1), 128 + dx * Orbs::kPx, o->link_y - 4 * Orbs::kPx - 6, dx, -4, ntr::TargetKind::Enemy);
                c.has_aim = true, c.aim_x = c.screen_x, c.aim_y = c.screen_y + 6;
                o->list.push(c);
            }
            if (room_has_orbs && o == &a) o->orb(50, -4, 1, false), o->orb(51, 4, 1, false);
            o->hold();
            for (int k = 0; k < 12; k++) {
                if (k % 5 == 3) o->back();
                o->flick(k % 4 < 2 ? 1.0f : -1.0f);
            }
        }
        assert(a.hud.path_count == b.hud.path_count && a.eng.selected_id() == b.eng.selected_id() && a.eng.boomerang_queue_count() == b.eng.boomerang_queue_count());
        a.in.use_held = b.in.use_held = false, a.step(), b.step();
        assert(a.out.point_count == b.out.point_count && a.out.point_count > 1);
        for (int i = 0; i < a.out.point_count; i++)
            assert(a.out.points[i].x == b.out.points[i].x && a.out.points[i].y == b.out.points[i].y && a.out.points[i].id == b.out.points[i].id && !a.out.points[i].bend);
    }
    Orbs o;  // (taken off and the same flick again: the same one)
    for (int i = 0; i < 3; i++) o.list.push(make_cand(uint64_t(i + 1), 78 + float(i) * 50, 50, float(i - 1) * 2, -4, ntr::TargetKind::Enemy));
    o.orb(50, -4, 1, false);
    o.step(), o.flick(-1), o.in.use_held = true, o.step(), o.flick(1);
    assert(o.eng.selected_id() == 2);
    o.back(), o.flick(1);
    assert(o.eng.selected_id() == 2);
}

// The pen, frame by frame: it goes through every corner of the way, and the bends stay where they are in the world while the
// picture moves under them.
void test_boomerang_pen_round_orbs() {
    for (const float pan : {0.0f, 0.6f}) {
        Rig rig;
        const ItemRow& r = kItems[3];
        float shift = 0;
        const ntr::AimCtx at = ctx_for(r);
        ntr::TargetList list;
        const auto see = [&] {
            const float ox = at.anchor_x - shift, oy = at.anchor_y;
            list.clear();
            list.ground = [ox, oy](float x, float z, float& sx, float& sy) { return sx = ox + x * 25, sy = oy + z * 25, true; };
            for (int i = 0; i < 3; i++) {
                const float dx = float(i - 1) * 2;
                if (i != 1) list.push(make_cand(uint64_t(i + 1), ox + dx * 25, oy - 50, dx, -2, ntr::TargetKind::Switch));
                list.push_in_way(uint64_t(i + 1), dx, -2);
            }
        };
        ntr::AimRaw raw;
        const auto run = [&](int frames) {
            for (int f = 0; f < frames; f++) {
                see();
                ntr::AimCtx c = ctx_for(r);
                c.anchor_x -= shift;
                rig.step(r.item, list, c, raw);
            }
        };
        run(5);
        const bool left = rig.targets.selected() == 1;
        raw.rt = 1, run(5), raw.rx = left ? 1.0f : -1.0f, run(4), raw.rx = 0, run(5);
        const ntr::TargetHudState shown = rig.targets.hud();
        assert(shown.path_count >= 4 && shown.path_points[2].bend);
        raw.rt = 0;
        int corner = 0;
        bool drawn = false;
        for (int f = 0; f < 300; f++) {
            see();
            ntr::AimCtx c = ctx_for(r);
            c.anchor_x -= shift;
            const ntr::AimOut o = rig.step(r.item, list, c, raw);
            if (!o.touch.on) continue;
            drawn = true;
            const float x = float(o.touch.x) + shift, y = float(o.touch.y);  // (in the picture as it was)
            if (corner < shown.path_count && std::hypot(x - shown.path_points[corner].x, y - shown.path_points[corner].y) <= 2.5f) corner++;
            assert(std::hypot(x - at.anchor_x, y - (at.anchor_y - 50)) >= 0.75f * 25);  // (the orb in the middle)
            shift += pan;
        }
        assert(drawn && corner == shown.path_count && !rig.targets.throwing() && !rig.aim.pen_down());
    }
}

// Orbs above the picture, as from where the player stands in Snowdrift Station: marked all the same, and the pen waits at the
// edge, on the straight way there, while the camera comes after it. A camera that stays where it is does not hold it for ever.
void test_boomerang_past_the_edge() {
    for (const float pan : {1.5f, 0.0f}) {
        Rig rig;
        const ItemRow& r = kItems[3];
        float down = 0;  // (what the picture has moved)
        const ntr::AimCtx at = ctx_for(r);
        const float row = (-6 - at.anchor_y) / 25;  // units
        ntr::TargetList list;
        const auto see = [&] {
            const float ox = at.anchor_x, oy = at.anchor_y + down;
            list.clear();
            list.ground = [ox, oy](float x, float z, float& sx, float& sy) { return sx = ox + x * 25, sy = oy + z * 25, true; };
            for (int i = 0; i < 3; i++) {
                const float dx = float(i - 1) * 2;
                ntr::TargetCandidate c = make_cand(uint64_t(i + 1), ox + dx * 25, std::max(12.0f, oy + row * 25), dx, row, ntr::TargetKind::Switch);
                c.has_aim = true, c.aim_x = ox + dx * 25, c.aim_y = oy + row * 25, c.at_edge = c.aim_y < 4;
                if (i != 1) list.push(c);
                list.push_in_way(uint64_t(i + 1), dx, row);
            }
        };
        ntr::AimRaw raw;
        const auto step = [&] {
            see();
            ntr::AimCtx c = ctx_for(r);
            c.anchor_y += down;
            return rig.step(r.item, list, c, raw);
        };
        const auto run = [&](int frames) { for (int f = 0; f < frames; f++) step(); };
        run(5);
        const bool left = rig.targets.selected() == 1;
        raw.rt = 1, run(5), raw.rx = left ? 1.0f : -1.0f, run(4), raw.rx = 0, run(5);
        const ntr::TargetHudState shown = rig.targets.hud();
        assert(shown.path_count >= 4 && shown.path_points[1].id && shown.path_points[shown.path_count - 1].id);
        raw.rt = 0;
        int corner = 0, frames = 0;
        float px = at.anchor_x, py = at.anchor_y;
        for (int f = 0; f < 400; f++) {
            const ntr::AimOut o = step();
            if (!o.touch.on) continue;
            frames++;
            const float x = float(o.touch.x), y = float(o.touch.y) - down;  // (in the picture as it was)
            if (pan > 0) {
                float off = 1e9f;
                for (int i = 0; i + 1 < shown.path_count; i++)
                    off = std::min(off, ntr::throw_way::to_segment(x, y, shown.path_points[i].x, shown.path_points[i].y, shown.path_points[i + 1].x, shown.path_points[i + 1].y));
                assert(off <= 3.0f && std::hypot(x - px, y - py) <= 24);  // (the line shown, and no leaps)
            }
            px = x, py = y;
            if (corner < shown.path_count && std::hypot(x - shown.path_points[corner].x, y - shown.path_points[corner].y) <= 2.5f) corner++;
            if (o.touch.y < 40) down += pan;
        }
        assert(frames > 0 && frames < 200 && !rig.targets.throwing() && !rig.aim.pen_down());
        if (pan > 0) assert(corner == shown.path_count);
    }
    {  // one in the picture is marked before one that is not, whichever way he faces
        Orbs o;
        o.orb(1, 0, -7), o.orb(2, 0, 1);
        o.list.items[0].at_edge = true;
        o.hold();
        assert(o.eng.selected_id() == 2);
    }
}

// The games' side, as their code does it, on the ground: the pen is read every other frame and the path kept from it, at most
// 64 points (Spirit Tracks: the way filled in with steps of half a unit; Phantom Hourglass: the pen's own points, none nearer
// than that to the last); the boomerang flies half a unit a step to each point in turn, and on to the next from 0.3 off.
struct Flight {
    std::vector<ntr::WayPoint> path, flown;
    void pen(float x, float z, bool fills) {
        if (path.empty()) return path.push_back({x, z});
        const float dx = x - path.back().x, dz = z - path.back().z, d = std::hypot(dx, dz);
        if (d < 0.5f) return;
        if (!fills && path.size() < 64) path.push_back({x, z});
        const ntr::WayPoint from = path.back();
        if (fills)
            for (int i = 1; i <= int(d / 0.5f) && path.size() < 64; i++) path.push_back({from.x + dx / d * 0.5f * float(i), from.z + dz / d * 0.5f * float(i)});
    }
    void fly() {
        ntr::WayPoint at = path[0];
        flown.push_back(at);
        for (size_t to = 0; flown.size() < 400;) {
            const auto off = [&] { return std::hypot(path[to].x - at.x, path[to].z - at.z); };
            if (off() <= 0.3f && ++to == path.size()) return;
            const float d = std::max(off(), 0.001f);
            at.x += (path[to].x - at.x) / d * 0.5f, at.z += (path[to].z - at.z) / d * 0.5f;
            flown.push_back(at);
        }
        assert(false);  // (it never got there)
    }
};

// Five orbs in a row, struck in any order that skips some: as shown, so it flies, and nothing but the marks is struck before
// its turn.
void test_boomerang_flight_is_the_line() {
    const float kPx = 27.0f, kLinkX = 128, kLinkY = 160;
    const std::vector<std::vector<int>> orders = {{0, 2, 4, 1, 3}, {1, 3}, {3, 1}, {0, 4}, {4, 2, 0}, {2, 0, 3}, {1, 2, 3}};
    for (const auto& order : orders)
        for (const bool fills : {true, false})
            for (const int phase : {0, 1}) {
                ntr::ThrowWay way;
                ntr::WayPoint to[5];
                ntr::WayBlock row[5];
                for (int i = 0; i < 5; i++) row[i] = {float(i - 2) * 2, -4, uint64_t(i + 1)};
                for (size_t i = 0; i < order.size(); i++) to[i] = {row[order[i]].x, row[order[i]].z, row[order[i]].id};
                way = ntr::throw_way::plan(to, int(order.size()), row, 5, [](float x, float z) { return std::abs(x) < 4.5f && z < 1; });
                assert(way.clear && way.length < ntr::kLongestThrow);
                ntr::ItemAim aim;
                ntr::AimCtx c = ctx_for(kItems[3]);
                c.anchor_x = kLinkX, c.anchor_y = kLinkY, c.target = c.lock = true, c.route = way.count;
                for (int i = 0; i < way.count; i++) c.route_x[i] = kLinkX + way.p[i].x * kPx, c.route_y[i] = kLinkY + way.p[i].z * kPx;
                Flight f;
                for (int k = 0; k < 400; k++) {
                    const ntr::AimOut o = aim.step(c, {}, {});
                    if (!aim.routing()) c.route = 0;
                    if (o.touch.on && k % 2 == phase) f.pen((float(o.touch.x) - kLinkX) / kPx, (float(o.touch.y) - kLinkY) / kPx, fills);
                }
                assert(f.path.size() > 4 && f.path.size() < 64);
                f.fly();
                size_t next = 0;
                float worst = 0;
                for (const ntr::WayPoint& p : f.flown) {
                    float x = 0, z = 0, off = 1e9f;
                    for (int i = 0; i < way.count; i++) off = std::min(off, ntr::throw_way::to_segment(p.x, p.z, x, z, way.p[i].x, way.p[i].z)), x = way.p[i].x, z = way.p[i].z;
                    worst = std::max(worst, off);
                    for (const ntr::WayBlock& b : row) {
                        if (std::hypot(p.x - b.x, p.z - b.z) > 0.65f) continue;  // (struck)
                        if (next < order.size() && row[order[next]].id == b.id) next++;
                        else assert(next > 0 && row[order[next - 1]].id == b.id);  // (the last one, not left yet)
                    }
                }
                assert(next == order.size());
                if (worst > 0.3f) std::printf("off the line by %.2f (fills %d, phase %d, first %d)\n", worst, fills, phase, order[0]);
                assert(worst <= 0.3f);
            }
}

// The one button (one_button.hpp) before Targets and ItemAim, as the games run them.
struct OneRig {
    Rig rig;
    ntr::OneButton one;
    ntr::OneButton::In in;
    ntr::AimRaw raw;  // the sticks and keys
    ItemRow row;
    ntr::TargetList list;
    bool was = false, was_b = false, ready = false, b = false;
    int downs = 0, x = -1, y = -1;  // times the pen went down, and where it was last
    bool pen = false, lock = false;  // (locked on to something, its middle at lx, ly)
    float lx = 0, ly = 0;
    int late = 0, since = 0;  // the item is in his hands this many frames after it is asked for
    int kept = 0;  // frames the item stayed ready since the pen was up: the game throws a boomerang 10 frames after it

    explicit OneRig(const ItemRow& r) : row(r) { in.on = in.free = true, in.way = ntr::OneButton::way_of(r.profile, r.throws), in.path = r.profile == ntr::AimProfile::Path; }
    void run(bool held, int frames) {
        for (int f = 0; f < frames; f++) {
            in.held = held, in.pressed = held && !was, was = held;
            in.b_held = b, in.b_pressed = b && !was_b, was_b = b;
            in.busy = rig.aim.pen_down() || rig.aim.routing() || rig.targets.throwing();
            in.takes_back = rig.targets.takes_back(), in.by_hand = rig.targets.by_hand();
            ready = one.step(in).ready;
            since = ready ? since + 1 : 0;
            if (!ready) {
                rig.aim.reset(), rig.targets.reset(), pen = false;
                continue;
            }
            ntr::AimRaw r = raw;
            if (one.drop()) rig.aim.reset(), rig.targets.reset(), pen = false;
            rig.targets.set_one_button(one.active());
            one.shape(r);
            ntr::AimCtx c = ctx_for(row);
            c.stand = one.stands(), c.item_out = since > late;
            if (lock) c.lock = true, c.lock_x = lx, c.lock_y = ly;
            const ntr::AimOut o = rig.step(row.item, list, c, r);
            if (o.touch.on) downs += !pen, x = o.touch.x, y = o.touch.y;
            pen = o.touch.on, kept = pen ? 0 : kept + 1;
        }
    }
    bool at(int tx, int ty, int off = 1) const { return std::abs(x - tx) <= off && std::abs(y - ty) <= off; }
};

void test_one_button_tap_hold_and_back() {
    for (const ItemRow& r : kItems) {
        if (!ntr::ItemTargetEngine::item_uses_targets(r.item)) continue;
        ntr::TargetList two;
        two.push(make_cand(1, 128, 50, 0.0f, 2.0f));
        two.push(make_cand(2, 200, 50, 3.0f, 2.0f));
        {  // a tap, Link running (the stick out since before): at the first mark, once, R kept down until then, and it ends
            OneRig g(r);
            g.list = two, g.raw.lx = 1.0f;
            g.run(true, 2);
            assert(g.ready);
            g.run(false, 200);
            assert(g.downs == 1 && g.at(128, 50) && !g.ready && !g.one.active() && g.kept >= 14);
        }
        for (const bool left : {true, false}) {  // held, one flick of either stick, let go
            OneRig g(r);
            g.list = two;
            g.run(true, 30);
            assert(g.ready && g.one.aiming());
            (left ? g.raw.lx : g.raw.rx) = 1.0f;
            g.run(true, 5);
            g.raw.lx = g.raw.rx = 0;
            g.run(true, 20);
            assert(g.rig.targets.selected() == 2);
            g.run(false, 200);
            assert(g.downs == 1 && g.at(200, 50) && !g.ready);
        }
        {  // B: put away unused, whatever is pressed after it until the button is up
            OneRig g(r);
            g.list = two;
            g.run(true, 5);
            const int before = g.downs;
            g.b = true;
            g.run(true, 1), g.b = false, g.run(true, 1), g.b = true;
            g.run(true, 40);
            assert(!g.ready && !g.one.active() && g.downs == before);
            g.run(false, 40);
            assert(g.downs == before);
            g.b = false;
            g.run(false, 2), g.run(true, 2), g.run(false, 200);
            assert(g.downs == before + 1);
        }
        {  // a conversation: away at once, and nothing more
            OneRig g(r);
            g.list = two;
            g.run(true, 5);
            g.in.stop = true;
            g.run(true, 1);
            assert(!g.ready);
            g.in.stop = false;
            g.run(true, 30), g.run(false, 60);
            assert(!g.ready && g.downs == 0);
        }
        {  // Item ready: Toggle - nothing held
            OneRig g(r);
            g.list = two, g.in.toggle = true;
            g.run(true, 3), g.run(false, 60);
            assert(g.ready && g.rig.targets.selected() == 1);
            g.run(true, 3), g.run(false, 200);
            assert(g.downs == 1 && g.at(128, 50) && !g.ready);
        }
        {  // nothing to hit: used all the same, ahead of Link (he faces up)
            OneRig g(r);
            g.run(true, 2), g.run(false, 200);
            assert(g.downs == 1 && g.y < 96 && std::abs(g.x - 128) <= 1 && !g.ready);
        }
    }
}

// A finger or the stylus used the item with the button held: letting go only puts it away. One on the picture since before
// (Link walked with it) is no use of it.
void test_one_button_after_a_finger() {
    for (const ItemRow& r : kItems) {
        if (!ntr::ItemTargetEngine::item_uses_targets(r.item)) continue;
        for (const bool before : {false, true}) {
            OneRig g(r);
            g.list.push(make_cand(1, 128, 50, 0.0f, 2.0f));
            g.in.touch = before;
            g.run(true, 30);
            const int downs = g.downs;  // (a drawn bow: down already)
            g.in.touch = true, g.run(true, 20);
            assert(before || !g.one.aiming());
            g.in.touch = false, g.run(true, 20);
            assert(g.ready && g.downs == downs);
            g.run(false, 200);
            assert(!g.ready && !g.one.active());
            assert(before ? g.at(128, 50) : g.downs == downs);
        }
    }
}

// L and R are the same button: the first one pressed has the item until it is up, the other one is not seen by anyone.
void test_one_button_left_and_right() {
    constexpr uint32_t kL = 0x200, kR = 0x100, kA = 1;
    struct Pad {
        ntr::OneButton one;
        ntr::ItemButtons keys{kL, kR};
        ntr::OneButton::In in;
        uint32_t last = 0, held = 0, pressed = 0;
        bool ready = false;
        Pad() { in.on = in.free = true, in.way = ntr::OneButton::Way::Held; }
        void run(uint32_t now, int frames) {
            for (int f = 0; f < frames; f++) {
                held = now, pressed = now & ~last, last = now;
                keys.take(held, pressed, one.busy(), in.held, in.pressed);
                const auto out = one.step(in);
                keys.hide(out.mine, one.busy(), held, pressed), ready = out.ready;
                assert(!out.mine || !(held & (kL | kR)));
            }
        }
    };
    for (const auto& [a, b] : {std::pair{kL, kR}, std::pair{kR, kL}}) {
        {  // either alone: out while held, used as it is let go
            Pad p;
            p.run(a, 40);
            assert(p.ready && p.one.aiming() && p.keys.left() == (a == kL));
            p.run(0, 1);
            assert(p.ready && !p.one.aiming());
            p.run(0, 200);
            assert(!p.ready);
        }
        {  // the other pressed meanwhile: nothing; held on after the throw, still nothing until it is up
            Pad p;
            p.run(a, 30), p.run(a | b | kA, 5);
            assert(p.one.aiming() && p.keys.left() == (a == kL) && p.held == kA);
            p.run(b, 1);
            assert(!p.one.aiming());
            p.run(b, 300);
            assert(!p.ready && p.held == 0);
            p.run(0, 1), p.run(b, 30);
            assert(p.one.aiming() && p.keys.left() == (b == kL));
        }
        {  // put away with B: the other does not bring it out again until the first is up
            Pad p;
            p.run(a, 30);
            p.in.b_held = p.in.b_pressed = true, p.run(a, 1), p.in.b_held = p.in.b_pressed = false;
            p.run(a | b, 30);
            assert(!p.ready && p.held == 0);
            p.run(b, 30);
            assert(!p.ready && p.held == 0);
            p.run(0, 1), p.run(b, 30);
            assert(p.ready);
        }
        {  // Item ready: Toggle - a press of either aims, the next of either uses
            Pad p;
            p.in.toggle = true;
            p.run(a, 3), p.run(0, 40);
            assert(p.one.aiming());
            p.run(b, 3);
            assert(!p.one.aiming());
            p.run(0, 200);
            assert(!p.ready);
        }
        {  // no item to aim (a flute, a menu, a vehicle): both are the game's
            Pad p;
            p.in.way = ntr::OneButton::Way::None;
            p.run(a, 5);
            assert(!p.ready && p.held == a);
            p.run(a | b, 5);
            assert(p.held == (a | b));
        }
    }
}

void test_one_button_uses_again_with_rt() {
    for (const ItemRow& r : kItems) {
        if (!ntr::ItemTargetEngine::item_uses_targets(r.item)) continue;
        OneRig g(r);
        g.list.push(make_cand(1, 128, 50, 0.0f, 2.0f));
        g.run(true, 40);
        for (int i = 0; i < 3; i++) {
            g.in.use = true, g.run(true, 20);
            g.in.use = false, g.run(true, 70);
        }
        const int downs = g.downs;
        assert(downs >= 3 && g.ready);
        g.run(false, 100);  // (it only puts it away)
        assert(g.downs == downs && !g.ready);
    }
}

void test_one_button_boomerang() {
    const ItemRow& r = kItems[3];
    ntr::TargetList three;
    three.push(make_cand(1, 128, 50, 0.0f, 2.0f));
    three.push(make_cand(2, 180, 50, 2.0f, 2.0f));
    three.push(make_cand(3, 230, 50, 4.0f, 2.0f));
    {  // two flicks, the last one off again with B, let go
        OneRig g(r);
        g.list = three;
        g.run(true, 30);
        for (int i = 0; i < 2; i++) g.raw.rx = 1, g.run(true, 6), g.raw.rx = 0, g.run(true, 10);
        assert(g.rig.targets.selected() == 3 && g.rig.targets.chaining());
        g.b = true, g.run(true, 2), g.b = false, g.run(true, 5);
        assert(g.ready && g.rig.targets.selected() == 2);
        g.run(false, 200);
        assert(g.downs == 1 && g.at(180, 50) && !g.ready && g.kept >= 14);
    }
    {  // the stick kept out goes on to the next ones
        OneRig g(r);
        g.list = three;
        g.run(true, 30);
        g.raw.lx = 1, g.run(true, 60), g.raw.lx = 0, g.run(true, 5);
        assert(g.rig.targets.selected() == 3);
        g.run(false, 200);
        assert(g.downs == 1 && g.at(230, 50) && g.kept >= 14);
    }
    {  // all taken off: nothing is thrown, and B again puts it away
        OneRig g(r);
        g.list = three;
        g.run(true, 30);
        g.b = true, g.run(true, 2), g.b = false, g.run(true, 5);
        assert(g.ready);
        OneRig h = g;
        h.run(false, 100);
        assert(h.downs == 0 && !h.ready);
        g.b = true, g.run(true, 2);
        assert(!g.ready);
    }
    {  // nothing that way: the stick kept out draws the path by hand, let go throws it
        OneRig g(r);
        g.list = three;
        g.run(true, 30);
        g.raw.ry = 1, g.run(true, 40);
        assert(!g.rig.aimed && g.pen);
        g.raw.ry = 0, g.run(true, 5), g.run(false, 100);
        assert(g.downs == 1 && g.y > 110 && !g.ready && g.kept >= 14);
        OneRig h(r);  // (B takes such a path back: the marks again)
        h.list = three;
        h.run(true, 30);
        h.raw.ry = 1, h.run(true, 40), h.raw.ry = 0, h.run(true, 5);
        h.b = true, h.run(true, 2), h.b = false, h.run(true, 40);
        assert(h.ready && !h.pen && h.rig.targets.chaining());
        h.run(false, 200);
        assert(h.at(128, 50) && !h.ready);
    }
}

// A tap with nothing marked goes straight ahead of him; locked on to something the pen does not reach, that way to the edge.
void test_one_button_boomerang_at_lock() {
    const ItemRow& r = kItems[3];
    const ntr::AimCtx c = ctx_for(r);
    const auto tap = [&](OneRig& g) { g.run(true, 2), g.run(false, 200); };
    OneRig ahead(r);
    tap(ahead);
    assert(ahead.downs == 1 && !ahead.ready);
    for (const auto& [lx, ly] : {std::pair{-60.0f, 170.0f}, {310.0f, 60.0f}, {60.0f, 300.0f}, {40.0f, 150.0f}, {200.0f, -30.0f}}) {
        for (const bool mouse : {false, true}) {  // (a mouse resting over the picture: the pen is not drawn there then)
            for (const int late : {0, 12}) {
                OneRig g(r);
                g.lock = true, g.lx = lx, g.ly = ly, g.late = late;
                g.raw.mouse_valid = mouse, g.raw.mouse_x = 200, g.raw.mouse_y = 20;
                tap(g);
                assert(g.downs == 1 && !g.ready && g.x >= 0 && g.x <= 255 && g.y >= 0 && g.y <= 191);
                const float dx = lx - c.anchor_x, dy = ly - c.anchor_y, px = float(g.x) - c.anchor_x, py = float(g.y) - c.anchor_y;
                const float far = std::hypot(dx, dy), went = std::hypot(px, py);
                assert(went > 20.0f && (dx * px + dy * py) / (far * went) > 0.999f);  // (the same way)
                if (lx == 40.0f) assert(g.at(40, 150));                               // (in reach: at it)
            }
        }
    }
}

// Aimed by hand it stays so, however long the stick rests, until B gives the marks back.
void test_one_button_free_aim_stays() {
    for (const int i : {0, 1, 2, 5, 6, 7}) {
        OneRig g(kItems[i]);
        g.list.push(make_cand(1, 128, 50, 0.0f, 2.0f));
        g.run(true, 20);
        g.raw.rx = 1, g.run(true, 40), g.raw.rx = 0, g.run(true, 120);
        assert(!g.rig.aimed && g.rig.targets.takes_back());
        OneRig h = g;
        h.run(false, 150);
        assert(h.x > 140);
        g.b = true, g.run(true, 2), g.b = false, g.run(true, 5);
        assert(g.ready && g.rig.aimed);
        const bool drawn = g.in.way == ntr::OneButton::Way::Held;  // (a drawn bow: never let go on the way back, that shoots)
        assert(!drawn || (g.pen && g.downs == 1));
        g.run(false, 150);
        assert(g.at(128, 50) && g.downs == 1);
    }
}

// The row of key hints while a boomerang's targets are chosen: what it says, and that it keeps off the minimap.
void test_hint_line() {
    const ntr::AimHintKeys keys{"Stick", "RT", "B"};
    const auto parts = ntr::aim_hint_parts(ntr::AimHint::Chain, keys);
    assert(parts.size() == 3 && parts[0].key == "Stick" && parts[1].key == "B" && parts[2].key == "RT");
    for (const auto& p : parts) assert(!p.word.empty());
    assert(ntr::aim_hint_parts(ntr::AimHint::Chain, {"Stick", "", "B"}).size() == 2);  // (a control not known: left out)
    assert(ntr::aim_hint_parts(ntr::AimHint::None, keys).empty());
    const ntr::AimHintKeys one{"Stick", "RT", "B", "RB"};  // (the one button throws; on Toggle nothing is let go)
    assert(ntr::aim_hint_parts(ntr::AimHint::OneMark, one)[2].key == "RB");
    ntr::AimHintNames both{"A", "B", "RB", "RT", "", {}};
    both.l = "LB";
    assert(ntr::aim_hint_parts(ntr::AimHint::OneMark, ntr::aim_hint_keys(ntr::HintDevice::Pad, both).with_left())[2].key == "LB");
    assert(ntr::aim_hint_parts(ntr::AimHint::OneMark, one)[2].word != ntr::aim_hint_parts(ntr::AimHint::OneMark, one, true)[2].word);
    const auto apart = [](const ntr::Rect& a, const ntr::Rect& b) { return a.x >= b.x + b.w || b.x >= a.x + a.w || a.y >= b.y + b.h || b.y >= a.y + a.h; };
    for (const auto& [w, h] : {std::pair{640.f, 480.f}, {1280.f, 800.f}, {1280.f, 720.f}, {1680.f, 720.f}, {500.f, 470.f}}) {
        const ntr::Rect pic{0, 0, w, h};
        for (const ntr::Rect& map : {ntr::Rect{}, ntr::Rect{0, h * 0.7f, w * 0.25f, h * 0.3f}, ntr::Rect{w * 0.7f, h * 0.7f, w * 0.3f, h * 0.3f}, ntr::Rect{0, h * 0.6f, w * 0.9f, h * 0.4f}}) {
            const ntr::Rect r = ntr::aim_hint_rect(pic, h * 0.6f, h * 0.05f, map);
            if (r.w <= 0) continue;  // (no room: left out)
            assert(r.x >= 0 && r.x + r.w <= w && r.y >= h * 0.8f && r.y + r.h <= h);
            if (map.w > 0) assert(apart(r, map));
        }
        assert(ntr::aim_hint_rect(pic, h * 0.6f, h * 0.05f, {}).w > 0);
    }
}

// The hints go by what was used last, at once, with the player's own buttons.
void test_hint_controls() {
    ntr::LastInput last;
    ntr::AimHintNames pad{"A", "B", "RB", "RT", "(stick)", {}}, keys{"X", "Z", "W", "", "", {"I", "K", "J", "L"}};
    const auto now = [&](bool there) {
        const ntr::HintDevice d = ntr::hint_device(false, there, last.pad());
        return ntr::aim_hint_parts(ntr::AimHint::OneMark, ntr::aim_hint_keys(d, d == ntr::HintDevice::Pad ? pad : keys));
    };
    last.pad_button();
    assert(now(true)[0].key == "(stick)" && now(true)[1].key == "B" && now(true)[2].key == "RB");
    last.keyboard();  // (in the middle of aiming)
    assert(now(true)[1].key == "Z" && now(true)[2].key == "W");
    const std::string arrows = now(true)[0].key;
    keys.arrows = false;  // (other direction keys: their names)
    assert(now(true)[0].key == "I K J L" && arrows != "I K J L");
    last.pad_axis(1, 2, 30000);
    assert(now(true)[2].key == "RB" && now(false)[2].key == "W");  // (unplugged: the keyboard's)
    pad.r = "Y";
    assert(now(true)[2].key == "Y");  // (R put on another button)
    pad.r = "";
    assert(now(true).size() == 2);  // (on none: nothing named)
    pad.stick = "";
    assert(!now(true)[0].key.empty());
    // RT held picks a boomerang's targets with the right stick alone; with A as the use button either does.
    pad.stick = "(stick)";
    auto k = ntr::aim_hint_keys(ntr::HintDevice::Pad, pad);
    assert(ntr::aim_hint_parts(ntr::AimHint::Chain, k)[0].key != "(stick)" && k.use == "RT");
    pad.rt_free = false, k = ntr::aim_hint_keys(ntr::HintDevice::Pad, pad);
    assert(ntr::aim_hint_parts(ntr::AimHint::Chain, k)[0].key == "(stick)" && k.use == "A");
    // A phone: never the keyboard's.
    assert(ntr::hint_device(true, false, false) == ntr::HintDevice::Screen && ntr::hint_device(true, true, false) == ntr::HintDevice::Pad);
}

void test_leading_what_walks() {
    ntr::TargetMotion m;
    const ntr::TargetLead lead{2.0f, 3.0f};
    float x = 0, z = 0;
    // 0.1 a step, a step every other frame: 0.05 a frame. Four units off it takes 14 frames: 0.7 ahead.
    for (int f = 0; f < 60; f++) {
        m.begin();
        x = 0.1f * float(f / 2), z = 4.0f;
        m.ahead(7, 4.0f, lead, x, z);
    }
    assert(std::fabs(x - 0.1f * 29 - 0.7f) < 0.12f && std::fabs(z - 4.0f) < 0.001f);
    // Set down elsewhere, it has not run there; one that stands is aimed at where it is; one very fast not far ahead.
    m.begin();
    x = 20.0f, z = 4.0f;
    m.ahead(7, 4.0f, lead, x, z);
    assert(x == 20.0f && z == 4.0f);
    for (int f = 0; f < 20; f++) {
        m.begin();
        x = 0.9f * float(f), z = 0.0f;
        m.ahead(8, 4.0f, lead, x, z);
    }
    assert(std::fabs(x - 0.9f * 19 - ntr::TargetMotion::kFarthest) < 0.01f);
}

} // namespace

int main() {
    test_one_button_tap_hold_and_back();
    test_one_button_after_a_finger();
    test_one_button_left_and_right();
    test_one_button_uses_again_with_rt();
    test_one_button_boomerang();
    test_one_button_boomerang_at_lock();
    test_one_button_free_aim_stays();
    test_hint_line();
    test_hint_controls();
    test_leading_what_walks();
    test_no_target_is_item_aware();
    test_the_pen_goes_to_the_target();
    test_boomerang_path_through_targets();
    test_boomerang_path_keeps_what_hides();
    test_boomerang_way_round_orbs();
    test_boomerang_without_orbs_as_ever();
    test_boomerang_pen_round_orbs();
    test_boomerang_past_the_edge();
    test_boomerang_flight_is_the_line();
    test_choosing_nearest_and_ahead();
    test_choosing_sticky_and_disappear_and_none();
    test_hidden_done_unknown_boss_and_lockon();
    test_stick_flicks_all_directions_and_hold_free_aim();
    test_boomerang_multi_target_and_edge_cases();
    test_boomerang_flick_passes_what_is_chosen();
    test_keys_reach_each_boss_part();
    test_boomerang_back_to_one_in_the_path();
    test_hook_two_posts_and_single_tap();
    test_passthrough_modes_pointer_and_non_target_items();
    test_setting_parsing_and_persistence();
    test_hud_geometry_and_aspect_ratios();
    std::puts("test_item_targets: ALL PASSED");
    return 0;
}
