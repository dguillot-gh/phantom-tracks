// Implementation of Deterministic Free-Cam Replay Clips (Phase 5).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "replay_recorder.hpp"

#include <algorithm>

namespace ntr::remaster {

namespace {

inline float catmull_rom(float p0, float p1, float p2, float p3, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) +
                   (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

inline Vec3 catmull_rom_vec3(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, float t) noexcept {
    return Vec3{
        catmull_rom(p0.x, p1.x, p2.x, p3.x, t),
        catmull_rom(p0.y, p1.y, p2.y, p3.y, t),
        catmull_rom(p0.z, p1.z, p2.z, p3.z, t),
    };
}

}  // namespace

void ReplayRecorder::beginRecording(const std::vector<uint8_t>& initial_savestate) {
    stop();
    clip_.initial_savestate = initial_savestate;
    mode_ = Mode::Recording;
}

void ReplayRecorder::recordInputFrame(const ReplayInputFrame& frame) {
    if (mode_ != Mode::Recording) return;
    clip_.inputs.push_back(frame);
}

ReplayClip ReplayRecorder::stopRecording() {
    ReplayClip out = std::move(clip_);
    stop();
    return out;
}

void ReplayRecorder::startPlayback(const ReplayClip& clip) {
    stop();
    clip_ = clip;
    std::sort(clip_.keyframes.begin(), clip_.keyframes.end(),
              [](const CameraKeyframe& a, const CameraKeyframe& b) { return a.frame < b.frame; });
    mode_ = Mode::Playing;
    paused_ = false;
}

void ReplayRecorder::addKeyframe(const CameraKeyframe& kf) {
    clip_.keyframes.push_back(kf);
    std::sort(clip_.keyframes.begin(), clip_.keyframes.end(),
              [](const CameraKeyframe& a, const CameraKeyframe& b) { return a.frame < b.frame; });
}

bool ReplayRecorder::getPlaybackInput(uint32_t frame_idx, ReplayInputFrame& out_input) const noexcept {
    if (mode_ != Mode::Playing || frame_idx >= clip_.inputs.size()) {
        return false;
    }
    out_input = clip_.inputs[frame_idx];
    return true;
}

SampledFreeCam ReplayRecorder::sampleFreeCam(float frame_time) const noexcept {
    SampledFreeCam out{};
    const auto& kfs = clip_.keyframes;
    if (kfs.empty()) return out;
    if (kfs.size() == 1 || frame_time <= static_cast<float>(kfs.front().frame)) {
        out.position = kfs.front().position;
        out.look_at = kfs.front().look_at;
        out.fov = kfs.front().fov;
        return out;
    }
    if (frame_time >= static_cast<float>(kfs.back().frame)) {
        out.position = kfs.back().position;
        out.look_at = kfs.back().look_at;
        out.fov = kfs.back().fov;
        return out;
    }

    size_t i1 = 0;
    while (i1 + 1 < kfs.size() && static_cast<float>(kfs[i1 + 1].frame) < frame_time) {
        ++i1;
    }
    const size_t i2 = std::min(kfs.size() - 1, i1 + 1);
    const size_t i0 = (i1 > 0) ? (i1 - 1) : i1;
    const size_t i3 = std::min(kfs.size() - 1, i2 + 1);

    const float span = std::max(1e-4f, static_cast<float>(kfs[i2].frame - kfs[i1].frame));
    const float t = std::clamp((frame_time - static_cast<float>(kfs[i1].frame)) / span, 0.0f, 1.0f);

    out.position = catmull_rom_vec3(kfs[i0].position, kfs[i1].position, kfs[i2].position, kfs[i3].position, t);
    out.look_at = catmull_rom_vec3(kfs[i0].look_at, kfs[i1].look_at, kfs[i2].look_at, kfs[i3].look_at, t);
    out.fov = catmull_rom(kfs[i0].fov, kfs[i1].fov, kfs[i2].fov, kfs[i3].fov, t);
    return out;
}

std::vector<ExportedClipFrame> ReplayRecorder::exportClipFrames(uint32_t target_fps) const {
    std::vector<ExportedClipFrame> exported;
    if (clip_.inputs.empty() || target_fps == 0) return exported;

    // 30 Hz game logic frames scaled cleanly to target_fps (default 60 FPS -> 2x).
    const float scale = static_cast<float>(target_fps) / 30.0f;
    const uint32_t total_out = std::max(1u, static_cast<uint32_t>(static_cast<float>(clip_.inputs.size()) * scale));
    exported.reserve(total_out);

    for (uint32_t f = 0; f < total_out; ++f) {
        const float src_time = static_cast<float>(f) / scale;
        const uint32_t src_idx = std::min(static_cast<uint32_t>(clip_.inputs.size() - 1),
                                          static_cast<uint32_t>(src_time));
        ExportedClipFrame ef{};
        ef.output_frame_60hz = f;
        ef.camera = sampleFreeCam(src_time);
        ef.input = clip_.inputs[src_idx];
        exported.push_back(ef);
    }
    return exported;
}

void ReplayRecorder::stop() noexcept {
    mode_ = Mode::Idle;
    paused_ = false;
    free_cam_active_ = false;
    std::vector<uint8_t>().swap(clip_.initial_savestate);
    std::vector<ReplayInputFrame>().swap(clip_.inputs);
    std::vector<CameraKeyframe>().swap(clip_.keyframes);
}

}  // namespace ntr::remaster
