#include "pc_launcher_music.hpp"
#include "music/music_pack.h"
#include "music/song_maker.h"
#include "music/wav_adpcm.h"
#include "sound_test_logic.hpp"
#include "title_music.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
namespace fs = std::filesystem;
namespace ntr::launcher {
namespace {
std::string tag_of(const fs::path& rom, int number) {
    std::FILE* f = std::fopen(rom.string().c_str(), "rb"); unsigned char h[0x160];
    if (!f || std::fread(h, 1, sizeof h, f) != sizeof h) { if (f) std::fclose(f); return {}; } std::fclose(f);
    uint64_t s = 0xCBF29CE484222325ull; for (unsigned char c : h) s = (s ^ c) * 0x100000001B3ull;
    char t[64]; std::snprintf(t, sizeof t, "phantom-tracks %04d %04d %016llx", 1, number, (unsigned long long)s); return t;
}
// Any 16 bit WAV read_wav accepts, brought to the stream's 32 kHz stereo.
bool read_samples(const fs::path& path, const gateway::WavInfo& info, std::vector<int16_t>& out, size_t& loop) {
    if (!info.frames || !info.rate || (info.channels != 1 && info.channels != 2)) return false;
    std::FILE* f = std::fopen(path.string().c_str(), "rb"); if (!f) return false;
    std::fseek(f, info.data, SEEK_SET);
    std::vector<int16_t> raw(size_t(info.frames) * info.channels);
    const size_t got = std::fread(raw.data(), 2, raw.size(), f); std::fclose(f);
    raw.resize(got - got % info.channels); if (raw.empty()) return false;
    const size_t frames = raw.size() / info.channels;
    auto at = [&](size_t i, int ch) { return double(raw[std::min(i, frames - 1) * info.channels + (info.channels == 2 ? ch : 0)]); };
    const size_t n = size_t(double(frames) * gateway::kMusicRate / info.rate);
    out.resize(n * 2);
    for (size_t i = 0; i < n; i++) {
        const double src = double(i) * info.rate / gateway::kMusicRate;
        const size_t a = size_t(src); const double f2 = src - double(a);
        for (int ch = 0; ch < 2; ch++)
            out[i * 2 + ch] = int16_t(std::clamp(at(a, ch) * (1 - f2) + at(a + 1, ch) * f2, -32768.0, 32767.0));
    }
    loop = std::min<size_t>(size_t(double(info.loop_start) * gateway::kMusicRate / info.rate), n ? n - 1 : 0);
    return n > 0;
}
bool read_rom_bytes(const fs::path& rom, std::vector<uint8_t>& out) {
    std::FILE* f = std::fopen(rom.string().c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    if (sz <= 0 || sz > (256L << 20)) { std::fclose(f); return false; }
    std::fseek(f, 0, SEEK_SET);
    out.resize(size_t(sz));
    const size_t got = std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    return got == out.size();
}
// Checks whether all Enhanced ADPCM WAV files for `track` exist with the current song_maker version.
bool enhanced_files_ready(const fs::path& rom, const fs::path& made_dir, int track,
                          const std::vector<uint8_t>* preloaded_rom = nullptr) {
    if (rom.empty() || made_dir.empty() || track < 0) return false;
    const std::string code = sound_test::enhanced_game_code(rom);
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
// Decodes and mixes all Enhanced ADPCM WAV files for `track`, resampling to 32 kHz stereo.
bool decode_enhanced_song(const fs::path& folder, const std::vector<std::string>& names,
                          std::vector<int16_t>& out, size_t& loop,
                          const std::atomic<bool>* cancel) {
    if (names.empty()) return false;
    uint32_t rate = 0;
    int64_t max_frames = 0;
    int64_t loop_start = 0;
    std::vector<int32_t> mixed;
    std::vector<int16_t> chunk(4096 * 2);
    for (size_t idx = 0; idx < names.size(); idx++) {
        if (cancel && cancel->load()) return false;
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
            if (cancel && cancel->load()) return false;
            const size_t n = size_t(std::min<int64_t>(4096, count - pos));
            reader.read(pos, chunk.data(), n);
            for (size_t i = 0; i < n * 2; i++) mixed[size_t(pos) * 2 + i] += chunk[i];
        }
    }
    if (rate == 0 || max_frames <= 0) return false;
    const size_t frames = size_t(max_frames);
    const size_t n = size_t(double(frames) * gateway::kMusicRate / double(rate));
    if (n == 0) return false;
    out.resize(n * 2);
    for (size_t i = 0; i < n; i++) {
        const double src = double(i) * double(rate) / double(gateway::kMusicRate);
        const size_t a = std::min(size_t(src), frames - 1);
        const size_t b = std::min(a + 1, frames - 1);
        const double f2 = src - double(size_t(src));
        for (int ch = 0; ch < 2; ch++) {
            const double va = std::clamp(double(mixed[a * 2 + ch]), -32768.0, 32767.0);
            const double vb = std::clamp(double(mixed[b * 2 + ch]), -32768.0, 32767.0);
            out[i * 2 + ch] = int16_t(std::clamp(va * (1.0 - f2) + vb * f2, -32768.0, 32767.0));
        }
    }
    loop = std::min<size_t>(size_t(double(loop_start) * gateway::kMusicRate / double(rate)), n - 1);
    return true;
}
void level(std::vector<int16_t>& samples) {
    int peak = 1; for (int16_t v : samples) peak = std::max(peak, std::abs(int(v)));
    const double gain = std::min(8.0, 14000.0 / peak);
    for (auto& v : samples) v = int16_t(std::clamp(v * gain, -32768.0, 32767.0));
}
// The chosen jingle from that game's own ROM, in memory only: the puzzle is
// a sequence-archive effect in both games, the rest are short sequences
// that end. Levelled the one-shot way, so the row does not jump in volume.
bool render_launch(const fs::path& rom, const std::string& game, int choice,
                   std::vector<int16_t>& out) {
    const int c = launcher_ux::clamp_launch_sound(choice);
    if (rom.empty() || c == launcher_ux::kLaunchOff) return false;
    gateway::Song s; std::string e;
    const int sequence = launcher_ux::launch_sequence(game, c);
    const bool ok = sequence < 0 ? gateway::render_archive_sequence(rom, 0, 1, s, e)
                                 : gateway::render_short_sequence(rom, sequence, s, e);
    if (!ok || s.samples.size() < 2) return false;
    level(s.samples);
    out = std::move(s.samples);
    return true;
}
std::string launch_key_of(const fs::path& rom, const std::string& game, int choice) {
    std::error_code ec;
    const auto stamp = fs::last_write_time(rom, ec).time_since_epoch().count();
    return game + "|" + std::to_string(launcher_ux::clamp_launch_sound(choice)) + "|" +
           rom.string() + "|" + std::to_string((long long)stamp) + "|" +
           std::to_string(fs::file_size(rom, ec));
}
}  // namespace
Music::~Music() { stop(); }
void Music::open_stream() {
    { std::lock_guard<std::mutex> g(lock_); if (stream_) return; }
    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, gateway::kMusicRate};
    SDL_AudioStream* s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Music::callback, this);
    if (!s) return;
    { std::lock_guard<std::mutex> g(lock_); if (stream_) { SDL_DestroyAudioStream(s); return; } stream_ = s; }
    SDL_ResumeAudioStreamDevice(s);
}
void Music::set_volume(double gain) { std::lock_guard<std::mutex> g(lock_); volume_ = std::clamp(gain, 0.0, 1.0); }
void Music::stop() {
    SDL_AudioStream* s = nullptr;
    { std::lock_guard<std::mutex> g(lock_);
      if (st_cancel_) st_cancel_->store(true);
      st_cancel_.reset();
      gate_.invalidate(); s = stream_; stream_ = nullptr;
      samples_.clear(); shot_.clear(); key_.clear(); at_ = loop_ = shot_at_ = 0; gain_ = target_ = 0;
      loop_enabled_ = true;
      st_active_ = st_playing_ = st_want_enhanced_ = st_actual_enhanced_ = false;
      st_making_orig_ = st_making_enh_ = st_failed_ = st_enh_failed_ = false;
      st_note_.clear(); st_orig_samples_.clear(); st_enh_samples_.clear(); }
    status_ = Status::None;
    if (s) SDL_DestroyAudioStream(s);  // outside the lock the callback takes
}
void Music::ensure(const Want& want) {
    uint64_t generation;
    { std::lock_guard<std::mutex> g(lock_);
      if (!st_active_ && want.key == key_) return;  // never restarts on redraw, skip or replay
      if (st_cancel_) st_cancel_->store(true);
      st_cancel_.reset();
      st_active_ = st_playing_ = st_making_orig_ = st_making_enh_ = false;
      loop_enabled_ = true;
      key_ = want.key; target_ = 0;  // the old one fades out (0.25 s)
      gate_.invalidate(); generation = gate_.begin(); }
    if (!want.enabled || (want.file.empty() && (want.rom.empty() || want.track < 0))) { status_ = Status::None; return; }
    status_ = Status::Making;
    open_stream();
    std::thread([this, want, generation] { load(want, generation); }).detach();
}
void Music::load(Want want, uint64_t generation) {
    auto current = [&] { std::lock_guard<std::mutex> g(lock_); return gate_.accept(generation); };
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // settle: passed tracks are abandoned
    if (!current()) return;
    std::vector<int16_t> samples; size_t loop = 0; bool ok = false;
    if (!want.file.empty()) {
        gateway::WavInfo info;
        ok = gateway::read_wav(want.file, info) && read_samples(want.file, info, samples, loop);
    } else {
        const std::string tag = tag_of(want.rom, want.track); std::string err;
        gateway::WavInfo info;
        if (!tag.empty() && !(gateway::read_wav(want.cache, info) && info.tag == tag)) {
            gateway::Song song;
            if (gateway::render_sequence(want.rom, want.track, song, err, [&](float) { return current(); })) {
                std::error_code ec; fs::create_directories(want.cache.parent_path(), ec);
                if (current()) gateway::write_wav(want.cache, song, tag, err);
            }
        }
        ok = !tag.empty() && gateway::read_wav(want.cache, info) && info.tag == tag &&
             read_samples(want.cache, info, samples, loop);
    }
    if (!current()) return;
    if (!ok) { status_ = Status::Failed; return; }
    { std::lock_guard<std::mutex> g(lock_);
      if (!gate_.accept(generation)) return;
      samples_ = std::move(samples); loop_ = loop; at_ = 0; gain_ = 0; target_ = 1; }
    status_ = Status::On;
}

