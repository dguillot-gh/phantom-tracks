// Enhanced audio (engine/remaster/audio) without a game or melonDS: settings, sample decoding, levels, resampling,
// speaker layouts, and the sound registers as a driver sees them.
#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "adapters/native_arm7_spu_adapter.h"
#include "remaster_audio_engine.h"

using namespace pt::remaster::audio;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t kRam = 0x02000000;

struct Machine {
    std::vector<uint8_t> ram = std::vector<uint8_t>(1 << 20);
    NativeArm7SpuAdapter spu{[this](uint32_t a, void* d, size_t n) {
        Arm7Memory m;
        m.main = ram.data(), m.mainMask = uint32_t(ram.size() - 1);
        return readArm7Memory(m, a, d, n);
    }};
    RemasterAudioEngine engine;

    Machine() : Machine(on(ChannelLayout::Stereo)) {}
    explicit Machine(AudioRemasterConfig c) {
        engine.setSource(&spu);
        engine.configure(c);
        write(0x04000500, 0x807F);
    }
    static AudioRemasterConfig on(ChannelLayout layout, InterpolationMode mode = InterpolationMode::CubicHermite,
                                  uint32_t rate = 48000) {
        AudioRemasterConfig c;
        c.enhanced = true, c.layout = layout, c.interpolation = mode, c.outputSampleRate = rate;
        return c;
    }
    void write(uint32_t a, uint32_t v) { engine.beforeWrite(), spu.writeMmio32(a, v); }
    void note(uint32_t ch, uint32_t format, uint32_t repeat, uint32_t timer, uint32_t loop, uint32_t length,
              uint32_t pan = 64, uint32_t volume = 127, uint32_t duty = 0) {
        const uint32_t r = 0x04000400 + ch * 16;
        write(r, 0);
        write(r + 4, kRam);
        write(r + 8, timer | (loop << 16));
        write(r + 12, length);
        write(r, cnt(format, repeat, pan, volume, duty));
    }
    static uint32_t cnt(uint32_t format, uint32_t repeat, uint32_t pan, uint32_t volume, uint32_t duty = 0) {
        return 0x80000000u | format << 29 | repeat << 27 | duty << 24 | pan << 16 | volume;
    }
    std::vector<float> run(int ticks) {
        for (int i = 0; i < ticks; i++) spu.tick(), engine.tick();
        return engine.take();
    }
    void pcm16(const std::vector<int16_t>& s) { std::memcpy(ram.data(), s.data(), s.size() * 2); }
};

bool near(double a, double b, double by) { return std::fabs(a - b) <= by; }

double rms(const std::vector<float>& v, uint32_t channels, uint32_t c, size_t from = 0) {
    double sum = 0;
    size_t n = 0;
    for (size_t f = from; f * channels < v.size(); f++, n++) sum += double(v[f * channels + c]) * v[f * channels + c];
    return std::sqrt(sum / double(n));
}

std::vector<int16_t> sine(int length, int cycles, double level) {
    std::vector<int16_t> s(size_t(length), 0);
    for (int i = 0; i < length; i++) s[size_t(i)] = int16_t(std::lround(std::sin(2 * kPi * cycles * i / length) * level));
    return s;
}

