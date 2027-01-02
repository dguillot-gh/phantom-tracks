#include "item_targets.hpp"

#include "item_aim.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace ntr {

namespace {

static_assert(AimCtx::kMaxRoute >= kMaxWayPoints);

const TargetHudState kNoHud;  // (assigned from, not from a temporary: GCC 12 stops with an internal error on that)

constexpr float kStickEngage = 0.45f;
constexpr float kStickRelease = 0.25f;
constexpr float kRepeatFirst = 0.45f, kRepeatNext = 0.30f;  // One button: a stick kept out, seconds
constexpr float kPathWarnDuration = 0.45f;
constexpr float kAhead = 80.0f;  // pixels: a boomerang thrown at nothing
constexpr float kKeyEighthDot = 0.924f;  // within 22.5 degrees: the eighth of the circle that is a direction key's own
constexpr float kMinFlickDot = 0.25f; // ~75-degree cone around flick direction

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

float hypot2(float dx, float dy) {
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace

AimMode parse_aim_mode(std::string_view text) {
    const std::string lower = to_lower_ascii(text);
    if (lower == "1" || lower == "classic" || lower == "classic_pointer" || lower == "pointer") {
        return AimMode::ClassicPointer;
    }
    if (lower == "2" || lower == "targets" || lower == "target") {
        return AimMode::Targets;
    }
    if (lower == "3" || lower == "one_button" || lower == "onebutton") {
        return AimMode::OneButton;
    }
    // Missing, "0", "item_aware", "smart", or any unknown value falls back safely to default.
    return AimMode::ItemAware;
}

const char* aim_mode_to_ini(AimMode mode) {
    switch (mode) {
        case AimMode::ClassicPointer: return "1";
        case AimMode::Targets:        return "2";
        case AimMode::OneButton:      return "3";
        case AimMode::ItemAware:
        default:                      return "0";
    }
}

AimMode clamp_aim_mode(int raw) {
    if (raw == static_cast<int>(AimMode::ClassicPointer)) return AimMode::ClassicPointer;
    if (raw == static_cast<int>(AimMode::Targets)) return AimMode::Targets;
    if (raw == static_cast<int>(AimMode::OneButton)) return AimMode::OneButton;
    return AimMode::ItemAware;
}

bool ItemTargetEngine::item_uses_targets(TargetItemKind item) {
    switch (item) {
        case TargetItemKind::Boomerang:
        case TargetItemKind::Bow:
        case TargetItemKind::Bomb:
        case TargetItemKind::GrappleHook:
        case TargetItemKind::Hammer:
        case TargetItemKind::Whip:
        case TargetItemKind::Whirlwind:
            return true;
        case TargetItemKind::None:
        case TargetItemKind::Shovel:
        case TargetItemKind::Sand:
        case TargetItemKind::Bombchu:
        default:
            return false;
    }
}

void ItemTargetEngine::reset() {
    selected_id_ = 0;
    free_aim_ = false;
    stick_deflected_prev_ = false;
    flick_consumed_ = false;
    stick_hold_sec_ = 0.0f;
    stick_rest_sec_ = 0.0f;
    repeat_at_ = 0.0f;
    flicked_ = miss_ = false;
    key_dir_prev_ = false;
    use_held_prev_ = false;
    active_item_ = TargetItemKind::None;
    boom_count_ = 0;
    std::fill(std::begin(off_count_), std::end(off_count_), 0);
    boom_holding_ = false;
    path_warn_timer_ = 0.0f;
    rope_active_ = false;
    rope_anchor_id_ = 0;
    rope_anchor_x_ = 0.0f;
    rope_anchor_y_ = 0.0f;
}

bool ItemTargetEngine::is_valid_candidate(const TargetCandidate& c) {
    if (c.id == 0) return false;
    if (c.kind == TargetKind::Unknown) return false;
    if (!c.on_screen || !c.in_reach) return false;
    if (c.hidden || c.done || c.free_aim_only) return false;
    return true;
}

float ItemTargetEngine::score_candidate(const TargetCandidate& c, const TargetInput& in, bool is_current) {
    // External enemy lock-on always wins when present.
    if (c.is_lock_target) {
        return 1000.0f;
    }

    // Normalized alignment with player facing vector [-1, 1].
    float align = 0.0f;
    const float wlen = hypot2(c.world_dx, c.world_dz);
    const float flen = hypot2(in.facing_x, in.facing_z);
    if (wlen > 1e-4f && flen > 1e-4f) {
        align = (c.world_dx * in.facing_x + c.world_dz * in.facing_z) / (wlen * flen);
    }

    // Distance score: closer is higher, smoothly decaying in (0, 1].
    const float dist_score = 1.0f / (1.0f + std::max(0.0f, c.dist) * 0.15f);

    // Direction dominates at medium/long range; near before far breaks ties.
    // Facing ahead (+1) gives +1.5, behind (-1) gives -1.5.
    float score = align * 1.5f + dist_score * 1.0f;

    // Close living enemy takes priority over switches/props.
    if (c.kind == TargetKind::Enemy && c.dist <= in.close_enemy_dist) {
        score += 2.5f;
    }

    // What is in the picture comes before what is only near it.
    if (c.at_edge) score -= 4.0f;

    // Hysteresis prevents jumping between two targets of similar score.
    if (is_current) {
        score += in.hysteresis_bonus;
    }

    return score;
}

int ItemTargetEngine::find_by_id(const TargetCandidate* valid, int count, uint64_t id) const {
    if (id == 0) return -1;
    for (int i = 0; i < count; ++i) {
        if (valid[i].id == id) return i;
    }
    return -1;
}

int ItemTargetEngine::pick_best(const TargetCandidate* valid, int count, const TargetInput& in) const {
    if (count <= 0) return -1;
    int best_idx = 0;
    float best_score = -std::numeric_limits<float>::infinity();
    for (int i = 0; i < count; ++i) {
        const bool is_cur = (valid[i].id == selected_id_);
        const float s = score_candidate(valid[i], in, is_cur);
        if (s > best_score) {
            best_score = s;
            best_idx = i;
        }
    }
    return best_idx;
}

int ItemTargetEngine::pick_flick(const TargetCandidate* valid, int count, int current_idx,
                                 float dir_x, float dir_y, const uint64_t* skip, int skips, bool keys) const {
    if (count <= 1 || current_idx < 0 || current_idx >= count) return current_idx;

    const float dlen = hypot2(dir_x, dir_y);
    if (dlen < 1e-4f) return current_idx;
    const float ux = dir_x / dlen;
    const float uy = dir_y / dlen;

    const float ox = valid[current_idx].screen_x;
    const float oy = valid[current_idx].screen_y;

    int best_idx = -1;
    float best_cost = std::numeric_limits<float>::infinity();

    for (int i = 0; i < count; ++i) {
        if (i == current_idx || std::find(skip, skip + skips, valid[i].id) != skip + skips) continue;
        const float dx = valid[i].screen_x - ox;
        const float dy = valid[i].screen_y - oy;
        const float dist = hypot2(dx, dy);
        if (dist < 1e-3f) continue;

        const float dot = (dx * ux + dy * uy) / dist;
        if (dot < kMinFlickDot) continue;

        // Favor candidates closer along the flick ray with small perpendicular deviation.
        const float along = dx * ux + dy * uy;
        const float perp = std::fabs(dx * (-uy) + dy * ux);
        float cost = along + perp * 2.2f;
        // Keys have eight directions only: a boss's part in another eighth has a key of its own, one in this eighth does
        // not. Nearness alone would leave the far one out of reach.
        if (keys && valid[i].boss_part && dot < kKeyEighthDot) cost += 1000.0f;
        if (cost < best_cost) {
            best_cost = cost;
            best_idx = i;
        }
    }

    return (best_idx >= 0) ? best_idx : current_idx;
}

int ItemTargetEngine::boomerang_way(const TargetInput& in, const TargetList& list, const TargetCandidate* valid, int valid_count,
                                    const TargetCandidate* extra, TargetPoint* out, bool& fits) const {
    const TargetCandidate* to[kMaxBoomerangQueue + 1];
    int n = 0;
    for (int i = 0; i < boom_count_; ++i)
        if (const int idx = find_by_id(valid, valid_count, boom_ids_[i]); idx >= 0) to[n++] = &valid[idx];
    if (extra != nullptr) to[n++] = extra;
    const auto at = [](const TargetCandidate& c) {  // (where the pen goes for it)
        return TargetPoint{c.has_aim ? c.aim_x : c.screen_x, c.has_aim ? c.aim_y : c.screen_y, c.id};
    };
    const auto straight = [&] {
        float length = 0.0f, px = in.player_screen_x, py = in.player_screen_y;
        for (int i = 0; i < n; ++i) {
            length += hypot2(to[i]->screen_x - px, to[i]->screen_y - py);
            px = to[i]->screen_x, py = to[i]->screen_y;
            out[i] = TargetPoint{px, py, to[i]->id};
        }
        fits = length <= in.max_boomerang_path_px;
        return n;
    };
    if (!list.ground || list.in_way_count == 0) return straight();
    WayPoint targets[kMaxBoomerangQueue + 1];
    for (int i = 0; i < n; ++i) targets[i] = WayPoint{to[i]->world_dx, to[i]->world_dz, to[i]->id};
    const auto place = [&](float dx, float dz, float& x, float& y) { return list.ground(list.link_x + dx, list.link_z + dz, x, y); };
    const bool past = std::any_of(to, to + n, [](const TargetCandidate* c) { return c->at_edge; });
    const float over = past ? kOffPicture : 0.0f;  // (the picture goes along)
    const ThrowWay way = throw_way::plan(targets, n, list.in_way, list.in_way_count, [&](float dx, float dz) {
        float x = 0, y = 0;  // (on the touch screen, clear of its edges)
        return place(dx, dz, x, y) && x >= 4.0f - over && x <= 251.0f + over && y >= 4.0f - over && y <= 187.0f + over;
    });
    // (no orb in it, neither meant nor in the way: as ever)
    if (way.count == n && std::none_of(to, to + n, [&](const TargetCandidate* c) { return list.is_orb(c->id); })) return straight();
    int target = 0;
    for (int i = 0; i < way.count; ++i) {
        const WayPoint& p = way.p[i];
        if (p.id != 0) {
            out[i] = at(*to[target++]);
            continue;
        }
        out[i] = TargetPoint{};
        place(p.x, p.z, out[i].x, out[i].y);
        out[i].bend = true, out[i].world_x = list.link_x + p.x, out[i].world_z = list.link_z + p.z;
    }
    fits = way.length <= in.max_boomerang_way;
    return way.count;
}

void ItemTargetEngine::take_off(const TargetList& list) {
    const uint64_t id = boom_ids_[--boom_count_];
    for (int i = boom_count_ + 1; i <= kMaxBoomerangQueue; ++i) off_count_[i] = 0;
    if (list.is_orb(id) && off_count_[boom_count_] < kMaxTakenOff) off_ids_[boom_count_][off_count_[boom_count_]++] = id;
}

TargetOutput ItemTargetEngine::update(const TargetInput& in, const TargetList& candidates, TargetHudState& hud) {
    TargetOutput out{};
    hud = kNoHud;

    const float dt = std::max(0.0f, in.dt);
    if (path_warn_timer_ > 0.0f) {
        path_warn_timer_ = std::max(0.0f, path_warn_timer_ - dt);
    }

    // Mode guard: Item-aware and Classic pointer behave identically to before.
    // Unsupported ROM releases, mouse/finger input, or non-targeted items also pass through.
    if (in.mode != AimMode::Targets || !in.release_supported || in.pointer_active || !item_uses_targets(in.item)) {
        reset();
        out.action = TargetActionKind::PassThrough;
        out.in_free_aim = true;
        return out;
    }

    // Menu, dialogue, or cutscene active: suppress HUD and targeting cleanly.
    if (in.ui_blocked || !in.item_ready) {
        reset();
        out.action = TargetActionKind::PassThrough;
        return out;
    }

    // If the held item changed, clear queued multi-point state.
    if (active_item_ != in.item) {
        active_item_ = in.item;
        boom_count_ = 0;
        boom_holding_ = false;
        rope_active_ = false;
        rope_anchor_id_ = 0;
        selected_id_ = 0;
    }

    // 1. Filter candidates to valid, visible, reachable, non-hidden, non-completed targets.
    TargetCandidate valid[kMaxTargets]{};
    int valid_count = 0;
    for (int i = 0; i < candidates.count && valid_count < kMaxTargets; ++i) {
        if (is_valid_candidate(candidates.items[i])) {
            valid[valid_count++] = candidates.items[i];
        }
    }

    // Prune any dead/vanished targets from an active boomerang queue.
    if (boom_holding_ && boom_count_ > 0) {
        int write_idx = 0;
        for (int i = 0; i < boom_count_; ++i) {
            if (find_by_id(valid, valid_count, boom_ids_[i]) >= 0) {
                boom_ids_[write_idx++] = boom_ids_[i];
            }
        }
        boom_count_ = write_idx;
        if (boom_count_ == 0 && !in.one_button) {
            boom_holding_ = false;
        }
    }

    // Prune vanished rope anchor.
    if (rope_active_) {
        const int aidx = find_by_id(valid, valid_count, rope_anchor_id_);
        if (aidx < 0) {
            rope_active_ = false;
            rope_anchor_id_ = 0;
        } else {
            rope_anchor_x_ = valid[aidx].screen_x;
            rope_anchor_y_ = valid[aidx].screen_y;
        }
    }

    // If no valid targets exist, fall back to free aim immediately.
    if (valid_count == 0) {
        selected_id_ = 0;
        boom_count_ = 0;
        boom_holding_ = false;
        rope_active_ = false;
        use_held_prev_ = in.use_held && !in.one_button;  // (one button: a target coming in reach is taken up)
        if (in.one_button) free_aim_ = false;
        out.action = TargetActionKind::PassThrough;
        out.in_free_aim = true;
        return out;
    }

    // 2. Process right stick & keyboard directional input (flick vs hold-for-free-aim).
    const float stick_mag = hypot2(in.stick_x, in.stick_y);
    const bool stick_deflected = stick_deflected_prev_ ? (stick_mag >= kStickRelease)
                                                       : (stick_mag >= kStickEngage);

    float key_dx = (in.key_right ? 1.0f : 0.0f) - (in.key_left ? 1.0f : 0.0f);
    float key_dy = (in.key_down ? 1.0f : 0.0f) - (in.key_up ? 1.0f : 0.0f);
    const bool key_dir_now = (key_dx != 0.0f || key_dy != 0.0f);
    const bool key_flick = key_dir_now && !key_dir_prev_;

    if (in.one_button && free_aim_ && in.cancel_pressed) {  // (back to the marks; the stick still out is no flick)
        free_aim_ = miss_ = false, repeat_at_ = 1e9f;
        stick_hold_sec_ = -1e9f, stick_deflected_prev_ = true;
        use_held_prev_ = false;
    }
    bool trigger_flick = false;
    float flick_dx = 0.0f;
    float flick_dy = 0.0f;

    if (stick_deflected) {
        stick_rest_sec_ = 0.0f;
        stick_hold_sec_ += dt;
        if (!stick_deflected_prev_ && !free_aim_) {
            // Rising edge of stick deflection -> directional flick.
            trigger_flick = true;
            flick_dx = in.stick_x;
            flick_dy = in.stick_y;
            flick_consumed_ = true;
            repeat_at_ = kRepeatFirst, miss_ = false;
        } else if (in.one_button && boom_holding_ && !free_aim_ && !miss_ && stick_hold_sec_ >= repeat_at_) {
            trigger_flick = true;  // (kept out: the next one that way)
            flick_dx = in.stick_x, flick_dy = in.stick_y;
            repeat_at_ = stick_hold_sec_ + kRepeatNext;
        }
        // Nothing that way, and the stick still out: the boomerang's path is drawn by the player from Link on.
        if (in.one_button && boom_holding_ && miss_ && boom_count_ <= 1 && stick_hold_sec_ >= in.hold_for_free_aim_sec) {
            free_aim_ = true, boom_holding_ = false, boom_count_ = 0;
        }
        // Holding stick past threshold (~0.2s) enters free aim (unless building a multi-point queue).
        if (!boom_holding_ && !rope_active_ && stick_hold_sec_ >= in.hold_for_free_aim_sec) {
            free_aim_ = true;
        }
    } else {
        stick_hold_sec_ = 0.0f;
        flick_consumed_ = false;
        if (free_aim_) {
            stick_rest_sec_ += dt;
            if (stick_rest_sec_ >= in.rest_return_sec) {
                free_aim_ = false;
                stick_rest_sec_ = 0.0f;
            }
        }
    }

    if (key_flick && !free_aim_) {
        trigger_flick = true;
        flick_dx = key_dx;
        flick_dy = key_dy;
    }

    stick_deflected_prev_ = stick_deflected;
    key_dir_prev_ = key_dir_now;

    // While in free aim, pass straight through to Item-aware aiming.
    if (free_aim_) {
        use_held_prev_ = in.use_held && !in.one_button;
        out.action = TargetActionKind::PassThrough;
        out.in_free_aim = true;
        return out;
    }

    // 3. Resolve current selection:
    //    - External lock-on target wins when active.
    //    - Otherwise keep the current mark sticky until it disappears, leaves reach, or the player flicks.
    //    - When no current mark exists, pick the highest-scoring candidate.
    int sel_idx = -1;
    for (int i = 0; i < valid_count; ++i) {
        if (valid[i].is_lock_target && !(in.one_button && flicked_ && find_by_id(valid, valid_count, selected_id_) >= 0)) {
            sel_idx = i;
            break;
        }
    }

    if (sel_idx < 0) {
        const int prev_idx = find_by_id(valid, valid_count, selected_id_);
        if (prev_idx >= 0) {
            sel_idx = prev_idx;
        } else {
            sel_idx = pick_best(valid, valid_count, in);
        }
    }

    // Apply directional flick if triggered.
    if (trigger_flick && sel_idx >= 0) {
        int& offs = off_count_[boom_count_];
        const bool past = boom_holding_ && boom_count_ > 0 && offs > 0;
        // (a boomerang's next target: one it does not go through yet, each only once)
        uint64_t skip[kMaxBoomerangQueue + kMaxTakenOff];
        int skips = 0;
        if (in.item == TargetItemKind::Boomerang && boom_holding_)
            for (int k = 0; k < boom_count_; ++k) skip[skips++] = boom_ids_[k];
        const int queued = skips;
        if (past)
            for (int k = 0; k < offs; ++k) skip[skips++] = off_ids_[boom_count_][k];
        int next_idx = pick_flick(valid, valid_count, sel_idx, flick_dx, flick_dy, skip, skips, key_flick);
        if (past && next_idx == sel_idx)  // (nothing behind those taken off: they are there to be chosen again)
            offs = 0, next_idx = pick_flick(valid, valid_count, sel_idx, flick_dx, flick_dy, skip, queued, key_flick);
        // (none left that way: back to one it goes through already, but never to a boss's part, which a second visit only takes
        // time from)
        if (queued && next_idx == sel_idx && !valid[sel_idx].boss_part)
            next_idx = pick_flick(valid, valid_count, sel_idx, flick_dx, flick_dy, nullptr, 0, key_flick);
        // (all taken off again: the one marked can be chosen anew)
        const bool anew = in.one_button && boom_holding_ && boom_count_ == 0;
        if (next_idx == sel_idx && repeat_at_ == kRepeatFirst) miss_ = !anew;
        if (next_idx != sel_idx || anew) {
            sel_idx = next_idx;
            flicked_ = true;

            // If holding use with Boomerang, each flick adds the new target to the queue (up to 5).
            if (in.item == TargetItemKind::Boomerang && boom_holding_) {
                const uint64_t next_id = valid[sel_idx].id;
                const bool same_as_last = (boom_count_ > 0 && boom_ids_[boom_count_ - 1] == next_id);
                if (!same_as_last && boom_count_ < kMaxBoomerangQueue) {
                    TargetPoint way[kMaxWayPoints];
                    bool fits = false;
                    boomerang_way(in, candidates, valid, valid_count, &valid[sel_idx], way, fits);
                    if (fits) {
                        boom_ids_[boom_count_++] = next_id;
                        off_count_[boom_count_] = 0;
                    } else {
                        out.path_too_long = true;
                        path_warn_timer_ = kPathWarnDuration;
                    }
                }
            }
        }
    }

    selected_id_ = valid[sel_idx].id;
    const TargetCandidate& cur = valid[sel_idx];

    // 4. Handle use / cancel button semantics per item.
    const bool use_pressed = in.use_held && !use_held_prev_;
    const bool use_released = !in.use_held && use_held_prev_;
    use_held_prev_ = in.use_held;

    if (in.item == TargetItemKind::Boomerang) {
        if (in.cancel_pressed && boom_holding_) {
            if (boom_count_ > 0) {
                take_off(candidates);
                if (boom_count_ == 0) {
                    boom_holding_ = in.one_button;
                } else {
                    const int last_idx = find_by_id(valid, valid_count, boom_ids_[boom_count_ - 1]);
                    if (last_idx >= 0) selected_id_ = valid[last_idx].id;
                }
            }
            out.action = TargetActionKind::None;
        } else if (use_pressed) {
            boom_holding_ = true;
            boom_count_ = 0;
            std::fill(std::begin(off_count_), std::end(off_count_), 0);
            TargetPoint way[kMaxWayPoints];
            bool fits = false;
            boomerang_way(in, candidates, valid, valid_count, &cur, way, fits);
            if (fits) {
                boom_ids_[boom_count_++] = cur.id;
            } else {
                boom_holding_ = false;
                out.path_too_long = true;
                path_warn_timer_ = kPathWarnDuration;
            }
            out.action = TargetActionKind::None;
        } else if (use_released && boom_holding_) {
            boom_holding_ = false;
            out.action = TargetActionKind::None;  // (all taken off again: nothing is thrown)
            if (boom_count_ > 0) {
                out.action = TargetActionKind::PolylineStroke;
                out.point_count = 0;
                out.points[out.point_count++] = TargetPoint{in.player_screen_x, in.player_screen_y, 0};
                bool fits = false;
                out.point_count += boomerang_way(in, candidates, valid, valid_count, nullptr, out.points + 1, fits);
                if (out.point_count <= 1) {
                    out.action = TargetActionKind::None;
                    out.point_count = 0;
                } else {
                    out.x = out.points[out.point_count - 1].x;
                    out.y = out.points[out.point_count - 1].y;
                }
            }
            boom_count_ = 0;
        } else {
            out.action = TargetActionKind::None;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        }
    } else if (in.item == TargetItemKind::GrappleHook || in.item == TargetItemKind::Whip) {
        if (in.cancel_pressed && rope_active_) {
            rope_active_ = false;
            rope_anchor_id_ = 0;
            out.action = TargetActionKind::None;
        } else if (use_pressed) {
            if (cur.can_link_pair) {
                rope_active_ = true;
                rope_anchor_id_ = cur.id;
                rope_anchor_x_ = cur.screen_x;
                rope_anchor_y_ = cur.screen_y;
                out.action = TargetActionKind::None;
            } else {
                out.action = TargetActionKind::TapPoint;
                out.x = cur.screen_x;
                out.y = cur.screen_y;
            }
        } else if (use_released && rope_active_) {
            const uint64_t anchor_id = rope_anchor_id_;
            const float ax = rope_anchor_x_;
            const float ay = rope_anchor_y_;
            rope_active_ = false;
            rope_anchor_id_ = 0;

            if (cur.id != anchor_id && cur.can_link_pair) {
                out.action = TargetActionKind::DragTwoPoints;
                out.point_count = 2;
                out.points[0] = TargetPoint{ax, ay, anchor_id};
                out.points[1] = TargetPoint{cur.screen_x, cur.screen_y, cur.id};
                out.x = cur.screen_x;
                out.y = cur.screen_y;
            } else {
                out.action = TargetActionKind::TapPoint;
                out.x = ax;
                out.y = ay;
            }
        } else {
            out.action = TargetActionKind::None;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        }
    } else if (in.item == TargetItemKind::Bow) {
        if (in.use_held) {
            out.action = TargetActionKind::AimAtPoint;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        } else if (use_released) {
            out.action = TargetActionKind::ThrowPoint;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        } else {
            out.action = TargetActionKind::AimAtPoint;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        }
    } else {
        // Bomb, Hammer, Whirlwind: press use acts immediately on the marked target.
        if (use_pressed) {
            out.action = (in.item == TargetItemKind::Bomb)
                             ? TargetActionKind::ThrowPoint
                             : TargetActionKind::TapPoint;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        } else {
            out.action = TargetActionKind::None;
            out.x = cur.screen_x;
            out.y = cur.screen_y;
        }
    }

    // 5. Build HUD snapshot for GlPresenter.
    hud.visible = true;
    hud.marker_count = valid_count;
    for (int i = 0; i < valid_count; ++i) {
        TargetHudMarker& m = hud.markers[i];
        m.id = valid[i].id;
        m.x = valid[i].screen_x;
        m.y = valid[i].screen_y;
        m.radius_px = valid[i].radius_px;
        m.kind = valid[i].kind;
        m.is_selected = (valid[i].id == selected_id_);
        m.queue_number = 0;
        if (boom_holding_) {
            for (int q = 0; q < boom_count_; ++q) {
                if (boom_ids_[q] == valid[i].id) {
                    m.queue_number = q + 1;
                }
            }
        }
    }

    if (boom_holding_ && boom_count_ > 0) {
        hud.path_count = 0;
        hud.path_points[hud.path_count++] = TargetPoint{in.player_screen_x, in.player_screen_y, 0};
        bool fits = false;
        hud.path_count += boomerang_way(in, candidates, valid, valid_count, nullptr, hud.path_points + 1, fits);
    }
    hud.path_too_long_flash = (path_warn_timer_ > 0.0f) || out.path_too_long;

    if (rope_active_) {
        hud.rope_preview = true;
        hud.rope_x0 = rope_anchor_x_;
        hud.rope_y0 = rope_anchor_y_;
        hud.rope_x1 = cur.screen_x;
        hud.rope_y1 = cur.screen_y;
    }

    return out;
}

void TargetMotion::begin() {
    for (Thing& t : things_) {
        if (!t.seen) t = Thing();
        t.seen = false;
    }
}

void TargetMotion::ahead(uint64_t id, float dist, const TargetLead& lead, float& x, float& z) {
    Thing* t = nullptr;
    for (Thing& k : things_)
        if (k.id == id) t = &k;
    if (!t)
        for (Thing& k : things_)
            if (k.id == 0) {
                t = &k, k.id = id;
                break;
            }
    if (!t) return;
    // Both games move things every other frame: the speed is a mean over about eight. A leap is not a speed.
    const float dx = x - t->x, dz = z - t->z;
    if (t->frames > 0 && hypot2(dx, dz) < 1.0f) {
        const float part = std::max(0.12f, 1.0f / float(t->frames + 1));
        t->vx += (dx - t->vx) * part, t->vz += (dz - t->vz) * part;
        t->frames++;
    } else {
        t->vx = t->vz = 0, t->frames = 1;
    }
    t->x = x, t->z = z, t->seen = true;
    const float frames = lead.start + lead.per_unit * dist;
    float ax = t->vx * frames, az = t->vz * frames;
    if (const float d = hypot2(ax, az); d > kFarthest) ax *= kFarthest / d, az *= kFarthest / d;
    x += ax, z += az;
}

bool TargetAim::step(TargetItemKind item, const TargetList& now, bool touching, bool routing, bool pen_down,
                     const AimTuning& tune, AimCtx& ctx, AimRaw& raw) {
    // What is marked stays for a moment when the game does not draw it (an enemy hit blinks).
    TargetList list = now;
    if (const uint64_t id = engine_.selected_id()) {
        bool there = false;
        for (int i = 0; i < now.count; i++)
            if (now.items[i].id == id) there = true, last_ = now.items[i], unseen_ = 0;
        if (!there && last_.id == id && ++unseen_ <= kUnseen) list.push(last_);
    }
    // So does each of a boomerang's path, longer: one that leaves the picture for a moment is not lost from it.
    for (int q = 0; q < engine_.boomerang_queue_count(); q++) {
        const uint64_t id = engine_.boomerang_queue_id(q);
        bool again = false;  // (gone through twice: its time out of the picture counts once)
        for (int j = 0; j < q; j++) again |= engine_.boomerang_queue_id(j) == id;
        if (again) continue;
        const TargetCandidate* seen = nullptr;
        for (int i = 0; i < now.count; i++)
            if (now.items[i].id == id) seen = &now.items[i];
        Kept* k = nullptr;
        for (Kept& e : kept_)
            if (e.target.id == id) k = &e;
        if (seen) {
            if (!k) {  // (in the place of one that is not in the path any more)
                for (Kept& e : kept_) {
                    bool used = false;
                    for (int j = 0; j < engine_.boomerang_queue_count(); j++) used |= engine_.boomerang_queue_id(j) == e.target.id;
                    if (!used) k = &e;
                }
            }
            if (k) k->target = *seen, k->unseen = 0;
        } else if (k && ++k->unseen <= kUnseenInPath) {
            bool there = false;
            for (int i = 0; i < list.count; i++) there |= list.items[i].id == id;
            if (!there) list.push(k->target);
        }
    }
    // The mouse aims once it moves or is pressed, until the stick or the direction keys do; one only resting there does not.
    const bool steered = hypot2(raw.rx, raw.ry) > tune.dead_zone || raw.kx != 0 || raw.ky != 0;
    if (steered) mouse_ = false;
    if (!raw.mouse_valid) {
        mouse_ = mouse_seen_ = false;
    } else {
        const bool moved = mouse_seen_ && hypot2(raw.mouse_x - mouse_x_, raw.mouse_y - mouse_y_) > 0.5f;
        if (raw.mouse_left || raw.mouse_right || (moved && !steered)) mouse_ = true;
        mouse_seen_ = true, mouse_x_ = raw.mouse_x, mouse_y_ = raw.mouse_y;
    }
    // Where the pen goes for a target: not always the middle of it, which the mark is on.
    const auto aim_at = [&](uint64_t id, float& x, float& y) {
        for (int k = 0; k < list.count; k++)
            if (const TargetCandidate& c = list.items[k]; c.id == id) {
                x = c.has_aim ? c.aim_x : c.screen_x, y = c.has_aim ? c.aim_y : c.screen_y;
                return;
            }
    };
    const auto send = [&] {  // (the input that chose the target is not the aim's too)
        raw.rx = raw.ry = raw.kx = raw.ky = 0;
        raw.lx = raw.ly = 0;
        raw.mouse_valid = raw.mouse_left = raw.mouse_right = false;
        ctx.target = ctx.lock = true;
    };
    const bool trigger = raw.rt >= (use_ ? tune.trigger_off : tune.trigger_on);

    // A boomerang's path on its way: nothing else until it is thrown. Its points follow what they mark.
    if (points_ > 0) {
        if (route_on_ && !routing) {
            points_ = 0, route_on_ = false;
        } else {
            route_on_ = true;
            hud_ = kNoHud;
            hud_.visible = true;
            int number = 0, marks = 0;
            for (int i = 0; i < points_; i++) marks += route_[i].id != 0;
            for (int i = 0; i < points_; i++) {
                // (a bend stays where it is in the world: the picture moves as the path grows)
                if (float x = 0, y = 0; route_[i].bend && list.ground && list.ground(route_[i].world_x, route_[i].world_z, x, y)) route_[i].x = x, route_[i].y = y;
                for (int k = 0; k < list.count; k++)
                    if (route_[i].id != 0 && list.items[k].id == route_[i].id) route_[i].x = list.items[k].screen_x, route_[i].y = list.items[k].screen_y;
                ctx.route_x[i] = route_[i].x, ctx.route_y[i] = route_[i].y;
                aim_at(route_[i].id, ctx.route_x[i], ctx.route_y[i]);
                if (route_[i].id == 0) continue;  // (a bend, or straight ahead: nothing there to mark)
                TargetHudMarker& m = hud_.markers[hud_.marker_count++];
                m.id = route_[i].id, m.x = route_[i].x, m.y = route_[i].y, m.is_selected = true;
                m.queue_number = marks > 1 ? ++number : 0, m.kind = TargetKind::Enemy;
            }
            ctx.route = points_, ctx.route_waits = route_orbs_;
            ctx.lock_x = route_[0].x, ctx.lock_y = route_[0].y;
            send();
            raw.rt = 0, raw.a_held = false;
            use_ = use_blocked_ = trigger;
            return true;
        }
    }

    TargetInput in;
    in.mode = AimMode::Targets;
    in.item = item;
    in.item_ready = ctx.item_out;
    use_ = trigger || raw.a_held;
    if ((!use_ || one_) && !pen_down) use_blocked_ = false;
    in.use_held = use_ && !use_blocked_;
    in.cancel_pressed = raw.b_pressed;
    in.pointer_active = mouse_ || touching;
    // (with A as the use button the left stick aims too, as in ItemAim)
    const bool left = raw.a_held && !trigger && hypot2(raw.rx, raw.ry) <= tune.dead_zone;
    in.stick_x = left ? raw.lx : raw.rx, in.stick_y = left ? raw.ly : raw.ry;
    in.key_left = raw.kx < 0, in.key_right = raw.kx > 0, in.key_up = raw.ky < 0, in.key_down = raw.ky > 0;
    in.player_screen_x = ctx.anchor_x, in.player_screen_y = ctx.anchor_y;
    in.facing_x = list.facing_x, in.facing_z = list.facing_z;
    if (one_) {
        in.one_button = true;
        in.hold_for_free_aim_sec = 0.30f, in.rest_return_sec = 1e9f;  // (a slower thumb; what was aimed by hand stays)
        // (nothing marked: the reticle begins as far off as the item goes well)
        if (item == TargetItemKind::GrappleHook) ctx.start_px = 72.0f;
        else if (item == TargetItemKind::Whip) ctx.start_px = 48.0f;
        else if (item == TargetItemKind::Bomb) ctx.radius_px = 48.0f;
    }
    const bool let_go = one_ && one_use_ && !use_;
    one_use_ = one_ && use_;

    // An aim begun without a target (nothing in reach, free aim) is played to its end that way.
    const bool by_hand = engine_.is_free_aim();
    const TargetOutput out = engine_.update(in, list, hud_);
    // (one button, B: a drawn bow turns back to its mark, it is not let go)
    if (one_ && by_hand && !engine_.is_free_aim() && ctx.profile == AimProfile::Radial) raw.b_pressed = false;
    if (out.action == TargetActionKind::PassThrough || use_blocked_) {
        hud_.visible = false;
        // (one button: what is not being drawn yet may still find a target)
        use_blocked_ = one_ ? pen_down && ctx.profile == AimProfile::Path : use_ || pen_down;
        // A boomerang let go with nothing marked and nothing drawn: straight ahead of Link, or towards what he is locked
        // on to (it is out of the pen's reach, TargetList::only_locked), as far as the pen goes that way.
        if (let_go && item == TargetItemKind::Boomerang && !pen_down && !mouse_) {
            const auto end = [](float from, float way, float most) { return std::clamp(from + way * kAhead, 4.0f, most); };
            points_ = 1, route_on_ = false;
            route_[0] = TargetPoint{end(ctx.anchor_x, ctx.facing_x, 251.0f), end(ctx.anchor_y, ctx.facing_y, 187.0f), 0};
            if (const float dx = ctx.lock_x - ctx.anchor_x, dy = ctx.lock_y - ctx.anchor_y; ctx.lock && hypot2(dx, dy) > 2.0f) {
                float part = 1.0f;  // (of the way there)
                const auto within = [&part](float from, float way, float most) {
                    if (from + way > most) part = std::min(part, std::max(0.0f, most - from) / way);
                    else if (from + way < 4.0f) part = std::min(part, std::max(0.0f, from - 4.0f) / -way);
                };
                within(ctx.anchor_x, dx, 251.0f), within(ctx.anchor_y, dy, 187.0f);
                route_[0].x = ctx.anchor_x + dx * part, route_[0].y = ctx.anchor_y + dy * part;
            }
        }
        keys_ = false;
        return false;
    }
    if (raw.kx != 0 || raw.ky != 0) keys_ = true;
    else if (hypot2(raw.lx, raw.ly) > tune.dead_zone) keys_ = false;
    float x = out.x, y = out.y;
    for (int i = 0; i < hud_.marker_count; i++)
        if (hud_.markers[i].is_selected) x = hud_.markers[i].x, y = hud_.markers[i].y, aim_at(hud_.markers[i].id, x, y);
    send();
    ctx.lock_x = x, ctx.lock_y = y;
    if (item == TargetItemKind::Boomerang) {
        // Drawn when the button is let go, through every target chosen: until then ItemAim sees no button.
        if (out.action == TargetActionKind::PolylineStroke) {
            points_ = 0, route_on_ = route_orbs_ = false;
            for (int i = 1; i < out.point_count; i++) {
                route_[points_++] = out.points[i];
                route_orbs_ |= out.points[i].bend || list.is_orb(out.points[i].id);
            }
        }
        if (in.use_held) ctx.stand = true;
        raw.rt = 0, raw.a_held = raw.b_pressed = false;
    } else if (hud_.rope_preview) {
        // The pen goes down on the first post and is drawn on to the one chosen since.
        ctx.lock_x = hud_.rope_x0, ctx.lock_y = hud_.rope_y0;
        if (hypot2(hud_.rope_x1 - hud_.rope_x0, hud_.rope_y1 - hud_.rope_y0) > 1.0f)
            ctx.route = 1, ctx.route_x[0] = hud_.rope_x1, ctx.route_y[0] = hud_.rope_y1;
    }
    return true;
}

} // namespace ntr
