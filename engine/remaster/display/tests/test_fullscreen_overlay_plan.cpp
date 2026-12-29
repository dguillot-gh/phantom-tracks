// Unit tests for ComputeOverlayFullscreenPlan, OpenGL viewport alignment,
// multi-monitor layouts, Windows DPI scaling (100%/125%/150%/200%), live
// resolution changes, and mouse/touch edge mapping (Issue #123).

#include "fullscreen_overlay_plan.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using remaster::display::ComputeNormalFullscreenPlan;
using remaster::display::ComputeOverlayFullscreenPlan;
using remaster::display::DisplayRect;
using remaster::display::FullscreenType;
using remaster::display::FullscreenTypeFromConfigString;
using remaster::display::FullscreenTypeFromInt;
using remaster::display::FullscreenTypeToConfigString;
using remaster::display::MapNormalizedTouchToVisible;
using remaster::display::MapWindowMouseToVisible;
using remaster::display::MapWindowMouseToVisibleNormalized;
using remaster::display::MonitorInfo;
using remaster::display::OverlayEdgeExtension;
using remaster::display::OverlayFullscreenPlan;
using remaster::display::Point2D;

int g_failures = 0;

void Check(bool cond, const char* expr, const char* test_name, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] %s:%d: %s\n", test_name, line, expr);
        ++g_failures;
    }
}