void settings() {
    AudioRemasterConfig c;
    assert(!c.active());
    assert(readAudioSetting(c, "audio_enhanced", " 1\r") && c.enhanced && c.active());
    assert(readAudioSetting(c, "audio_sample_rate", "96000\r") && c.outputSampleRate == 96000);
    assert(readAudioSetting(c, "audio_layout", "5.1\r") && c.layout == ChannelLayout::Surround51);
    assert(readAudioSetting(c, "audio_interp", "sinc\r") && c.interpolation == InterpolationMode::WindowedSinc);
    assert(readAudioSetting(c, "audio_surround_reverb", "7") && c.surroundReverbMix == 1.0f);
    assert(readAudioSetting(c, "audio_layout", "nonsense") && c.layout == ChannelLayout::Surround51);
    assert(!readAudioSetting(c, "master_volume", "50"));

    AudioRemasterConfig back;
    const std::string text = writeAudioSettings(c);
    for (size_t at = 0; at < text.size();) {
        const size_t end = text.find('\n', at), eq = text.find('=', at);
        assert(readAudioSetting(back, text.substr(at, eq - at), text.substr(eq + 1, end - eq - 1)));
        at = end + 1;
    }
    assert(back == c);
    c.layout = ChannelLayout::Classic32k;
    assert(!c.active());
    assert(layoutForDevice(ChannelLayout::Surround71, 6) == ChannelLayout::Surround51);
    assert(layoutForDevice(ChannelLayout::Surround71, 2) == ChannelLayout::Stereo);
    assert(layoutForDevice(ChannelLayout::HrtfBinaural, 2) == ChannelLayout::HrtfBinaural);
}

void off_does_nothing() {
    Machine m{AudioRemasterConfig{}};
    m.note(8, 3, 1, 0x10000 - 512, 0, 0);
    assert(m.run(1000).empty());
    std::vector<float> out(64, 0.37f);
    assert(!m.engine.mixer().renderFrames(out.data(), 32));
    for (float f : out) assert(f == 0.37f);
}

std::vector<int32_t> decoded(Machine& m, uint32_t ch, int count) {
    ChannelDecoder d;
    std::vector<int32_t> out;
    d.start(m.spu, ch, m.spu.spuState().channels[ch].startPosition);
    for (int i = 0; i < count && !d.ended(); i++) out.push_back(d.next(m.spu, ch));
    return out;
}

void decoding() {
    using V = std::vector<int32_t>;
    Machine m;
    for (int i = 0; i < 64; i++) m.ram[size_t(i)] = uint8_t(i * 3 - 20);
    const auto b = [&](int i) { return int32_t(int8_t(m.ram[size_t(i)])) * 256; };
    // PCM8: two samples of delay, then the loop from word 1 to word 4
    m.note(0, 0, 1, 0xFE00, 1, 3);
    V v = decoded(m, 0, 2 + 16 + 12 + 1);
    assert(v[0] == 0 && v[1] == 0 && v[2] == b(0) && v[17] == b(15) && v[18] == b(4) && v[30] == b(4));
    // one-shot: one 0 at the end, then nothing
    m.note(0, 0, 2, 0xFE00, 0, 4);
    v = decoded(m, 0, 1000);
    assert(v.size() == 2 + 16 + 1 && v[17] == b(15) && v[18] == 0);
    // PCM16
    m.pcm16({1, -2, 3, -4, 5, -6, 7, -32768});
    m.note(0, 1, 2, 0xFE00, 0, 4);
    v = decoded(m, 0, 1000);
    assert((V(v.begin() + 2, v.end()) == V{1, -2, 3, -4, 5, -6, 7, -32768, 0}));
    // ADPCM: header (value 0, index 0), the low nibble first; the loop starts again from the value it had there. The
    // header counts in the lengths: 5 words are 32 samples, looping from sample 8.
    std::memset(m.ram.data(), 0, 64);
    m.ram[4] = 0xF7, m.ram[8] = 0x07;
    m.note(0, 2, 1, 0xFE00, 2, 3);
    v = decoded(m, 0, 2 + 8 + 32 + 2);
    assert(v[2] == 0 && v[10] == 11 && v[11] == -19);
    assert(v[10 + 32] == v[10 + 8] && v[10 + 33] == v[10 + 9]);
    // pulses: how much of the time each duty is high
    const int high[8] = {1, 2, 3, 4, 5, 6, 7, 0};
    for (uint32_t duty = 0; duty < 8; duty++) {
        m.note(8, 3, 1, 0xFE00, 0, 0, 64, 127, duty);
        int n = 0;
        for (int32_t s : decoded(m, 8, 80)) n += s > 0;
        assert(n == high[duty] * 10);
    }
    // noise: 32767 steps until it repeats
    m.note(14, 3, 1, 0xFE00, 0, 0);
    v = decoded(m, 14, 32767 + 100);
    for (int i = 0; i < 100; i++) assert(v[size_t(i)] == v[size_t(i + 32767)]);
    // going on in the middle gives the samples a run from the start has there
    for (int i = 0; i < 256; i++) m.ram[size_t(i)] = uint8_t(i * 73 + 5);
    m.ram[2] = 30;
    for (uint32_t format : {0u, 1u, 2u}) {
        m.note(0, format, 1, 0xFE00, 3, 20);
        v = decoded(m, 0, 400);
        const int32_t at = 40;
        ChannelDecoder d;
        assert(d.start(m.spu, 0, at) == v[size_t(at + 2)]);
        for (int i = 1; i < 300; i++) assert(d.next(m.spu, 0) == v[size_t(at + 2 + i)]);
    }
}

