#include "studio_look_packs.hpp"
#include "look_files.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <system_error>

namespace remaster {

namespace {

std::uint64_t fnv1a_hash(std::string_view a, std::string_view b, std::string_view c) noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    auto feed = [&](std::string_view sv) {
        for (unsigned char ch : sv) {
            h ^= ch;
            h *= 1099511628211ULL;
        }
        h ^= 0xFF;
        h *= 1099511628211ULL;
    };
    feed(a);
    feed(b);
    feed(c);
    return h;
}

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char ch : sv) out.push_back(static_cast<char>(std::tolower(ch)));
    return out;
}

bool read_regular_capped(const std::filesystem::path& p,
                         std::size_t max_bytes,
                         std::string& out,
                         std::string& err) {
    std::error_code ec;
    auto st = std::filesystem::symlink_status(p, ec);
    if (ec || std::filesystem::is_symlink(st) || !std::filesystem::is_regular_file(st)) {
        err = "not a regular file (or is symlink)";
        return false;
    }
    auto sz = std::filesystem::file_size(p, ec);
    if (ec || sz > max_bytes) {
        err = "exceeds size limit";
        return false;
    }
    std::ifstream in(p, std::ios::binary);
    if (!in) {
        err = "cannot open file";
        return false;
    }
    out.assign(static_cast<std::size_t>(sz), '\0');
    in.read(out.data(), static_cast<std::streamsize>(out.size()));
    out.resize(static_cast<std::size_t>(in.gcount()));
    return true;
}

// Minimal, hardened JSON parser with explicit max nesting depth 5.
class MiniJsonParser {
public:
    explicit MiniJsonParser(std::string_view src) : src_(src) {}

    bool skip_ws() noexcept {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
        return pos_ < src_.size();
    }

    bool parse_string(std::string& out) {
        if (!skip_ws() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 't':  out.push_back('\t'); break;
                    default:   return false;
                }
            } else {
                if (out.size() < 256) out.push_back(c);
            }
        }
        return false;
    }

    bool parse_number(double& out) {
        if (!skip_ws()) return false;
        std::size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        bool digits = false;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            digits = true;
            ++pos_;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                digits = true;
                ++pos_;
            }
        }
        if (!digits || pos_ - start > 32) return false;
        std::string buf(src_.substr(start, pos_ - start));
        char* end = nullptr;
        double v = std::strtod(buf.c_str(), &end);
        if (end != buf.c_str() + buf.size() || !std::isfinite(v)) return false;
        out = v;
        return true;
    }

    bool parse_bool(bool& out) {
        if (!skip_ws()) return false;
        if (src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out = true;
            return true;
        }
        if (src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool skip_value(int depth) {
        if (depth > kMaxStudioJsonDepth) return false;
        if (!skip_ws()) return false;
        char c = src_[pos_];
        if (c == '"') {
            std::string dummy;
            return parse_string(dummy);
        }
        if (c == '{') {
            ++pos_;
            if (!skip_ws()) return false;
            if (src_[pos_] == '}') { ++pos_; return true; }
            while (true) {
                std::string k;
                if (!parse_string(k)) return false;
                if (!skip_ws() || src_[pos_] != ':') return false;
                ++pos_;
                if (!skip_value(depth + 1)) return false;
                if (!skip_ws()) return false;
                if (src_[pos_] == '}') { ++pos_; return true; }
                if (src_[pos_] != ',') return false;
                ++pos_;
            }
        }
        if (c == '[') {
            ++pos_;
            if (!skip_ws()) return false;
            if (src_[pos_] == ']') { ++pos_; return true; }
            while (true) {
                if (!skip_value(depth + 1)) return false;
                if (!skip_ws()) return false;
                if (src_[pos_] == ']') { ++pos_; return true; }
                if (src_[pos_] != ',') return false;
                ++pos_;
            }
        }
        if (c == 't' || c == 'f') {
            bool b = false;
            return parse_bool(b);
        }
        if (src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            return true;
        }
        double n = 0.0;
        return parse_number(n);
    }

    bool consume(char expected) noexcept {
        if (!skip_ws() || src_[pos_] != expected) return false;
        ++pos_;
        return true;
    }

    bool at_end() noexcept {
        skip_ws();
        return pos_ == src_.size();
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0;
};

}  // namespace

bool is_valid_studio_look_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > kMaxStudioIdChars) return false;
    auto is_alnum_lower = [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };
    if (!is_alnum_lower(static_cast<unsigned char>(id.front()))) return false;
    for (unsigned char c : id) {
        if (!is_alnum_lower(c) && c != '-') return false;
    }
    return true;
}