bool Music::sound_test_enhanced_ready(const fs::path& rom, const fs::path& made_dir, int track) const {
    return enhanced_files_ready(rom, made_dir, track);
}

void Music::sound_test_play(const fs::path& rom, const fs::path& home_cache,
                            const fs::path& made_dir, int track, bool enhanced, bool loop) {
    uint64_t generation;
    std::shared_ptr<std::atomic<bool>> cancel;
    {
        std::lock_guard<std::mutex> g(lock_);
        if (st_cancel_) st_cancel_->store(true);
        cancel = std::make_shared<std::atomic<bool>>(false);
        st_cancel_ = cancel;
        gate_.invalidate();
        generation = gate_.begin();
        key_.clear();
        samples_.clear();
        at_ = loop_ = 0;
        gain_ = 0;
        target_ = 0;
        loop_enabled_ = loop;
        st_active_ = true;
        st_playing_ = true;
        st_want_enhanced_ = enhanced;
        st_actual_enhanced_ = false;
        st_making_orig_ = true;
        st_making_enh_ = enhanced;
        st_failed_ = false;
        st_enh_failed_ = false;
        st_note_ = enhanced ? "Loading song; making Enhanced in background..." : "Loading song...";
        st_rom_ = rom;
        st_home_cache_ = home_cache;
        st_made_dir_ = made_dir;
        st_track_ = track;
        st_orig_samples_.clear();
        st_enh_samples_.clear();
        st_orig_loop_ = st_enh_loop_ = 0;
    }
    if (rom.empty() || track < 0) {
        std::lock_guard<std::mutex> g(lock_);
        st_playing_ = st_making_orig_ = st_making_enh_ = false;
        st_failed_ = true;
        st_note_ = "No ROM available.";
        return;
    }
    open_stream();
    std::thread([this, rom, home_cache, track, generation, cancel] {
        st_load_original(rom, home_cache, track, generation, cancel);
    }).detach();
    if (enhanced) {
        std::thread([this, rom, made_dir, track, generation, cancel] {
            st_load_enhanced(rom, made_dir, track, generation, cancel);
        }).detach();
    }
}

