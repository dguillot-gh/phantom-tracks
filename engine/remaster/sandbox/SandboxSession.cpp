#include "SandboxSession.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <utility>

namespace ntr::remaster::sandbox {

namespace fs = std::filesystem;

namespace {

constexpr uint64_t kFnvOffset = 1469598103934665603ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;

bool read_all_bytes(const fs::path& path, std::vector<uint8_t>& out, std::string* error) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        if (error) *error = "failed to open snapshot file: " + path.generic_string();
        return false;
    }
    const auto end = in.tellg();
    if (end < 0) {
        if (error) *error = "failed to stat snapshot file: " + path.generic_string();
        return false;
    }
    out.resize(static_cast<size_t>(end));
    in.seekg(0, std::ios::beg);
    if (!out.empty() && !in.read(reinterpret_cast<char*>(out.data()), end)) {
        if (error) *error = "failed to read snapshot file: " + path.generic_string();
        out.clear();
        return false;
    }
    return true;
}

bool parse_uint64_field(const std::string& content, const char* key, uint64_t& value) {
    const std::string prefix = std::string(key) + "=";
    const size_t pos = content.find(prefix);
    if (pos == std::string::npos) return false;
    const size_t start = pos + prefix.size();
    size_t end = content.find('\n', start);
    if (end == std::string::npos) end = content.size();
    const std::string raw = content.substr(start, end - start);
    char* parse_end = nullptr;
    const unsigned long long parsed = std::strtoull(raw.c_str(), &parse_end, 10);
    if (parse_end == raw.c_str()) return false;
    value = static_cast<uint64_t>(parsed);
    return true;
}

}  // namespace

SandboxSession::~SandboxSession() {
    if (active_ && config_.restore_on_destroy) {
        std::string ignored;
        ExitSandbox(&ignored);
    }
}

SandboxSession::SandboxSession(SandboxSession&& other) noexcept
    : active_(other.active_),
      config_(std::move(other.config_)),
      host_(other.host_),
      real_at_enter_(other.real_at_enter_),
      ra_was_hardcore_(other.ra_was_hardcore_),
      last_restore_clean_(other.last_restore_clean_),
      last_report_(std::move(other.last_report_)),
      settings_snapshot_(std::move(other.settings_snapshot_)) {
    other.active_ = false;
    other.host_ = nullptr;
}

SandboxSession& SandboxSession::operator=(SandboxSession&& other) noexcept {
    if (this == &other) return *this;
    if (active_ && config_.restore_on_destroy) {
        std::string ignored;
        ExitSandbox(&ignored);
    }
    active_ = other.active_;
    config_ = std::move(other.config_);
    host_ = other.host_;
    real_at_enter_ = other.real_at_enter_;
    ra_was_hardcore_ = other.ra_was_hardcore_;
    last_restore_clean_ = other.last_restore_clean_;
    last_report_ = std::move(other.last_report_);
    settings_snapshot_ = std::move(other.settings_snapshot_);
    other.active_ = false;
    other.host_ = nullptr;
    return *this;
}

void SandboxSession::attach_settings_snapshot(SettingsSnapshot snapshot) {
    settings_snapshot_ = std::move(snapshot);
}

