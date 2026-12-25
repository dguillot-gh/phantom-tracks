// Enhanced audio against melonDS's sound chip: the same register writes to both, and after every output sample the same
// registers, timers, positions and sample values. Then the same through the recompiled ARM7's core, and a hand-over.
#undef NDEBUG
#include <algorithm>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include "Args.h"
#include "SPU.h"
#include "arm7core.hpp"
#include "remaster_tap.hpp"

using melonDS::u16;
using melonDS::u32;
using melonDS::u8;
namespace audio = pt::remaster::audio;

namespace melonDS {
struct FfccSpuTapHooks {
    void* ctx;
    void (*write)(void* ctx, u32 addr, u32 val, u32 bytes);
    void (*sample)(void* ctx, const SPUChannel* channels, u16 cnt, bool mute);
};
extern FfccSpuTapHooks FfccSpuTap;
extern u32 FfccAudioSilenced;
}  // namespace melonDS

static int failures = 0;
#define CHECK(x)                                                                                 \
    do {                                                                                         \
        if (!(x) && failures++ < 20) std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x);   \
    } while (0)

namespace {

std::unique_ptr<ntr::RecompNDS> console() {
    auto n = std::make_unique<ntr::RecompNDS>(melonDS::NDSArgs{}, nullptr);
    n->Reset();
    n->SPU.SetPowerCnt(1);
    std::mt19937 random(7);
    for (u32 a = 0; a < 0x40000; a += 4) n->ARM7Write32(0x02000000 + a, random());
    for (u32 a = 0; a < 0x40000; a += 0x1000) n->ARM7Write32(0x02000000 + a, (random() % 89) << 16);  // (ADPCM headers)
    return n;
}

// What a sound driver does: starts and stops notes of every kind, and changes volume, pan and pitch as they play.
struct Driver {
    std::mt19937 random{1};
    u32 pick(u32 n) { return random() % n; }
    template <class Write>
    void step(Write&& write) {
        const u32 ch = pick(16), r = 0x04000400 + ch * 16;
        const u32 mix = pick(128) | pick(4) << 8 | pick(128) << 16 | pick(8) << 24;
        switch (pick(4)) {
            case 0: {
                u32 format = pick(4);
                if (format == 3 && ch < 8) format = pick(3);
                write(r, 0u, 4u);
                write(r + 4, 0x02000000 + pick(0x40) * 0x1000, 4u);
                write(r + 8, 0x10000 - (pick(4) ? 200 + pick(3000) : 20 + pick(200)), 2u);
                write(r + 10, 1 + pick(40), 2u);
                write(r + 12, 4 + pick(300), 4u);
                write(r, 0x80000000 | format << 29 | (1 + pick(2)) << 27 | mix, 4u);
                break;
            }
            case 1: write(r, pick(128), 1u), write(r + 2, pick(128), 1u); break;
            case 2: write(r + 8, 0x10000 - (100 + pick(3000)), 2u); break;
            case 3:
                if (!pick(4)) write(r + 3, 0u, 1u);
                break;
        }
    }
};

void channels_match() {
    auto n = console();
    struct Pair {
        melonDS::NDS& nds;
        audio::NativeArm7SpuAdapter ours;
        audio::ChannelDecoder decoder[16], late[16];
        bool late_on[16] = {};
        uint64_t generation[16] = {};
        u32 timer[16] = {};
        long compared = 0, resumed = 0;
    };
    auto p = std::make_unique<Pair>(Pair{*n, audio::NativeArm7SpuAdapter{[&](uint32_t a, void* d, size_t size) {
                                             audio::Arm7Memory m;
                                             m.main = n->MainRAM, m.mainMask = n->MainRAMMask;
                                             return audio::readArm7Memory(m, a, d, size);
                                         }}});
    melonDS::FfccSpuTap.ctx = p.get();
    melonDS::FfccSpuTap.write = [](void* c, u32 a, u32 v, u32 bytes) {
        auto& o = static_cast<Pair*>(c)->ours;
        if (bytes == 4) o.writeMmio32(a, v);
        else if (bytes == 2) o.writeMmio16(a, u16(v));
        else o.writeMmio8(a, u8(v));
    };
    melonDS::FfccSpuTap.sample = [](void* c, const melonDS::SPUChannel* chans, u16, bool) {
        Pair& t = *static_cast<Pair*>(c);
        t.ours.tick();
        for (u32 i = 0; i < 16; i++) {
            const auto& theirs = chans[i];
            const auto& mine = t.ours.spuState().channels[i];
            CHECK(theirs.Cnt == t.ours.readMmio32(0x04000400 + i * 16));
            if (t.generation[i] != t.ours.channelKeyOnGeneration(i)) {
                t.generation[i] = t.ours.channelKeyOnGeneration(i);
                t.decoder[i].start(t.ours, i, mine.startPosition);
                t.timer[i] = mine.timer;
                t.late_on[i] = false;
            }
            if (!mine.keyed || t.decoder[i].ended()) continue;
            t.timer[i] += 512;
            int32_t value = theirs.CurSample, late = value;
            bool moved = false;
            while (t.timer[i] >> 16) {
                t.timer[i] = mine.timer + (t.timer[i] - 0x10000);
                value = t.decoder[i].next(t.ours, i);
                if (t.late_on[i]) late = t.late[i].next(t.ours, i);
                moved = true;
            }
            const bool tone = mine.format() == audio::SpuSampleFormat::PsgOrNoise;
            if (moved) {
                CHECK(value == theirs.CurSample);
                CHECK(!t.late_on[i] || late == value);
                t.compared++;
            }
            if (!mine.isRunning()) continue;
            CHECK(theirs.Timer == mine.timerCount);
            CHECK(tone ? i >= 14 || (theirs.Pos & 7) == (mine.position & 7) : theirs.Pos == mine.position);
            // A second reader that joins in the middle (a loaded state) must agree from there on.
            if (!t.late_on[i] && i < 14 && theirs.Pos > 20 && moved) {
                CHECK(t.late[i].start(t.ours, i, theirs.Pos) == theirs.CurSample);
                t.late_on[i] = true, t.resumed++;
            }
        }
    };
    Driver driver;
    const auto write = [&](u32 a, u32 v, u32 bytes) {
        if (bytes == 4) n->ARM7Write32(a, v);
        else if (bytes == 2) n->ARM7Write16(a, u16(v));
        else n->ARM7Write8(a, u8(v));
    };
    write(0x04000304, 3, 2);
    write(0x04000500, 0x807F, 2);
    for (int i = 0; i < 200000; i++) {
        if (!driver.pick(12)) driver.step(write);
        n->SPU.Mix(512);
    }
    melonDS::FfccSpuTap = {};
    std::printf("channels: %ld samples compared, %ld notes joined in the middle\n", p->compared, p->resumed);
    CHECK(p->compared > 500000 && p->resumed > 500);
}

void levels_match() {
    auto n = console();
    melonDS::SPUChannel c(0, *n, melonDS::AudioInterpolation::None);
    audio::AudioRemasterConfig config;
    for (u32 pan = 0; pan < 128; pan++) {
        c.SetCnt(pan << 16);
        audio::SpuChannelState hw;
        hw.cnt = pan << 16;
        melonDS::s32 left = 0, right = 0;
        c.PanOutput(1024, left, right);
        const auto p = audio::RemasterAudioMixer::place(hw, config, {}, {});
        CHECK(p.left * 128 == float(left) && p.right * 128 == float(right));
        c.SetCnt(pan | (pan & 3) << 8);
        hw.cnt = pan | (pan & 3) << 8;
        CHECK(c.Volume == hw.volume() && (16u >> hw.volumeDivShift()) == (1u << c.VolumeShift));
    }
}

struct Sound final : ntr::Host {
    size_t classic = 0, enhanced = 0;
    float peak = 0;
    int rate = 0, channels = 0;
    std::vector<float> last;
    bool on_frame(const ntr::Frame&) override { return true; }
    void on_audio(const int16_t*, size_t frames) override { classic += frames; }
    void on_audio_enhanced(const float* s, size_t frames, int r, int ch) override {
        enhanced += frames, rate = r, channels = ch;
        last.assign(s, s + frames * size_t(ch));
        for (size_t i = 0; i < frames * size_t(ch); i++) peak = std::max(peak, std::fabs(s[i]));
    }
};

// melonDS's own output must not change by a bit, whether enhanced audio is on, off or not there at all.
std::vector<int16_t> melon_output(int mode) {
    auto n = console();
    std::unique_ptr<ntr::RemasterTap> tap;
    Sound host;
    if (mode) {
        tap = std::make_unique<ntr::RemasterTap>(*n);
        audio::AudioRemasterConfig c;
        c.enhanced = mode == 2;
        tap->request(c);
        CHECK(!tap->end_frame(host));
    }
    Driver driver;
    const auto write = [&](u32 a, u32 v, u32 bytes) {
        if (bytes == 4) n->ARM7Write32(a, v);
        else if (bytes == 2) n->ARM7Write16(a, u16(v));
        else n->ARM7Write8(a, u8(v));
    };
    write(0x04000304, 3, 2);
    write(0x04000500, 0x807F, 2);
    std::vector<int16_t> all;
    for (int frame = 0; frame < 200; frame++) {
        for (int i = 0; i < 547; i++) {
            if (!driver.pick(12)) driver.step(write);
            n->SPU.Mix(512);
        }
        std::vector<int16_t> part(size_t(n->SPU.GetOutputSize()) * 2);
        part.resize(size_t(n->SPU.ReadOutput(part.data(), int(part.size() / 2))) * 2);
        all.insert(all.end(), part.begin(), part.end());
        if (tap) CHECK(tap->end_frame(host) == (mode == 2));
    }
    CHECK((mode == 2) == (host.enhanced > 0));
    return all;
}

void output_untouched() {
    const auto plain = melon_output(0);
    CHECK(plain.size() > 100000);
    CHECK(plain == melon_output(1));
    CHECK(plain == melon_output(2));
}

// Own music: the sound chip leaves a channel out of its sound and of its recording, and the channel itself runs on.
void left_out() {
    std::vector<int16_t> sound[3];
    std::vector<u32> state[3];
    for (int run = 0; run < 3; run++) {  // 0: everything plays; 1: nothing; 2: all but channels 4 to 15
        auto n = console();
        melonDS::FfccAudioSilenced = run == 0 ? 0u : run == 1 ? 0xFFFFu : 0xFFF0u;
        Driver driver;
        const auto write = [&](u32 a, u32 v, u32 bytes) {
            if (bytes == 4) n->ARM7Write32(a, v);
            else if (bytes == 2) n->ARM7Write16(a, u16(v));
            else n->ARM7Write8(a, u8(v));
        };
        write(0x04000304, 3, 2);
        write(0x04000504, 0x200, 2);  // (the middle; without it the output starts far off it)
        write(0x04000500, 0x807F, 2);
        for (int frame = 0; frame < 100; frame++) {
            for (int i = 0; i < 547; i++) {
                if (!driver.pick(12)) driver.step(write);
                n->SPU.Mix(512);
            }
            std::vector<int16_t> part(size_t(n->SPU.GetOutputSize()) * 2);
            part.resize(size_t(n->SPU.ReadOutput(part.data(), int(part.size() / 2))) * 2);
            sound[run].insert(sound[run].end(), part.begin(), part.end());
            for (u32 ch = 0; ch < 16; ch++) state[run].push_back(n->SPU.Read32(0x04000400 + ch * 16));
        }
        melonDS::FfccAudioSilenced = 0;
    }
    CHECK(state[0] == state[1] && state[0] == state[2]);
    const auto loud = [](const std::vector<int16_t>& s) {
        return std::count_if(s.begin(), s.end(), [](int16_t v) { return std::abs(int(v)) > 1; });
    };
    std::printf("left out: %lld of %zu samples sound, %lld with every channel left out\n", (long long)loud(sound[0]),
                sound[0].size(), (long long)loud(sound[1]));
    CHECK(loud(sound[0]) > 20000 && loud(sound[1]) == 0);
    CHECK(loud(sound[2]) > 0 && sound[2] != sound[0]);
}

// The recompiled ARM7's writes, straight from its core; then melonDS's ARM7 takes over in the middle.
void native_and_hand_over() {
    auto n = console();
    n->ARM7Write16(0x04000304, 3);
    const ntr::Arm7Core::FunctionIndex none;
    ntr::Arm7Core core(*n, none);
    ntr::RemasterTap tap(*n);
    core.set_sound_tap(&tap);
    tap.set_check(true);
    tap.set_native(true);
    Sound host;
    audio::AudioRemasterConfig c;
    c.enhanced = true, c.outputSampleRate = 96000, c.layout = audio::ChannelLayout::Surround51;
    tap.request(c);
    tap.end_frame(host);

    Driver driver;
    bool native = true;
    const auto write = [&](u32 a, u32 v, u32 bytes) {
        if (native) {
            if (bytes == 4) core.bus_write32(a, v);
            else if (bytes == 2) core.bus_write16(a, v);
            else core.bus_write8(a, v);
        } else {
            if (bytes == 4) n->ARM7Write32(a, v);
            else if (bytes == 2) n->ARM7Write16(a, u16(v));
            else n->ARM7Write8(a, u8(v));
        }
    };
    write(0x04000500, 0x807F, 2);
    for (int frame = 0; frame < 400; frame++) {
        if (frame == 200) {
            CHECK(tap.counts().direct_writes > 1000 && tap.counts().tapped_writes == 0);
            native = false;
            tap.set_native(false);
        }
        if (frame == 300) tap.state_loaded();
        for (int i = 0; i < 547; i++) {
            if (!driver.pick(12)) driver.step(write);
            n->SPU.Mix(512);
        }
        tap.end_frame(host);
    }
    CHECK(tap.counts().differences == 0);
    CHECK(tap.counts().data > 200000 && tap.counts().data_differences == 0);
    CHECK(tap.counts().samples > 200000 && tap.counts().tapped_writes > 1000);
    CHECK(host.rate == 96000 && host.channels == 6 && host.classic == 0);
    CHECK(host.enhanced > 630000 && host.enhanced < 645000);
    CHECK(host.peak > 0.1f && host.peak <= 1.0f);
    // Off again: nothing more comes, and melonDS's sound is the host's again.
    tap.request({});
    tap.end_frame(host);
    const size_t before = host.enhanced;
    n->SPU.Mix(512);
    CHECK(!tap.end_frame(host) && host.enhanced == before);
}

// Both games' width: the sound chip records its own mix into two short buffers, the game works on them there, and
// channels 1 and 3 play them, just ahead of the recording. Read a moment too late they hold the new sound; and the
// enhanced mixer must play its own mix the same way, not the 16-bit copy.
void recorded_mix() {
    using Recorded = audio::RemasterAudioMixer::Recorded;
    for (int effect = 0; effect < 3; effect++)
        for (int layout : {0, 1, 2}) {
            auto n = console();
            n->ARM7Write16(0x04000304, 3);
            ntr::RemasterTap tap(*n);
            tap.set_check(true);
            Sound host;
            audio::AudioRemasterConfig c;
            c.enhanced = layout != 0, c.layout = audio::ChannelLayout(layout);
            tap.request(c);
            tap.end_frame(host);
            const u32 buffer[2] = {0x02100000, 0x02101000}, words = 0x180, timer = 0x10000 - 512, half = words;
            for (u32 a = 0; a < 0x2000; a += 4) n->ARM7Write32(buffer[0] + a, 0);
            for (int i = 0; i < 0x4000; i++)  // (a tone to record)
                n->ARM7Write16(0x02200000 + i * 2, u16(int16_t(std::lround(9000 * std::sin(i * 2 * 3.14159265 * 20 / 0x4000 * 8)))));
            n->ARM7Write16(0x04000504, 0x200);
            n->ARM7Write16(0x04000500, 0xB97F);  // left: channel 1, right: channel 3, neither in the mix they record
            for (u32 i = 0; i < 2; i++) {
                const u32 r = 0x04000410 + i * 0x20;
                n->ARM7Write32(r + 4, buffer[i]);
                n->ARM7Write16(r + 8, u16(timer));
                n->ARM7Write16(r + 10, 0);
                n->ARM7Write32(r + 12, words);
                n->ARM7Write32(0x04000510 + i * 8, buffer[i]);
                n->ARM7Write16(0x04000514 + i * 8, u16(words));
            }
            n->ARM7Write32(0x04000440, 0);
            n->ARM7Write32(0x04000444, 0x02200000);
            n->ARM7Write16(0x04000448, u16(0x10000 - 700));
            n->ARM7Write32(0x0400044C, 0x2000);
            n->ARM7Write32(0x04000440, 0xA8300000 | 100);  // (a little to the left)
            n->ARM7Write32(0x04000410, 0xA800007F);
            n->ARM7Write32(0x04000430, 0xA87F007F);
            n->ARM7Write16(0x04000508, 0x8080);
            u32 tick = 0;
            double left = 0, right = 0, cross = 0;
            for (int frame = 0; frame < 120; frame++) {
                for (int i = 0; i < 547; i++) {
                    n->SPU.Mix(512);
                    // The game: each half of the buffers, once it is recorded.
                    if (++tick < half + 24 || (tick - 24) % half || !effect) continue;
                    const u32 at = ((tick - 24) / half - 1) % 2 * half * 2;
                    for (u32 a = at; a < at + half * 2; a += 2) {
                        const int l = int16_t(n->ARM7Read16(buffer[0] + a)), r = int16_t(n->ARM7Read16(buffer[1] + a));
                        const auto clip = [](int v) { return u16(int16_t(std::clamp(v, -32768, 32767))); };
                        n->ARM7Write16(buffer[0] + a, clip(effect == 1 ? 2 * l - r : (l + r) / 2));
                        n->ARM7Write16(buffer[1] + a, clip(effect == 1 ? 2 * r - l : (l + r) / 2));
                    }
                }
                host.last.clear();
                tap.end_frame(host);
                if (!layout) {
                    std::vector<int16_t> part(size_t(n->SPU.GetOutputSize()) * 2);
                    part.resize(size_t(n->SPU.ReadOutput(part.data(), int(part.size() / 2))) * 2);
                    for (int16_t v : part) host.last.push_back(float(v) / 32768.0f);
                }
                if (frame < 40) continue;
                for (size_t f = 0; f + 1 < host.last.size(); f += 2)
                    left += host.last[f] * host.last[f], right += host.last[f + 1] * host.last[f + 1],
                        cross += host.last[f] * host.last[f + 1];
            }
            static double console_left, console_right, console_cross;
            if (!layout) {
                console_left = left, console_right = right, console_cross = cross;
                continue;
            }
            CHECK(tap.counts().differences == 0);
            CHECK(tap.counts().data > 150000 && tap.counts().data_differences == 0);
            std::printf("recorded mix: effect %d layout %d: left %.3f right %.3f shared %.3f of the console's\n", effect, layout, left / console_left, right / console_right, cross / console_cross);
            CHECK(tap.recorded() == Recorded(int(Recorded::Plain) + effect));
            if (layout == 1) {
                CHECK(std::fabs(left / console_left - 1) < 0.03 && std::fabs(right / console_right - 1) < 0.03);
                CHECK(std::fabs(cross - console_cross) < 0.03 * std::sqrt(console_left * console_right));
            } else {
                CHECK(left + right > 0.6 * (console_left + console_right) && left + right < 1.7 * (console_left + console_right));
            }
        }
}

}  // namespace

int main() {
    channels_match();
    levels_match();
    output_untouched();
    left_out();
    native_and_hand_over();
    recorded_mix();
    std::printf("audio_spu: %d failures\n", failures);
    return failures != 0;
}