void Music::sound_test_set_enhanced(bool enhanced) {
    uint64_t generation = 0;
    fs::path rom, made_dir;
    int track = -1;
    std::shared_ptr<std::atomic<bool>> cancel;
    bool need_spawn = false;
    {
        std::lock_guard<std::mutex> g(lock_);
        st_want_enhanced_ = enhanced;
        if (!st_active_ || !st_playing_) return;
        if (!enhanced) {
            st_making_enh_ = false;
            st_enh_failed_ = false;
            if (!st_orig_samples_.empty()) {
                const size_t new_at = sound_test::seek_frame_for_switch(
                    at_, gateway::kMusicRate, st_orig_samples_.size() / 2, gateway::kMusicRate,
                    st_orig_loop_, loop_enabled_);
                samples_ = st_orig_samples_;
                loop_ = st_orig_loop_;
                at_ = new_at;
                target_ = 1;
                st_actual_enhanced_ = false;
                st_note_.clear();
            }
            return;
        }
        // Switching to Enhanced: if already decoded in memory, swap immediately at the same place.
        if (!st_enh_samples_.empty()) {
            const size_t new_at = sound_test::seek_frame_for_switch(
                at_, gateway::kMusicRate, st_enh_samples_.size() / 2, gateway::kMusicRate,
                st_enh_loop_, loop_enabled_);
            samples_ = st_enh_samples_;
            loop_ = st_enh_loop_;
            at_ = new_at;
            target_ = 1;
            st_actual_enhanced_ = true;
            st_making_enh_ = false;
            st_enh_failed_ = false;
            st_note_.clear();
            return;
        }
        // Not ready yet: keep Original playing and make Enhanced in the background.
        if (!st_making_enh_) {
            st_making_enh_ = true;
            st_enh_failed_ = false;
            st_note_ = "Making Enhanced version... Original keeps playing.";
            generation = gate_.begin();
            rom = st_rom_;
            made_dir = st_made_dir_;
            track = st_track_;
            cancel = st_cancel_;
            need_spawn = true;
        }
    }
    if (need_spawn && !rom.empty() && track >= 0) {
        std::thread([this, rom, made_dir, track, generation, cancel] {
            st_load_enhanced(rom, made_dir, track, generation, cancel);
        }).detach();
    }
}

