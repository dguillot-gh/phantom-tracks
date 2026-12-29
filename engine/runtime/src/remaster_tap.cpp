#include "remaster_tap.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

#include "NDS.h"
#include "SPU.h"
#include "music_swap.hpp"
#include "runtime_internal.hpp"

namespace melonDS {
struct FfccSpuTapHooks {  // (SPU.cpp, patched in third_party/CMakeLists.txt)
    void* ctx;
    void (*write)(void* ctx, u32 addr, u32 val, u32 bytes);
    void (*sample)(void* ctx, const SPUChannel* channels, u16 cnt, bool mute);
};
extern FfccSpuTapHooks FfccSpuTap;
extern bool FfccAudioPerChannel;
extern u32 FfccAudioMasterGainQ16;
extern u32 FfccAudioChannelGainQ16[16];
extern u32 FfccAudioSilenced;
}  // namespace melonDS

namespace ntr {

namespace audio = pt::remaster::audio;

namespace {
audio::ReadRamFn ram_reader(melonDS::NDS& n) {
    return [&n](uint32_t addr, void* dst, size_t size) {
        audio::Arm7Memory m;
        m.main = n.MainRAM, m.mainMask = n.MainRAMMask;
        m.sharedWram = n.SWRAM_ARM7.Mem, m.sharedMask = n.SWRAM_ARM7.Mask;
        m.wram = n.ARM7WRAM, m.wramMask = n.ARM7WRAMSize - 1;
        return audio::readArm7Memory(m, addr, dst, size);
    };
}
}  // namespace

RemasterTap::RemasterTap(melonDS::NDS& nds)
    : nds_(nds), melon_adapter_(ram_reader(nds)), native_adapter_(ram_reader(nds)) {
    if (const char* e = std::getenv("NTR_AUDIO_CHECK")) check_ = e[0] == '1';
}

RemasterTap::~RemasterTap() {
    stop_making();
    if (check_)
        log("enhanced audio: check: %llu samples, %llu channel differences from melonDS, sound data: %llu compared, "
            "%llu different, writes %llu direct, %llu tapped\n",
            (unsigned long long)counts_.samples, (unsigned long long)counts_.differences,
            (unsigned long long)counts_.data, (unsigned long long)counts_.data_differences,
            (unsigned long long)counts_.direct_writes,
            (unsigned long long)counts_.tapped_writes);
    if (check_)
        log("enhanced audio: check: %llu notes, %llu with a better sample\n", (unsigned long long)engine_.mixer().notes,
            (unsigned long long)engine_.mixer().betterNotes);
    hook(false);
}

void RemasterTap::stop_making() {
    stop_making_ = true;
    if (maker_.joinable()) maker_.join();
    stop_making_ = false;
}

void RemasterTap::make_samples(const audio::AudioRemasterConfig& config) {
    if (!config.active() ||
        (samples_made_ && samples_better_ == config.betterSamples && samples_pack_ == config.packDirectory))
        return;
    stop_making();
    samples_made_ = true, samples_better_ = config.betterSamples, samples_pack_ = config.packDirectory;
    made_.reset();
    engine_.mixer().setSamples(nullptr);
    const auto* cart = nds_.NDSCartSlot.GetCart();
    if (!cart || !cart->GetROM() || (!config.betterSamples && config.packDirectory.empty())) return;
    audio::SampleLibrary::Options options;
    options.overtones = config.betterSamples;
    options.pack = std::filesystem::path(std::u8string(config.packDirectory.begin(), config.packDirectory.end()));
    const std::span<const uint8_t> rom(cart->GetROM(), cart->GetROMLength());  // (stays as long as this does)
    maker_ = std::thread([this, rom, options] {
        const auto start = std::chrono::steady_clock::now();
        auto library = audio::SampleLibrary::make(rom, options, stop_making_);
        if (!library) return;
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        log("enhanced audio: %zu samples improved, %zu from the pack, %.0f MB, %.1f s\n", library->made,
            library->fromPack, double(library->bytes) / 1048576, took);
        for (size_t i = 0; i < library->problems.size() && i < 20; i++)
            log("enhanced audio: pack: %s; the ROM's own is played\n", library->problems[i].c_str());
        std::lock_guard<std::mutex> g(lock_);
        made_ = std::move(library);
    });
}

void RemasterTap::hook(bool on) {
    if (on == hooked_) return;
    hooked_ = on;
    melonDS::FfccSpuTap = {};
    if (!on) return;
    melonDS::FfccSpuTap.ctx = this;
    melonDS::FfccSpuTap.write = [](void* self, u32 addr, u32 val, u32 bytes) {
        RemasterTap& t = *static_cast<RemasterTap*>(self);
        if (t.direct_) return;  // (the recompiled ARM7 gave it to the adapter itself)
        t.counts_.tapped_writes++;
        t.store(addr, val, bytes);
    };
    melonDS::FfccSpuTap.sample = [](void* self, const melonDS::SPUChannel* channels, u16 cnt, bool mute) {
        static_cast<RemasterTap*>(self)->on_sample(channels, cnt, mute);
    };
}

void RemasterTap::request(const audio::AudioRemasterConfig& config) {
    std::lock_guard<std::mutex> g(lock_);
    wanted_ = config;
    changed_ = true;
}

void RemasterTap::set_native(bool on) {
    if (on == native_) return;
    native_ = on;
    resync_ = true;
}

void RemasterTap::write(uint32_t addr, uint32_t value, uint32_t bytes) {
    if (!hooked_ || !native_) return;
    direct_ = true;
    counts_.direct_writes++;
    store(addr, value, bytes);
}

void RemasterTap::store(uint32_t addr, uint32_t value, uint32_t bytes) {
    for (uint32_t i = 0; i < 2; i++)  // (melonDS does not give these back)
        if (addr == 0x04000514 + i * 8) capture_length_[i] = uint16_t(value);
    if (resync_) return;  // (the next sample takes over whatever the registers hold then)
    engine_.beforeWrite();
    if (bytes == 4) adapter().writeMmio32(addr, value);
    else if (bytes == 2) adapter().writeMmio16(addr, uint16_t(value));
    else adapter().writeMmio8(addr, uint8_t(value));
}

void RemasterTap::resync(const melonDS::SPUChannel* channels, uint16_t cnt) {
    audio::SpuMasterState s;
    s.soundCnt = cnt;
    for (uint32_t i = 0; i < 2; i++) {
        s.capture[i].cnt = nds_.SPU.Read8(0x04000508 + i);
        s.capture[i].destAddr = nds_.SPU.Read32(0x04000510 + i * 8);
        s.capture[i].length = capture_length_[i];
    }
    for (uint32_t i = 0; i < audio::kDsSpuChannelCount; i++) {
        const melonDS::SPUChannel& c = channels[i];
        audio::SpuChannelState& o = s.channels[i];
        o.cnt = c.Cnt;
        o.sourceAddr = c.SrcAddr;
        o.timer = c.TimerReload;
        o.loopStart = uint16_t(c.LoopPos >> 2);
        o.length = c.Length >> 2;
        o.position = c.Pos;
        o.timerCount = c.Timer;
        const bool held = o.format() == audio::SpuSampleFormat::PsgOrNoise;
        if (c.KeyOn) o.position = held ? -1 : -3, o.timerCount = c.TimerReload;
        else if (held && o.position > 0) o.position &= 7;
    }
    engine_.setSource(&adapter());
    adapter().adopt(s);
    resync_ = false;
}

void RemasterTap::on_sample(const melonDS::SPUChannel* channels, uint16_t cnt, bool mute) {
    if (resync_) return resync(channels, cnt);
    audio::SpuRegisterFile& a = adapter();
    std::array<float, audio::kDsSpuChannelCount> gains;
    for (size_t i = 0; i < gains.size(); i++)
        gains[i] = melonDS::FfccAudioPerChannel ? float(melonDS::FfccAudioChannelGainQ16[i]) / 65536.0f : 1.0f;
    a.setHostGains(float(melonDS::FfccAudioMasterGainQ16) / 65536.0f, gains);
    a.setMuted(mute);
    a.setSilenced(melonDS::FfccAudioSilenced);
    a.tick();
    if (!native_) {
        uint32_t running = 0;
        for (uint32_t i = 0; i < audio::kDsSpuChannelCount; i++) running |= (channels[i].Cnt >> 31) << i;
        melon_adapter_.followRunning(running);
    }
    engine_.tick();
    if (check_) compare(channels);
}

void RemasterTap::compare(const melonDS::SPUChannel* channels) {
    counts_.samples++;
    for (uint32_t i = 0; i < audio::kDsSpuChannelCount; i++) {
        const melonDS::SPUChannel& c = channels[i];
        const audio::SpuChannelState& o = adapter().spuState().channels[i];
        const bool held = o.format() == audio::SpuSampleFormat::PsgOrNoise;
        bool same = c.Cnt == o.cnt && c.SrcAddr == o.sourceAddr && c.TimerReload == o.timer &&
                    c.LoopPos == u32(o.loopStart) << 2 && c.Length == o.length << 2;
        if (same && o.isRunning() && !c.KeyOn && !(held && i < 8))
            same = c.Timer == o.timerCount && (held ? i >= 14 || (c.Pos & 7) == (o.position & 7) : c.Pos == o.position);
        // The sample itself. (Not a channel taken over in the middle, until what the console had read by then is played.)
        float sample = 0;
        const bool adpcm = o.format() == audio::SpuSampleFormat::ImaAdpcm;
        if (same && o.isRunning() && !c.KeyOn && !held && (o.startPosition < 0 || (!adpcm && o.advanced > 64)) &&
            engine_.mixer().sampleNow(i, sample)) {
            counts_.data++;
            if (std::fabs(sample * 32768.0f - float(c.CurSample)) > 0.5f && counts_.data_differences++ < 10)
                log("enhanced audio: check: channel %u at %d: melonDS plays %d, here %.0f (cnt %08x)\n", i, c.Pos,
                    c.CurSample, double(sample * 32768.0f), c.Cnt);
        }
        if (same) continue;
        if (counts_.differences++ < 10)
            log("enhanced audio: check: channel %u: melonDS cnt %08x pos %d timer %x, here cnt %08x pos %d timer %x\n", i,
                c.Cnt, c.Pos, c.Timer, o.cnt, o.position, o.timerCount);
    }
}

bool RemasterTap::end_frame(Host& host, MusicSwap* music, uint32_t music_gain_q16) {
    const bool was_active = engine_.active();
    if (was_active) {
        const auto& sound = engine_.take();
        const uint32_t channels = audio::channelCountForLayout(engine_.config().layout);
        const float* samples = sound.data();
        if (music && music->on() && !sound.empty()) {
            with_music_ = sound;
            music->mix(with_music_.data(), uint32_t(with_music_.size() / channels), channels,
                      engine_.config().outputSampleRate, music_gain_q16);
            for (float& v : with_music_) v = audio::RemasterAudioMixer::softLimit(v);
            samples = with_music_.data();
        }
        if (!sound.empty())
            host.on_audio_enhanced(samples, sound.size() / channels, int(engine_.config().outputSampleRate),
                                   int(channels));
    }
    if (check_ && was_active && recorded() != recorded_) {
        recorded_ = recorded();
        log("enhanced audio: check: the game plays its recorded mix: %d (0 no, 1 not known yet, 2 plain, 3 wide, 4 mono)\n",
            int(recorded_));
    }
    std::optional<audio::AudioRemasterConfig> next;
    {
        std::lock_guard<std::mutex> g(lock_);
        if (changed_) next = wanted_;
        changed_ = false;
        if (made_) engine_.mixer().setSamples(std::move(made_)), made_ = nullptr;
    }
    if (next) {
        make_samples(*next);
        engine_.configure(*next);
        hook(engine_.active());
        if (!was_active) resync_ = true;
        if (engine_.active() != was_active) log("enhanced audio: %s\n", engine_.active() ? "on" : "off");
    }
    return was_active;
}

}  // namespace ntr
