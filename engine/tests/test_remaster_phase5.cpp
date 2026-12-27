#undef NDEBUG  // (a Release test must still run the assertions)
// Headless unit test for Phase 5 of the Phantom Tracks remaster stack:
//   - 60 FPS gx_match matrix interpolation (O(N) sorted merge-join, rigid lerp, teleport guard)
//   - Camera-cut detection (translation jump, FOV > 0.15, >45% draw-count cliff)
//   - Per-object screen-space motion vectors & zero per-frame allocations
//   - CPU overhead check (<= 1.0 ms/frame for 300-draw scene)
//   - Host 60 Hz pacing + pause/resume flush
//   - Deterministic Free-Cam Replay Clips (Catmull-Rom spline, 60 FPS export, clean teardown)
// Compiles and passes strictly WITHOUT melonDS.
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "gx_interp.hpp"
#include "replay_recorder.hpp"

using namespace ntr::remaster;

static CapturedScene make_scene(uint64_t serial, int draw_count, float obj_x, float cam_x, float proj_m0 = 1.0f) {
    CapturedScene s;
    s.frame_serial = serial;
    s.game_id = GameId::PH;
    s.view = Mat4::identity();
    s.view.m[12] = cam_x;
    s.projection = Mat4::identity();
    s.projection.m[0] = proj_m0;
    s.projection.m[5] = proj_m0;
    s.draw_calls.reserve(static_cast<size_t>(draw_count));
    for (int i = 0; i < draw_count; ++i) {
        CapturedDrawCall dc{};
        dc.key = DrawCallKey{0x1000ULL + static_cast<uint64_t>(i), 0u};
        dc.model = Mat4::identity();
        dc.model.m[12] = obj_x + static_cast<float>(i) * 0.25f;
        s.draw_calls.push_back(dc);
    }
    return s;
}

static void test_defaults_and_interpolation() {
    GxInterpolator interp;
    assert(!interp.settings().enhanced_60fps_interp);

    CapturedScene out;
    Vec3 shadow_target{};
    // Classic default: 0.0 ms fast path.
    assert(!interp.buildInterpolatedScene(0.5f, out, shadow_target));

    InterpSettings cfg{};
    cfg.enhanced_60fps_interp = true;
    cfg.interp_cut_threshold = 4.0f;
    cfg.snap_dist_sq = 4.0f;
    interp.setSettings(cfg);
    interp.reserve(64, 64, 64);

    // Push prev and curr scenes (matched moving draw + teleporting draw + new draw).
    CapturedScene prev = make_scene(1, 2, 0.0f, 0.0f);
    prev.draw_calls[1].model.m[12] = 0.0f;
    interp.pushScene(prev);

    CapturedScene curr = make_scene(2, 3, 1.0f, 0.5f);
    curr.draw_calls[1].model.m[12] = 10.0f;  // Teleport (> sqrt(4.0) = 2.0)
    interp.pushScene(curr);

    assert(interp.hasPair());
    assert(!interp.detectCameraCut());
    assert(interp.buildInterpolatedScene(0.5f, out, shadow_target));

    // Matched draw 0 interpolated halfway: 0.0 -> 1.0 at alpha 0.5 => 0.5.
    assert(std::fabs(out.draw_calls[0].model.m[12] - 0.5f) < 1e-4f);
    // The shadow target is the interpolated camera's eye in the world (the view moves points by -eye).
    assert(std::fabs(shadow_target.x + 0.25f) < 1e-4f);
    // Teleporting draw 1 snapped to curr_ (10.0).
    assert(std::fabs(out.draw_calls[1].model.m[12] - 10.0f) < 1e-4f);
    // Unmatched new draw 2 snapped to curr_.
    assert(std::fabs(out.draw_calls[2].model.m[12] - curr.draw_calls[2].model.m[12]) < 1e-4f);

    // Motion vector valid for matched moving draw 0, invalid for teleport & new draw.
    assert(interp.motionVectors().size() == 3);
    assert(interp.motionVectors()[0].valid);
    assert(std::fabs(interp.motionVectors()[0].vx) > 0.0f);
    assert(!interp.motionVectors()[1].valid);
    assert(!interp.motionVectors()[2].valid);

    // Camera-cut: translation jump (> 4.0).
    CapturedScene cut_trans = make_scene(3, 3, 2.0f, 20.0f);
    interp.pushScene(cut_trans);
    assert(interp.detectCameraCut());
    assert(interp.buildInterpolatedScene(0.5f, out, shadow_target));
    assert(std::fabs(out.draw_calls[0].model.m[12] - 2.0f) < 1e-4f);

    // Camera-cut: FOV jump (> 0.15).
    CapturedScene cut_fov = make_scene(4, 3, 2.5f, 20.0f, 1.30f);
    interp.pushScene(cut_fov);
    assert(interp.detectCameraCut());

    // Camera-cut: > 45% draw-count cliff.
    CapturedScene base_many = make_scene(5, 20, 0.0f, 0.0f);
    interp.pushScene(base_many);
    CapturedScene cliff = make_scene(6, 5, 0.5f, 0.0f);
    interp.pushScene(cliff);
    assert(interp.detectCameraCut());

    // Flush prevents smear on pause/resume.
    interp.flush();
    assert(!interp.hasPair());
}

