// melonDS adapter implementing IRenderSceneCapture by wrapping gx_match 3D scene capture.
// All melonDS headers are strictly isolated inside backends/melonds/.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "gx_match.hpp"
#include "i_render_scene_capture.hpp"

namespace ntr::remaster::melonds {

class MelonDSSceneCapture final : public IRenderSceneCapture {
public:
    MelonDSSceneCapture() = default;

    // Classic mode MUST leave enabled = false for 0.0 ms overhead.
    void setEnabled(bool enabled) noexcept { enabled_ = enabled; }
    bool enabled() const noexcept { return enabled_; }

    void setGameId(GameId game_id) noexcept { game_id_ = game_id; }

    // Feeds a captured GX command stream from the runtime (gx_stream / gx_match) for conversion
    // into a backend-agnostic CapturedScene on the next captureFrame() call. Not copied: `entries` must live until then
    // (nullptr clears it).
    void setLatestGxStream(const std::vector<ntr::gx::Entry>* entries,
                           uint64_t frame_serial,
                           bool capture_pass) noexcept;

    // IRenderSceneCapture
    bool captureFrame(CapturedScene& out_scene) override;
    void setCameraOverride(const CameraOverride& override_cam) override;
    bool submitRemasteredScene(const CapturedScene& scene) override;

private:
    bool enabled_ = false;
    GameId game_id_ = GameId::Unknown;
    const std::vector<ntr::gx::Entry>* latest_entries_ = nullptr;
    uint64_t latest_frame_serial_ = 0;
    bool latest_capture_pass_ = false;
    CameraOverride camera_override_{};
    std::unordered_map<uint64_t, uint32_t> instance_counts_;
};

}  // namespace ntr::remaster::melonds