void levels() {
    // A constant sample: volume, divider, master volume and pan as on the console.
    const std::vector<int16_t> flat(512, 16384);
    const auto level = [&](uint32_t cntLow, uint32_t pan, uint32_t master) {
        Machine m;
        m.pcm16(flat);
        m.write(0x04000500, 0x8000 | master);
        m.note(0, 1, 1, 0xFE00, 0, 256, pan, cntLow);
        const auto v = m.run(2000);
        return std::pair<double, double>(v[v.size() - 2], v[v.size() - 1]);
    };
    auto [l, r] = level(127, 64, 127);
    assert(near(l, 0.25, 1e-4) && near(r, 0.25, 1e-4));
    std::tie(l, r) = level(127, 0, 127);
    assert(near(l, 0.5, 1e-4) && near(r, 0, 1e-6));
    std::tie(l, r) = level(64 | (3 << 8), 127, 64);
    assert(near(l, 0, 1e-6) && near(r, 0.5 / 2 / 16 / 2, 1e-5));

    // Channels 1 and 3: taken out of the mixer, or put straight to a side.
    Machine m;
    m.pcm16(flat);
    m.note(1, 1, 1, 0xFE00, 0, 256, 64);
    m.write(0x04000500, 0x907F);
    m.run(500);
    auto v = m.run(100);
    assert(near(rms(v, 2, 0), 0, 1e-4) && near(rms(v, 2, 1), 0, 1e-4));
    m.write(0x04000500, 0x917F);  // left: channel 1
    m.run(500);
    v = m.run(100);
    assert(near(rms(v, 2, 0), 0.25, 1e-3) && near(rms(v, 2, 1), 0, 1e-4));

    // The player's volume; the mute bit of POWCNT2.
    std::array<float, 16> all;
    all.fill(1.0f);
    m.spu.setHostGains(0.5f, all);
    m.run(500);
    assert(near(rms(m.run(100), 2, 0), 0.125, 1e-3));
    m.spu.setMuted(true);
    m.run(500);
    assert(near(rms(m.run(100), 2, 0), 0, 1e-4));

    assert(RemasterAudioMixer::softLimit(0.9f) == 0.9f && RemasterAudioMixer::softLimit(-0.5f) == -0.5f);
    assert(RemasterAudioMixer::softLimit(3.0f) <= 1.0f && RemasterAudioMixer::softLimit(-3.0f) >= -1.0f);
}

void silence_keeps_time() {
    std::vector<int16_t> ramp(8000);
    for (size_t i = 0; i < ramp.size(); i++) ramp[i] = int16_t(i);
    Machine m{Machine::on(ChannelLayout::Stereo, InterpolationMode::Linear)};
    m.pcm16(ramp);
    m.note(0, 1, 2, 0xFE00, 0, 4000, 0);
    m.run(1000);
    m.write(0x04000400, Machine::cnt(1, 2, 0, 0));
    m.run(1000);
    m.write(0x04000400, Machine::cnt(1, 2, 0, 127));
    const auto v = m.run(1000);
    assert(near(v[v.size() - 2] * 32768, 2997, 4));  // (3000 samples, less the start delay)
}