bool SandboxSession::EnterSandbox(const SandboxConfig& config,
                                  ISaveIsolationHost& host,
                                  std::string* error) {
    if (active_) {
        if (error) *error = "sandbox session is already active";
        return false;
    }

    // Load initial SRAM payload before touching the host or marker.
    std::vector<uint8_t> initial_bytes;
    bool is_snapshot = false;
    if (config.mode == SandboxSramMode::CuratedSnapshot) {
        if (!config.snapshot_path.empty()) {
            if (!read_all_bytes(config.snapshot_path, initial_bytes, error)) {
                return false;
            }
            is_snapshot = true;
        } else if (!config.template_sram.empty()) {
            initial_bytes = config.template_sram;
            is_snapshot = true;
        } else {
            if (error) *error = "CuratedSnapshot mode requires snapshot_path or template_sram";
            return false;
        }
    } else {
        initial_bytes = config.template_sram;
    }

    const FileFingerprint fp = config.real_sram_path.empty()
                                   ? FileFingerprint{}
                                   : fingerprint_file(config.real_sram_path);

    if (!config.dirty_marker_path.empty()) {
        if (!write_dirty_marker(config, fp, error)) {
            return false;
        }
    }

    if (!host.detach_real_sram()) {
        remove_dirty_marker(config.dirty_marker_path);
        if (error) *error = "host failed to detach real SRAM";
        return false;
    }

    if (!host.mount_ephemeral_sram(initial_bytes, is_snapshot)) {
        host.restore_real_sram();
        remove_dirty_marker(config.dirty_marker_path);
        if (error) *error = "host failed to mount ephemeral SRAM";
        return false;
    }

    ra_was_hardcore_ = host.is_ra_hardcore_enabled();
    if (config.suppress_ra_hardcore && ra_was_hardcore_) {
        host.set_ra_hardcore_enabled(false);
    }

    config_ = config;
    host_ = &host;
    real_at_enter_ = fp;
    active_ = true;
    last_restore_clean_ = true;
    last_report_ = "sandbox entered (" + config_.session_label + ")";
    return true;
}

bool SandboxSession::ExecuteSetup(hooks::IGameStateAdapter& adapter,
                                  const hooks::WarpRequest& warp,
                                  const hooks::FlagPatchList& flags,
                                  const hooks::InventoryPatchList& inventory,
                                  std::string* error) {
    if (!active_) {
        if (error) *error = "cannot execute sandbox setup while session is inactive";
        return false;
    }

    for (const auto& f : flags) {
        if (!adapter.SetFlag(f.flag_id, f.value)) {
            if (error) *error = "failed to apply flag patch " + std::to_string(f.flag_id);
            return false;
        }
    }
    for (const auto& item : inventory) {
        if (!adapter.SetInventory(item)) {
            if (error) *error = "failed to apply inventory patch " + std::to_string(item.item_id);
            return false;
        }
    }
    if (warp.course_id >= 0) {
        if (!adapter.RequestSceneWarp(warp)) {
            if (error) *error = "failed to execute scene warp to course " + std::to_string(warp.course_id);
            return false;
        }
    }
    return true;
}

bool SandboxSession::ExitSandbox(std::string* error) {
    if (!active_) {
        return true;
    }

    // Restore visual/audio/input overrides first.
    settings_snapshot_.invoke();

    bool restored = true;
    if (host_) {
        if (!host_->restore_real_sram()) {
            restored = false;
            if (error) *error = "host failed to restore real SRAM";
        }
        if (config_.suppress_ra_hardcore && ra_was_hardcore_) {
            host_->set_ra_hardcore_enabled(true);
        }
    }

    std::string verify_detail;
    const bool unchanged = verify_real_sram_unchanged(&verify_detail);
    last_restore_clean_ = restored && unchanged;
    last_report_ = verify_detail;

    if (!unchanged && error && error->empty()) {
        *error = verify_detail;
    }

    if (last_restore_clean_ && !config_.dirty_marker_path.empty()) {
        remove_dirty_marker(config_.dirty_marker_path);
    }

    active_ = false;
    host_ = nullptr;
    return last_restore_clean_;
}

bool SandboxSession::verify_real_sram_unchanged(std::string* detail) const {
    if (config_.real_sram_path.empty()) {
        if (detail) *detail = "no real SRAM path configured";
        return true;
    }
    const FileFingerprint now = fingerprint_file(config_.real_sram_path);
    const bool same = (now == real_at_enter_);
    if (detail) {
        *detail = same ? "real SRAM unchanged (" + describe_fingerprint(now) + ")"
                       : "real SRAM CHANGED during sandbox: was " +
                             describe_fingerprint(real_at_enter_) + ", now " +
                             describe_fingerprint(now);
    }
    return same;
}

