// Pure Sound Test logic: state machine, favourites persistence, track-list validation,
// and seamless Original <-> Enhanced seek mapping. Platform-free (no SDL or Android),
// so engine/tests/test_sound_test.cpp tests every transition directly.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ntr::sound_test {

enum class Mode { Original = 0, Enhanced = 1 };
enum class EnhancedStatus { Idle = 0, Making = 1, Ready = 2, Failed = 3 };

// Matches MadeMusic (engine/remaster/audio/music/made_music.cpp) disk-space guard and rate.
inline constexpr uint64_t kEnhancedLeaveFree = 500ull << 20;  // 500 MiB left free on disk
inline constexpr uint64_t kEnhancedBytesPerSecond = 48200;    // ~48.2 KB/s IMA ADPCM 48 kHz stereo

// Plain song label from its sequence number in the ROM's sound archive. Never invented names.
inline std::string song_label(int seq_number) {
    return "Song " + std::to_string(seq_number);
}

inline std::string favourites_key(const std::string& game) {
    return "sound_test_favs_" + game;
}

// Reads the 4-character DS game code at ROM header offset 0x0C..0x10 (same rule as MadeMusic).
inline std::string enhanced_game_code(const std::filesystem::path& rom) {
    std::FILE* f = std::fopen(rom.string().c_str(), "rb");
    if (!f) return {};
    unsigned char h[0x10]{};
    const size_t got = std::fread(h, 1, sizeof h, f);
    std::fclose(f);
    if (got < sizeof h) return {};
    std::string code;
    for (size_t i = 0x0C; i < 0x10; i++) {
        const unsigned char c = h[i];
        code += ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) ? char(c) : '_';
    }
    return code;
}

// Parses a comma-separated list of sequence numbers, keeping only valid entries in `tracks`,
// deduplicated and in ascending order. Unknown numbers or garbage tokens are ignored.
inline std::vector<int> parse_favourites(std::string_view raw, const std::vector<int>& tracks) {
    std::vector<int> out;
    size_t i = 0;
    while (i < raw.size()) {
        while (i < raw.size() && (raw[i] == ',' || std::isspace(static_cast<unsigned char>(raw[i])))) i++;
        if (i >= raw.size()) break;
        size_t j = i;
        while (j < raw.size() && raw[j] != ',') j++;
        std::string_view tok = raw.substr(i, j - i);
        while (!tok.empty() && std::isspace(static_cast<unsigned char>(tok.back()))) tok.remove_suffix(1);
        bool all_digits = !tok.empty();
        int val = 0;
        for (char c : tok) {
            if (!std::isdigit(static_cast<unsigned char>(c))) {
                all_digits = false;
                break;
            }
            if (val > 1000000) {
                all_digits = false;
                break;
            }
            val = val * 10 + (c - '0');
        }
        if (all_digits && std::find(tracks.begin(), tracks.end(), val) != tracks.end() &&
            std::find(out.begin(), out.end(), val) == out.end()) {
            out.push_back(val);
        }
        i = j + 1;
    }
    std::sort(out.begin(), out.end());
    return out;
}

inline std::string format_favourites(const std::vector<int>& favs) {
    std::string out;
    for (size_t i = 0; i < favs.size(); i++) {
        if (i) out += ',';
        out += std::to_string(favs[i]);
    }
    return out;
}

inline bool is_favourite(const std::vector<int>& favs, int seq) {
    return std::find(favs.begin(), favs.end(), seq) != favs.end();
}

// Returns true if `seq` is now a favourite, false if removed or unknown.
inline bool toggle_favourite(std::vector<int>& favs, int seq, const std::vector<int>& tracks) {
    if (std::find(tracks.begin(), tracks.end(), seq) == tracks.end()) return false;
    auto it = std::find(favs.begin(), favs.end(), seq);
    if (it != favs.end()) {
        favs.erase(it);
        return false;
    }
    favs.push_back(seq);
    std::sort(favs.begin(), favs.end());
    return true;
}

// Verifies a game's track list has no duplicate sequence numbers and every number exists in the archive.
inline bool validate_track_list(const std::vector<int>& tracks,
                                const std::function<bool(uint32_t)>& exists_in_archive) {
    if (tracks.empty()) return false;
    std::vector<int> seen;
    seen.reserve(tracks.size());
    for (int n : tracks) {
        if (n < 0) return false;
        if (std::find(seen.begin(), seen.end(), n) != seen.end()) return false;
        seen.push_back(n);
        if (exists_in_archive && !exists_in_archive(uint32_t(n))) return false;
    }
    return true;
}

// Maps playback position when switching between Original and Enhanced at the same place in the song.
inline size_t seek_frame_for_switch(size_t current_frame, uint32_t current_rate,
                                    size_t new_frames, uint32_t new_rate,
                                    size_t new_loop_start, bool loop) {
    if (new_frames == 0 || current_rate == 0 || new_rate == 0) return 0;
    const double seconds = double(current_frame) / double(current_rate);
    const size_t mapped = size_t(seconds * double(new_rate));
    if (mapped < new_frames) return mapped;
    if (!loop) return new_frames - 1;
    const size_t ls = std::min(new_loop_start, new_frames - 1);
    const size_t span = new_frames - ls;
    return span ? ls + (mapped - ls) % span : 0;
}