static void test_scale_and_camera_turns() {
    // A scaled model keeps its size, at the ends exactly and between them blended.
    Mat4 a, b;
    a.m[0] = a.m[5] = a.m[10] = 2.0f;
    b.m[0] = b.m[5] = b.m[10] = 4.0f;
    assert(lerp_rigid_matrix(a, a, 1.0f) == a && lerp_rigid_matrix(a, b, 1.0f) == b);
    assert(std::fabs(lerp_rigid_matrix(a, b, 0.5f).m[0] - 3.0f) < 1e-4f);
    // A mirrored model stays mirrored.
    Mat4 mir;
    mir.m[10] = -1.0f;
    assert(lerp_rigid_matrix(mir, mir, 0.5f).m[10] < -0.99f);

    // A small turn far from the world's origin is no cut, and the eye stays where it is halfway through it.
    const auto turned = [](float deg) {
        CapturedScene c = make_scene(1, 4, 0.0f, 0.0f);
        const float r = deg * 3.14159265f / 180.0f, cs = std::cos(r), sn = std::sin(r);
        c.view = Mat4{};
        c.view.m[0] = cs, c.view.m[2] = sn, c.view.m[8] = -sn, c.view.m[10] = cs;
        c.view.m[12] = -cs * 100.0f, c.view.m[14] = -sn * 100.0f;  // (the eye at (100, 0, 0))
        return c;
    };
    GxInterpolator interp;
    InterpSettings cfg{};
    cfg.enhanced_60fps_interp = true;
    interp.setSettings(cfg);
    interp.pushScene(turned(0.0f));
    interp.pushScene(turned(3.0f));
    assert(!interp.detectCameraCut());
    CapturedScene out;
    Vec3 eye{};
    assert(interp.buildInterpolatedScene(0.5f, out, eye));
    assert(std::fabs(eye.x - 100.0f) < 0.01f && std::fabs(eye.z) < 0.01f);
    interp.pushScene(turned(60.0f));
    assert(interp.detectCameraCut());
}

