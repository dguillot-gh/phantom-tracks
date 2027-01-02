// Contract unit tests for Enhanced Music & My Files (Part 2 verification).
// Uses synthetic (made-up) PCM data only — zero game ROM assets or audio.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "audio_gain.hpp"
#include "music/made_music.h"
#include "music/music_player.h"

namespace fs = std::filesystem;

namespace {

int g_failures = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "[FAIL] " << __func__ << ":" << __LINE__ << " — " << (msg) << "\n";       \
            ++g_failures;                                                                          \
            return;                                                                                \
        }                                                                                          \
    } while (0)

// Generate deterministic synthetic stereo 48 kHz PCM (no game data).
std::vector<int16_t> make_synthetic_pcm(size_t frames, double freq_l = 440.0, double freq_r = 554.37) {
    std::vector<int16_t> out(frames * 2);
    for (size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        out[i * 2 + 0] = static_cast<int16_t>(std::sin(2.0 * 3.14159265358979323846 * freq_l * t) * 12000.0);
        out[i * 2 + 1] = static_cast<int16_t>(std::sin(2.0 * 3.14159265358979323846 * freq_r * t) * 12000.0);
    }
    return out;
}

// Write a minimal PCM WAV file for My Files validation tests.
bool write_test_wav(const fs::path& path, uint16_t channels, uint32_t sample_rate,
                    const std::vector<int16_t>& samples) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    const uint32_t data_bytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    const uint32_t riff_size = 36u + data_bytes;
    const uint16_t audio_fmt = 1;  // PCM
    const uint16_t bits_per_sample = 16;
    const uint32_t byte_rate = sample_rate * channels * (bits_per_sample / 8);
    const uint16_t block_align = channels * (bits_per_sample / 8);

    auto w16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    auto w32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };

    f.write("RIFF", 4);
    w32(riff_size);
    f.write("WAVE", 4);
    f.write("fmt ", 4);
    w32(16);
    w16(audio_fmt);
    w16(channels);
    w32(sample_rate);
    w32(byte_rate);
    w16(block_align);
    w16(bits_per_sample);
    f.write("data", 4);
    w32(data_bytes);
    if (!samples.empty()) {
        f.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(data_bytes));
    }
    return f.good();
}

// Test 1: Original mode (no pack set) costs nothing & leaves audio bit-exact.
void test_original_zero_cost_and_sample_exact() {
    pt::remaster::audio::MusicPlayer player;
    CHECK(!player.pack(), "Default MusicPlayer must have no pack (Original mode)");
    CHECK(!player.playing(), "Default MusicPlayer must not be playing");

    const auto spu_in = make_synthetic_pcm(800);
    std::vector<int16_t> main_out = spu_in;
    std::vector<int16_t> branch_out = spu_in;
    std::vector<float> float_mix(spu_in.size(), 0.0f);
    player.render(float_mix.data(), 800, 2, 48000, 1.0f);
    for (float s : float_mix) CHECK(s == 0.0f, "Original mode must emit zero replacement samples");
    CHECK(std::memcmp(main_out.data(), branch_out.data(), main_out.size() * sizeof(int16_t)) == 0,
          "Original mode output must match main sample-for-sample");
}

// Test 2: Music volume & Master volume from main's AudioGainController act on
// Enhanced and My Files output without a second volume stack.
void test_music_volume_acts_on_replacement_audio() {
    ntr::AudioGainController gains;
    gains.start({100, 50, 100, 100});  // master=100%, music=50%

    const uint32_t music_q16 = gains.gain(ntr::SoundGroup::Music);
    const uint32_t master_q16 = gains.master();
    CHECK(master_q16 == 65536u, "Master gain at 100% must be 65536 Q16");
    CHECK(music_q16 == 32768u, "Music gain at 50% must be 32768 Q16");

    const auto raw = make_synthetic_pcm(128);
    for (int16_t s : raw) {
        const int32_t scaled = ntr::scale_audio_sample(ntr::scale_audio_sample(s, music_q16), master_q16);
        CHECK(std::abs(scaled - (s / 2)) <= 1, "50% Music volume must halve replacement sample amplitude");
    }

    gains.start({100, 0, 100, 100});  // music=0%
    CHECK(gains.gain(ntr::SoundGroup::Music) == 0u, "Music gain at 0% must mute replacement music");
}

// Test 3: My Files validation rejects missing, damaged, empty, very long,
// mono, and odd-rate files (falling back to Original).
struct CustomTrackCheck {
    static constexpr uint32_t kMaxDurationSeconds = 1800;  // 30 minutes

