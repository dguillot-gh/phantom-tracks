#include "look_files.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

namespace remaster {

namespace {

std::string_view trim_sv(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1);
    }
    return sv;
}

bool parse_strict_float(std::string_view sv, float& out) noexcept {
    sv = trim_sv(sv);
    if (sv.empty() || sv.size() > 32) return false;
    std::string buf(sv);
    char* end = nullptr;
    float val = std::strtof(buf.c_str(), &end);
    if (end != buf.c_str() + buf.size()) return false;
    if (!std::isfinite(val)) return false;
    out = val;
    return true;
}

bool parse_strict_int(std::string_view sv, int& out) noexcept {
    sv = trim_sv(sv);
    if (sv.empty() || sv.size() > 16) return false;
    std::string buf(sv);
    char* end = nullptr;
    long val = std::strtol(buf.c_str(), &end, 10);
    if (end != buf.c_str() + buf.size()) return false;
    out = static_cast<int>(val);
    return true;
}

bool in_range(float v, ColorGradeRange r) noexcept {
    return std::isfinite(v) && v >= r.min_val && v <= r.max_val;
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

bool has_look_extension(const std::filesystem::path& p) {
    std::string ext = to_lower_ascii(p.extension().string());
    return ext == ".look" || ext == ".txt";
}

void emit_warn(const LookLogFn& fn, std::string_view msg) {
    if (fn) fn(msg);
}

}  // namespace

std::string sanitize_look_name(std::string_view raw) {
    std::string out;
    out.reserve(std::min(raw.size(), kMaxLookNameChars));
    bool prev_space = true;  // trims leading whitespace
    for (unsigned char ch : raw) {
        if (ch < 0x20 || ch == 0x7F) continue;  // strip control chars
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            continue;  // strip path / filesystem-hostile chars
        }
        if (ch == ' ' || ch == '\t') {
            if (!prev_space && out.size() < kMaxLookNameChars) {
                out.push_back(' ');
                prev_space = true;
            }
            continue;
        }
        if (out.size() >= kMaxLookNameChars) break;
        out.push_back(static_cast<char>(ch));
        prev_space = false;
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string make_safe_look_filename(std::string_view display_name) {
    std::string clean = sanitize_look_name(display_name);
    std::string stem;
    stem.reserve(clean.size());
    for (unsigned char ch : clean) {
        if (std::isalnum(ch)) {
            stem.push_back(static_cast<char>(std::tolower(ch)));
        } else if (ch == ' ' || ch == '-' || ch == '_') {
            if (!stem.empty() && stem.back() != '_') {
                stem.push_back('_');
            }
        }
        if (stem.size() >= 32) break;
    }
    while (!stem.empty() && stem.back() == '_') {
        stem.pop_back();
    }
    if (stem.empty()) stem = "my_look";
    return stem + ".look";
}

std::string serialize_look_text(std::string_view display_name, const ColorGradeParams& raw_p) {
    const ColorGradeParams p = clamp_grade(raw_p);
    std::string safe_name = sanitize_look_name(display_name);
    if (safe_name.empty()) safe_name = "My look";

    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "version %d\n"
        "name %s\n"
        "exposure %.4f\n"
        "contrast %.4f\n"
        "highlights %.4f\n"
        "shadows %.4f\n"
        "saturation %.4f\n"
        "hue_shift %.4f\n"
        "warmth %.4f\n",
        kLookFileVersion,
        safe_name.c_str(),
        p.exposure,
        p.contrast,
        p.highlights,
        p.shadows,
        p.saturation,
        p.hue_shift,
        p.warmth);
    return std::string(buf);
}

