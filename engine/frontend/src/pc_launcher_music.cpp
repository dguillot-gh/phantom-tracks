#include "pc_launcher_music.hpp"
#include "open_file.hpp"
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
    std::FILE* f = ntr::open_file(rom, "rb"); unsigned char h[0x160];
    if (!f || std::fread(h, 1, sizeof h, f) != sizeof h) { if (f) std::fclose(f); return {}; } std::fclose(f);
    uint64_t s = 0xCBF29CE484222325ull; for (unsigned char c : h) s = (s ^ c) * 0x100000001B3ull;
    char t[64]; std::snprintf(t, sizeof t, "phantom-tracks %04d %04d %016llx", 1, number, (unsigned long long)s); return t;
}
// Any 16 bit WAV read_wav accepts, brought to the stream's 32 kHz stereo.
bool read_samples(const fs::path& path, const gateway::WavInfo& info, std::vector<int16_t>& out, size_t& loop) {
    if (!info.frames || !info.rate || (info.channels != 1 && info.channels != 2)) return false;
    std::FILE* f = ntr::open_file(path, "rb"); if (!f) return false;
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
    const auto name = rom.u8string();
    const auto stamp = fs::last_write_time(rom, ec).time_since_epoch().count();
    return game + "|" + std::to_string(launcher_ux::clamp_launch_sound(choice)) + "|" +
           std::string(name.begin(), name.end()) + "|" + std::to_string((long long)stamp) + "|" +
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
      gate_.invalidate(); s = stream_; stream_ = nullptr;
      samples_.clear(); shot_.clear(); key_.clear(); at_ = loop_ = shot_at_ = 0; gain_ = target_ = 0; }
    status_ = Status::None;
    if (s) SDL_DestroyAudioStream(s);  // outside the lock the callback takes
}
void Music::ensure(const Want& want) {
    uint64_t generation;
    { std::lock_guard<std::mutex> g(lock_);
      if (want.key == key_) return;  // never restarts on redraw, skip or replay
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
      gate_.invalidate();
      samples_.clear(); shot_.clear(); key_.clear(); at_ = loop_ = shot_at_ = 0; gain_ = target_ = 0; }
    status_ = Status::None;
    if (samples.empty() && !render_launch(rom, game, choice, samples)) return false;
    const long long ms = launcher_ux::launch_jingle_ms(
        (long long)samples.size(), gateway::kMusicRate, 2);
    if (ms <= 0) return false;
    { std::lock_guard<std::mutex> g(lock_);
      shot_ = std::move(samples); shot_at_ = 0; shot_gain_ = .55; }
    // A short head start only, pumping events so the window stays alive,
    // then the caller spawns the game and the rest rings out over its first
    // moments: the game is a process of its own and this stream's callback
    // runs on the audio device's thread while the launcher waits for it.
    // Waiting the whole sound out was the bug hands-on testing found. A
    // stuck device cannot hold the launch either: the head start is the
    // most this ever waits, whatever the callback does.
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
            const size_t f = m->samples_.size() / 2; if (m->at_ >= f) m->at_ = m->loop_;
            l = m->samples_[m->at_ * 2] * m->gain_ * m->volume_;
            r = m->samples_[m->at_ * 2 + 1] * m->gain_ * m->volume_; m->at_++;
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