bool SandboxSession::RecoverIfDirty(const fs::path& dirty_marker_path,
                                    const fs::path& real_sram_path,
                                    std::string* report) {
    std::error_code ec;
    if (dirty_marker_path.empty() || !fs::exists(dirty_marker_path, ec)) {
        return false;
    }

    std::string content;
    {
        std::ifstream in(dirty_marker_path);
        std::stringstream ss;
        ss << in.rdbuf();
        content = ss.str();
    }

    uint64_t exists_num = 0;
    uint64_t size_num = 0;
    uint64_t hash_num = 0;
    const bool parsed = parse_uint64_field(content, "exists", exists_num) &&
                        parse_uint64_field(content, "size", size_num) &&
                        parse_uint64_field(content, "hash", hash_num);

    const FileFingerprint now = real_sram_path.empty()
                                    ? FileFingerprint{}
                                    : fingerprint_file(real_sram_path);
    if (parsed) {
        const FileFingerprint recorded{exists_num != 0, size_num, hash_num};
        if (now == recorded) {
            if (report) {
                *report = "recovered from unclean sandbox exit; real SRAM intact (" +
                          describe_fingerprint(now) + ")";
            }
        } else {
            if (report) {
                *report = "recovered from unclean sandbox exit; WARNING real SRAM differs: "
                          "recorded " +
                          describe_fingerprint(recorded) + ", now " + describe_fingerprint(now);
            }
        }
    } else if (report) {
        *report = "recovered from unclean sandbox exit; cleared unreadable dirty marker";
    }

    remove_dirty_marker(dirty_marker_path);
    return true;
}

FileFingerprint SandboxSession::fingerprint_file(const fs::path& path) {
    FileFingerprint fp;
    std::ifstream in(path, std::ios::binary);
    if (!in) return fp;
    fp.exists = true;
    uint64_t h = kFnvOffset;
    char buf[65536];
    for (;;) {
        in.read(buf, sizeof buf);
        const std::streamsize n = in.gcount();
        if (n <= 0) break;
        for (std::streamsize i = 0; i < n; i++) {
            h ^= static_cast<uint8_t>(buf[i]);
            h *= kFnvPrime;
        }
        fp.size += static_cast<uint64_t>(n);
    }
    fp.hash = h;
    return fp;
}

std::string SandboxSession::describe_fingerprint(const FileFingerprint& fp) {
    if (!fp.exists) return "no file";
    char text[64];
    std::snprintf(text, sizeof text, "%llu bytes, %016llx",
                  static_cast<unsigned long long>(fp.size),
                  static_cast<unsigned long long>(fp.hash));
    return text;
}

bool SandboxSession::write_dirty_marker(const SandboxConfig& config,
                                        const FileFingerprint& fp,
                                        std::string* error) {
    std::error_code ec;
    const fs::path parent = config.dirty_marker_path.parent_path();
    if (!parent.empty()) {
        fs::create_directories(parent, ec);
    }
    fs::path tmp = config.dirty_marker_path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "failed to write sandbox dirty marker: " + tmp.generic_string();
            return false;
        }
        out << "session=" << config.session_label << "\n"
            << "real_sram=" << config.real_sram_path.generic_string() << "\n"
            << "exists=" << (fp.exists ? 1 : 0) << "\n"
            << "size=" << fp.size << "\n"
            << "hash=" << fp.hash << "\n";
        out.flush();
        if (!out) {
            if (error) *error = "failed to flush sandbox dirty marker: " + tmp.generic_string();
            return false;
        }
    }
    fs::rename(tmp, config.dirty_marker_path, ec);
    if (ec) {
        fs::remove(config.dirty_marker_path, ec);
        ec.clear();
        fs::rename(tmp, config.dirty_marker_path, ec);
        if (ec) {
            if (error) *error = "failed to commit sandbox dirty marker: " + ec.message();
            return false;
        }
    }
    return true;
}

bool SandboxSession::remove_dirty_marker(const fs::path& marker_path) {
    if (marker_path.empty()) return true;
    std::error_code ec;
    fs::remove(marker_path, ec);
    return !ec;
}

}  // namespace ntr::remaster::sandbox
