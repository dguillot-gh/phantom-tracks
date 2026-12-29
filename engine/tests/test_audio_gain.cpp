// The volume sliders: the ramps, the gains of each group, and which sound the console's sound driver plays on a channel.
#undef NDEBUG  // (a Release test must still run the assertions)
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "audio_gain.hpp"
#include "ntr/recorded_mix.hpp"
#include "sound_groups.hpp"

namespace {

using Bytes = std::vector<uint8_t>;
void put(Bytes& b, size_t at, uint32_t v, int bytes = 4) {
    if (b.size() < at + size_t(bytes)) b.resize(at + size_t(bytes));
    for (int i = 0; i < bytes; i++) b[at + size_t(i)] = uint8_t(v >> (8 * i));
}
void put(Bytes& b, size_t at, const Bytes& v) {
    if (b.size() < at + v.size()) b.resize(at + v.size());
    std::copy(v.begin(), v.end(), b.begin() + long(at));
}

Bytes song(uint32_t size, uint8_t mark) {
    Bytes f(size, mark);
    std::memcpy(f.data(), "SSEQ", 4);
    put(f, 8, size), put(f, 0x18, 0x1C);
    return f;
}
Bytes effects() {  // three: at 0, 0x10 and 0x20 of the data
    Bytes f(0x80, 0);
    std::memcpy(f.data(), "SSAR", 4);
    put(f, 8, 0x80), put(f, 0x18, 0x44), put(f, 0x1C, 3);
    for (uint32_t i = 0; i < 3; i++) put(f, 0x20 + i * 12, i * 0x10);
    return f;
}

// A ROM whose one file is a sound archive: songs on players 0, 1 and 1, and an archive of effects.
Bytes rom(const std::vector<Bytes>& files) {
    Bytes info(8 + 8 * 4, 0), list, data;
    const uint8_t players[] = {0, 1, 1};
    put(info, 8, 0x40), put(info, 12, 0x80);
    put(info, 0x40, 3), put(info, 0x80, 1), put(info, 0x84, 0xC0);
    for (uint32_t i = 0; i < 3; i++) put(info, 0x44 + i * 4, 0x90 + i * 0x10), put(info, 0x90 + i * 0x10, i), put(info, 0x90 + i * 0x10 + 9, players[i], 1), put(info, 0x90 + i * 0x10 + 12, 0);
    put(info, 0xC0, 3), put(info, 0xCC, 0);
    const uint32_t info_at = 0x40, list_at = 0x140, data_at = 0x200;
    put(list, 8, uint32_t(files.size()));
    uint32_t at = data_at;
    for (size_t i = 0; i < files.size(); i++) {
        put(list, 12 + i * 16, at), put(list, 16 + i * 16, uint32_t(files[i].size())), put(list, 24 + i * 16, 0);
        put(data, at - data_at, files[i]), at += uint32_t(files[i].size());
    }
    Bytes sdat;
    put(sdat, 0, 0x54414453), put(sdat, 0x18, info_at), put(sdat, 0x1C, uint32_t(info.size()));
    put(sdat, 0x20, list_at), put(sdat, 0x24, uint32_t(list.size()));
    put(sdat, info_at, info), put(sdat, list_at, list), put(sdat, data_at, data);
    Bytes r;
    put(r, 0x48, 0x400), put(r, 0x4C, 8), put(r, 0x400, 0x800), put(r, 0x404, uint32_t(0x800 + sdat.size()));
    put(r, 0x800, sdat);
    return r;
}

constexpr uint32_t kDriver = 0x1230;  // where the sound driver's work area is in the ARM7's memory
struct Console {
    Bytes ram = Bytes(0x10000, 0), wram = Bytes(0x10000, 0);
    Console() {
        for (uint32_t i = 0; i < 16; i++) wram[kDriver + i * 0x54] = uint8_t(i), wram[kDriver + 0x540 + i * 0x24 + 1] = uint8_t(i);
    }
    // Player `p` plays, on track `t` and channel `ch`, the commands at `position` of the sequence at `sequence`.
    void play(uint32_t p, uint32_t t, uint32_t ch, uint32_t sequence, uint32_t position) {
        const uint32_t player = kDriver + 0x540 + p * 0x24, track = kDriver + 0x780 + t * 0x40, c = kDriver + ch * 0x54;
        wram[player] = 3;
        for (uint32_t i = 0; i < 16; i++) wram[player + 8 + i] = i ? 0xFF : uint8_t(t);
        wram[track] = 1, put(wram, track + 0x24, sequence), put(wram, track + 0x28, position);
        put(wram, c + 0x48, 1), put(wram, c + 0x4C, 0x03800000 + track);
    }
};

void ramps() {
    assert(ntr::scale_audio_sample(12345, 65536u) == 12345);
    assert(ntr::scale_audio_sample(-10000, 32768u) == -5000);
    assert(ntr::scale_audio_sample(10000, 0u) == 0);

    ntr::AudioGainRamp ramp;
    assert(ramp.current_q16() == 65536u);
    ramp.set_target(50);
    uint32_t last = 65536u, most = 0;
    for (int i = 0; i < ntr::AudioGainRamp::kRampTicks; ++i) {
        const uint32_t now = ramp.advance();
        assert(now <= last);
        most = std::max(most, last - now), last = now;
    }
    assert(last == 50u * 65536u / 100u && most <= 101);  // (no step that clicks)
    const auto snap = ramp.snapshot();
    ramp.set_target(0);
    ramp.advance();
    ramp.restore(snap.current, snap.target, snap.from, snap.position);
    assert(ramp.current_q16() == snap.current && ramp.target_q16() == snap.target);
}

void gains() {
    using G = ntr::SoundGroup;
    ntr::AudioGainController c;
    uint32_t master = 0, channels[16]{};
    bool per_channel = true;
    c.tick(master, per_channel, channels);
    assert(master == 65536u && !per_channel);  // (all at 100 %: the console's own output, sample for sample)

    c.set_group(5, G::Music), c.set_group(6, G::SoundEffects), c.set_group(7, G::LowHealthBeep);
    c.set_gains({100, 50, 0, 20});
    c.tick(master, per_channel, channels);
    assert(per_channel && channels[5] < 65536u && channels[5] > 65000u);
    for (int i = 0; i < ntr::AudioGainRamp::kRampTicks; ++i) c.tick(master, per_channel, channels);
    assert(master == 65536u && channels[5] == 50u * 65536u / 100u && channels[6] == 0 && channels[7] == 20u * 65536u / 100u);
    assert(channels[0] == 65536u);
    c.set_gains({30, 100, 100, 100});
    for (int i = 0; i < ntr::AudioGainRamp::kRampTicks; ++i) c.tick(master, per_channel, channels);
    assert(master == 30u * 65536u / 100u && !per_channel);

    ntr::AudioGainController s;  // a start with the sliders down: down from the first sample
    s.set_group(1, G::Music);
    s.start({40, 0, 100, 100});
    s.tick(master, per_channel, channels);
    assert(master == 40u * 65536u / 100u && per_channel && channels[1] == 0);
}

void groups() {
    using G = ntr::SoundGroup;
    const Bytes a = song(0x60, 1), b = song(0x60, 2), c = song(0x70, 3), e = effects(), r = rom({a, b, c, e});
    ntr::SoundRules rules;
    rules.effect_players = 1u << 1, rules.music_songs = {2}, rules.beep_archive = 0, rules.beeps = {1};
    Console m;
    put(m.ram, 0x1000, a), put(m.ram, 0x2000, b), put(m.ram, 0x3000, c), put(m.ram, 0x4000, e);
    m.ram.resize(0x10000);
    const uint32_t main = 0x02000000;
    m.play(9, 0, 0, main + 0x101C, main + 0x1020);   // (the driver's player says nothing about the song's)
    m.play(1, 1, 1, main + 0x201C, main + 0x2020);
    m.play(2, 2, 2, main + 0x301C, main + 0x3020);
    m.play(3, 3, 3, main + 0x4044, main + 0x4048);   // the first effect
    m.play(4, 4, 4, main + 0x4044, main + 0x4056);   // the second: the beep
    m.play(5, 5, 5, main + 0x4044, main + 0x4066);   // the third
    const ntr::SoundGroups g(m.ram, m.wram.data(), uint32_t(m.wram.size()), r, rules);
    assert(g.of(0).group == G::Music && g.of(1).group == G::SoundEffects && g.of(2).group == G::Music);
    assert(g.of(3).group == G::SoundEffects && g.of(4).group == G::LowHealthBeep && g.of(5).group == G::SoundEffects);
    assert(g.of(6).group == G::Music && g.of(6).player == -1);  // a stream
    assert(g.names(0).number == 0 && g.names(2).number == 2 && g.names(5).number == 0 && g.names(5).entry == 2);

    // Without rules every song is music; without a sound driver nothing is known, and only the master counts.
    const ntr::SoundGroups plain(m.ram, m.wram.data(), uint32_t(m.wram.size()), r, {});
    assert(plain.of(1).group == G::Music && plain.of(4).group == G::SoundEffects);
    const Bytes empty(0x10000, 0);
    assert(ntr::SoundGroups(m.ram, empty.data(), uint32_t(empty.size()), r, rules).of(0).group == G::Unknown);
    // No sound archive in the ROM: the kind of file still tells.
    const ntr::SoundGroups bare(m.ram, m.wram.data(), uint32_t(m.wram.size()), Bytes(0x1000, 0), rules);
    assert(bare.of(1).group == G::Music && bare.of(4).group == G::SoundEffects);
}

}  // namespace

