// The Android launcher's music seam: a tiny JNI shim over the shared, platform-free renderer
// (title_music.hpp), the shared track lists and the shared choice logic, so the phone offers
// exactly the PC choice and stores it the same way. Behaviour mirrors the PC music
// owner: the cache tag is which ROM, which track, which version of this code; an exact-tag
// cache is reused, anything else is made again from the player's own ROM; a render whose
// generation has been left behind is abandoned and never written. Short sounds are rendered
// in memory only. No audio, no names and nothing of any game is in this program: the music is
// made on the phone from the player's own ROM, or there is silence.
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "launcher_tracks.hpp"
#include "launcher_ux_logic.hpp"
#include "music/music_pack.h"
#include "music/song_maker.h"
#include "music/wav_adpcm.h"
#include "sound_test_logic.hpp"
#include "title_music.hpp"

namespace fs = std::filesystem;

namespace {

std::atomic<long long> g_generation{0};
std::atomic<long long> g_st_generation{0};
std::atomic<bool> g_st_cancel{false};
std::mutex g_make_mutex;

std::string from_java(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}

// The PC cache tag, byte for byte: a hash of the ROM header, the track, and this code's version.
std::string tag_of(const fs::path& rom, int number) {
    std::FILE* f = std::fopen(rom.string().c_str(), "rb");
    unsigned char h[0x160];
    if (!f || std::fread(h, 1, sizeof h, f) != sizeof h) {
        if (f) std::fclose(f);
        return {};
    }
    std::fclose(f);
    uint64_t s = 0xCBF29CE484222325ull;
    for (unsigned char c : h) s = (s ^ c) * 0x100000001B3ull;
    char t[64];
    std::snprintf(t, sizeof t, "phantom-tracks %04d %04d %016llx", 1, number,
                  (unsigned long long)s);
    return t;
}

bool current(long long generation) { return g_generation.load() == generation; }
bool current_st(long long generation) { return g_st_generation.load() == generation; }

bool read_rom_bytes(const fs::path& rom, std::vector<uint8_t>& out) {
    std::FILE* f = std::fopen(rom.string().c_str(), "rb");
    if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        return false;
    }
    const long sz = std::ftell(f);
    if (sz <= 0 || std::fseek(f, 0, SEEK_SET) != 0) {
        std::fclose(f);
        return false;
    }
    out.resize(size_t(sz));
    const size_t got = std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    return got == out.size();
}

bool enhanced_files_ready(const fs::path& rom, const fs::path& made_dir, int track,
                          const std::vector<uint8_t>* preloaded_rom = nullptr) {
    if (rom.empty() || made_dir.empty() || track < 0) return false;
    const std::string code = ntr::sound_test::enhanced_game_code(rom);
    if (code.empty()) return false;
    std::vector<uint8_t> buf;
    const std::vector<uint8_t>* rom_bytes = preloaded_rom;
    if (!rom_bytes) {
        if (!read_rom_bytes(rom, buf)) return false;
        rom_bytes = &buf;
    }
    const fs::path folder = made_dir / code;
    const auto names = pt::remaster::audio::songFiles(*rom_bytes, uint32_t(track));
    if (names.empty()) return false;
    std::error_code ec;
    for (const auto& name : names) {
        const fs::path p = folder / name;
        if (!fs::exists(p, ec)) return false;
        if (pt::remaster::audio::adpcmVersion(p) != pt::remaster::audio::kSongMakerVersion) return false;
    }
    return true;
}