void one_shot_ends() {
    Machine m;
    m.pcm16(std::vector<int16_t>(64, 8000));
    m.note(0, 1, 2, 0xFE00, 0, 32);
    m.run(60);
    assert(m.spu.readMmio32(0x04000400) >> 31 == 1);
    m.run(10);
    assert(m.spu.readMmio32(0x04000400) >> 31 == 0);  // drivers wait for this
    m.run(200);
    assert(rms(m.run(100), 2, 0) < 1e-5);
    // started again within one sample of the console: a new note, though it plays the same data
    const uint64_t before = m.spu.channelKeyOnGeneration(0);
    m.note(0, 1, 2, 0xFE00, 0, 32);
    m.note(0, 1, 2, 0xFE00, 0, 32);
    assert(m.spu.channelKeyOnGeneration(0) == before + 2);
    assert(rms(m.run(50), 2, 0) > 0.05);
    // stopped by the driver: gone in a few milliseconds, without a jump
    m.pcm16(std::vector<int16_t>(512, 16384));
    m.note(0, 1, 1, 0xFE00, 0, 256, 0);
    m.run(500);
    m.write(0x04000400, 0);
    const auto v = m.run(500);
    assert(v[0] > 0.4f && std::fabs(v[v.size() - 2]) < 1e-4f);
    for (size_t i = 2; i < v.size(); i += 2) assert(std::fabs(v[i] - v[i - 2]) < 0.05f);
}

// What of the output is not the sine it should be, against the sine (fitted by least squares).
double impurity(const std::vector<float>& v, double hz, uint32_t rate) {
    const size_t from = 2000, n = v.size() / 2 - from;
    const double w = 2 * kPi * hz / rate;
    double ss = 0, cc = 0, sc = 0, xs = 0, xc = 0;
    for (size_t i = 0; i < n; i++) {
        const double x = v[(from + i) * 2], s = std::sin(w * double(i)), c = std::cos(w * double(i));
        ss += s * s, cc += c * c, sc += s * c, xs += x * s, xc += x * c;
    }
    const double det = ss * cc - sc * sc, a = (xs * cc - xc * sc) / det, b = (xc * ss - xs * sc) / det;
    double rest = 0;
    for (size_t i = 0; i < n; i++) {
        const double d = v[(from + i) * 2] - a * std::sin(w * double(i)) - b * std::cos(w * double(i));
        rest += d * d;
    }
    return std::sqrt(rest / double(n)) / std::sqrt((a * a + b * b) / 2);
}

void resampling() {
    for (uint32_t rate : {48000u, 96000u}) {
        double left[4];
        for (int mode = 0; mode < 4; mode++) {
            Machine m{Machine::on(ChannelLayout::Stereo, InterpolationMode(mode), rate)};
            m.pcm16(sine(1024, 100, 16000));
            m.note(0, 1, 1, 0x10000 - 1024, 0, 512, 0);  // 16364 Hz data, 1598 Hz tone
            const auto v = m.run(33000);
            assert(near(double(v.size()) / 2, 33000.0 * rate / 32728.498, 2));
            left[mode] = impurity(v, 33513982.0 / 2 / 1024 * 100 / 1024, rate);
            assert(near(rms(v, 2, 0, 2000), 16000 / 32768.0 / std::sqrt(2.0), 0.02));
        }
        std::printf("resampling to %u Hz, unwanted sound: nearest %.4f linear %.4f hermite %.4f sinc %.5f\n", rate, left[0],
                    left[1], left[2], left[3]);
        assert(left[1] < left[0] / 3 && left[2] < left[1] / 2 && left[3] < left[2] / 2);
    }
    // Data far faster than the output does not fold into a loud tone.
    Machine m;
    m.pcm16(sine(1024, 400, 16000));
    m.note(0, 1, 1, 0x10000 - 64, 0, 512, 0);  // 262 kHz data, 102 kHz tone
    assert(rms(m.run(8000), 2, 0, 500) < 0.05);
}

