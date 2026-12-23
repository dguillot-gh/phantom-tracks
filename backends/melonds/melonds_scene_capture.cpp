// melonDS adapter implementing IRenderSceneCapture by wrapping gx_match 3D scene capture.
// All melonDS headers are strictly isolated inside backends/melonds/.
#include "melonds_scene_capture.hpp"

#include "gx_match.hpp"

namespace ntr::remaster::melonds {

void MelonDSSceneCapture::setLatestGxStream(const std::vector<ntr::gx::Entry>* entries,
                                            uint64_t frame_serial,
                                            bool capture_pass) noexcept {
    if (!enabled_) return;
    latest_entries_ = entries;
    latest_frame_serial_ = frame_serial;
    latest_capture_pass_ = capture_pass;
}

bool MelonDSSceneCapture::captureFrame(CapturedScene& out_scene) {
    // Classic mode fast path: 0.0 ms overhead.
    if (!enabled_) {
        return false;
    }

    // Reuse backing flat vector capacities (zero per-frame heap allocations once reserved).
    out_scene.clear();
    out_scene.game_id = game_id_;
    out_scene.frame_serial = latest_frame_serial_;
    out_scene.capture_pass = latest_capture_pass_;

    if (!latest_entries_ || latest_entries_->empty()) {
        return false;
    }

    // Extract camera from the GX stream using existing gx_match helper.
    ntr::gx::Camera cam{};
    if (ntr::gx::scene_camera(*latest_entries_, cam)) {
        out_scene.camera_valid = true;
        // (The DS draws p at p r + t, a row vector: its row i is this column-major matrix's column i.)
        out_scene.view = Mat4::identity();
        out_scene.view.m[0] = static_cast<float>(cam.r[0][0]);
        out_scene.view.m[1] = static_cast<float>(cam.r[0][1]);
        out_scene.view.m[2] = static_cast<float>(cam.r[0][2]);
        out_scene.view.m[4] = static_cast<float>(cam.r[1][0]);
        out_scene.view.m[5] = static_cast<float>(cam.r[1][1]);
        out_scene.view.m[6] = static_cast<float>(cam.r[1][2]);
        out_scene.view.m[8] = static_cast<float>(cam.r[2][0]);
        out_scene.view.m[9] = static_cast<float>(cam.r[2][1]);
        out_scene.view.m[10] = static_cast<float>(cam.r[2][2]);
        out_scene.view.m[12] = static_cast<float>(cam.t[0]);
        out_scene.view.m[13] = static_cast<float>(cam.t[1]);
        out_scene.view.m[14] = static_cast<float>(cam.t[2]);
    }

    if (camera_override_.active) {
        out_scene.view = camera_override_.view;
        out_scene.projection = camera_override_.projection;
        out_scene.camera_valid = true;
    }

    // Partition the GX stream into chunks using gx_match::chunks() and record draw call metadata.
    instance_counts_.clear();
    const auto gx_chunks = ntr::gx::chunks(*latest_entries_);
    for (uint32_t i = 0; i < static_cast<uint32_t>(gx_chunks.size()); ++i) {
        const auto& ch = gx_chunks[i];
        CapturedDrawCall dc{};
        dc.key.mesh_hash = ch.shape != 0 ? ch.shape : ch.key;
        // Counted per mesh, not the place in the stream: one object more or less must not rename all those after it.
        dc.key.instance_idx = instance_counts_[dc.key.mesh_hash]++;
        dc.flags = static_cast<uint32_t>(DrawFlags::Opaque);
        if (ch.has_pose) {
            constexpr float kInvFixed = 1.0f / 4096.0f;
            dc.model.m[0] = static_cast<float>(ch.linear[0]) * kInvFixed;
            dc.model.m[1] = static_cast<float>(ch.linear[1]) * kInvFixed;
            dc.model.m[2] = static_cast<float>(ch.linear[2]) * kInvFixed;
            dc.model.m[4] = static_cast<float>(ch.linear[3]) * kInvFixed;
            dc.model.m[5] = static_cast<float>(ch.linear[4]) * kInvFixed;
            dc.model.m[6] = static_cast<float>(ch.linear[5]) * kInvFixed;
            dc.model.m[8] = static_cast<float>(ch.linear[6]) * kInvFixed;
            dc.model.m[9] = static_cast<float>(ch.linear[7]) * kInvFixed;
            dc.model.m[10] = static_cast<float>(ch.linear[8]) * kInvFixed;
            dc.model.m[12] = static_cast<float>(ch.tx) * kInvFixed;
            dc.model.m[13] = static_cast<float>(ch.ty) * kInvFixed;
            dc.model.m[14] = static_cast<float>(ch.tz) * kInvFixed;
        }
        out_scene.draw_calls.push_back(dc);
    }

    return !out_scene.draw_calls.empty();
}

void MelonDSSceneCapture::setCameraOverride(const CameraOverride& override_cam) {
    camera_override_ = override_cam;
}

bool MelonDSSceneCapture::submitRemasteredScene(const CapturedScene& /*scene*/) {
    return false;  // (nothing draws a submitted scene yet: unsupported, so the caller keeps the DS picture)
}

}  // namespace ntr::remaster::melonds