void Music::sound_test_set_loop(bool loop) {
    std::lock_guard<std::mutex> g(lock_);
    loop_enabled_ = loop;
}

void Music::sound_test_stop() {
    std::lock_guard<std::mutex> g(lock_);
    if (st_cancel_) st_cancel_->store(true);
    st_cancel_.reset();
    gate_.invalidate();
    key_.clear();
    samples_.clear();
    at_ = loop_ = 0;
    gain_ = target_ = 0;
    loop_enabled_ = true;
    st_active_ = st_playing_ = st_making_orig_ = st_making_enh_ = false;
    st_actual_enhanced_ = st_failed_ = st_enh_failed_ = false;
    st_note_.clear();
    st_orig_samples_.clear();
    st_enh_samples_.clear();
}

Music::SoundTestStatus Music::sound_test_status() const {
    std::lock_guard<std::mutex> g(lock_);
    return {st_active_, st_playing_, st_making_orig_, st_making_enh_,
            st_actual_enhanced_, st_failed_, st_enh_failed_, st_note_};
}

void Music::st_load_original(fs::path rom, fs::path home_cache, int track, uint64_t generation,
                             std::shared_ptr<std::atomic<bool>> cancel) {
    auto alive = [&] {
        if (cancel && cancel->load()) return false;
        std::lock_guard<std::mutex> g(lock_);
        return gate_.accept(generation);
    };
    std::vector<int16_t> samples;
    size_t loop = 0;
    bool ok = false;
    // Reuse existing home-screen cache if it already holds this exact track.
    const std::string tag = tag_of(rom, track);
    gateway::WavInfo info;
    if (!tag.empty() && !home_cache.empty() && gateway::read_wav(home_cache, info) && info.tag == tag) {
        ok = read_samples(home_cache, info, samples, loop);
    }
    if (!ok && alive()) {
        gateway::Song song;
        std::string err;
        if (gateway::render_sequence(rom, track, song, err, [&](float) { return alive(); })) {
            samples = std::move(song.samples);
            loop = song.loop_start;
            ok = !samples.empty();
        }
    }
    if (!alive()) return;
    std::lock_guard<std::mutex> g(lock_);
    if (!gate_.accept(generation)) return;
    st_making_orig_ = false;
    if (!ok) {
        if (!st_actual_enhanced_) {
            st_failed_ = true;
            st_playing_ = false;
            st_note_ = "Could not play this song from your ROM.";
        }
        return;
    }
    st_orig_samples_ = std::move(samples);
    st_orig_loop_ = loop;
    // Install Original unless Enhanced already won the race and is playing.
    if (!st_actual_enhanced_) {
        samples_ = st_orig_samples_;
        loop_ = st_orig_loop_;
        at_ = 0;
        gain_ = 0;
        target_ = 1;
        if (st_want_enhanced_ && st_making_enh_) {
            st_note_ = "Making Enhanced version... Original keeps playing.";
        } else {
            st_note_.clear();
        }
    }
}

