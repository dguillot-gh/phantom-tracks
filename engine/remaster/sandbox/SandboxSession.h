// Crash-safe session isolator for sandboxed gameplay modes (Theater Mode, Boss Rush).
// Detaches real SRAM writes, mounts ephemeral RAM-backed SRAM (or a compressed .ptsnap snapshot),
// suppresses RetroAchievements Hardcore mode, executes scene warp + flag/inventory setup,
// and restores exact user state on exit (guaranteed via RAII and dirty-marker recovery).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "GameStateAdapter.h"

namespace ntr::remaster::sandbox {

enum class SandboxSramMode : uint8_t {
    EphemeralRam = 0,      // Blank or template RAM-backed SRAM
    CuratedSnapshot = 1,   // Loaded from a .ptsnap snapshot buffer/file
};

struct FileFingerprint {
    bool exists = false;
    uint64_t size = 0;
    uint64_t hash = 0;

    bool operator==(const FileFingerprint& o) const {
        return exists == o.exists && size == o.size && hash == o.hash;
    }
    bool operator!=(const FileFingerprint& o) const { return !(*this == o); }
};

struct SandboxConfig {
    SandboxSramMode mode = SandboxSramMode::EphemeralRam;
    std::filesystem::path real_sram_path;
    std::filesystem::path dirty_marker_path;
    std::filesystem::path snapshot_path;     // Optional .ptsnap file for CuratedSnapshot
    std::vector<uint8_t> template_sram;      // Optional initial SRAM bytes for EphemeralRam
    bool suppress_ra_hardcore = true;
    bool restore_on_destroy = true;
    std::string session_label = "sandbox";
};

// Host bridge implemented by the runtime/frontend to swap active SRAM handles and RA gating.
class ISaveIsolationHost {
public:
    virtual ~ISaveIsolationHost() = default;

    // Detach real SRAM file so guest saves can never hit disk at the real save path.
    virtual bool detach_real_sram() = 0;
    // Mount an ephemeral in-memory SRAM buffer (or decoded snapshot bytes) for the sandbox session.
    virtual bool mount_ephemeral_sram(const std::vector<uint8_t>& initial_bytes,
                                      bool is_snapshot) = 0;
    // Tear down ephemeral SRAM and reattach the player's real SRAM handle untouched.
    virtual bool restore_real_sram() = 0;

    // RetroAchievements Hardcore mode gating.
    virtual bool is_ra_hardcore_enabled() const = 0;
    virtual void set_ra_hardcore_enabled(bool enabled) = 0;
};

struct SettingsSnapshot {
    std::function<void()> restore;
    bool has_restore() const { return static_cast<bool>(restore); }
    void invoke() {
        if (restore) {
            auto fn = std::move(restore);
            restore = nullptr;
            fn();
        }
    }
};

// Compressed .ptsnap container helpers (magic "PTSN", version 1, RLE compression + FNV-1a-32 checksum).
std::vector<uint8_t> encode_ptsnap(const std::vector<uint8_t>& raw_bytes, bool compress = true);
bool decode_ptsnap(const std::vector<uint8_t>& encoded,
                   std::vector<uint8_t>& out_raw,
                   std::string* error = nullptr);
bool is_ptsnap_container(const std::vector<uint8_t>& bytes);

class SandboxSession {
public:
    SandboxSession() = default;
    ~SandboxSession();

    SandboxSession(const SandboxSession&) = delete;
    SandboxSession& operator=(const SandboxSession&) = delete;

    SandboxSession(SandboxSession&& other) noexcept;
    SandboxSession& operator=(SandboxSession&& other) noexcept;

    bool active() const { return active_; }
    const SandboxConfig& config() const { return config_; }
    const FileFingerprint& real_fingerprint_at_enter() const { return real_at_enter_; }
    bool ra_hardcore_was_enabled() const { return ra_was_hardcore_; }
    bool last_restore_verified_clean() const { return last_restore_clean_; }
    const std::string& last_report() const { return last_report_; }

    // Capture a restoration callback for audio/video/input overrides made during the sandbox.
    void attach_settings_snapshot(SettingsSnapshot snapshot);

    // Enters sandbox isolation: writes dirty marker, records real SRAM fingerprint,
    // detaches real SRAM writes, mounts ephemeral SRAM, and suppresses RA Hardcore.
    bool EnterSandbox(const SandboxConfig& config, ISaveIsolationHost& host,
                      std::string* error = nullptr);

    // Remounts a fresh ephemeral SRAM or snapshot while remaining inside the active sandbox
    // (used by Movie Mode and Boss Rush transitions without flapping real SRAM or RA Hardcore).
    bool RemountEphemeral(SandboxSramMode mode,
                          const std::filesystem::path& snapshot_path,
                          const std::vector<uint8_t>& template_sram,
                          std::string* error = nullptr);

    // Executes flag patches, inventory patches, and a native scene warp inside the sandbox.
    // Fails if not currently in an active sandbox session.
    bool ExecuteSetup(hooks::IGameStateAdapter& adapter,
                      const hooks::WarpRequest& warp,
                      const hooks::FlagPatchList& flags,
                      const hooks::InventoryPatchList& inventory,
                      std::string* error = nullptr);

    // Exits sandbox isolation: restores settings snapshot, restores real SRAM handle,
    // restores RA Hardcore mode (only if real SRAM restored cleanly), verifies real SRAM
    // matches entry fingerprint, and removes marker.
    bool ExitSandbox(std::string* error = nullptr);

    // Checks whether real SRAM on disk still matches the fingerprint taken at EnterSandbox.
    bool verify_real_sram_unchanged(std::string* detail = nullptr) const;

    // Crash-recovery check to run at startup before mounting normal gameplay saves.
    // If a dirty marker exists from an unclean exit, verifies real SRAM was never modified
    // (never overwrites real SRAM) and removes the stale marker.
    // Returns true if a stale marker was found and handled.
    static bool RecoverIfDirty(const std::filesystem::path& dirty_marker_path,
                               const std::filesystem::path& real_sram_path,
                               std::string* report = nullptr);

    static FileFingerprint fingerprint_file(const std::filesystem::path& path);
    static std::string describe_fingerprint(const FileFingerprint& fp);

private:
    static bool load_initial_payload(SandboxSramMode mode,
                                     const std::filesystem::path& snapshot_path,
                                     const std::vector<uint8_t>& template_sram,
                                     std::vector<uint8_t>& out_bytes,
                                     bool& out_is_snapshot,
                                     std::string* error);
    static bool write_dirty_marker(const SandboxConfig& config,
                                   const FileFingerprint& fp,
                                   std::string* error);
    static bool remove_dirty_marker(const std::filesystem::path& marker_path);

    bool active_ = false;
    SandboxConfig config_{};
    ISaveIsolationHost* host_ = nullptr;
    FileFingerprint real_at_enter_{};
    bool ra_was_hardcore_ = false;
    bool last_restore_clean_ = true;
    std::string last_report_;
    SettingsSnapshot settings_snapshot_{};
};

}  // namespace ntr::remaster::sandbox
