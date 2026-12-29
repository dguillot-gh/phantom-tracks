#include "look_files.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace remaster;
namespace fs = std::filesystem;

static bool near_f(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

static void write_raw(const fs::path& p, const std::string& content) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

int main() {
    const fs::path tmp_dir = fs::temp_directory_path() / "pt_test_looks_dir";
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);

    // 1. Missing directory returns empty without throwing.
    {
        auto list = scan_looks_directory(tmp_dir);
        assert(list.empty());
    }

    // 2. Write and read back round-trip.
    {
        ColorGradeParams p{1.08f, 0.15f, -0.05f, 0.12f, 1.18f, -6.5f, 0.25f};
        auto saved = save_look_file(tmp_dir, "Sunset Harbor", p);
        assert(saved.has_value());
        assert(fs::exists(*saved));

        auto list = scan_looks_directory(tmp_dir);
        assert(list.size() == 1);
        assert(list[0].display_name == "Sunset Harbor");
        assert(near_f(list[0].params.exposure, p.exposure));
        assert(near_f(list[0].params.contrast, p.contrast));
        assert(near_f(list[0].params.highlights, p.highlights));
        assert(near_f(list[0].params.shadows, p.shadows));
        assert(near_f(list[0].params.saturation, p.saturation));
        assert(near_f(list[0].params.hue_shift, p.hue_shift));
        assert(near_f(list[0].params.warmth, p.warmth));
    }

    // 3. Adding a new file appears in list immediately on next scan (no restart).
    {
        ColorGradeParams p2{0.92f, -0.10f, 0.0f, 0.10f, 0.85f, 5.0f, -0.20f};
        write_raw(tmp_dir / "ocean_breeze.look", serialize_look_text("Ocean Breeze", p2));
        auto list = scan_looks_directory(tmp_dir);
        assert(list.size() == 2);
        assert(list[0].display_name == "Ocean Breeze");
        assert(list[1].display_name == "Sunset Harbor");
    }

    // 4. Reject unknown keys, huge files, broken numbers, NaN, out-of-range, NUL bytes, bad version.
    {
        std::string err;

        // Unknown key
        assert(!parse_look_text(
            "version 1\nname Bad\nexposure 1.0\ncontrast 0\nhighlights 0\nshadows 0\n"
            "saturation 1\nhue_shift 0\nwarmth 0\nevil_path /etc/passwd\n",
            "bad.look", &err).has_value());

        // Out of range
        assert(!parse_look_text(
            "version 1\nname HugeExp\nexposure 99.0\ncontrast 0\nhighlights 0\nshadows 0\n"
            "saturation 1\nhue_shift 0\nwarmth 0\n",
            "oob.look", &err).has_value());

        // NaN
        assert(!parse_look_text(
            "version 1\nname Nan\nexposure NaN\ncontrast 0\nhighlights 0\nshadows 0\n"
            "saturation 1\nhue_shift 0\nwarmth 0\n",
            "nan.look", &err).has_value());

        // Wrong version
        assert(!parse_look_text(
            "version 99\nname Future\nexposure 1.0\ncontrast 0\nhighlights 0\nshadows 0\n"
            "saturation 1\nhue_shift 0\nwarmth 0\n",
            "v99.look", &err).has_value());

        // Huge file (> 4096 bytes)
        std::string huge(kMaxLookFileBytes + 100, 'a');
        assert(!parse_look_text(huge, "huge.look", &err).has_value());

        // NUL byte
        std::string nul = serialize_look_text("Ok", ColorGradeParams{});
        nul.push_back('\0');
        assert(!parse_look_text(nul, "nul.look", &err).has_value());

        // Hostile name with path traversal and length > 32 -> sanitized & truncated safely
        std::string hostile_name = "../../etc/passwd\x01\x02 VeryLongNameThatExceedsThirtyTwoCharactersLimit";
        std::string clean = sanitize_look_name(hostile_name);
        assert(clean.find('/') == std::string::npos);
        assert(clean.find('\\') == std::string::npos);
        assert(clean.size() <= kMaxLookNameChars);
    }

    // 5. Bad files in directory are skipped with one log line each and never stop scanning.
    {
        write_raw(tmp_dir / "broken.look", "not a valid look file\n");
        write_raw(tmp_dir / "huge.look", std::string(kMaxLookFileBytes + 64, 'x'));

        std::vector<std::string> warnings;
        auto list = scan_looks_directory(tmp_dir, [&](std::string_view msg) {
            warnings.emplace_back(msg);
        });
        assert(list.size() == 2);       // Valid looks still loaded
        assert(warnings.size() == 2);   // Exactly 1 log line per bad file
    }

    // 6. Cap at kMaxLookFiles (64).
    {
        const fs::path many_dir = fs::temp_directory_path() / "pt_test_looks_many";
        fs::remove_all(many_dir, ec);
        fs::create_directories(many_dir, ec);
        for (int i = 0; i < 70; ++i) {
            char name[32];
            std::snprintf(name, sizeof(name), "look_%03d.look", i);
            write_raw(many_dir / name, serialize_look_text(name, ColorGradeParams{}));
        }
        std::vector<std::string> warnings;
        auto list = scan_looks_directory(many_dir, [&](std::string_view msg) {
            warnings.emplace_back(msg);
        });
        assert(list.size() == kMaxLookFiles);
        assert(!warnings.empty());
        fs::remove_all(many_dir, ec);
    }

    fs::remove_all(tmp_dir, ec);
    std::printf("[PASS] test_look_files\n");
    return 0;
}
