// Deterministic Free-Cam Replay Clips (Phase 5).
// Records an initial save state + compact per-frame input log (controller + touch),
// with deterministic playback, pause, detached free-cam, Catmull-Rom keyframe splines,
// and 60 FPS clip export.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>
#include <vector>

#include "remaster_types.hpp"

namespace ntr::remaster {

struct ReplayInputFrame {
    uint32_t frame = 0;
    uint16_t buttons = 0;
    uint8_t touch_down = 0;
    uint8_t touch_x = 0;
    uint8_t touch_y = 0;
};

struct CameraKeyframe {
    uint32_t frame = 0;
    Vec3 position{};
    Vec3 look_at{};
    float fov = 45.0f;
};

struct SampledFreeCam {
    Vec3 position{};
    Vec3 look_at{};
    float fov = 45.0f;
};

struct ReplayClip {
    std::vector<uint8_t> initial_savestate;
    std::vector<ReplayInputFrame> inputs;
    std::vector<CameraKeyframe> keyframes;
};

struct ExportedClipFrame {
    uint32_t output_frame_60hz = 0;
    SampledFreeCam camera{};
    ReplayInputFrame input{};
};

class ReplayRecorder {
public:
    enum class Mode : uint8_t {
        Idle = 0,
        Recording = 1,
        Playing = 2,
    };

    Mode mode() const noexcept { return mode_; }
    bool isPaused() const noexcept { return paused_; }
    bool isFreeCamActive() const noexcept { return free_cam_active_; }

    void beginRecording(const std::vector<uint8_t>& initial_savestate);
    void recordInputFrame(const ReplayInputFrame& frame);
    ReplayClip stopRecording();

    void startPlayback(const ReplayClip& clip);
    void pausePlayback(bool paused) noexcept { paused_ = paused; }
    void setFreeCamActive(bool active) noexcept { free_cam_active_ = active; }
    void addKeyframe(const CameraKeyframe& kf);

    // Deterministic input lookup for playback frame index.
    bool getPlaybackInput(uint32_t frame_idx, ReplayInputFrame& out_input) const noexcept;

    // Catmull-Rom spline interpolation between camera keyframes.
    SampledFreeCam sampleFreeCam(float frame_time) const noexcept;

    // Exports deterministic 60 FPS camera + input clip frames.
    std::vector<ExportedClipFrame> exportClipFrames(uint32_t target_fps = 60) const;

    // Clean memory teardown on stop.
    void stop() noexcept;

    size_t inputCount() const noexcept { return clip_.inputs.size(); }
    size_t keyframeCount() const noexcept { return clip_.keyframes.size(); }
    size_t savestateBytes() const noexcept { return clip_.initial_savestate.size(); }

private:
    Mode mode_ = Mode::Idle;
    bool paused_ = false;
    bool free_cam_active_ = false;
    ReplayClip clip_{};
};

}  // namespace ntr::remaster