void layouts() {
    AudioRemasterConfig c = Machine::on(ChannelLayout::Surround51);
    c.enableSpatial3dSfx = true;
    SpatialListener3D ear;
    SpuChannelState hw;
    hw.cnt = Machine::cnt(1, 1, 64, 127);
    SpatialEmitter3D e;
    const auto at = [&](double degrees, ChannelLayout layout) {  // 0 ahead, 90 to the right
        c.layout = layout;
        e.active = true, e.rolloff = 0;
        e.position = {float(5 * std::sin(degrees * kPi / 180)), 0, float(-5 * std::cos(degrees * kPi / 180))};
        return RemasterAudioMixer::speakerGains(RemasterAudioMixer::place(hw, c, ear, e), c, false);
    };
    for (int d = 0; d < 360; d += 15)
        for (ChannelLayout layout : {ChannelLayout::Stereo, ChannelLayout::Surround51, ChannelLayout::Surround71}) {
            const auto g = at(d, layout);
            const auto p = RemasterAudioMixer::place(hw, c, ear, e);
            double power = 0;
            for (float x : g) power += double(x) * x;
            assert(near(power, double(p.left) * p.left + double(p.right) * p.right, 1e-5));
            assert(g[3] == 0);
        }
    auto g = at(0, ChannelLayout::Surround51);
    assert(near(g[0], g[1], 1e-5) && g[0] > 2 * g[4]);
    g = at(180, ChannelLayout::Surround51);
    assert(g[0] < 1e-3 && g[4] > 0.4f && near(g[4], g[5], 1e-5));
    g = at(90, ChannelLayout::Surround71);
    assert(g[1] > 0.3f && g[5] > 0.3f && g[7] > 0.3f && g[0] < 1e-3 && g[6] < 1e-3);
    e.rolloff = 1, e.position = {0, 0, -20};
    const float far = RemasterAudioMixer::place(hw, c, ear, e).gain;
    e.position = {0, 0, -4};
    assert(far < RemasterAudioMixer::place(hw, c, ear, e).gain);

    // The subwoofer gets only the low part, and only of sounds marked for it.
    for (int cycles : {2, 64}) {  // 64 Hz and 2 kHz
        Machine m{c};
        c.layout = ChannelLayout::Surround51;
        m.engine.configure(c);
        m.pcm16(sine(1024, cycles, 16000));
        m.note(0, 1, 1, 0xFE00, 0, 512);
        m.run(8000);
        assert(rms(m.run(4000), 6, 3) == 0);
        e.isLfeHeavy = true;
        m.engine.mixer().setChannelEmitter(0, e);
        m.run(8000);
        const double low = rms(m.run(4000), 6, 3);
        assert(cycles == 2 ? low > 0.05 : low < 0.002);
        e.isLfeHeavy = false;
    }
    // Rear ambience can be switched off, and then the rear is only the width setting's share.
    double rear[2];
    for (int on = 0; on < 2; on++) {
        AudioRemasterConfig s = Machine::on(ChannelLayout::Surround51);
        s.surroundMusicWidth = 0, s.surroundReverbMix = on ? 0.25f : 0.0f;
        Machine m{s};
        m.pcm16(sine(1024, 16, 16000));
        m.note(0, 1, 1, 0xFE00, 0, 512);
        m.run(8000);
        rear[on] = rms(m.run(4000), 6, 4);
    }
    assert(rear[0] == 0 && rear[1] > 0.005 && rear[1] < 0.2);
}

void headphones() {
    // Centred sounds are as in stereo; a sound on the right reaches the left ear later and quieter.
    std::vector<float> v[2][2];
    for (int phones = 0; phones < 2; phones++)
        for (int side = 0; side < 2; side++) {
            Machine m{Machine::on(phones ? ChannelLayout::HrtfBinaural : ChannelLayout::Stereo)};
            m.pcm16(sine(1024, 16, 16000));
            m.note(0, 1, 1, 0xFE00, 0, 512, side ? 127 : 64);
            v[phones][side] = m.run(4000);
        }
    for (size_t i = 0; i < v[0][0].size(); i++) assert(near(v[0][0][i], v[1][0][i], 1e-6));
    const double right = rms(v[1][1], 2, 1, 500), left = rms(v[1][1], 2, 0, 500);
    assert(near(right, rms(v[0][1], 2, 1, 500), 1e-3));
    assert(left > 0.2 * right && left < 0.6 * right);
    size_t first[2] = {};
    for (size_t ear = 0; ear < 2; ear++)
        while (std::fabs(v[1][1][first[ear] * 2 + ear]) < 1e-5) first[ear]++;
    assert(first[0] >= first[1] + 20 && first[0] <= first[1] + 32);  // (0.49 ms)
}