void Music::st_load_enhanced(fs::path rom, fs::path made_dir, int track, uint64_t generation,
                             std::shared_ptr<std::atomic<bool>> cancel) {
    auto alive = [&] {
        if (cancel && cancel->load()) return false;
        std::lock_guard<std::mutex> g(lock_);
        return gate_.accept(generation);
    };
    std::vector<uint8_t> rom_bytes;
    if (!read_rom_bytes(rom, rom_bytes) || !alive()) {
        std::lock_guard<std::mutex> g(lock_);
        if (gate_.accept(generation)) {
            st_making_enh_ = false;
            st_enh_failed_ = true;
            st_note_ = "Could not read ROM for Enhanced version.";
        }
        return;
    }
    const std::string code = sound_test::enhanced_game_code(rom);
    const fs::path folder = made_dir / code;
    const auto names = pt::remaster::audio::songFiles(rom_bytes, uint32_t(track));
    bool ok = enhanced_files_ready(rom, made_dir, track, &rom_bytes);
    std::string err;
    if (!ok && alive()) {
        std::error_code ec;
        fs::create_directories(folder, ec);
        const auto space = fs::space(folder, ec);
        // Enforce the existing MadeMusic 500 MiB free-space guard.
        if (!ec && space.available < sound_test::kEnhancedLeaveFree + 16ull * 1024 * 1024) {
            err = "Not enough free disk space for Enhanced cache.";
        } else {
            ok = pt::remaster::audio::makeSong(rom_bytes, uint32_t(track), folder, err, cancel.get());
        }
    }
    std::vector<int16_t> samples;
    size_t loop = 0;
    if (ok && alive()) {
        ok = decode_enhanced_song(folder, names, samples, loop, cancel.get());
        if (!ok && err.empty()) err = "Could not decode Enhanced song.";
    }
    if (!alive()) return;
    std::lock_guard<std::mutex> g(lock_);
    if (!gate_.accept(generation)) return;
    st_making_enh_ = false;
    if (!ok) {
        st_enh_failed_ = true;
        st_note_ = err.empty() ? "Enhanced version unavailable; playing Original." : err;
        return;
    }
    st_enh_samples_ = std::move(samples);
    st_enh_loop_ = loop;
    if (st_want_enhanced_ && st_playing_) {
        const size_t new_at = samples_.empty()
            ? 0
            : sound_test::seek_frame_for_switch(at_, gateway::kMusicRate,
                                                st_enh_samples_.size() / 2, gateway::kMusicRate,
                                                st_enh_loop_, loop_enabled_);
        samples_ = st_enh_samples_;
        loop_ = st_enh_loop_;
        at_ = new_at;
        target_ = 1;
        st_actual_enhanced_ = true;
        st_enh_failed_ = false;
        st_note_.clear();
    }
}