// A console that records its mix, reworks it a chunk at a time, and plays that a buffer later (three samples behind).
void recorded(ntr::RecordedMix::Rework how) {
    using ntr::RecordedMix;
    static RecordedMix mix;
    mix = {};
    constexpr uint32_t kLen = 1024, kBase = 0x02380000;
    std::vector<int32_t> made[2];  // (what each side's buffer held, by the time it was recorded)
    const auto music = [](int side, uint32_t t) { return int32_t((t * (side ? 37 : 91)) % 4001) - 2000; };
    const auto effect = [](int side, uint32_t t) { return int32_t((t * (side ? 53 : 17)) % 3001) - 1500; };
    static int16_t raw[2][RecordedMix::kRing], wanted[2][RecordedMix::kRing];
    uint32_t wrong = 0;
    for (uint32_t t = 0; t < 40000; t++) {
        // (the right side is first recorded a sample later, as the left one begins the buffer again)
        const bool late = t == 5120;
        const bool low = t >= 5120 && t < 30000;  // (music at 0, then back at 100 %)
        const bool on = mix.wanted(low);
        assert(on || t < 5120 || t > 30000);
        for (int side = 0; side < 2 && t >= 3; side++) {
            const uint32_t p = (t - 3) % kLen, from = t - 3 - kLen;
            const int32_t played = t >= 3 + kLen ? made[side][from] : 0;  // (read ahead, before it is recorded over)
            const int32_t heard = on ? played + mix.correction(side, kBase + uint32_t(side) * 0x1000, p, played, true) : played;
            if (t < 5 + kLen || (how != RecordedMix::Rework::Plain && t >= 5000 && t < 9000)) continue;  // (still finding out how)
            wrong += heard != RecordedMix::rework(how, wanted[side], wanted[side ^ 1], from);
        }
        for (int side = 0; side < 2; side++) {
            raw[side][t % RecordedMix::kRing] = int16_t(music(side, t) + effect(side, t));
            wanted[side][t % RecordedMix::kRing] = int16_t(low && t >= 5124 ? effect(side, t) : music(side, t) + effect(side, t));  // (the ramp's start is still at 100 %)
            if (on && !(late && side == 1)) mix.record(side, kBase + uint32_t(side) * 0x1000, kLen, t % kLen,
                               raw[side][t % RecordedMix::kRing], wanted[side][t % RecordedMix::kRing]);
        }
        for (int side = 0; side < 2; side++) made[side].push_back(t < 2 ? 0 : RecordedMix::rework(how, raw[side], raw[side ^ 1], t));
    }
    assert(wrong == 0);
    assert(mix.mode() == how);
    mix.wanted(true), mix.forget();
    assert(mix.correction(0, kBase, 5, 1234, false) == -1234);  // another moment of the game: no echo until it is known
}

