#include "SandboxSession.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

namespace ntr::remaster::sandbox {

namespace fs = std::filesystem;

namespace {

constexpr uint64_t kFnv64Offset = 1469598103934665603ull;
constexpr uint64_t kFnv64Prime = 1099511628211ull;
constexpr uint32_t kFnv32Offset = 2166136261u;
constexpr uint32_t kFnv32Prime = 16777619u;

constexpr size_t kPtsnapHeaderSize = 16;
constexpr uint16_t kPtsnapVersion = 1;
constexpr uint16_t kPtsnapFlagRle = 1u << 0;
constexpr uint32_t kPtsnapMaxUncompressed = 16u * 1024u * 1024u;  // 16 MiB safety cap

uint32_t fnv32(const std::vector<uint8_t>& data) {
    uint32_t h = kFnv32Offset;
    for (uint8_t b : data) {
        h ^= b;
        h *= kFnv32Prime;
    }
    return h;
}

void write_u16_le(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void write_u32_le(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

uint16_t read_u16_le(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

// PackBits-style byte RLE: [0..127] = literal run of (n+1) bytes; [128..255] = repeat next byte (257-n) times.
std::vector<uint8_t> rle_compress(const std::vector<uint8_t>& in) {
    std::vector<uint8_t> out;
    out.reserve(in.size());
    size_t i = 0;
    while (i < in.size()) {
        size_t run = 1;
        while (i + run < in.size() && run < 128 && in[i + run] == in[i]) run++;
        if (run >= 3) {
            out.push_back(static_cast<uint8_t>(257 - run));
            out.push_back(in[i]);
            i += run;
            continue;
        }
        const size_t lit_start = i;
        size_t lit_len = 0;
        while (i < in.size() && lit_len < 128) {
            size_t next_run = 1;
            while (i + next_run < in.size() && next_run < 3 && in[i + next_run] == in[i]) next_run++;
            if (next_run >= 3 && lit_len > 0) break;
            i++;
            lit_len++;
        }
        out.push_back(static_cast<uint8_t>(lit_len - 1));
        out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(lit_start),
                   in.begin() + static_cast<std::ptrdiff_t>(lit_start + lit_len));
    }
    return out;
}

bool rle_decompress(const uint8_t* data, size_t size, size_t expected_size, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(expected_size);
    size_t i = 0;
    while (i < size) {
        const uint8_t ctrl = data[i++];
        if (ctrl < 128) {
            const size_t len = static_cast<size_t>(ctrl) + 1;
            if (i + len > size || out.size() + len > expected_size) return false;
            out.insert(out.end(), data + i, data + i + len);
            i += len;
        } else {
            const size_t count = 257u - static_cast<size_t>(ctrl);
            if (i >= size || out.size() + count > expected_size) return false;
            const uint8_t val = data[i++];
            out.insert(out.end(), count, val);
        }
    }
    return out.size() == expected_size;
}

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

// Line-anchored strict unsigned integer parser (cannot match substrings inside session_label/paths).
bool parse_uint64_field(const std::string& content, const char* key, uint64_t& value) {
    const std::string prefix = std::string(key) + "=";
    std::istringstream lines(content);
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() <= prefix.size() || line.compare(0, prefix.size(), prefix) != 0) continue;
        const std::string raw = line.substr(prefix.size());
        if (raw.empty() || raw[0] == '-' || raw[0] == '+') return false;
        char* parse_end = nullptr;
        const unsigned long long parsed = std::strtoull(raw.c_str(), &parse_end, 10);
        if (parse_end == raw.c_str() || *parse_end != '\0') return false;
        value = static_cast<uint64_t>(parsed);
        return true;
    }
    return false;
}

}  // namespace

bool is_ptsnap_container(const std::vector<uint8_t>& bytes) {
    return bytes.size() >= kPtsnapHeaderSize &&
           bytes[0] == 'P' && bytes[1] == 'T' && bytes[2] == 'S' && bytes[3] == 'N';
}

std::vector<uint8_t> encode_ptsnap(const std::vector<uint8_t>& raw_bytes, bool compress) {
    std::vector<uint8_t> payload = compress ? rle_compress(raw_bytes) : raw_bytes;
    uint16_t flags = compress ? kPtsnapFlagRle : 0u;
    if (compress && payload.size() >= raw_bytes.size()) {
        payload = raw_bytes;
        flags = 0u;
    }

    std::vector<uint8_t> out;
    out.reserve(kPtsnapHeaderSize + payload.size());
    out.push_back('P');
    out.push_back('T');
    out.push_back('S');
    out.push_back('N');
    write_u16_le(out, kPtsnapVersion);
    write_u16_le(out, flags);
    write_u32_le(out, static_cast<uint32_t>(raw_bytes.size()));
    write_u32_le(out, fnv32(raw_bytes));
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

bool decode_ptsnap(const std::vector<uint8_t>& encoded,
                   std::vector<uint8_t>& out_raw,
                   std::string* error) {
    if (!is_ptsnap_container(encoded)) {
        if (error) *error = "invalid .ptsnap header magic";
        return false;
    }
    const uint16_t version = read_u16_le(encoded.data() + 4);
    const uint16_t flags = read_u16_le(encoded.data() + 6);
    const uint32_t expected_size = read_u32_le(encoded.data() + 8);
    const uint32_t expected_hash = read_u32_le(encoded.data() + 12);

    if (version != kPtsnapVersion) {
        if (error) *error = "unsupported .ptsnap version: " + std::to_string(version);
        return false;
    }
    if (expected_size > kPtsnapMaxUncompressed) {
        if (error) *error = ".ptsnap payload exceeds safety limit";
        return false;
    }

    const uint8_t* payload = encoded.data() + kPtsnapHeaderSize;
    const size_t payload_size = encoded.size() - kPtsnapHeaderSize;
    std::vector<uint8_t> decoded;
    if ((flags & kPtsnapFlagRle) != 0) {
        if (!rle_decompress(payload, payload_size, expected_size, decoded)) {
            if (error) *error = "corrupt RLE stream in .ptsnap snapshot";
            return false;
        }
    } else {
        if (payload_size != expected_size) {
            if (error) *error = ".ptsnap raw payload size mismatch";
            return false;
        }
        decoded.assign(payload, payload + payload_size);
    }

    if (fnv32(decoded) != expected_hash) {
        if (error) *error = ".ptsnap checksum mismatch";
        return false;
    }
    out_raw = std::move(decoded);
    return true;
}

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
    other.ra_was_hardcore_ = false;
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
    other.ra_was_hardcore_ = false;
    return *this;
}

void SandboxSession::attach_settings_snapshot(SettingsSnapshot snapshot) {
    settings_snapshot_ = std::move(snapshot);
}

bool SandboxSession::load_initial_payload(SandboxSramMode mode,
                                          const fs::path& snapshot_path,
                                          const std::vector<uint8_t>& template_sram,
                                          std::vector<uint8_t>& out_bytes,
                                          bool& out_is_snapshot,
                                          std::string* error) {
    out_bytes.clear();
    out_is_snapshot = false;
    if (mode != SandboxSramMode::CuratedSnapshot) {
        out_bytes = template_sram;
        return true;
    }

    std::vector<uint8_t> raw_source;
    if (!snapshot_path.empty()) {
        if (!read_all_bytes(snapshot_path, raw_source, error)) {
            return false;
        }
    } else if (!template_sram.empty()) {
        raw_source = template_sram;
    } else {
        if (error) *error = "CuratedSnapshot mode requires snapshot_path or template_sram";
        return false;
    }

    out_is_snapshot = true;
    if (is_ptsnap_container(raw_source) || snapshot_path.extension() == ".ptsnap") {
        return decode_ptsnap(raw_source, out_bytes, error);
    }
    out_bytes = std::move(raw_source);
    return true;
}

bool SandboxSession::EnterSandbox(const SandboxConfig& config,
                                  ISaveIsolationHost& host,
                                  std::string* error) {
    if (active_) {
        if (error) *error = "sandbox session is already active";
        return false;
    }

    std::vector<uint8_t> initial_bytes;
    bool is_snapshot = false;
    if (!load_initial_payload(config.mode, config.snapshot_path, config.template_sram,
                              initial_bytes, is_snapshot, error)) {
        return false;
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

bool SandboxSession::RemountEphemeral(SandboxSramMode mode,
                                      const fs::path& snapshot_path,
                                      const std::vector<uint8_t>& template_sram,
                                      std::string* error) {
    if (!active_ || !host_) {
        if (error) *error = "cannot remount ephemeral SRAM while sandbox is inactive";
        return false;
    }
    std::vector<uint8_t> initial_bytes;
    bool is_snapshot = false;
    if (!load_initial_payload(mode, snapshot_path, template_sram,
                              initial_bytes, is_snapshot, error)) {
        return false;
    }
    if (!host_->mount_ephemeral_sram(initial_bytes, is_snapshot)) {
        if (error) *error = "host failed to remount ephemeral SRAM";
        return false;
    }
    config_.mode = mode;
    config_.snapshot_path = snapshot_path;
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
        } else if (config_.suppress_ra_hardcore && ra_was_hardcore_) {
            // Only re-enable RA Hardcore once real SRAM is confirmed reattached.
            host_->set_ra_hardcore_enabled(true);
        }
    }

    std::string verify_detail;
    const bool unchanged = verify_real_sram_unchanged(&verify_detail);
    last_restore_clean_ = restored && unchanged;
    last_report_ = restored ? verify_detail : "host failed to restore real SRAM; " + verify_detail;

    if (!unchanged && error && error->empty()) {
        *error = verify_detail;
    }

    if (!restored) {
        // Stay active and preserve dirty marker so callers know sandbox SRAM is still live.
        return false;
    }

    if (last_restore_clean_ && !config_.dirty_marker_path.empty()) {
        remove_dirty_marker(config_.dirty_marker_path);
    }

    active_ = false;
    host_ = nullptr;
    ra_was_hardcore_ = false;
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
    uint64_t h = kFnv64Offset;
    char buf[65536];
    for (;;) {
        in.read(buf, sizeof buf);
        const std::streamsize n = in.gcount();
        if (n <= 0) break;
        for (std::streamsize i = 0; i < n; i++) {
            h ^= static_cast<uint8_t>(buf[i]);
            h *= kFnv64Prime;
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