void Music::preload_launch(fs::path rom, std::string game, int choice) {
    if (rom.empty() || launcher_ux::clamp_launch_sound(choice) == launcher_ux::kLaunchOff) return;
    const std::string key = launch_key_of(rom, game, choice);
    { std::lock_guard<std::mutex> g(lock_);
      if (key == launch_key_ || key == launch_pending_) return;
      launch_pending_ = key; }
    std::thread([this, rom, game, choice, key] {
        std::vector<int16_t> samples;
        const bool ok = render_launch(rom, game, choice, samples);
        std::lock_guard<std::mutex> g(lock_);
        if (launch_pending_ != key) return;  // the choice moved on meanwhile
        launch_pending_.clear();
        if (ok) { launch_cache_ = std::move(samples); launch_key_ = key; }
    }).detach();
}
bool Music::launch_jingle(fs::path rom, std::string game, int choice) {
    if (rom.empty() || launcher_ux::clamp_launch_sound(choice) == launcher_ux::kLaunchOff) return false;
    { std::lock_guard<std::mutex> g(lock_); if (volume_ <= 0) return false; }
    open_stream();
    SDL_AudioStream* stream = nullptr;
    std::vector<int16_t> samples;
    const std::string key = launch_key_of(rom, game, choice);
    { std::lock_guard<std::mutex> g(lock_);
      stream = stream_;
      if (key == launch_key_) samples = launch_cache_; }
    if (!stream) return false;  // no audio device: silence, and no delay for it
    // The music stops first, whatever happens next: no late track render
    // can resurrect under the jingle or the game.
    { std::lock_guard<std::mutex> g(lock_);
      if (st_cancel_) st_cancel_->store(true);
      st_cancel_.reset();
      gate_.invalidate();
      samples_.clear(); shot_.clear(); key_.clear(); at_ = loop_ = shot_at_ = 0; gain_ = target_ = 0;
      st_active_ = st_playing_ = false; }
    status_ = Status::None;
    if (samples.empty() && !render_launch(rom, game, choice, samples)) return false;
    const long long ms = launcher_ux::launch_jingle_ms(
        (long long)samples.size(), gateway::kMusicRate, 2);
    if (ms <= 0) return false;
    { std::lock_guard<std::mutex> g(lock_);
      shot_ = std::move(samples); shot_at_ = 0; shot_gain_ = .55; }
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::milliseconds(launcher_ux::launch_head_start_ms(ms));
    while (std::chrono::steady_clock::now() < until) {
        bool taken;
        { std::lock_guard<std::mutex> g(lock_); taken = shot_at_ + 1 >= shot_.size(); }
        if (taken && SDL_GetAudioStreamAvailable(stream) <= 0) break;
        SDL_PumpEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}
void SDLCALL Music::callback(void* self, SDL_AudioStream* stream, int additional, int) {
    auto* m = (Music*)self; if (additional <= 0) return;
    std::vector<int16_t> out(size_t(additional) / 2);
    { std::lock_guard<std::mutex> g(m->lock_);
      for (size_t i = 0; i + 1 < out.size(); i += 2) {
        const double rate = 1.0 / ((m->target_ > m->gain_ ? .60 : .25) * gateway::kMusicRate);
        m->gain_ += std::clamp(m->target_ - m->gain_, -rate, rate);
        double l = 0, r = 0;
        if (!m->samples_.empty() && m->gain_ > 0) {
            const size_t f = m->samples_.size() / 2;
            if (m->at_ >= f) {
                if (m->loop_enabled_) {
                    m->at_ = m->loop_;
                } else {
                    m->samples_.clear();
                    m->at_ = 0;
                    m->target_ = 0;
                    m->st_playing_ = false;
                }
            }
            if (!m->samples_.empty()) {
                l = m->samples_[m->at_ * 2] * m->gain_ * m->volume_;
                r = m->samples_[m->at_ * 2 + 1] * m->gain_ * m->volume_; m->at_++;
            }
        }
        if (m->shot_at_ + 1 < m->shot_.size()) {
            l += m->shot_[m->shot_at_] * m->shot_gain_ * m->volume_;
            r += m->shot_[m->shot_at_ + 1] * m->shot_gain_ * m->volume_; m->shot_at_ += 2;
        }
        out[i] = int16_t(std::clamp(l, -32768.0, 32767.0));
        out[i + 1] = int16_t(std::clamp(r, -32768.0, 32767.0));
      } }
    SDL_PutAudioStreamData(stream, out.data(), int(out.size() * 2));
}
}  // namespace ntr::launcher
