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
#include <string>
#include <vector>

#include "launcher_tracks.hpp"
#include "open_file.hpp"
#include "launcher_ux_logic.hpp"
#include "title_music.hpp"

namespace fs = std::filesystem;

namespace {

std::atomic<long long> g_generation{0};

std::string from_java(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}

// The PC cache tag, byte for byte: a hash of the ROM header, the track, and this code's version.
std::string tag_of(const fs::path& rom, int number) {
    std::FILE* f = ntr::open_file(rom, "rb");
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

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_com_ntrrecomp_engine_LauncherMusic_nativeTrackCount(JNIEnv* env, jclass,
                                                                                 jstring game) {
    return jint(ntr::launcher_tracks::tracks(from_java(env, game)).size());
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
