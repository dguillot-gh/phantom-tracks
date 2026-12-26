// Concrete ISaveIsolationHost bridging ntr::SaveSink (engine/frontend/src/save_sink.hpp)
// with SandboxSession (engine/remaster/sandbox/SandboxSession.h).
// Guarantees the player's real save file is never opened for writing while sandboxed.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "SandboxSession.h"
#include "save_sink.hpp"

namespace ntr {

class SaveSinkIsolationHost final : public remaster::sandbox::ISaveIsolationHost {
public:
    using MountCallback = std::function<bool(const std::vector<uint8_t>& initial_bytes, bool is_snapshot)>;
    using RestoreCallback = std::function<bool()>;

    SaveSinkIsolationHost(SaveSink& sink,
                          std::atomic<bool>& sandboxed_flag,
                          std::atomic<bool>& ra_hardcore_flag,
                          MountCallback on_mount = nullptr,
                          RestoreCallback on_restore = nullptr)
        : sink_(sink),
          sandboxed_flag_(sandboxed_flag),
          ra_hardcore_flag_(ra_hardcore_flag),
          on_mount_(std::move(on_mount)),
          on_restore_(std::move(on_restore)) {}

    bool detach_real_sram() override {
        sink_.enter_sandbox();
        sandboxed_flag_.store(true);
        return sink_.sandboxed();
    }

    bool mount_ephemeral_sram(const std::vector<uint8_t>& initial_bytes,
                              bool is_snapshot) override {
        if (!sink_.sandboxed()) return false;
        ephemeral_sram_ = initial_bytes;
        if (on_mount_) return on_mount_(ephemeral_sram_, is_snapshot);
        return true;
    }

    bool restore_real_sram() override {
        if (on_restore_ && !on_restore_()) {
            return false;
        }
        ephemeral_sram_.clear();
        std::string detail;
        const bool clean = sink_.exit_sandbox(&detail);
        last_sink_detail_ = std::move(detail);
        sandboxed_flag_.store(false);
        return clean;
    }

    bool is_ra_hardcore_enabled() const override { return ra_hardcore_flag_.load(); }
    void set_ra_hardcore_enabled(bool enabled) override { ra_hardcore_flag_.store(enabled); }

    const std::vector<uint8_t>& ephemeral_sram() const { return ephemeral_sram_; }
    const std::string& last_sink_detail() const { return last_sink_detail_; }

private:
    SaveSink& sink_;
    std::atomic<bool>& sandboxed_flag_;
    std::atomic<bool>& ra_hardcore_flag_;
    MountCallback on_mount_;
    RestoreCallback on_restore_;
    std::vector<uint8_t> ephemeral_sram_;
    std::string last_sink_detail_;
};

}  // namespace ntr