static void test_zero_alloc_and_cpu_budget() {
    GxInterpolator interp;
    InterpSettings cfg{};
    cfg.enhanced_60fps_interp = true;
    interp.setSettings(cfg);
    interp.reserve(0, 0, 320);

    CapturedScene out;
    out.reserve(0, 0, 320);
    const auto cap_p = interp.prevSortedCapacity();
    const auto cap_c = interp.currSortedCapacity();
    const auto cap_mv = interp.motionVectorsCapacity();
    const auto out_ptr = out.draw_calls.data();

    CapturedScene a = make_scene(1, 300, 0.0f, 0.0f);
    CapturedScene b = make_scene(2, 300, 0.4f, 0.1f);
    Vec3 shadow_target{};

    interp.pushScene(a);
    const auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < 100; ++f) {
        interp.pushScene((f & 1) ? a : b);
        assert(interp.buildInterpolatedScene(0.5f, out, shadow_target));
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double avg_ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / 100.0;

    // Zero per-frame heap allocations.
    assert(interp.prevSortedCapacity() == cap_p);
    assert(interp.currSortedCapacity() == cap_c);
    assert(interp.motionVectorsCapacity() == cap_mv);
    assert(out.draw_calls.data() == out_ptr);
    // Strict CPU budget <= 1.0 ms/frame.
    assert(avg_ms <= 1.0);
    std::printf("gx_interp 300-draw avg: %.4f ms/frame\n", avg_ms);
}

static void test_host_60hz_pacer() {
    GxInterpolator interp;
    InterpSettings cfg{};
    cfg.enhanced_60fps_interp = true;
    interp.setSettings(cfg);
    interp.pushScene(make_scene(1, 1, 0.0f, 0.0f));

    Host60HzPacer pacer;
    pacer.notifyLogicTick30Hz();
    const auto now = std::chrono::steady_clock::now();
    assert(!pacer.poll(now).should_present);
    const auto r = pacer.poll(now + std::chrono::milliseconds(17));
    assert(r.should_present && r.is_subframe_b && std::fabs(r.alpha - 1.0f) < 1e-4f);

    pacer.onPauseOrResume(interp);
    assert(!interp.hasPair());
}

static void test_replay_recorder() {
    ReplayRecorder rec;
    std::vector<uint8_t> save = {0xDE, 0xAD, 0xBE, 0xEF};
    rec.beginRecording(save);
    assert(rec.mode() == ReplayRecorder::Mode::Recording);
    for (uint32_t i = 0; i < 10; ++i) {
        rec.recordInputFrame(ReplayInputFrame{i, static_cast<uint16_t>(i & 0xF), 1, 128, 96});
    }
    ReplayClip clip = rec.stopRecording();
    assert(rec.mode() == ReplayRecorder::Mode::Idle);
    assert(clip.inputs.size() == 10 && clip.initial_savestate.size() == 4);

    rec.startPlayback(clip);
    assert(rec.mode() == ReplayRecorder::Mode::Playing);
    rec.pausePlayback(true);
    assert(rec.isPaused());
    rec.setFreeCamActive(true);
    assert(rec.isFreeCamActive());

    ReplayInputFrame in{};
    assert(rec.getPlaybackInput(5, in));
    assert(in.frame == 5 && in.touch_down == 1);

    rec.addKeyframe(CameraKeyframe{0, {0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 45.0f});
    rec.addKeyframe(CameraKeyframe{10, {10.0f, 4.0f, 2.0f}, {5.0f, 0.0f, 0.0f}, 60.0f});
    const SampledFreeCam mid = rec.sampleFreeCam(5.0f);
    assert(mid.position.x > 4.0f && mid.position.x < 6.0f);
    assert(mid.fov > 50.0f && mid.fov < 55.0f);

    const auto exported = rec.exportClipFrames(60);
    assert(exported.size() == 20);  // 10 frames @ 30 Hz -> 20 frames @ 60 Hz

    rec.stop();
    assert(rec.mode() == ReplayRecorder::Mode::Idle);
    assert(rec.inputCount() == 0 && rec.keyframeCount() == 0 && rec.savestateBytes() == 0);
}

int main() {
    test_defaults_and_interpolation();
    test_scale_and_camera_turns();
    test_zero_alloc_and_cpu_budget();
    test_host_60hz_pacer();
    test_replay_recorder();
    std::printf("test_remaster_phase5: all checks passed\n");
    return 0;
}
