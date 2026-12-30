#include "target_hud.hpp"

#include <algorithm>
#include <cmath>

namespace ntr {

namespace {

// Distinct high-contrast colors (also differentiated by shape: brackets vs dot vs badge).
constexpr TargetHudColor kColorSelectedEnemy  {1.00f, 0.85f, 0.15f, 0.96f}; // Warm gold
constexpr TargetHudColor kColorSelectedObject {0.25f, 0.92f, 0.88f, 0.96f}; // Bright cyan
constexpr TargetHudColor kColorSelectedEdge   {0.08f, 0.08f, 0.10f, 0.80f}; // Dark edge, so it shows on sand and snow
constexpr TargetHudColor kColorCandidateDot   {0.92f, 0.95f, 1.00f, 0.45f}; // Small faint dot
constexpr TargetHudColor kColorQueueBadgeBg   {0.10f, 0.14f, 0.20f, 0.88f}; // Dark pill backing
constexpr TargetHudColor kColorQueueDigit     {1.00f, 0.95f, 0.35f, 0.98f}; // Crisp yellow digit
constexpr TargetHudColor kColorPathLine       {0.35f, 0.90f, 1.00f, 0.82f}; // Cyan path
constexpr TargetHudColor kColorPathWarn       {1.00f, 0.30f, 0.25f, 0.95f}; // Red warning flash
constexpr TargetHudColor kColorRopeLine       {1.00f, 0.78f, 0.28f, 0.88f}; // Amber rope

// Draw a 7-segment style digit (1..5) using quads so no font atlas is required.
void emit_digit_1_to_5(TargetHudDrawList& out, int digit, float cx, float cy,
                       float scale, TargetHudColor color) {
    if (digit < 1 || digit > 5) return;
    const float w = 4.6f * scale;
    const float h = 7.4f * scale;
    const float t = std::max(1.5f, 1.4f * scale);
    const float left = cx - w * 0.5f;
    const float top = cy - h * 0.5f;
    const float mid_y = cy - t * 0.5f;
    const float bot_y = top + h - t;
    const float right_x = left + w - t;
    const float half_h = h * 0.5f;

    auto seg_top   = [&]() { out.quads.push_back({left, top, w, t, color}); };
    auto seg_mid   = [&]() { out.quads.push_back({left, mid_y, w, t, color}); };
    auto seg_bot   = [&]() { out.quads.push_back({left, bot_y, w, t, color}); };
    auto seg_tl    = [&]() { out.quads.push_back({left, top, t, half_h, color}); };
    auto seg_tr    = [&]() { out.quads.push_back({right_x, top, t, half_h, color}); };
    auto seg_bl    = [&]() { out.quads.push_back({left, mid_y, t, half_h, color}); };
    auto seg_br    = [&]() { out.quads.push_back({right_x, mid_y, t, half_h, color}); };

    switch (digit) {
        case 1:
            out.quads.push_back({cx - t * 0.5f, top, t, h, color});
            break;
        case 2:
            seg_top(); seg_tr(); seg_mid(); seg_bl(); seg_bot();
            break;
        case 3:
            seg_top(); seg_tr(); seg_mid(); seg_br(); seg_bot();
            break;
        case 4:
            seg_tl(); seg_mid(); seg_tr(); seg_br();
            break;
        case 5:
            seg_top(); seg_tl(); seg_mid(); seg_br(); seg_bot();
            break;
        default:
            break;
    }
}

void emit_corner_brackets(TargetHudDrawList& out, float cx, float cy,
                          float half_size, float arm, float thick,
                          TargetHudColor color) {
    const float x0 = cx - half_size;
    const float y0 = cy - half_size;
    const float x1 = cx + half_size;
    const float y1 = cy + half_size;

    // Top-left
    out.quads.push_back({x0, y0, arm, thick, color});
    out.quads.push_back({x0, y0, thick, arm, color});
    // Top-right
    out.quads.push_back({x1 - arm, y0, arm, thick, color});
    out.quads.push_back({x1 - thick, y0, thick, arm, color});
    // Bottom-left
    out.quads.push_back({x0, y1 - thick, arm, thick, color});
    out.quads.push_back({x0, y1 - arm, thick, arm, color});
    // Bottom-right
    out.quads.push_back({x1 - arm, y1 - thick, arm, thick, color});
    out.quads.push_back({x1 - thick, y1 - arm, thick, arm, color});
}

} // namespace

void target_ds_to_window(const TargetHudViewport& vp, float ds_x, float ds_y,
                         float& out_px, float& out_py) {
    const float total_w = 256.0f + 2.0f * static_cast<float>(vp.wide_extra);
    const float sx = vp.w / total_w;
    const float sy = vp.h / 192.0f;
    out_px = vp.x + (ds_x + static_cast<float>(vp.wide_extra)) * sx;
    out_py = vp.y + ds_y * sy;
}

void build_target_hud(const TargetHudState& state, const TargetHudViewport& vp,
                      TargetHudDrawList& out) {
    out.clear();
    if (!state.visible || vp.w <= 0.0f || vp.h <= 0.0f) return;

    // Uniform icon scale from vertical DS ratio so brackets stay square in 4:3, 16:9, 21:9, and portrait.
    const float unit = std::max(0.75f, vp.h / 192.0f);

    // 1. Boomerang polyline preview (drawn underneath markers).
    if (state.path_count >= 2) {
        const TargetHudColor line_col = state.path_too_long_flash ? kColorPathWarn : kColorPathLine;
        const float thick = std::max(1.5f, 1.8f * unit);
        for (int i = 0; i + 1 < state.path_count; ++i) {
            float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
            target_ds_to_window(vp, state.path_points[i].x, state.path_points[i].y, x0, y0);
            target_ds_to_window(vp, state.path_points[i + 1].x, state.path_points[i + 1].y, x1, y1);
            out.lines.push_back({x0, y0, x1, y1, thick, line_col});
        }
    }

    // 2. Two-post rope preview.
    if (state.rope_preview) {
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        target_ds_to_window(vp, state.rope_x0, state.rope_y0, x0, y0);
        target_ds_to_window(vp, state.rope_x1, state.rope_y1, x1, y1);
        out.lines.push_back({x0, y0, x1, y1, std::max(1.5f, 2.0f * unit), kColorRopeLine});
    }

    // 3. Markers: non-selected faint dots first, selected 4-corner brackets on top.
    for (int pass = 0; pass < 2; ++pass) {
        const bool draw_selected = (pass == 1);
        for (int i = 0; i < state.marker_count; ++i) {
            const TargetHudMarker& m = state.markers[i];
            if (m.is_selected != draw_selected) continue;

            float cx = 0.0f, cy = 0.0f;
            target_ds_to_window(vp, m.x, m.y, cx, cy);

            if (m.is_selected) {
                const float half = std::clamp(m.radius_px, 8.0f, 26.0f) * unit;
                const float arm = std::max(4.0f, half * 0.42f);
                const float thick = std::max(1.8f, 1.8f * unit);
                const TargetHudColor col = (m.kind == TargetKind::Enemy)
                                               ? kColorSelectedEnemy
                                               : kColorSelectedObject;
                const float edge = std::max(1.0f, 0.6f * unit);
                emit_corner_brackets(out, cx, cy, half + edge, arm + 2.0f * edge, thick + 2.0f * edge, kColorSelectedEdge);
                emit_corner_brackets(out, cx, cy, half, arm, thick, col);
            } else {
                // Small faint dot (shape-distinct from brackets).
                const float dot_sz = std::max(3.0f, 3.6f * unit);
                out.quads.push_back({cx - dot_sz * 0.5f, cy - dot_sz * 0.5f,
                                     dot_sz, dot_sz, kColorCandidateDot});
            }

            // Boomerang queue badge (1..5).
            if (m.queue_number >= 1 && m.queue_number <= kMaxBoomerangQueue) {
                const float badge_w = 10.0f * unit;
                const float badge_h = 11.0f * unit;
                const float bx = cx;
                const float by = cy - std::clamp(m.radius_px, 8.0f, 26.0f) * unit - badge_h * 0.65f;
                out.quads.push_back({bx - badge_w * 0.5f, by - badge_h * 0.5f,
                                     badge_w, badge_h, kColorQueueBadgeBg});
                emit_digit_1_to_5(out, m.queue_number, bx, by, unit, kColorQueueDigit);
            }
        }
    }
}

} // namespace ntr