std::optional<UserLook> parse_look_text(std::string_view text,
                                        std::string_view source_filename,
                                        std::string* out_error) {
    auto fail = [&](std::string_view reason) -> std::optional<UserLook> {
        if (out_error) *out_error = std::string(reason);
        return std::nullopt;
    };

    if (text.size() > kMaxLookFileBytes) {
        return fail("file exceeds size limit");
    }

    // Reject NUL bytes (binary/hostile payload).
    if (text.find('\0') != std::string_view::npos) {
        return fail("contains NUL byte");
    }

    bool seen_version    = false;
    bool seen_name       = false;
    bool seen_exposure   = false;
    bool seen_contrast   = false;
    bool seen_highlights = false;
    bool seen_shadows    = false;
    bool seen_saturation = false;
    bool seen_hue_shift  = false;
    bool seen_warmth     = false;

    int version = 0;
    std::string name;
    ColorGradeParams params{};

    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
                                    ? text.substr(pos)
                                    : text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() : nl + 1;

        line = trim_sv(line);
        if (line.empty() || line.front() == '#') continue;

        // Split key and value on first space, tab, or '='.
        std::size_t sep = line.find_first_of(" \t=");
        if (sep == std::string_view::npos) {
            return fail("malformed line without value");
        }
        std::string_view key = trim_sv(line.substr(0, sep));
        std::string_view val = line.substr(sep + 1);
        if (!val.empty() && val.front() == '=') val.remove_prefix(1);
        val = trim_sv(val);

        if (key == "version") {
            if (seen_version) return fail("duplicate key: version");
            if (!parse_strict_int(val, version) || version != kLookFileVersion) {
                return fail("unsupported or invalid version");
            }
            seen_version = true;
        } else if (key == "name") {
            if (seen_name) return fail("duplicate key: name");
            name = sanitize_look_name(val);
            if (name.empty()) return fail("empty name after sanitization");
            seen_name = true;
        } else if (key == "exposure") {
            if (seen_exposure) return fail("duplicate key: exposure");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kExposureRange)) {
                return fail("exposure out of range");
            }
            params.exposure = v;
            seen_exposure = true;
        } else if (key == "contrast") {
            if (seen_contrast) return fail("duplicate key: contrast");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kContrastRange)) {
                return fail("contrast out of range");
            }
            params.contrast = v;
            seen_contrast = true;
        } else if (key == "highlights") {
            if (seen_highlights) return fail("duplicate key: highlights");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kHighlightsRange)) {
                return fail("highlights out of range");
            }
            params.highlights = v;
            seen_highlights = true;
        } else if (key == "shadows") {
            if (seen_shadows) return fail("duplicate key: shadows");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kShadowsRange)) {
                return fail("shadows out of range");
            }
            params.shadows = v;
            seen_shadows = true;
        } else if (key == "saturation") {
            if (seen_saturation) return fail("duplicate key: saturation");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kSaturationRange)) {
                return fail("saturation out of range");
            }
            params.saturation = v;
            seen_saturation = true;
        } else if (key == "hue_shift") {
            if (seen_hue_shift) return fail("duplicate key: hue_shift");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kHueShiftRange)) {
                return fail("hue_shift out of range");
            }
            params.hue_shift = v;
            seen_hue_shift = true;
        } else if (key == "warmth") {
            if (seen_warmth) return fail("duplicate key: warmth");
            float v = 0.0f;
            if (!parse_strict_float(val, v) || !in_range(v, kWarmthRange)) {
                return fail("warmth out of range");
            }
            params.warmth = v;
            seen_warmth = true;
        } else {
            return fail("unknown key");
        }
    }

    if (!seen_version) return fail("missing version");
    if (!seen_name) return fail("missing name");
    if (!seen_exposure || !seen_contrast || !seen_highlights ||
        !seen_shadows || !seen_saturation || !seen_hue_shift || !seen_warmth) {
        return fail("missing one or more grade values");
    }

    UserLook look;
    look.filename = std::filesystem::path(source_filename).filename().string();
    look.display_name = std::move(name);
    look.params = params;
    return look;
}

std::vector<UserLook> scan_looks_directory(const std::filesystem::path& looks_dir,
                                           const LookLogFn& log_warn) {
    std::vector<UserLook> result;
    std::error_code ec;
    if (!std::filesystem::exists(looks_dir, ec) || ec) {
        return result;
    }
    if (!std::filesystem::is_directory(looks_dir, ec) || ec) {
        emit_warn(log_warn, "looks: path is not a directory");
        return result;
    }

    std::vector<std::filesystem::path> candidates;
    for (const auto& entry : std::filesystem::directory_iterator(looks_dir, ec)) {
        if (ec) break;
        std::error_code st_ec;
        // Skip symlinks and non-regular files to prevent traversal/hostile links.
        auto sym_status = entry.symlink_status(st_ec);
        if (st_ec || std::filesystem::is_symlink(sym_status) ||
            !std::filesystem::is_regular_file(sym_status)) {
            continue;
        }
        if (!has_look_extension(entry.path())) continue;
        candidates.push_back(entry.path());
    }

    // Deterministic order before enforcing file count cap.
    std::sort(candidates.begin(), candidates.end());
    if (candidates.size() > kMaxLookFiles) {
        emit_warn(log_warn, "looks: more than 64 look files found; extra files skipped");
        candidates.resize(kMaxLookFiles);
    }

    for (const auto& path : candidates) {
        const std::string fname = path.filename().string();
        std::error_code sz_ec;
        const auto file_size = std::filesystem::file_size(path, sz_ec);
        if (sz_ec || file_size > kMaxLookFileBytes) {
            emit_warn(log_warn, "looks: skipped '" + fname + "' (file too large or unreadable)");
            continue;
        }

        std::ifstream in(path, std::ios::binary);
        if (!in) {
            emit_warn(log_warn, "looks: skipped '" + fname + "' (cannot open)");
            continue;
        }

        std::string content(static_cast<std::size_t>(file_size), '\0');
        in.read(content.data(), static_cast<std::streamsize>(content.size()));
        content.resize(static_cast<std::size_t>(in.gcount()));

        std::string err;
        auto parsed = parse_look_text(content, fname, &err);
        if (!parsed) {
            emit_warn(log_warn, "looks: skipped '" + fname + "' (" + err + ")");
            continue;
        }
        result.push_back(std::move(*parsed));
    }

    std::sort(result.begin(), result.end(), [](const UserLook& a, const UserLook& b) {
        const std::string la = to_lower_ascii(a.display_name);
        const std::string lb = to_lower_ascii(b.display_name);
        if (la != lb) return la < lb;
        return a.filename < b.filename;
    });

    return result;
}

std::optional<std::filesystem::path> save_look_file(const std::filesystem::path& looks_dir,
                                                    std::string_view display_name,
                                                    const ColorGradeParams& params,
                                                    const LookLogFn& log_warn) {
    std::error_code ec;
    std::filesystem::create_directories(looks_dir, ec);
    if (ec) {
        emit_warn(log_warn, "looks: failed to create looks directory");
        return std::nullopt;
    }

    const std::string filename = make_safe_look_filename(display_name);
    const std::filesystem::path full_path = looks_dir / filename;
    const std::string payload = serialize_look_text(display_name, params);

    std::ofstream out(full_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        emit_warn(log_warn, "looks: failed to write '" + filename + "'");
        return std::nullopt;
    }
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    if (!out.good()) {
        emit_warn(log_warn, "looks: write error on '" + filename + "'");
        return std::nullopt;
    }
    return full_path;
}

}  // namespace remaster
