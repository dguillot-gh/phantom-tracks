#include "music_swap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <span>
#include <utility>

#include "NDS.h"
#include "SPU.h"
#include "music/rom_songs.h"
#include "remaster_audio_mixer.h"
#include "runtime_internal.hpp"

namespace melonDS {
extern u32 FfccAudioSilenced;  // (SPU.cpp, patched in third_party/CMakeLists.txt): one bit a channel
extern u32 FfccAudioMasterGainQ16;
}  // namespace melonDS

namespace ntr {

namespace audio = pt::remaster::audio;

namespace {
constexpr uint32_t kHeader = 0x1C;  // of a sequence's file, before its commands
}

MusicSwap::MusicSwap(melonDS::NDS& nds) : nds_(nds), driver_(nds.ARM7WRAM, nds.ARM7WRAMSize) {
    if (const char* e = std::getenv("NTR_MUSIC_TRACE")) trace_ = e[0] == '1';
}

MusicSwap::~MusicSwap() {
    if (opener_.joinable()) opener_.join();
    melonDS::FfccAudioSilenced = 0;
}

void MusicSwap::request(const audio::AudioRemasterConfig& config) {
    std::lock_guard<std::mutex> g(lock_);
    wanted_ = config.music, folder_ = config.musicDirectory, made_folder_ = config.madeMusicDirectory;
    if ((wanted_ == audio::MusicChoice::Own ? folder_ : made_folder_).empty()) wanted_ = audio::MusicChoice::Original;
    changed_ = true;
}

void MusicSwap::stop() {
    player_.setPack(nullptr);
    on_ = found_ = false;
    songs_ = {}, tracks_ = {}, played_ = {};
    melonDS::FfccAudioSilenced = 0;
}

// The song (its hash) whose commands are at `sequence`, 0 if the pack has no file for it.
uint64_t MusicSwap::song_at(uint32_t player, uint32_t sequence) {
    Song& s = songs_[player];
    const uint32_t mask = nds_.MainRAMMask, at = (sequence - kHeader) & mask;
    if ((sequence >> 24) != 2 || at + 0x20 > mask) return 0;
    const uint8_t* file = nds_.MainRAM + at;
    uint32_t head[8];
    std::memcpy(head, file, sizeof head);
    if (head[0] != 0x51455353) return 0;  // "SSEQ" (sound effects are in archives of another kind)
    uint64_t mark = sequence;
    for (const uint32_t v : head) mark = (mark ^ v) * 1099511628211ull;
    if (s.sequence == sequence && s.mark == mark) return s.hash;
    s = {sequence, mark, 0};
    const uint32_t size = head[2];
    if (size < kHeader || size > 0x40000 || size > mask + 1 - at) return 0;
    const uint64_t hash = audio::songHash({file, size});
    if (player_.pack() && player_.pack()->songs.count(hash)) s.hash = hash;
    else if (maker_) maker_->want(hash);
    return s.hash;
}

// Whether the sound chip leaves this channel out. A note that rings on after its track let go of it stays as it was.
void MusicSwap::silence(uint32_t channel, bool also_free) {
    const int track = driver_.channel_track(channel);
    if (track < 0 && !also_free) return;
    bool replaced = false;
    for (uint32_t i = 0; i < SoundDriver::kPlayers && track >= 0 && !replaced; i++) {
        const SoundDriver::Player p = driver_.player(i);
        replaced = (p.tracks >> track & 1) && song_at(i, p.sequence);
    }
    const uint32_t bit = 1u << channel;
    melonDS::FfccAudioSilenced = replaced ? melonDS::FfccAudioSilenced | bit : melonDS::FfccAudioSilenced & ~bit;
}

void MusicSwap::key_on(uint32_t channel) {
    if (on_ && found_) silence(channel, true);
}

void MusicSwap::open(const std::string& folder) {
    if (opener_.joinable()) opener_.join();
    const auto* cart = nds_.NDSCartSlot.GetCart();
    if (!cart || !cart->GetROM()) return;
    const std::span<const uint8_t> rom(cart->GetROM(), cart->GetROMLength());  // (stays as long as this does)
    {
        std::lock_guard<std::mutex> g(lock_);
        opened_ = folder;
    }
    opener_ = std::thread([this, rom, folder] {
        auto opened = audio::MusicPack::open(std::filesystem::path(std::u8string(folder.begin(), folder.end())), rom);
        std::lock_guard<std::mutex> g(lock_);
        if (opened_ == folder) ready_ = std::move(opened);
    });
}

// The enhanced songs: those that are made by now.
void MusicSwap::making() {
    const auto progress = maker_->progress();
    made_ = int(progress.made), to_make_ = int(progress.all);
    if (!progress.working && !told_) {
        told_ = true;
        log("music: %u of %u enhanced songs are made%s%s\n", progress.made, progress.all, progress.problem.empty() ? "" : ": ",
            progress.problem.c_str());
    }
    std::shared_ptr<const audio::MusicPack> pack = maker_->take();
    if (!pack || pack->songs.empty()) return;
    player_.addTo(std::move(pack));
    songs_ = {};  // (one that had no file may have one now)
    on_ = true;
}

void MusicSwap::end_frame(bool mono) {
    std::shared_ptr<const audio::MusicPack> pack;
    bool changed = false;
    auto wanted = audio::MusicChoice::Original;
    std::string folder, made_folder;
    {
        std::lock_guard<std::mutex> g(lock_);
        changed = std::exchange(changed_, false), wanted = wanted_;
        folder = folder_, made_folder = made_folder_;
        if (changed && (wanted != audio::MusicChoice::Own || opened_ != folder)) ready_.reset(), opened_.clear();
        pack = std::move(ready_), ready_ = nullptr;
    }
    if (changed && wanted != open_) {
        if (on_) stop(), log("music: the game's own\n");
        maker_.reset(), made_ = to_make_ = 0, told_ = false;
        open_ = wanted;
        const auto* cart = nds_.NDSCartSlot.GetCart();
        if (wanted == audio::MusicChoice::Enhanced && cart && cart->GetROM())
            maker_ = std::make_unique<audio::MadeMusic>(std::span<const uint8_t>(cart->GetROM(), cart->GetROMLength()),
                                                        std::filesystem::path(std::u8string(made_folder.begin(), made_folder.end())));
    }
    if (changed && wanted == audio::MusicChoice::Own && opened_.empty()) open(folder);
    if (maker_) making();
    if (pack) {
        stop();
        log("music: %zu songs have a file\n", pack->songs.size());
        for (size_t i = 0; i < pack->problems.size() && i < 20; i++)
            log("music: %s\n", pack->problems[i].c_str());
        on_ = !pack->songs.empty();
        player_.setPack(std::move(pack));
    }
    if (trace_) trace();
    if (!on_ && !maker_) return;

    std::array<audio::DriverPlayer, SoundDriver::kPlayers> players{};
    const bool found = driver_.find();
    if (found && !found_) log("music: the sound driver is there\n");
    found_ = found;
    // The speakers play channels 1 and 3 only, what the console recorded: the driver's surround effect, or its mono mode.
    const bool wide = !mono && (nds_.SPU.Read16(0x04000500) & 0x3F00) == 0x3900;
    for (uint32_t i = 0; i < SoundDriver::kPlayers && found; i++) {
        const SoundDriver::Player p = driver_.player(i);
        audio::DriverPlayer& to = players[i];
        if (p.playing) to.song = song_at(i, p.sequence);
        if (to.song) {
            const audio::PackSong& song = *player_.pack()->songs.at(to.song);
            // (the game's list has a volume for each song, which the driver counts in: at that one the file is itself)
            to.decibels = float(p.own) / 10 - 20 * std::log10(float(song.volume) / 127);
            to.live = p.live, to.wide = wide;
            for (size_t t = 0; t < to.tracks.size(); t++) to.tracks[t] = float(p.faders[t]) / 10;
            to.paused = p.paused;
            tracks_[i] = p.tracks;
            if (played_[i] != to.song) {
                // It may not start at its beginning: a song goes on from where it was, or a state was loaded.
                std::array<uint32_t, 16> positions{};
                std::array<int32_t, 16> waits{};
                driver_.where(i, positions, waits);
                const double at = song.notes ? song.notes->secondsAt(positions, waits, p.live) : 0;
                if (at > 0.5) to.microseconds = uint64_t(at * 1e6);
                log("music: song %u from %.1f s\n", song.number, double(to.microseconds) / 1e6);
            }
        } else if (played_[i]) {
            // Every track that was left had read its last command (0xFF), or the game stopped it.
            to.ended = !p.playing;
            for (uint32_t t = 0; t < SoundDriver::kTracks; t++)
                if (tracks_[i] >> t & 1)
                    to.ended = to.ended && nds_.MainRAM[(driver_.track_position(t) - 1) & nds_.MainRAMMask] == 0xFF;
        }
        played_[i] = to.song;
    }
    for (uint32_t ch = 0; ch < SoundDriver::kChannels && found; ch++) silence(ch, false);
    if (!found) melonDS::FfccAudioSilenced = 0;
    player_.update(players);
}

void MusicSwap::mix(float* out, uint32_t frames, uint32_t channels, uint32_t rate, uint32_t music_gain_q16) {
    if (!on_ || !frames || !player_.playing()) return;
    const uint16_t cnt = nds_.SPU.Read16(0x04000500);
    const uint32_t master = (cnt & 0x7F) == 0x7F ? 128 : cnt & 0x7F;
    const bool sounds = (cnt & 0x8000) && (nds_.ARM7Read16(0x04000304) & 1);
    const float master_scale = float(melonDS::FfccAudioMasterGainQ16) / 65536.0f;
    const float music_scale = float(music_gain_q16) / 65536.0f;
    player_.render(out, frames, channels, rate,
                   sounds ? float(master) / 128 * master_scale * music_scale : 0.0f);
}

void MusicSwap::mix(int16_t* out, uint32_t frames, uint32_t music_gain_q16) {
    if (!on_ || !frames || !player_.playing()) return;
    mixed_.assign(size_t(frames) * 2, 0);
    mix(mixed_.data(), frames, 2, 48000, music_gain_q16);
    // (rounded off at the top as in the enhanced output, not cut: the train's song and sounds together go over it)
    for (size_t i = 0; i < mixed_.size(); i++) {
        if (mixed_[i] == 0) continue;
        const float both = audio::RemasterAudioMixer::softLimit(float(out[i]) / 32768.0f + mixed_[i]);
        out[i] = int16_t(std::lround(std::clamp(both * 32768.0f, -32768.0f, 32767.0f)));
    }
}

std::vector<uint32_t> MusicSwap::save() const {
    std::vector<uint32_t> out;
    if (!on_) return out;
    for (const auto& p : player_.places())
        for (const uint32_t v : {p.player, uint32_t(p.song), uint32_t(p.song >> 32), uint32_t(p.microseconds),
                                 uint32_t(p.microseconds >> 32)})
            out.push_back(v);
    return out;
}

void MusicSwap::load(const std::vector<uint32_t>& words) {
    if (!on_) return;
    std::vector<audio::MusicPlayer::Place> places;
    for (size_t i = 0; i + 5 <= words.size(); i += 5)
        places.push_back({words[i], words[i + 1] | uint64_t(words[i + 2]) << 32, words[i + 3] | uint64_t(words[i + 4]) << 32});
    player_.restore(std::move(places));
    played_ = {}, tracks_ = {}, songs_ = {};
    melonDS::FfccAudioSilenced = 0;
}

// NTR_MUSIC_TRACE=1: every change of what the driver plays, with or without a pack.
void MusicSwap::trace() {
    if (!driver_.find()) return;
    const auto* cart = nds_.NDSCartSlot.GetCart();
    static const auto songs = audio::romSongs({cart->GetROM(), cart->GetROMLength()});
    for (uint32_t i = 0; i < SoundDriver::kPlayers; i++) {
        const SoundDriver::Player p = driver_.player(i);
        std::string now;
        const uint32_t at = (p.sequence - kHeader) & nds_.MainRAMMask;
        if (p.playing && at + 0x40000 < nds_.MainRAMMask && !std::memcmp(nds_.MainRAM + at, "SSEQ", 4)) {
            uint32_t size;
            std::memcpy(&size, nds_.MainRAM + at + 8, 4);
            const auto it = songs.find(audio::songHash({nds_.MainRAM + at, std::min(size, 0x40000u)}));
            char text[64];
            std::snprintf(text, sizeof text, "song %d%s volume %d tracks", it == songs.end() ? -1 : int(it->second.numbers[0]),
                          p.paused ? " paused" : "", p.fader);
            now = text;
            for (uint32_t t = 0; t < 16; t++)
                if (p.live >> t & 1) now += " " + std::to_string(t) + ":" + std::to_string(p.faders[t]);
        }
        if (now != traced_[i]) log("music trace: player %u: %s\n", i, now.empty() ? "nothing" : now.c_str());
        traced_[i] = now;
    }
}

}  // namespace ntr