bool decode_enhanced_song(const fs::path& folder, const std::vector<std::string>& names,
                          gateway::Song& out, long long generation) {
    if (names.empty()) return false;
    uint32_t rate = 0;
    int64_t max_frames = 0;
    int64_t loop_start = 0;
    std::vector<int32_t> mixed;
    std::vector<int16_t> chunk(4096 * 2);
    for (size_t idx = 0; idx < names.size(); idx++) {
        if (!current_st(generation)) return false;
        pt::remaster::audio::WavReader reader;
        std::string err;
        if (!reader.open(folder / names[idx], err) || reader.frames <= 0 || reader.rate == 0) return false;
        if (idx == 0) {
            rate = reader.rate;
            max_frames = reader.frames;
            loop_start = reader.loopStart >= 0 ? reader.loopStart : 0;
            mixed.assign(size_t(max_frames) * 2, 0);
        }
        const int64_t count = std::min(reader.frames, max_frames);
        for (int64_t pos = 0; pos < count; pos += 4096) {
            if (!current_st(generation)) return false;
            const size_t n = size_t(std::min<int64_t>(4096, count - pos));
            reader.read(pos, chunk.data(), n);
            for (size_t i = 0; i < n * 2; i++) mixed[size_t(pos) * 2 + i] += chunk[i];
        }
    }
    if (rate == 0 || max_frames <= 0) return false;
    const size_t frames = size_t(max_frames);
    const size_t n = size_t(double(frames) * gateway::kMusicRate / double(rate));
    if (n == 0) return false;
    out.samples.resize(n * 2);
    for (size_t i = 0; i < n; i++) {
        const double src = double(i) * double(rate) / double(gateway::kMusicRate);
        const size_t a = std::min(size_t(src), frames - 1);
        const size_t b = std::min(a + 1, frames - 1);
        const double f2 = src - double(size_t(src));
        for (int ch = 0; ch < 2; ch++) {
            const double va = std::clamp(double(mixed[a * 2 + ch]), -32768.0, 32767.0);
            const double vb = std::clamp(double(mixed[b * 2 + ch]), -32768.0, 32767.0);
            out.samples[i * 2 + ch] = int16_t(std::clamp(va * (1.0 - f2) + vb * f2, -32768.0, 32767.0));
        }
    }
    out.loop_start = std::min<size_t>(size_t(double(loop_start) * gateway::kMusicRate / double(rate)), n - 1);
    return true;
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeTrackCount(JNIEnv* env, jclass,
                                                                                 jstring game) {
    return jint(ntr::launcher_tracks::tracks(from_java(env, game)).size());
}

JNIEXPORT jintArray JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeTrackNumbers(JNIEnv* env, jclass,
                                                                                        jstring game) {
    const auto& tracks = ntr::launcher_tracks::tracks(from_java(env, game));
    jintArray out = env->NewIntArray(jsize(tracks.size()));
    if (!out) return nullptr;
    std::vector<jint> nums(tracks.begin(), tracks.end());
    if (!nums.empty()) env->SetIntArrayRegion(out, 0, jsize(nums.size()), nums.data());
    return out;
}

// A stored preference ("off", "track <sequence number>", or nothing yet) to a track-list
// index, -1 for off. An unknown or missing choice is the title theme, as on PC.
JNIEXPORT jint JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeTrackIndex(JNIEnv* env, jclass,
                                                                                 jstring game,
                                                                                 jstring pref) {
    const auto& tracks = ntr::launcher_tracks::tracks(from_java(env, game));
    return ntr::launcher_ux::parse_music_choice(from_java(env, pref), tracks, {}).track;
}

JNIEXPORT jstring JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeChoiceForIndex(
    JNIEnv* env, jclass, jstring game, jint index) {
    const auto& tracks = ntr::launcher_tracks::tracks(from_java(env, game));
    ntr::launcher_ux::MusicChoice c;
    c.track = int(index);
    return env->NewStringUTF(ntr::launcher_ux::format_music_choice(c, tracks).c_str());
}

JNIEXPORT void JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeBegin(JNIEnv*, jclass,
                                                                            jlong generation) {
    g_generation.store(generation);
}

JNIEXPORT void JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeSoundTestBegin(JNIEnv*, jclass,
                                                                                     jlong generation) {
    g_st_generation.store(generation);
    g_st_cancel.store(true);
}

JNIEXPORT jboolean JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeEnhancedReady(
    JNIEnv* env, jclass, jstring rom_path, jstring made_music_dir, jint song_number) {
    const fs::path rom = from_java(env, rom_path);
    const fs::path made = from_java(env, made_music_dir);
    return enhanced_files_ready(rom, made, int(song_number)) ? JNI_TRUE : JNI_FALSE;
}

// Sound Test Original render: reuses the home screen cache when the tag matches, otherwise writes
// a single temporary WAV in app cacheDir. Returns {dataOffset, frames, loopStart, rate, channels, reusedHomeCache}.
JNIEXPORT jlongArray JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeSoundTestOriginal(
    JNIEnv* env, jclass, jstring rom_path, jint song_number, jstring home_cache_path,
    jstring out_wav_path, jlong generation) {
    if (!current_st(generation) || song_number < 0) return nullptr;
    const fs::path rom = from_java(env, rom_path);
    const fs::path home_cache = from_java(env, home_cache_path);
    const fs::path out_wav = from_java(env, out_wav_path);
    const std::string tag = tag_of(rom, int(song_number));
    if (tag.empty()) return nullptr;
    gateway::WavInfo info;
    jlong reused = 0;
    if (!home_cache.empty() && gateway::read_wav(home_cache, info) && info.tag == tag && info.frames) {
        reused = 1;
    } else {
        gateway::Song song;
        std::string err;
        if (!gateway::render_sequence(rom, int(song_number), song, err,
                                      [&](float) { return current_st(generation); }))
            return nullptr;
        if (!current_st(generation)) return nullptr;
        std::error_code ec;
        fs::create_directories(out_wav.parent_path(), ec);
        if (!gateway::write_wav(out_wav, song, tag, err)) return nullptr;
        if (!current_st(generation)) return nullptr;
        if (!gateway::read_wav(out_wav, info) || !info.frames) return nullptr;
    }
    const jlong values[6] = {jlong(info.data), jlong(info.frames), jlong(info.loop_start),
                             jlong(info.rate), jlong(info.channels), reused};
    jlongArray out = env->NewLongArray(6);
    if (out) env->SetLongArrayRegion(out, 0, 6, values);
    return out;
}

// Sound Test Enhanced make/decode: reuses <made_music_dir>/<4-char-ROM-code>/ if already cached,
// otherwise builds it with makeSong (respecting the 500 MiB free-space guard and atomic cancel)
// and decodes to a single 32 kHz stereo PCM WAV in app cacheDir for AudioTrack streaming.
JNIEXPORT jlongArray JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeSoundTestEnhanced(
    JNIEnv* env, jclass, jstring rom_path, jstring made_music_dir, jint song_number,
    jstring out_wav_path, jlong generation) {
    if (!current_st(generation) || song_number < 0) return nullptr;
    const fs::path rom = from_java(env, rom_path);
    const fs::path made_dir = from_java(env, made_music_dir);
    const fs::path out_wav = from_java(env, out_wav_path);
    std::vector<uint8_t> rom_bytes;
    if (!read_rom_bytes(rom, rom_bytes) || !current_st(generation)) return nullptr;
    const std::string code = ntr::sound_test::enhanced_game_code(rom);
    if (code.empty()) return nullptr;
    const fs::path folder = made_dir / code;
    const auto names = pt::remaster::audio::songFiles(rom_bytes, uint32_t(song_number));
    if (names.empty()) return nullptr;
    bool ok = enhanced_files_ready(rom, made_dir, int(song_number), &rom_bytes);
    if (!ok) {
        std::lock_guard<std::mutex> lock(g_make_mutex);
        if (!current_st(generation)) return nullptr;
        g_st_cancel.store(false);
        if (!current_st(generation)) return nullptr;
        std::error_code ec;
        fs::create_directories(folder, ec);
        const auto space = fs::space(folder, ec);
        if (!ec && space.available < ntr::sound_test::kEnhancedLeaveFree + 16ull * 1024 * 1024)
            return nullptr;
        std::string err;
        ok = pt::remaster::audio::makeSong(rom_bytes, uint32_t(song_number), folder, err, &g_st_cancel);
    }
    if (!ok || !current_st(generation)) return nullptr;
    gateway::Song song;
    if (!decode_enhanced_song(folder, names, song, generation) || !current_st(generation)) return nullptr;
    std::string err;
    std::error_code ec;
    fs::create_directories(out_wav.parent_path(), ec);
    if (!gateway::write_wav(out_wav, song, "sound-test-enh", err)) return nullptr;
    if (!current_st(generation)) return nullptr;
    gateway::WavInfo info;
    if (!gateway::read_wav(out_wav, info) || !info.frames) return nullptr;
    const jlong values[5] = {jlong(info.data), jlong(info.frames), jlong(info.loop_start),
                             jlong(info.rate), jlong(info.channels)};
    jlongArray out = env->NewLongArray(5);
    if (out) env->SetLongArrayRegion(out, 0, 5, values);
    return out;
}

// Make (or reuse, exact tag only) this game's cached track and say where its samples are:
// {dataOffset, frames, loopStart, rate, channels}, or null for silence. The settle before
// this call and the playback are Java's; the generation gate is honoured here too, so a
// render abandoned halfway is neither finished nor written.
JNIEXPORT jlongArray JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeEnsureTrack(
    JNIEnv* env, jclass, jstring game, jint index, jstring rom_path, jstring cache_path,
    jlong generation) {
    const auto& tracks = ntr::launcher_tracks::tracks(from_java(env, game));
    if (index < 0 || index >= jint(tracks.size()) || !current(generation)) return nullptr;
    const fs::path rom = from_java(env, rom_path);
    const fs::path cache = from_java(env, cache_path);
    const int number = tracks[size_t(index)];
    const std::string tag = tag_of(rom, number);
    if (tag.empty()) return nullptr;
    gateway::WavInfo info;
    if (!(gateway::read_wav(cache, info) && info.tag == tag)) {
        gateway::Song song;
        std::string err;
        if (!gateway::render_sequence(rom, number, song, err,
                                      [&](float) { return current(generation); }))
            return nullptr;
        if (!current(generation)) return nullptr;
        std::error_code ec;
        fs::create_directories(cache.parent_path(), ec);
        if (!gateway::write_wav(cache, song, tag, err)) return nullptr;
    }
    if (!current(generation)) return nullptr;
    if (!gateway::read_wav(cache, info) || info.tag != tag || !info.frames) return nullptr;
    const jlong values[5] = {jlong(info.data), jlong(info.frames), jlong(info.loop_start),
                             jlong(info.rate), jlong(info.channels)};
    jlongArray out = env->NewLongArray(5);
    if (out) env->SetLongArrayRegion(out, 0, 5, values);
    return out;
}

// The chosen launch jingle from that game's own ROM, in memory only and levelled the PC way:
// the puzzle is a sequence-archive effect in both games, the rest are short sequences that
// end, and which sequence is which is the shared launcher_ux mapping, so the phone and the
// PC can never offer different sounds under the same name. Off is null.
JNIEXPORT jshortArray JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeLaunchShot(
    JNIEnv* env, jclass, jstring game, jstring rom_path, jint choice) {
    const fs::path rom = from_java(env, rom_path);
    const int c = ntr::launcher_ux::clamp_launch_sound(int(choice));
    if (rom.empty() || c == ntr::launcher_ux::kLaunchOff) return nullptr;
    gateway::Song s;
    std::string err;
    const int sequence = ntr::launcher_ux::launch_sequence(from_java(env, game), c);
    const bool ok = sequence < 0 ? gateway::render_archive_sequence(rom, 0, 1, s, err)
                                 : gateway::render_short_sequence(rom, sequence, s, err);
    if (!ok || s.samples.size() < 2) return nullptr;
    int peak = 1;
    for (int16_t v : s.samples) peak = std::max(peak, std::abs(int(v)));
    const double level = std::min(8.0, 14000.0 / peak);
    for (auto& v : s.samples) v = int16_t(std::clamp(v * level, -32768.0, 32767.0));
    jshortArray out = env->NewShortArray(jsize(s.samples.size()));
    if (out) env->SetShortArrayRegion(out, 0, jsize(s.samples.size()), s.samples.data());
    return out;
}

}  // extern "C"