std::optional<StudioLookMeta> parse_studio_look_json(std::string_view json_text,
                                                     std::string_view folder_id,
                                                     std::string* out_error) {
    auto fail = [&](std::string_view msg) -> std::optional<StudioLookMeta> {
        if (out_error) *out_error = std::string(msg);
        return std::nullopt;
    };

    if (!is_valid_studio_look_id(folder_id)) {
        return fail("invalid studio look folder id");
    }
    if (json_text.empty() || json_text.size() > kMaxStudioFileBytes) {
        return fail("look.json empty or exceeds 16 KiB");
    }
    if (json_text.find('\0') != std::string_view::npos) {
        return fail("look.json contains NUL byte");
    }

    MiniJsonParser p(json_text);
    if (!p.consume('{')) {
        return fail("look.json must be a JSON object");
    }

    StudioLookMeta meta{};
    meta.id = std::string(folder_id);
    bool seen_name = false;
    bool seen_api = false;

    if (!p.consume('}')) {
        while (true) {
            std::string key;
            if (!p.parse_string(key)) return fail("invalid JSON key");
            if (!p.consume(':')) return fail("expected ':' after key");

            if (key == "name") {
                std::string raw;
                if (!p.parse_string(raw)) return fail("'name' must be a string");
                meta.name = sanitize_look_name(raw);
                if (meta.name.empty()) return fail("'name' empty after sanitization");
                seen_name = true;
            } else if (key == "author") {
                std::string raw;
                if (!p.parse_string(raw)) return fail("'author' must be a string");
                meta.author = sanitize_look_name(raw);
            } else if (key == "version") {
                std::string raw;
                if (!p.parse_string(raw)) return fail("'version' must be a string");
                meta.version = sanitize_look_name(raw).substr(0, 16);
            } else if (key == "api_version" || key == "apiVersion") {
                double v = 0.0;
                if (!p.parse_number(v) || static_cast<int>(v) != kStudioLookApiVersion ||
                    std::fabs(v - static_cast<double>(kStudioLookApiVersion)) > 1e-6) {
                    return fail("unsupported api_version (expected 1)");
                }
                meta.api_version = kStudioLookApiVersion;
                seen_api = true;
            } else if (key == "default_intensity" || key == "defaultIntensity") {
                double v = 0.0;
                if (!p.parse_number(v) || v < 0.0 || v > 1.0) {
                    return fail("default_intensity must be in [0, 1]");
                }
                meta.default_intensity = static_cast<float>(v);
            } else if (key == "needs_depth" || key == "needsDepth") {
                bool b = false;
                if (!p.parse_bool(b)) return fail("needs_depth must be boolean");
                meta.needs_depth = b;
            } else {
                // Skip unknown metadata fields while still enforcing max nesting depth 5.
                if (!p.skip_value(2)) {
                    return fail("malformed value or JSON nesting depth exceeds 5");
                }
            }

            if (p.consume('}')) break;
            if (!p.consume(',')) return fail("expected ',' or '}' in look.json");
        }
    }

    if (!p.at_end()) {
        return fail("trailing garbage in look.json");
    }
    if (!seen_name) return fail("missing 'name' in look.json");
    if (!seen_api)  return fail("missing 'api_version' in look.json");

    return meta;
}

std::vector<StudioLookPack> scan_studio_looks_directory(const std::filesystem::path& looks_dir,
                                                        const StudioLogFn& log_warn) {
    std::vector<StudioLookPack> packs;
    std::error_code ec;
    if (!std::filesystem::exists(looks_dir, ec) || ec ||
        !std::filesystem::is_directory(looks_dir, ec) || ec) {
        return packs;
    }

    auto warn = [&](const std::string& msg) {
        if (log_warn) log_warn(msg);
    };

    std::vector<std::filesystem::path> dirs;
    for (const auto& entry : std::filesystem::directory_iterator(looks_dir, ec)) {
        if (ec) break;
        std::error_code st_ec;
        auto st = entry.symlink_status(st_ec);
        // Ignore symlinks and regular files (Part A flat .look files live alongside!).
        if (st_ec || std::filesystem::is_symlink(st) || !std::filesystem::is_directory(st)) {
            continue;
        }
        dirs.push_back(entry.path());
    }

    std::sort(dirs.begin(), dirs.end());
    if (dirs.size() > kMaxStudioPacks) {
        warn("studio_looks: more than 16 shader packs found; extra packs skipped");
        dirs.resize(kMaxStudioPacks);
    }

    for (const auto& dir : dirs) {
        const std::string id = dir.filename().string();
        if (!is_valid_studio_look_id(id)) {
            warn("studio_looks: skipped '" + id + "' (invalid folder id)");
            continue;
        }

        std::string json_text, post_text, common_text, err;
        if (!read_regular_capped(dir / "look.json", kMaxStudioFileBytes, json_text, err)) {
            warn("studio_looks: skipped '" + id + "' (look.json: " + err + ")");
            continue;
        }

        auto meta = parse_studio_look_json(json_text, id, &err);
        if (!meta) {
            warn("studio_looks: skipped '" + id + "' (look.json: " + err + ")");
            continue;
        }

        if (!read_regular_capped(dir / "post.frag", kMaxStudioFileBytes, post_text, err)) {
            warn("studio_looks: skipped '" + id + "' (post.frag: " + err + ")");
            continue;
        }

        const auto common_path = dir / "common.glsl";
        if (std::filesystem::exists(common_path, ec) && !ec) {
            if (!read_regular_capped(common_path, kMaxStudioFileBytes, common_text, err)) {
                warn("studio_looks: skipped '" + id + "' (common.glsl: " + err + ")");
                continue;
            }
        }

        if (json_text.size() + post_text.size() + common_text.size() > kMaxStudioPackBytes) {
            warn("studio_looks: skipped '" + id + "' (pack exceeds 64 KiB)");
            continue;
        }

        StudioLookPack pack;
        pack.meta = std::move(*meta);
        pack.dir_path = dir;
        pack.common_glsl = std::move(common_text);
        pack.post_frag = std::move(post_text);
        pack.content_hash = fnv1a_hash(json_text, pack.common_glsl, pack.post_frag);
        packs.push_back(std::move(pack));
    }

    std::sort(packs.begin(), packs.end(), [](const StudioLookPack& a, const StudioLookPack& b) {
        const std::string la = to_lower_ascii(a.meta.name);
        const std::string lb = to_lower_ascii(b.meta.name);
        if (la != lb) return la < lb;
        return a.meta.id < b.meta.id;
    });

    return packs;
}

}  // namespace remaster