// The dungeons' echo: found without being told how old and how loud it is.
void echo() {
    static ntr::RecordedMix mix;
    static int16_t raw[2][60000], heard[2][60000];
    constexpr uint32_t kLen = 512, kAge = 3660;
    uint32_t noise = 1;
    float worst = 0;
    for (uint32_t t = 0; t < 60000; t++) {
        const bool low = t >= 1000;  // (music at 0)
        const bool on = mix.wanted(low);
        int32_t played[2] = {}, now[2] = {};
        for (int side = 0; side < 2 && t >= kAge + 3; side++) {
            const auto four = [&](const int16_t* x) { return x[t - kAge] + x[t - kAge - 1] + x[t - kAge - 2] + x[t - kAge - 3]; };
            played[side] = four(raw[side]) * 56 >> 9;
            now[side] = played[side] + (on ? mix.correction(side, 0x02380000 + uint32_t(side) * 0x1000, (t - 3) % kLen, played[side], false) : 0);
            if (t > 30000) worst = std::max(worst, std::fabs(float(now[side]) - float(four(heard[side])) * 56 / 512));
        }
        for (int side = 0; side < 2; side++) {
            noise = noise * 1103515245 + 12345;
            const int32_t music = int32_t(noise >> 16) % 6000 - 3000, effect = int32_t(t * (side ? 53 : 17) % 3001) - 1500;
            raw[side][t] = int16_t(music + effect + played[side]);
            heard[side][t] = int16_t((low ? 0 : music) + effect + now[side]);
            if (on) mix.record(side, 0x02380000 + uint32_t(side) * 0x1000, kLen, t % kLen, raw[side][t], heard[side][t]);
        }
    }
    assert(mix.mode() == ntr::RecordedMix::Rework::Echo);
    assert(mix.echo_gain() == 56.0f / 512);
    assert(worst <= 2);
}

int main() {
    echo();
    for (int how = 0; how < 3; how++) recorded(ntr::RecordedMix::Rework(how));
    ramps();
    gains();
    groups();
    return 0;
}