void registers() {
    Machine m;
    m.spu.writeMmio8(0x04000400, 0x55);
    m.spu.writeMmio8(0x04000402, 0x40);
    m.spu.writeMmio16(0x04000408, 0xFE00);
    m.spu.writeMmio16(0x0400040A, 0x0012);
    m.spu.writeMmio32(0x0400040C, 0xFFFFFFFF);
    assert(m.spu.readMmio32(0x04000400) == 0x00400055 && m.spu.readMmio8(0x04000402) == 0x40);
    assert(m.spu.readMmio32(0x04000408) == 0x0012FE00 && m.spu.readMmio16(0x0400040A) == 0x12);
    assert(m.spu.readMmio32(0x0400040C) == 0x1FFFFF);
    m.spu.writeMmio8(0x04000508, 0x80), m.spu.writeMmio8(0x04000509, 0x81);
    m.spu.writeMmio32(0x04000510, 0x02345678), m.spu.writeMmio16(0x0400051C, 0x99);
    assert(m.spu.readMmio16(0x04000508) == 0x8180);
    assert(m.spu.readMmio32(0x04000510) == 0x02345678 && m.spu.readMmio32(0x0400051C) == 0x99);
    m.spu.writeMmio16(0x04000504, 0x200);
    assert(m.spu.readMmio32(0x04000504) == 0x200 && m.spu.readMmio32(0x04000600) == 0);

    std::vector<uint8_t> main(4096, 1), shared(4096, 2), own(4096, 3);
    Arm7Memory map{main.data(), 4095, shared.data(), 4095, own.data(), 4095};
    uint8_t b[4];
    assert(readArm7Memory(map, 0x02FFF000, b, 1) == 1 && b[0] == 1);
    assert(readArm7Memory(map, 0x03000010, b, 1) == 1 && b[0] == 2);
    assert(readArm7Memory(map, 0x03800010, b, 1) == 1 && b[0] == 3);
    map.sharedWram = nullptr;
    assert(readArm7Memory(map, 0x03000010, b, 1) == 1 && b[0] == 3);
    assert(readArm7Memory(map, 0x02FFFFFE, b, 4) == 4 && b[3] == 3 && readArm7Memory(map, 0x04000000, b, 4) == 0);
}

// The other ARM7 (or a loaded state) takes over in the middle of a note: the sound goes on where it was.
void hand_over() {
    Machine a, b;
    for (Machine* m : {&a, &b}) {
        m->pcm16(sine(1024, 16, 16000));
        m->note(0, 1, 1, 0xFE33, 0, 512);
        m->run(5000);
    }
    NativeArm7SpuAdapter other{[&](uint32_t at, void* d, size_t n) { return b.spu.readGuestRam(at, d, n); }};
    b.engine.setSource(&other);
    other.adopt(b.spu.spuState());
    const auto whole = a.run(3000);
    std::vector<float> after;
    for (int i = 0; i < 3000; i++) other.tick(), b.engine.tick();
    after = b.engine.take();
    assert(after.size() == whole.size());
    for (size_t i = 400; i < whole.size(); i++) assert(near(whole[i], after[i], 0.01));
}

}  // namespace

int main() {
    settings();
    off_does_nothing();
    decoding();
    levels();
    silence_keeps_time();
    one_shot_ends();
    resampling();
    layouts();
    headphones();
    registers();
    hand_over();
    std::puts("audio_remaster: ok");
}