bool ApproxEqual(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

#define EXPECT_TRUE(cond) Check((cond), #cond, __func__, __LINE__)
#define EXPECT_EQ(a, b) Check(((a) == (b)), #a " == " #b, __func__, __LINE__)
#define EXPECT_NEAR(a, b, eps) Check(ApproxEqual((a), (b), (eps)), #a " ~= " #b, __func__, __LINE__)

void TestSingleMonitor1080p100Percent() {
    MonitorInfo m1{1, {0, 0, 1920, 1080}, {0, 0, 1920, 1040}, 1.0f, 1.0f, true};
    std::vector<MonitorInfo> all{m1};

    const OverlayFullscreenPlan plan = ComputeOverlayFullscreenPlan(m1, all);
    EXPECT_TRUE(plan.valid);
    EXPECT_EQ(plan.edge_extension, OverlayEdgeExtension::Bottom);
    EXPECT_EQ(plan.window_rect.x, 0);
    EXPECT_EQ(plan.window_rect.y, 0);
    EXPECT_EQ(plan.window_rect.w, 1920);
    EXPECT_EQ(plan.window_rect.h, 1081);
    EXPECT_TRUE(plan.covers_full_monitor);
    EXPECT_TRUE(!plan.exact_monitor_match);
    EXPECT_TRUE(!plan.spills_into_neighbor);

    // Visible rect matches monitor; GL viewport skips the 1 off-screen bottom pixel.
    EXPECT_EQ(plan.visible_local_rect.x, 0);
    EXPECT_EQ(plan.visible_local_rect.y, 0);
    EXPECT_EQ(plan.visible_local_rect.w, 1920);
    EXPECT_EQ(plan.visible_local_rect.h, 1080);
    EXPECT_EQ(plan.framebuffer_w, 1920);
    EXPECT_EQ(plan.framebuffer_h, 1081);
    EXPECT_EQ(plan.gl_viewport.x, 0);
    EXPECT_EQ(plan.gl_viewport.y, 1);
    EXPECT_EQ(plan.gl_viewport.w, 1920);
    EXPECT_EQ(plan.gl_viewport.h, 1080);
}

void TestWindowsScaling125And150Percent() {
    // Case A: Per-Monitor-V2 DPI aware (SDL3 default on Windows):
    // Display bounds are physical pixels, content_scale = 1.25 / 1.50, pixel_density = 1.0.
    {
        MonitorInfo m1440_125{1, {0, 0, 2560, 1440}, {0, 0, 2560, 1390}, 1.25f, 1.0f, true};
        std::vector<MonitorInfo> all{m1440_125};
        const auto plan = ComputeOverlayFullscreenPlan(m1440_125, all);
        EXPECT_TRUE(plan.valid);
        EXPECT_EQ(plan.window_rect.w, 2560);
        EXPECT_EQ(plan.window_rect.h, 1441);
        EXPECT_EQ(plan.gl_viewport.y, 1);
        EXPECT_EQ(plan.gl_viewport.w, 2560);
        EXPECT_EQ(plan.gl_viewport.h, 1440);
        EXPECT_TRUE(plan.covers_full_monitor);
        EXPECT_TRUE(!plan.exact_monitor_match);
    }

    // Case B: High-DPI scaled logical coordinate mode (pixel_density = 1.50 on 4K -> 2560x1440 logical).
    {
        MonitorInfo m4k_150{1, {0, 0, 2560, 1440}, {0, 0, 2560, 1400}, 1.5f, 1.5f, true};
        std::vector<MonitorInfo> all{m4k_150};
        const auto plan = ComputeOverlayFullscreenPlan(m4k_150, all);
        EXPECT_TRUE(plan.valid);
        EXPECT_EQ(plan.window_rect.w, 2560);
        EXPECT_EQ(plan.window_rect.h, 1441);
        EXPECT_EQ(plan.framebuffer_w, 3840);
        EXPECT_EQ(plan.framebuffer_h, 2162);  // round(1441 * 1.5) == 2162
        EXPECT_EQ(plan.gl_viewport.x, 0);
        EXPECT_EQ(plan.gl_viewport.y, 2);     // 2162 - 2160 == 2 off-screen px at bottom
        EXPECT_EQ(plan.gl_viewport.w, 3840);
        EXPECT_EQ(plan.gl_viewport.h, 2160);
        EXPECT_TRUE(plan.covers_full_monitor);
        EXPECT_TRUE(!plan.exact_monitor_match);
    }

    // Case C: 125% logical coordinate mode (1920x1080 physical -> 1536x864 logical, density 1.25).
    {
        MonitorInfo m1080_125{1, {0, 0, 1536, 864}, {0, 0, 1536, 824}, 1.25f, 1.25f, true};
        std::vector<MonitorInfo> all{m1080_125};
        const auto plan = ComputeOverlayFullscreenPlan(m1080_125, all);
        EXPECT_TRUE(plan.valid);
        EXPECT_EQ(plan.window_rect.w, 1536);
        EXPECT_EQ(plan.window_rect.h, 865);
        EXPECT_EQ(plan.framebuffer_w, 1920);
        EXPECT_EQ(plan.framebuffer_h, 1081);  // round(865 * 1.25) == 1081
        EXPECT_EQ(plan.gl_viewport.y, 1);
        EXPECT_EQ(plan.gl_viewport.w, 1920);
        EXPECT_EQ(plan.gl_viewport.h, 1080);
    }
}

void TestDualMonitorSideBySideNegativeCoords() {
    // Left secondary monitor at negative X (-1920, 0), right primary 1440p @ 125%.
    MonitorInfo left{1, {-1920, 180, 1920, 1080}, {-1920, 180, 1920, 1040}, 1.0f, 1.0f, false};
    MonitorInfo right{2, {0, 0, 2560, 1440}, {0, 0, 2560, 1390}, 1.25f, 1.0f, true};
    std::vector<MonitorInfo> all{left, right};

    const auto left_plan = ComputeOverlayFullscreenPlan(left, all);
    EXPECT_TRUE(left_plan.valid);
    EXPECT_EQ(left_plan.edge_extension, OverlayEdgeExtension::Bottom);
    EXPECT_EQ(left_plan.window_rect.x, -1920);
    EXPECT_EQ(left_plan.window_rect.y, 180);
    EXPECT_EQ(left_plan.window_rect.w, 1920);
    EXPECT_EQ(left_plan.window_rect.h, 1081);
    EXPECT_TRUE(!left_plan.spills_into_neighbor);

    const auto right_plan = ComputeOverlayFullscreenPlan(right, all);
    EXPECT_TRUE(right_plan.valid);
    EXPECT_EQ(right_plan.edge_extension, OverlayEdgeExtension::Bottom);
    EXPECT_EQ(right_plan.window_rect.x, 0);
    EXPECT_EQ(right_plan.window_rect.y, 0);
    EXPECT_EQ(right_plan.window_rect.w, 2560);
    EXPECT_EQ(right_plan.window_rect.h, 1441);
    EXPECT_TRUE(!right_plan.spills_into_neighbor);
}

void TestDualMonitorVerticalStackAvoidsSpill() {
    // Top monitor sits directly above bottom monitor.
    MonitorInfo top{1, {0, -1080, 1920, 1080}, {0, -1080, 1920, 1080}, 1.0f, 1.0f, false};
    MonitorInfo bottom{2, {0, 0, 1920, 1080}, {0, 0, 1920, 1040}, 1.0f, 1.0f, true};
    std::vector<MonitorInfo> all{top, bottom};

    // Top monitor MUST extend upward (y = -1081, h = 1081) so it does not spill
    // 1 pixel onto the bottom monitor's top edge.
    const auto top_plan = ComputeOverlayFullscreenPlan(top, all);
    EXPECT_TRUE(top_plan.valid);
    EXPECT_EQ(top_plan.edge_extension, OverlayEdgeExtension::Top);
    EXPECT_EQ(top_plan.window_rect.x, 0);
    EXPECT_EQ(top_plan.window_rect.y, -1081);
    EXPECT_EQ(top_plan.window_rect.w, 1920);
    EXPECT_EQ(top_plan.window_rect.h, 1081);
    EXPECT_TRUE(top_plan.covers_full_monitor);
    EXPECT_TRUE(!top_plan.spills_into_neighbor);

    // Visible area starts at window-local y = 1; in OpenGL bottom-left coords,
    // the visible area starts at gl_y = 0 (skipping the off-screen top pixel).
    EXPECT_EQ(top_plan.visible_local_rect.x, 0);
    EXPECT_EQ(top_plan.visible_local_rect.y, 1);
    EXPECT_EQ(top_plan.gl_viewport.x, 0);
    EXPECT_EQ(top_plan.gl_viewport.y, 0);
    EXPECT_EQ(top_plan.gl_viewport.w, 1920);
    EXPECT_EQ(top_plan.gl_viewport.h, 1080);

    // Bottom monitor has free space below, so it extends downward.
    const auto bottom_plan = ComputeOverlayFullscreenPlan(bottom, all);
    EXPECT_EQ(bottom_plan.edge_extension, OverlayEdgeExtension::Bottom);
    EXPECT_EQ(bottom_plan.window_rect.y, 0);
    EXPECT_EQ(bottom_plan.window_rect.h, 1081);
    EXPECT_TRUE(!bottom_plan.spills_into_neighbor);
}

void TestTripleVerticalStackPicksRightEdge() {
    MonitorInfo top{1, {0, -1080, 1920, 1080}, {}, 1.0f, 1.0f, false};
    MonitorInfo mid{2, {0, 0, 1920, 1080}, {}, 1.0f, 1.0f, true};
    MonitorInfo bot{3, {0, 1080, 1920, 1080}, {}, 1.0f, 1.0f, false};
    std::vector<MonitorInfo> all{top, mid, bot};

    const auto mid_plan = ComputeOverlayFullscreenPlan(mid, all);
    EXPECT_TRUE(mid_plan.valid);
    EXPECT_EQ(mid_plan.edge_extension, OverlayEdgeExtension::Right);
    EXPECT_EQ(mid_plan.window_rect.x, 0);
    EXPECT_EQ(mid_plan.window_rect.y, 0);
    EXPECT_EQ(mid_plan.window_rect.w, 1921);
    EXPECT_EQ(mid_plan.window_rect.h, 1080);
    EXPECT_TRUE(!mid_plan.spills_into_neighbor);
    EXPECT_EQ(mid_plan.gl_viewport.x, 0);
    EXPECT_EQ(mid_plan.gl_viewport.y, 0);
    EXPECT_EQ(mid_plan.gl_viewport.w, 1920);
    EXPECT_EQ(mid_plan.gl_viewport.h, 1080);
}

void TestSurroundedMonitorFallback() {
    MonitorInfo center{5, {0, 0, 1920, 1080}, {}, 1.0f, 1.0f, true};
    std::vector<MonitorInfo> all{
        center,
        {1, {0, -1080, 1920, 1080}, {}, 1.0f, 1.0f, false},
        {2, {0, 1080, 1920, 1080}, {}, 1.0f, 1.0f, false},
        {3, {-1920, 0, 1920, 1080}, {}, 1.0f, 1.0f, false},
        {4, {1920, 0, 1920, 1080}, {}, 1.0f, 1.0f, false},
    };
    const auto plan = ComputeOverlayFullscreenPlan(center, all);
    EXPECT_TRUE(plan.valid);
    EXPECT_EQ(plan.edge_extension, OverlayEdgeExtension::Bottom);
    EXPECT_TRUE(plan.covers_full_monitor);
    EXPECT_TRUE(!plan.exact_monitor_match);
    EXPECT_TRUE(plan.spills_into_neighbor);
}

void TestResolutionChangeWhilePlaying() {
    // Simulate mid-session resolution switch: 1920x1080 -> 2560x1440 -> 1280x720.
    const DisplayRect modes[3] = {
        {0, 0, 1920, 1080},
        {0, 0, 2560, 1440},
        {0, 0, 1280, 720},
    };
    for (const auto& mode : modes) {
        MonitorInfo m{1, mode, mode, 1.0f, 1.0f, true};
        std::vector<MonitorInfo> all{m};
        const auto plan = ComputeOverlayFullscreenPlan(m, all);
        EXPECT_TRUE(plan.valid);
        EXPECT_EQ(plan.window_rect.w, mode.w);
        EXPECT_EQ(plan.window_rect.h, mode.h + 1);
        EXPECT_EQ(plan.gl_viewport.w, mode.w);
        EXPECT_EQ(plan.gl_viewport.h, mode.h);
    }
}

void TestMouseAndTouchAllFourEdges() {
    // 1. Bottom-extended 1920x1080 window (win = 1920x1081, visible = (0,0,1920,1080)).
    {
        MonitorInfo m{1, {0, 0, 1920, 1080}, {}, 1.0f, 1.0f, true};
        std::vector<MonitorInfo> all{m};
        const auto plan = ComputeOverlayFullscreenPlan(m, all);

        // Mouse at all 4 monitor edges: x in {0, 1919}, y in {0, 1079}.
        const Point2D tl = MapWindowMouseToVisibleNormalized(0.0f, 0.0f, plan);
        const Point2D tr = MapWindowMouseToVisibleNormalized(1919.0f, 0.0f, plan);
        const Point2D bl = MapWindowMouseToVisibleNormalized(0.0f, 1079.0f, plan);
        const Point2D br = MapWindowMouseToVisibleNormalized(1919.0f, 1079.0f, plan);
        EXPECT_NEAR(tl.x, 0.0f, 1e-5f);
        EXPECT_NEAR(tl.y, 0.0f, 1e-5f);
        EXPECT_NEAR(tr.x, 1.0f, 1e-5f);
        EXPECT_NEAR(tr.y, 0.0f, 1e-5f);
        EXPECT_NEAR(bl.x, 0.0f, 1e-5f);
        EXPECT_NEAR(bl.y, 1.0f, 1e-5f);
        EXPECT_NEAR(br.x, 1.0f, 1e-5f);
        EXPECT_NEAR(br.y, 1.0f, 1e-5f);

        // Touch at bottom visible edge (y = 1080 / 1081 in window coords) maps to 1.0.
        const Point2D touch_top = MapNormalizedTouchToVisible(0.5f, 0.0f, plan);
        const Point2D touch_bot =
            MapNormalizedTouchToVisible(0.5f, 1080.0f / 1081.0f, plan);
        const Point2D touch_left = MapNormalizedTouchToVisible(0.0f, 0.5f, plan);
        const Point2D touch_right = MapNormalizedTouchToVisible(1.0f, 0.5f, plan);
        EXPECT_NEAR(touch_top.y, 0.0f, 1e-5f);
        EXPECT_NEAR(touch_bot.y, 1.0f, 1e-5f);
        EXPECT_NEAR(touch_left.x, 0.0f, 1e-5f);
        EXPECT_NEAR(touch_right.x, 1.0f, 1e-5f);
    }

    // 2. Top-extended 1920x1080 window (win = (0,-1081,1920,1081), visible_local_y = 1).
    {
        MonitorInfo top{1, {0, -1080, 1920, 1080}, {}, 1.0f, 1.0f, false};
        MonitorInfo bot{2, {0, 0, 1920, 1080}, {}, 1.0f, 1.0f, true};
        std::vector<MonitorInfo> all{top, bot};
        const auto plan = ComputeOverlayFullscreenPlan(top, all);

        // Monitor top edge is at window-local y = 1; monitor bottom edge is y = 1080.
        const Point2D m_top = MapWindowMouseToVisible(100.0f, 1.0f, plan);
        const Point2D m_bot = MapWindowMouseToVisible(100.0f, 1080.0f, plan);
        EXPECT_NEAR(m_top.y, 0.0f, 1e-5f);
        EXPECT_NEAR(m_bot.y, 1079.0f, 1e-5f);

        // Touch at monitor top edge (norm_y = 1 / 1081) maps cleanly to 0.0.
        const Point2D t_top =
            MapNormalizedTouchToVisible(0.5f, 1.0f / 1081.0f, plan);
        const Point2D t_bot = MapNormalizedTouchToVisible(0.5f, 1.0f, plan);
        EXPECT_NEAR(t_top.y, 0.0f, 1e-5f);
        EXPECT_NEAR(t_bot.y, 1.0f, 1e-5f);
    }
}

void TestNormalPlanAndConfigSerialization() {
    MonitorInfo m{1, {0, 0, 1920, 1080}, {}, 1.0f, 1.0f, true};
    const auto normal = ComputeNormalFullscreenPlan(m);
    EXPECT_TRUE(normal.valid);
    EXPECT_TRUE(normal.exact_monitor_match);
    EXPECT_EQ(normal.edge_extension, OverlayEdgeExtension::None);
    EXPECT_EQ(normal.window_rect.w, 1920);
    EXPECT_EQ(normal.window_rect.h, 1080);

    // Default is always Normal (OFF).
    EXPECT_EQ(FullscreenTypeFromConfigString(""), FullscreenType::Normal);
    EXPECT_EQ(FullscreenTypeFromConfigString("normal"), FullscreenType::Normal);
    EXPECT_EQ(FullscreenTypeFromConfigString("invalid_value"), FullscreenType::Normal);
    EXPECT_EQ(FullscreenTypeFromConfigString("overlay"), FullscreenType::OverlayFriendly);
    EXPECT_EQ(FullscreenTypeFromConfigString("OVERLAY"), FullscreenType::OverlayFriendly);
    EXPECT_EQ(FullscreenTypeFromConfigString("1"), FullscreenType::OverlayFriendly);
    EXPECT_EQ(FullscreenTypeFromInt(0), FullscreenType::Normal);
    EXPECT_EQ(FullscreenTypeFromInt(1), FullscreenType::OverlayFriendly);
    EXPECT_EQ(FullscreenTypeFromInt(99), FullscreenType::Normal);
    EXPECT_EQ(FullscreenTypeToConfigString(FullscreenType::Normal), "normal");
    EXPECT_EQ(FullscreenTypeToConfigString(FullscreenType::OverlayFriendly), "overlay");
}

}  // namespace

int main() {
    TestSingleMonitor1080p100Percent();
    TestWindowsScaling125And150Percent();
    TestDualMonitorSideBySideNegativeCoords();
    TestDualMonitorVerticalStackAvoidsSpill();
    TestTripleVerticalStackPicksRightEdge();
    TestSurroundedMonitorFallback();
    TestResolutionChangeWhilePlaying();
    TestMouseAndTouchAllFourEdges();
    TestNormalPlanAndConfigSerialization();

    if (g_failures != 0) {
        std::fprintf(stderr, "FAILED: %d assertion(s) failed.\n", g_failures);
        return EXIT_FAILURE;
    }
    std::printf("PASS: all fullscreen_overlay_plan unit tests passed.\n");
    return EXIT_SUCCESS;
}
