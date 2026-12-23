// Null backend implementations for headless unit tests and Classic-mode builds without melonDS.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include "i_hud_compositor_hook.hpp"
#include "i_render_scene_capture.hpp"
#include "i_texture_source.hpp"

namespace ntr::remaster {

class NullTextureSource final : public ITextureSource {
public:
    explicit NullTextureSource(GameId game_id = GameId::Unknown, uint32_t rom_crc32 = 0) noexcept
        : game_id_(game_id), rom_crc32_(rom_crc32) {}

    GameId activeGameId() const override { return game_id_; }
    uint32_t activeRomCrc32() const override { return rom_crc32_; }

    bool fetchRgba8(const TextureKey& /*key*/,
                    uint32_t& out_width,
                    uint32_t& out_height,
                    std::vector<uint8_t>& out_rgba8) const override {
        out_width = 0;
        out_height = 0;
        out_rgba8.clear();
        return false;
    }

    void setUploadInterceptor(TextureUploadInterceptor interceptor) override {
        interceptor_ = std::move(interceptor);
    }

    bool hasInterceptor() const noexcept { return static_cast<bool>(interceptor_); }

private:
    GameId game_id_ = GameId::Unknown;
    uint32_t rom_crc32_ = 0;
    TextureUploadInterceptor interceptor_;
};

class NullSceneCapture final : public IRenderSceneCapture {
public:
    bool captureFrame(CapturedScene& out_scene) override {
        out_scene.clear();
        return false;
    }

    void setCameraOverride(const CameraOverride& override_cam) override {
        camera_override_ = override_cam;
    }

    bool submitRemasteredScene(const CapturedScene& /*scene*/) override { return false; }

    const CameraOverride& cameraOverride() const noexcept { return camera_override_; }

private:
    CameraOverride camera_override_{};
};

class NullHudCompositorHook final : public IHudCompositorHook {
public:
    void setCullRule(const HudCullRule& rule) override { rule_ = rule; }
    HudCullRule currentCullRule() const override { return rule_; }
    void clearCullRules() override { rule_ = HudCullRule{}; }

private:
    HudCullRule rule_{};
};

}  // namespace ntr::remaster