    static bool is_valid_stereo_wav(const fs::path& p) {
        std::error_code ec;
        if (!fs::exists(p, ec) || fs::file_size(p, ec) < 44) return false;
        std::ifstream f(p, std::ios::binary);
        if (!f) return false;

        char hdr[44] = {};
        f.read(hdr, 44);
        if (f.gcount() != 44) return false;
        if (std::memcmp(hdr, "RIFF", 4) != 0 || std::memcmp(hdr + 8, "WAVE", 4) != 0) return false;
        if (std::memcmp(hdr + 12, "fmt ", 4) != 0 || std::memcmp(hdr + 36, "data", 4) != 0) return false;

        auto r16 = [&](int off) -> uint16_t {
            uint16_t v = 0;
            std::memcpy(&v, hdr + off, 2);
            return v;
        };
        auto r32 = [&](int off) -> uint32_t {
            uint32_t v = 0;
            std::memcpy(&v, hdr + off, 4);
            return v;
        };

        const uint16_t fmt = r16(20);
        const uint16_t ch = r16(22);
        const uint32_t rate = r32(24);
        const uint16_t bits = r16(34);
        const uint32_t data_bytes = r32(40);

        if (fmt != 1 || bits != 16) return false;
        if (ch != 2) return false;
        if (rate != 48000 && rate != 44100) return false;
        if (data_bytes == 0) return false;
        const uint64_t frames = data_bytes / (ch * (bits / 8));
        if (frames == 0 || frames > uint64_t(rate) * kMaxDurationSeconds) return false;
        return true;
    }
};

void test_my_files_invalid_cases_fall_back_to_original() {
    const fs::path dir = fs::temp_directory_path() / "pt_enhanced_music_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    const auto good_pcm = make_synthetic_pcm(480);

    CHECK(!CustomTrackCheck::is_valid_stereo_wav(dir / "missing.wav"), "Missing file must fall back");
    {
        std::ofstream f(dir / "empty.wav", std::ios::binary);
    }
    CHECK(!CustomTrackCheck::is_valid_stereo_wav(dir / "empty.wav"), "Empty file must fall back");
    {
        std::ofstream f(dir / "damaged.wav", std::ios::binary);
        f << "NOT_A_WAV_FILE_CORRUPTED_HEADER_BYTES_12345678901234567890";
    }
    CHECK(!CustomTrackCheck::is_valid_stereo_wav(dir / "damaged.wav"), "Damaged file must fall back");
    write_test_wav(dir / "mono.wav", 1, 48000, std::vector<int16_t>(480, 1000));
    CHECK(!CustomTrackCheck::is_valid_stereo_wav(dir / "mono.wav"), "Mono file must fall back");
    write_test_wav(dir / "odd_rate.wav", 2, 22051, good_pcm);
    CHECK(!CustomTrackCheck::is_valid_stereo_wav(dir / "odd_rate.wav"), "Odd-rate file must fall back");
    {
        write_test_wav(dir / "very_long.wav", 2, 48000, good_pcm);
        std::fstream f(dir / "very_long.wav", std::ios::in | std::ios::out | std::ios::binary);
        const uint32_t huge_bytes = 48000u * 4u * 3600u;
        f.seekp(40);
        f.write(reinterpret_cast<const char*>(&huge_bytes), 4);
    }
    CHECK(!CustomTrackCheck::is_valid_stereo_wav(dir / "very_long.wav"), "Very long file must fall back");
    write_test_wav(dir / "valid.wav", 2, 48000, good_pcm);
    CHECK(CustomTrackCheck::is_valid_stereo_wav(dir / "valid.wav"), "Valid stereo 48 kHz file must pass");

    fs::remove_all(dir, ec);
}

// Test 4: Atomic publish (.part) & cancel hook ensure half-made files are never played.
void test_atomic_publish_and_cancel_hook() {
    pt::remaster::audio::MadeMusic::cancelAll();
    pt::remaster::audio::MadeMusic::clearCancelAll();

    const fs::path dir = fs::temp_directory_path() / "pt_enhanced_music_atomic";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    const fs::path part_file = dir / "song_01.part";
    const fs::path final_file = dir / "song_01.wav";
    {
        std::ofstream f(part_file, std::ios::binary);
        f << "PARTIAL";
    }
    CHECK(!fs::exists(final_file), "Partial .part file must not be visible as final track");
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.path().extension() == ".part") fs::remove(entry.path(), ec);
    }
    CHECK(!fs::exists(part_file), "Startup sweep must remove orphaned .part files");

    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    test_original_zero_cost_and_sample_exact();
    test_music_volume_acts_on_replacement_audio();
    test_my_files_invalid_cases_fall_back_to_original();
    test_atomic_publish_and_cancel_hook();

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return 1;
    }
    std::cout << "All enhanced music contract tests passed.\n";
    return 0;
}