// Plain state machine for the Sound Test player.
struct State {
    std::string game = "ph";
    int selected = 0;
    bool playing = false;
    int playing_index = -1;
    std::string playing_game;
    Mode mode = Mode::Original;         // what the player asked for
    Mode actual_mode = Mode::Original;  // what is actually sounding right now
    EnhancedStatus enhanced_status = EnhancedStatus::Idle;
    bool loop = true;
    int volume = 8;  // 0..10
    uint64_t generation = 0;

    void select_game(const std::string& g, int track_count) {
        if (game == g) return;
        game = g;
        selected = track_count > 0 ? 0 : -1;
    }

    void select_index(int index, int track_count) {
        if (track_count <= 0) {
            selected = -1;
            return;
        }
        selected = std::clamp(index, 0, track_count - 1);
    }

    // Starts playing `index` in the current game. If `mode == Enhanced` and `!enhanced_ready_now`,
    // Original plays while Enhanced is made in the background.
    uint64_t play(int index, int track_count, bool enhanced_ready_now = false) {
        if (track_count <= 0) return generation;
        selected = std::clamp(index, 0, track_count - 1);
        playing = true;
        playing_index = selected;
        playing_game = game;
        generation++;
        if (mode == Mode::Enhanced) {
            if (enhanced_ready_now) {
                actual_mode = Mode::Enhanced;
                enhanced_status = EnhancedStatus::Ready;
            } else {
                actual_mode = Mode::Original;
                enhanced_status = EnhancedStatus::Making;
            }
        } else {
            actual_mode = Mode::Original;
            enhanced_status = EnhancedStatus::Idle;
        }
        return generation;
    }

    void stop() {
        playing = false;
        playing_index = -1;
        playing_game.clear();
        actual_mode = Mode::Original;
        enhanced_status = EnhancedStatus::Idle;
        generation++;
    }

    uint64_t toggle_play(int track_count, bool enhanced_ready_now = false) {
        if (playing && playing_game == game && playing_index == selected) {
            stop();
            return generation;
        }
        return play(selected < 0 ? 0 : selected, track_count, enhanced_ready_now);
    }

    // Advances to the next song, wrapping at the end of the list back to 0.
    uint64_t next(int track_count, bool enhanced_ready_now = false) {
        if (track_count <= 0) return generation;
        const int next_idx = (selected + 1) % track_count;
        selected = next_idx;
        if (playing) return play(next_idx, track_count, enhanced_ready_now);
        return generation;
    }

    // Moves to the previous song, wrapping from 0 to the end of the list.
    uint64_t prev(int track_count, bool enhanced_ready_now = false) {
        if (track_count <= 0) return generation;
        const int prev_idx = (selected + track_count - 1) % track_count;
        selected = prev_idx;
        if (playing) return play(prev_idx, track_count, enhanced_ready_now);
        return generation;
    }

    // Switches between Original and Enhanced. If switching to Enhanced while playing and it is not
    // yet made, Original keeps playing (`actual_mode == Mode::Original`) and `enhanced_status`
    // becomes `Making`. Returns the active generation token for the background job.
    uint64_t set_mode(Mode m, bool enhanced_ready_now) {
        mode = m;
        if (!playing) {
            actual_mode = m;
            enhanced_status = (m == Mode::Enhanced && enhanced_ready_now) ? EnhancedStatus::Ready
                                                                          : EnhancedStatus::Idle;
            return generation;
        }
        if (m == Mode::Original) {
            actual_mode = Mode::Original;
            enhanced_status = EnhancedStatus::Idle;
            return generation;
        }
        if (enhanced_ready_now) {
            actual_mode = Mode::Enhanced;
            enhanced_status = EnhancedStatus::Ready;
        } else {
            // Keep Original playing while Enhanced is being made in the background.
            actual_mode = Mode::Original;
            enhanced_status = EnhancedStatus::Making;
        }
        return generation;
    }

    // Called when background Enhanced synthesis finishes for `job_gen`.
    // Returns true if playback should swap to Enhanced now; false if stale or failed.
    bool on_enhanced_ready(uint64_t job_gen, bool ok) {
        if (job_gen != generation || !playing || mode != Mode::Enhanced) return false;
        if (ok) {
            actual_mode = Mode::Enhanced;
            enhanced_status = EnhancedStatus::Ready;
            return true;
        }
        actual_mode = Mode::Original;
        enhanced_status = EnhancedStatus::Failed;
        return false;
    }

    // Leaving the Sound Test page stops playback, cancels any in-flight Enhanced build,
    // and signals the launcher to bring home-screen music back.
    void leave_page() {
        stop();
    }

    void set_loop(bool on) { loop = on; }
    void toggle_loop() { loop = !loop; }
    void set_volume(int v) { volume = std::clamp(v, 0, 10); }
};

}  // namespace ntr::sound_test
