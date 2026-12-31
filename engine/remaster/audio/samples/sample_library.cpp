// SPDX-License-Identifier: GPL-3.0-or-later
#include "sample_library.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>

#include "../remaster_audio_mixer.h"

namespace pt::remaster::audio {
namespace {

constexpr double kPi = 3.14159265358979323846;
using Bytes = std::span<const uint8_t>;

uint32_t get(Bytes b, size_t at, uint32_t bytes) {
    if (at > b.size() || b.size() - at < bytes) return 0;
    uint32_t v = 0;
    for (uint32_t i = 0; i < bytes; i++) v |= uint32_t(b[at + i]) << (8 * i);
    return v;
}
Bytes part(Bytes b, size_t at, size_t size) {
    return at > b.size() || size > b.size() - at ? Bytes{} : b.subspan(at, size);
}

// What tells one sample from another: its registers, and its first and last bytes.
constexpr uint32_t kHead = 64, kTail = 16;
uint64_t keyOf(uint32_t format, uint32_t loopStart, uint32_t length, const uint8_t* head, uint32_t headSize,
               const uint8_t* tail) {
    uint64_t h = 1469598103934665603ull;
    const auto add = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    add(format), add(loopStart), add(length);
    for (uint32_t i = 0; i < headSize; i++) add(head[i]);
    for (uint32_t i = 0; i < kTail; i++) add(tail[i]);
    return h;
}

// Linear-phase low pass (Blackman), 2 * half + 1 taps; `cutoff` in cycles per sample.
std::vector<float> lowPass(double cutoff, int half) {
    std::vector<float> h(size_t(half) * 2 + 1);
    double sum = 0;
    for (int i = -half; i <= half; i++) {
        const double x = 2 * cutoff * i, w = double(i) / (half + 1);
        const double v = (i ? std::sin(kPi * x) / (kPi * x) : 1.0) * (0.42 + 0.5 * std::cos(kPi * w) + 0.08 * std::cos(2 * kPi * w));
        h[size_t(i + half)] = float(v), sum += v;
    }
    for (float& v : h) v = float(v / sum);
    return h;
}
std::vector<float> filter(const std::vector<float>& x, const std::vector<float>& h) {
    // (in blocks, one tap at a time over each: compilers turn that into vector code)
    const size_t half = h.size() / 2, n = x.size();
    std::vector<float> y(n), wide(n + 2 * half);
    std::copy(x.begin(), x.end(), wide.begin() + std::ptrdiff_t(half));
    for (size_t at = 0; at < n; at += 2048) {
        const size_t count = std::min<size_t>(2048, n - at);
        float* to = y.data() + at;
        for (size_t k = 0; k < h.size(); k++) {
            const float t = h[k];
            const float* from = wide.data() + at + k;  // (h is symmetric)
            for (size_t i = 0; i < count; i++) to[i] += t * from[i];
        }
    }
    return y;
}
std::vector<float> minus(std::vector<float> a, const std::vector<float>& b) {
    for (size_t i = 0; i < a.size(); i++) a[i] -= b[i];
    return a;
}
double power(const std::vector<float>& x) {
    double s = 0;
    for (float v : x) s += double(v) * v;
    return x.empty() ? 0 : s / double(x.size());
}

// Twice the rate, and an octave more: the top octave of what is there, squared, holds the sums of its overtones, which
// are overtones of the same note one octave up. Its level goes on falling the way the octaves below it do.
std::vector<float> octaveUp(const std::vector<float>& x) {
    std::vector<float> up(x.size() * 2);
    for (size_t i = 0; i < x.size(); i++) up[i * 2] = 2 * x[i];
    static const std::vector<float> half = lowPass(0.235, 48), top = lowPass(0.22, 48), middle = lowPass(0.11, 48),
                                    low = lowPass(0.055, 96);
    up = filter(up, half);
    const std::vector<float> belowTop = filter(up, middle);
    const std::vector<float> octave = minus(filter(up, top), belowTop), before = minus(belowTop, filter(up, low));
    const double here = power(octave), under = power(before);
    if (here < 1e-10) return up;

    float level = float(here);
    std::vector<float> sums(octave.size());
    // (the level follows over about 3 ms, forwards and back, so that an attack is not heard before it comes)
    std::vector<float> env(octave.size());
    for (size_t i = 0; i < octave.size(); i++) env[i] = level += 0.02f * (octave[i] * octave[i] - level);
    for (size_t i = octave.size(); i-- > 0;) env[i] = level += 0.02f * (env[i] - level);
    for (size_t i = 0; i < octave.size(); i++) sums[i] = octave[i] * octave[i] / std::sqrt(env[i] + 1e-9f);
    sums = minus(sums, filter(sums, top));
    const double made = power(sums);
    if (made < 1e-14) return up;
    const double fall = std::clamp(10 * std::log10(here / std::max(under, 1e-12)), -15.0, -5.0);
    const float gain = float(std::sqrt(here * std::pow(10.0, fall / 10) / made));
    for (size_t i = 0; i < up.size(); i++) up[i] += gain * sums[i];
    return up;
}

void setPcm(BetterSample& b, const std::vector<float>& x) {
    float peak = 0;
    for (float v : x) peak = std::max(peak, std::fabs(v));
    b.level = std::max(1.0f, peak);
    b.pcm.resize(x.size());
    for (size_t i = 0; i < x.size(); i++) b.pcm[i] = int16_t(std::lround(x[i] / b.level * 32767.0f));
}

}  // namespace

std::vector<float> RomSample::decode() const {
    // (the mixer's own decoder, on the sample instead of the console's memory)
    struct One final : IAudioSource {
        SpuMasterState state;
        Bytes data;
        const SpuMasterState& spuState() const override { return state; }
        size_t readGuestRam(uint32_t at, void* to, size_t size) const override {
            if (at >= data.size()) return 0;
            size = std::min(size, data.size() - at);
            std::memcpy(to, data.data() + at, size);
            return size;
        }
        uint64_t channelKeyOnGeneration(uint32_t) const override { return 1; }
    } one;
    one.data = data;
    SpuChannelState& hw = one.state.channels[0];
    hw.cnt = uint32_t(format) << 29 | 2u << 27;
    hw.loopStart = uint16_t(loopStart), hw.length = length;
    const uint32_t skip = format == 2 ? 8 : 0, perWord = format == 0 ? 4 : format == 1 ? 2 : 8;
    std::vector<float> out;
    const uint32_t total = (loopStart + length) * perWord;
    if (total <= skip) return out;
    out.reserve(total - skip);
    ChannelDecoder d;
    int32_t v = d.start(one, 0, 0);
    for (uint32_t i = 0; i < total; i++) {
        if (i >= skip) out.push_back(float(v) / 32768.0f);
        v = d.next(one, 0);
    }
    return out;
}

uint32_t RomSample::loopSample() const {
    const uint32_t at = loopStart * (format == 0 ? 4 : format == 1 ? 2 : 8);
    return format == 2 ? (at > 8 ? at - 8 : 0) : at;
}

std::vector<RomSample> romSamples(Bytes rom) {
    std::vector<RomSample> out;
    const Bytes table = part(rom, get(rom, 0x48, 4), get(rom, 0x4C, 4));
    Bytes sdat;
    for (size_t i = 0; i + 8 <= table.size() && sdat.empty(); i += 8) {
        const uint32_t a = get(table, i, 4), b = get(table, i + 4, 4);
        if (b > a && b - a >= 0x40 && get(rom, a, 4) == 0x54414453) sdat = part(rom, a, b - a);  // "SDAT"
    }
    const Bytes info = part(sdat, get(sdat, 0x18, 4), get(sdat, 0x1C, 4));
    const Bytes files = part(sdat, get(sdat, 0x20, 4), get(sdat, 0x24, 4));
    const size_t list = get(info, 8 + 3 * 4, 4);
    if (!list) return out;
    const uint32_t archives = std::min(get(info, list, 4), 0x10000u);
    for (uint32_t a = 0; a < archives; a++) {
        const uint32_t record = get(info, list + 4 + size_t(a) * 4, 4);
        if (!record) continue;
        const size_t entry = 12 + size_t(get(info, record, 2)) * 16;
        const Bytes swar = part(sdat, get(files, entry, 4), get(files, entry + 4, 4));
        const uint32_t count = std::min(get(swar, 0x38, 4), 0x10000u);
        for (uint32_t n = 0; n < count; n++) {
            const size_t at = get(swar, 0x3C + size_t(n) * 4, 4);
            RomSample s;
            s.archive = a, s.number = n;
            s.format = uint8_t(get(swar, at, 1)), s.looped = get(swar, at + 1, 1) != 0;
            s.rate = get(swar, at + 2, 2), s.loopStart = get(swar, at + 6, 2), s.length = get(swar, at + 8, 4);
            if (s.format > 2 || !s.rate || s.length > 0x200000) continue;
            s.data = part(swar, at + 12, size_t(s.loopStart + s.length) * 4);
            if (s.data.size() >= kTail) out.push_back(s);
        }
    }
    return out;
}

BetterSample addOvertones(const RomSample& s) {
    BetterSample out;
    if (s.rate >= 30000) return out;
    const std::vector<float> pcm = s.decode();
    uint32_t start = s.loopSample();
    if (pcm.size() < 32 || start >= pcm.size()) return out;
    // A loop goes round once more first, so that what is added runs on smoothly from its end to its start.
    std::vector<float> x = pcm;
    size_t loop = 0;
    if (s.looped) {
        const size_t one = pcm.size() - start, times = (1024 + one - 1) / one;
        loop = one * times;
        x.resize(start + 2 * loop + 256);
        for (size_t i = pcm.size(); i < x.size(); i++) x[i] = x[i - one];
    }
    const int octaves = s.rate < 14000 ? 2 : 1;
    for (int i = 0; i < octaves; i++) x = octaveUp(x);
    const uint32_t ratio = 1u << octaves;
    out.ratio = ratio, out.looped = s.looped;
    if (s.looped) {
        out.loopStart = uint32_t(start + loop) * ratio, out.loopEnd = uint32_t(start + 2 * loop) * ratio;
        x.resize(out.loopEnd);
    }
    setPcm(out, x);
    return out;
}

bool readSampleWav(const std::filesystem::path& file, const RomSample& original, BetterSample& out, std::string& error) {
    std::ifstream f(file, std::ios::binary);
    std::vector<uint8_t> all{std::istreambuf_iterator<char>(f), {}};
    const Bytes b = all;
    const auto bad = [&](const char* why) { return error = why, false; };
    if (get(b, 0, 4) != 0x46464952 || get(b, 8, 4) != 0x45564157) return bad("not a WAV file");
    uint32_t tag = 0, channels = 0, rate = 0, bits = 0, from = 0, to = 0;
    Bytes data;
    bool loop = false;
    for (size_t at = 12; at + 8 <= b.size();) {
        const uint32_t id = get(b, at, 4), size = get(b, at + 4, 4);
        if (id == 0x20746D66) {
            tag = get(b, at + 8, 2), channels = get(b, at + 10, 2), rate = get(b, at + 12, 4), bits = get(b, at + 22, 2);
            if (tag == 0xFFFE) tag = get(b, at + 32, 2);
        } else if (id == 0x61746164) {
            data = part(b, at + 8, std::min<size_t>(size, b.size() - at - 8));
        } else if (id == 0x6C706D73 && size >= 60 && get(b, at + 8 + 28, 4)) {
            loop = true, from = get(b, at + 8 + 44, 4), to = get(b, at + 8 + 48, 4) + 1;
        }
        at += 8 + size_t(size) + (size & 1);
    }
    const bool real = tag == 3 && bits == 32, whole = tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    if ((!real && !whole) || !channels || channels > 8 || rate < 1000 || rate > 384000) return bad("a kind of WAV not read here");
    const uint32_t step = bits / 8, frame = step * channels;
    const size_t frames = data.size() / frame;
    if (frames < 2) return bad("no sound in it");
    out = {};
    out.pcm.resize(frames);
    for (size_t i = 0; i < frames; i++) {
        double sum = 0;
        for (uint32_t c = 0; c < channels; c++) {
            const uint32_t v = get(data, i * frame + c * step, step);
            if (real) {
                float r;
                std::memcpy(&r, &v, 4);
                sum += std::isfinite(r) ? r : 0;
            } else {
                sum += bits == 8 ? (double(v) - 128) / 128 : double(int32_t(v << (32 - bits))) / 2147483648.0;
            }
        }
        out.pcm[i] = int16_t(std::lround(std::clamp(sum / channels, -1.0, 1.0) * 32767));
    }
    out.ratio = double(rate) / original.rate;
    out.looped = original.looped;
    if (out.looped) {
        const uint32_t perWord = original.format == 0 ? 4 : original.format == 1 ? 2 : 8;
        const double length = double(original.length) * perWord;
        out.loopStart = loop ? from : uint32_t(std::lround(original.loopSample() * out.ratio));
        out.loopEnd = loop ? to : uint32_t(std::lround((original.loopSample() + length) * out.ratio));
        out.loopEnd = std::min(out.loopEnd, uint32_t(frames));
        if (out.loopStart + 2 > out.loopEnd) return bad("its loop is not in it");
    }
    return true;
}

std::shared_ptr<const SampleLibrary> SampleLibrary::make(Bytes rom, const Options& options, const std::atomic<bool>& stop) {
    auto lib = std::make_shared<SampleLibrary>();
    std::set<uint64_t> done;
    if (std::error_code ec; !options.pack.empty() && !std::filesystem::is_directory(options.pack, ec))
        lib->problems.push_back("the folder is not there");
    for (const RomSample& s : romSamples(rom)) {
        if (stop) return nullptr;
        const uint32_t head = std::min<uint32_t>(kHead, uint32_t(s.data.size()));
        const uint64_t key = keyOf(s.format, s.loopStart, s.length, s.data.data(), head, s.data.data() + s.data.size() - kTail);
        BetterSample better;
        if (!options.pack.empty()) {
            char name[48];
            std::snprintf(name, sizeof name, "%u/%04u.wav", s.archive, s.number);
            const auto file = options.pack / name;
            std::error_code ec;
            if (std::filesystem::is_regular_file(file, ec)) {
                std::string error;
                if (readSampleWav(file, s, better, error)) lib->fromPack++;
                else better = {}, lib->problems.push_back(std::string(name) + ": " + error);
            }
        }
        const bool pack = !better.pcm.empty();
        if (!pack && (!options.overtones || done.count(key))) continue;  // (the same sample is in several archives)
        if (!pack) better = addOvertones(s);
        if (better.pcm.empty()) continue;
        if (!pack) lib->made++;
        done.insert(key);
        lib->samples_[key] = std::move(better);
    }
    for (const auto& [key, s] : lib->samples_) lib->bytes += s.pcm.size() * 2;
    return lib;
}

const BetterSample* SampleLibrary::find(const IAudioSource& source, const SpuChannelState& hw) const {
    const uint32_t size = (hw.loopStart + hw.length) * 4, head = std::min(kHead, size);
    if (size < kTail || hw.format() == SpuSampleFormat::PsgOrNoise) return nullptr;
    uint8_t first[kHead], last[kTail];
    if (source.readGuestRam(hw.sourceAddr, first, head) != head ||
        source.readGuestRam(hw.sourceAddr + size - kTail, last, kTail) != kTail)
        return nullptr;
    const auto it = samples_.find(keyOf(uint32_t(hw.format()), hw.loopStart, hw.length, first, head, last));
    return it == samples_.end() ? nullptr : &it->second;
}

}  // namespace pt::remaster::audio
