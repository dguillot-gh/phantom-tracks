// SPDX-License-Identifier: GPL-3.0-or-later
#include "song_maker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>

#include "rom_songs.h"
#include "song_notes.h"
#include "wav_adpcm.h"

namespace pt::remaster::audio {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kRate = 48000;
constexpr int kStep = 64;          // samples between two looks at a note's volume, pitch and place
constexpr double kDriver = 192;    // how often a second the console's driver moves a note's volume
constexpr double kRingOut = 2.5;   // seconds a released note may go on
constexpr double kHall = 2.4;      // seconds
constexpr double kSettle = 2 + kRingOut;  // seconds after which a note that is over is not heard any more

// ---- the game's instruments ---------------------------------------------------------------------------------------

struct Sample {
    std::vector<float> x;
    double rate = 0;
    int64_t loop = -1;  // -1: it ends
};
struct Region {
    uint8_t low = 0, high = 127;
    uint16_t kind = 0;  // 1: a sample, 2: a pulse wave, 3: noise
    uint16_t wave = 0, archive = 0;
    uint8_t base = 60, pan = 64;
    std::array<uint8_t, 4> envelope{};
};

Sample decodeWave(Bytes archive, uint32_t n) {
    Sample s;
    const uint32_t at = readLittle(archive, 0x3C + size_t(n) * 4, 4);
    if (!at) return s;
    const uint32_t kind = readLittle(archive, at, 1), loops = readLittle(archive, at + 1, 1);
    const uint32_t start = readLittle(archive, at + 6, 2), length = readLittle(archive, at + 8, 4);
    if (length > 1u << 22) return s;
    const Bytes d = partOf(archive, at + 12, size_t(start + length) * 4);
    s.rate = readLittle(archive, at + 2, 2);
    if (kind == 0) {
        for (const uint8_t v : d) s.x.push_back(float(int8_t(v)) / 128);
        s.loop = int64_t(start) * 4;
    } else if (kind == 1) {
        for (size_t i = 0; i + 1 < d.size(); i += 2) s.x.push_back(float(int16_t(readLittle(d, i, 2))) / 32768);
        s.loop = int64_t(start) * 2;
    } else if (d.size() > 4) {
        AdpcmState a{int16_t(readLittle(d, 0, 2)), std::min<int>(d[2] & 127, 88)};
        for (size_t i = 8; i < d.size() * 2; i++) s.x.push_back(float(a.step(d[i / 2] >> (i & 1 ? 4 : 0) & 15, -32767)) / 32768);
        s.loop = std::max<int64_t>(int64_t(start) * 8 - 8, 0);
    }
    if (!loops || s.loop >= int64_t(s.x.size())) s.loop = -1;
    if (s.rate < 100) s.x.clear();
    return s;
}

class Instruments {
public:
    Instruments(const SoundArchive& a, uint32_t bank) {
        const Bytes record = a.record(SoundArchive::Bank, bank);
        file_ = a.file(SoundArchive::Bank, bank);
        for (uint32_t i = 0; i < 4; i++)
            if (const uint32_t n = readLittle(record, 4 + i * 2, 2); !record.empty() && n != 0xFFFF)
                waves_[i] = a.file(SoundArchive::WaveArchive, n);
    }
    const std::vector<Region>& program(uint32_t n) {
        const auto [it, fresh] = programs_.try_emplace(n);
        if (fresh && n < readLittle(file_, 0x38, 4)) {
            const uint32_t kind = readLittle(file_, 0x3C + size_t(n) * 4, 1), at = readLittle(file_, 0x3D + size_t(n) * 4, 3);
            if (kind >= 1 && kind <= 3) {
                it->second.push_back(region(at, uint16_t(kind), 0, 127));
            } else if (kind == 16) {
                const uint32_t low = readLittle(file_, at, 1), high = std::min(readLittle(file_, at + 1, 1), 127u);
                for (uint32_t k = low; k <= high; k++) {
                    const size_t r = at + 2 + size_t(k - low) * 12;
                    it->second.push_back(region(r + 2, uint16_t(readLittle(file_, r, 2)), k, k));
                }
            } else if (kind == 17) {
                uint32_t low = 0;
                for (uint32_t i = 0; i < 8; i++) {
                    const uint32_t high = readLittle(file_, at + i, 1);
                    if (!high) break;
                    const size_t r = at + 8 + size_t(i) * 12;
                    it->second.push_back(region(r + 2, uint16_t(readLittle(file_, r, 2)), low, high)), low = high + 1;
                }
            }
        }
        return it->second;
    }
    const Sample& sample(const Region& r) {
        const auto [it, fresh] = samples_.try_emplace(uint64_t(r.kind) << 32 | uint64_t(r.archive) << 16 | r.wave);
        Sample& s = it->second;
        if (!fresh) return s;
        if (r.kind == 1 && r.archive < 4) {
            s = decodeWave(waves_[r.archive], r.wave);
        } else if (r.kind == 2) {
            const int duty = r.wave & 7;
            for (int i = 0; i < 8; i++) s.x.push_back(duty != 7 && i >= 7 - duty ? 1.0f : -1.0f);
            s.rate = 8 * 440, s.loop = 0;
        } else if (r.kind == 3) {
            uint32_t bits = 0x7FFF;
            for (int i = 0; i < 32767; i++) {
                const bool low = bits & 1;
                bits = bits >> 1 ^ (low ? 0x6000 : 0), s.x.push_back(low ? -1.0f : 1.0f);
            }
            s.rate = 32768, s.loop = 0;
        }
        return s;
    }

private:
    Region region(size_t at, uint16_t kind, uint32_t low, uint32_t high) const {
        Region r;
        r.low = uint8_t(low), r.high = uint8_t(high), r.kind = kind;
        r.wave = uint16_t(readLittle(file_, at, 2)), r.archive = uint16_t(readLittle(file_, at + 2, 2));
        r.base = uint8_t(readLittle(file_, at + 4, 1)), r.pan = uint8_t(readLittle(file_, at + 9, 1));
        for (uint32_t i = 0; i < 4; i++) r.envelope[i] = uint8_t(readLittle(file_, at + 5 + i, 1));
        return r;
    }
    Bytes file_;
    std::array<Bytes, 4> waves_;
    std::unordered_map<uint32_t, std::vector<Region>> programs_;
    std::unordered_map<uint64_t, Sample> samples_;
};

// The driver's volumes, in tenths of a decibel.
constexpr float kSilent = -723;
float squareLevel(int v) { return v <= 0 ? kSilent : std::max(kSilent, float(400 * std::log10(std::min(v, 127) / 127.0))); }
float toGain(float tenths) { return tenths <= kSilent ? 0.0f : std::pow(10.0f, tenths / 200); }

// A note's own volume over time, one value for each move of the driver's.
std::vector<float> envelope(const std::array<int, 4>& adsr, double hold) {
    static constexpr uint8_t kAttack[19] = {0, 1, 5, 14, 26, 38, 51, 63, 73, 84, 92, 100, 109, 116, 123, 127, 132, 137, 143};
    const auto rate = [](int v) { return v >= 127 ? 0xFFFF : v == 126 ? 0x3C00 : v < 50 ? v * 2 + 1 : 0x1E00 / (126 - v); };
    const int attack = adsr[0] < 109 ? 255 - adsr[0] : kAttack[127 - std::min(adsr[0], 127)];
    const int decay = rate(adsr[1]), release = rate(adsr[3]), low = int(squareLevel(adsr[2]) * 128);
    const int held = std::max(1, int(std::lround(hold * kDriver)));
    std::vector<float> out;
    int level = -92544, stage = 0;
    for (int k = 0; k < int((hold + kRingOut) * kDriver); k++) {
        if (k == held) stage = 2;
        if (stage == 0) {
            level = -(-level * attack >> 8);
            if (level == 0) stage = 1;
        } else if (stage == 1) level = std::max(level - decay, low);
        else level -= release;
        out.push_back(float(level) / 128);
        if (stage == 2 && level <= -92544) break;
    }
    return out;
}

// ---- small tools ---------------------------------------------------------------------------------------------------

struct Dice {  // (the same note always gets the same players, so a loop comes round without a seam)
    uint64_t s;
    explicit Dice(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567) { next(), next(); }
    uint64_t next() { return s ^= s << 13, s ^= s >> 7, s ^= s << 17; }
    float even(float a, float b) { return a + (b - a) * float(next() >> 40) / float(1 << 24); }
    float bell(float width) {
        const double u = (double(next() >> 11) + 1) / 9007199254740993.0;
        return width * float(std::sqrt(-2 * std::log(u)) * std::cos(2 * kPi * double(next() >> 11) / 9007199254740992.0));
    }
};

using Complex = std::complex<float>;
class Fft {
public:
    explicit Fft(uint32_t bits) : n_(1u << bits), turn_(n_ / 2), order_(n_) {
        for (uint32_t i = 0; i < n_ / 2; i++) turn_[i] = Complex(std::polar(1.0, -2 * kPi * i / n_));
        for (uint32_t i = 0; i < n_; i++) order_[i] = order_[i / 2] / 2 | (i & 1 ? n_ / 2 : 0);
    }
    uint32_t size() const { return n_; }
    void run(std::vector<Complex>& x, bool back) const {
        for (uint32_t i = 0; i < n_; i++)
            if (i < order_[i]) std::swap(x[i], x[order_[i]]);
        for (uint32_t half = 1; half < n_; half *= 2) {
            const uint32_t skip = n_ / 2 / half;
            for (uint32_t at = 0; at < n_; at += half * 2)
                for (uint32_t i = 0; i < half; i++) {
                    const Complex w = turn_[i * skip], b = x[at + half + i], a = x[at + i];
                    const float im = back ? -w.imag() : w.imag();
                    const Complex t(b.real() * w.real() - b.imag() * im, b.real() * im + b.imag() * w.real());
                    x[at + i] = a + t, x[at + half + i] = a - t;
                }
        }
        if (back)
            for (Complex& v : x) v /= float(n_);
    }

private:
    uint32_t n_;
    std::vector<Complex> turn_;
    std::vector<uint32_t> order_;
};

double lowPass(double f, double at, int order) { return 1 / (1 + std::pow(f / at, 2 * order)); }
double highPass(double f, double at, int order) { return 1 - lowPass(f, at, order); }

using Stereo = std::array<std::vector<float>, 2>;

// Puts the hall around it and sets the colour of the whole, a piece at a time. Out: `dry`.
class Hall {
public:
    Hall() : fft_(18), pad_(8192) {
        const uint32_t n = fft_.size(), length = uint32_t(kHall * kRate);
        piece_ = n - length - 2 * pad_;
        Dice dice(7);
        const auto shape = [&](std::vector<Complex>& x, const auto& f) {
            fft_.run(x, false);
            for (uint32_t i = 0; i < n; i++) x[i] *= float(f(double(std::min(i, n - i)) * kRate / n));
            fft_.run(x, true);
        };
        for (uint32_t side = 0; side < 2; side++) {
            std::vector<Complex> bright(n), dark(n);
            for (uint32_t i = 0; i < length; i++) {
                const double t = double(i) / kRate;
                bright[i] = dark[i] = t > 0.018 ? float(dice.bell(1) * std::pow(10, -3 * t / 1.0)) : 0.0f;
            }
            shape(bright, [](double f) { return lowPass(f, 7000, 1); });
            shape(dark, [](double f) { return lowPass(f, 2600, 1); });
            std::vector<Complex>& h = room_[side];
            h.assign(n, 0);
            for (uint32_t i = 0; i < length; i++)
                h[i] = 0.45f * bright[i].real() + 0.55f * dark[i].real() * float(std::exp(-0.2 * i / kRate));
            constexpr double kEchoes[4][2] = {{0.019, 0.5}, {0.027, 0.42}, {0.036, 0.36}, {0.048, 0.3}};
            for (const auto& [at, loud] : kEchoes) h[size_t((at + 0.003 * side) * kRate)] += float(loud * 8);
            double power = 0;
            for (const Complex& v : h) power += double(std::norm(v));
            for (Complex& v : h) v *= float(0.19 / std::sqrt(power));
            fft_.run(h, false);
            for (uint32_t i = 0; i < n; i++) h[i] *= float(highPass(double(std::min(i, n - i)) * kRate / n, 160, 2));
        }
        colour_.resize(n);
        for (uint32_t i = 0; i < n; i++) {
            const double f = double(std::min(i, n - i)) * kRate / n;
            colour_[i] = float(highPass(f, 28, 2) * (1 + 0.7 * highPass(f, 3000, 1)) * (1 + 1.0 * lowPass(f, 150, 2)));
        }
    }
    void around(Stereo& dry, const Stereo& wet, const std::atomic<bool>* stop) const {
        const size_t length = dry[0].size();
        const uint32_t n = fft_.size();
        std::vector<Complex> d(n), w(n), sum(n);
        std::vector<Complex> open(n);  // from at - pad_ on: what later pieces still add to
        for (size_t at = 0; at < length && !(stop && *stop); at += piece_) {
            const size_t count = std::min<size_t>(piece_, length - at);
            std::fill(d.begin(), d.end(), Complex()), std::fill(w.begin(), w.end(), Complex());
            for (size_t i = 0; i < count; i++) {  // (left and right at once, as the two parts of a complex number)
                d[pad_ + i] = {dry[0][at + i], dry[1][at + i]};
                w[pad_ + i] = {0.75f * wet[0][at + i] + 0.25f * wet[1][at + i], 0.75f * wet[1][at + i] + 0.25f * wet[0][at + i]};
            }
            fft_.run(d, false), fft_.run(w, false);
            for (uint32_t i = 0; i < n; i++) {
                const Complex a = w[i], b = std::conj(w[(n - i) & (n - 1)]);
                const Complex left = (a + b) * 0.5f, right = (a - b) * 0.5f;  // (right: times i already)
                sum[i] = (d[i] + left * room_[0][i] + right * room_[1][i]) * colour_[i];
            }
            fft_.run(sum, true);
            for (uint32_t i = 0; i < n; i++) open[i] += sum[i];
            // (the next piece begins to add at at + piece_ - pad_, and reads from at + piece_ on)
            const uint32_t over = at + piece_ < length ? piece_ : n;
            for (uint32_t i = 0; i < over; i++) {
                const int64_t to = int64_t(at) + i - pad_;
                if (to >= 0 && to < int64_t(length)) dry[0][size_t(to)] = open[i].real(), dry[1][size_t(to)] = open[i].imag();
            }
            std::copy(open.begin() + std::ptrdiff_t(over), open.end(), open.begin());
            std::fill(open.end() - std::ptrdiff_t(over), open.end(), Complex());
        }
    }

private:
    Fft fft_;
    uint32_t pad_, piece_;
    std::array<std::vector<Complex>, 2> room_;
    std::vector<float> colour_;
};

// How loud it is to the ear, roughly: less of the bass, more of the treble.
double loudnessOf(const std::vector<float>& x, size_t from, size_t to) {
    const double low = 1 - std::exp(-2 * kPi * 45 / kRate), high = 1 - std::exp(-2 * kPi * 1500 / kRate);
    double a = 0, b = 0, c = 0, sum = 0;
    for (size_t i = from; i < to; i++) {
        double v = x[i];
        v -= a += (v - a) * low, v -= b += (v - b) * low;
        c += (v - c) * high, v += 0.58 * (v - c), sum += v * v;
    }
    return to > from ? std::sqrt(sum / double(to - from)) : 0;
}

double loudness(const Stereo& x, size_t from, size_t to) {
    const double l = loudnessOf(x[0], from, to), r = loudnessOf(x[1], from, to);
    return std::sqrt((l * l + r * r) / 2);
}

// What the sound driver's surround effect (recorded_mix.hpp: Wide) makes of it: each side twice, less the other one.
Stereo widened(const Stereo& x) {
    Stereo out = x;
    for (size_t i = 0; i < x[0].size(); i++) out[0][i] = 2 * x[0][i] - x[1][i], out[1][i] = 2 * x[1][i] - x[0][i];
    return out;
}

// ---- the song ------------------------------------------------------------------------------------------------------

struct Curve {  // a track's state, or the whole song's volume, in samples
    int64_t at;
    float level, pan, bend;
};

class Maker {
public:
    Maker(const SongNotes& song, Instruments& instruments, const std::atomic<bool>* stop)
        : song_(song), instruments_(instruments), stop_(stop) {
        from_ = sampleAt(song.loops ? song.loopStart : 0), round_ = sampleAt(song.end) - from_;
        // The file goes on past the loop's end until nothing from before the loop rings any more, and loops there.
        for (const SongNote& n : song.notes)
            if (song.loops && n.tick <= song.loopStart)
                settle_ = std::max(settle_, sampleAt(std::min(n.tick + n.length, n.tick + 48 * 60)) - from_ + int64_t(kSettle * kRate));
        if (song.loops) settle_ = std::max(settle_, int64_t(kSettle * kRate));
        length_ = from_ + round_ + (song.loops ? settle_ : int64_t(4 * kRate));
        for (uint32_t t = 0; t < 16; t++) {
            for (const TrackState& s : song.states[t])
                curves_[t].push_back({sampleAt(s.tick), squareLevel(s.volume) + squareLevel(s.expression), float(s.pan), s.bend});
            goOn(curves_[t]);
        }
        whole_.push_back({0, 0, 64, 0});
        for (const SongVolume& v : song.volumes) whole_.push_back({sampleAt(v.tick), squareLevel(v.volume), 64, 0});
        goOn(whole_);
    }
    int64_t loopStart() const { return from_ + settle_; }
    int64_t length() const { return length_; }

    // The tracks of `which` (one bit each). `plain`: how the game itself sounds, about, is added to it.
    bool play(uint32_t which, const Hall& hall, Stereo& out, Stereo& plain) {
        const size_t room = size_t(length_) + 1;
        Stereo wet;
        for (uint32_t s = 0; s < 2; s++) out[s].assign(room, 0), wet[s].assign(room, 0);
        for (auto& side : plain) side.resize(room);
        out_ = &out, wet_ = &wet, plain_ = &plain;
        for (const SongNote& n : song_.notes) {
            if (!(which >> n.track & 1)) continue;
            if (stop_ && *stop_) return false;
            const int64_t at = sampleAt(n.tick);
            note(n, at);
            if (song_.loops && n.tick >= song_.loopStart)
                for (int64_t again = at + round_; again < length_; again += round_) note(n, again);
        }
        size_t c = 0;
        float gain = toGain(whole_[0].level);
        for (int64_t i = 0; i < length_; i++) {
            while (c + 1 < whole_.size() && whole_[c + 1].at <= i) c++;
            gain += (toGain(whole_[c].level) - gain) * 0.004f;
            for (auto* side : {&out[0], &out[1], &wet[0], &wet[1]}) (*side)[size_t(i)] *= gain;
        }
        if (stop_ && *stop_) return false;
        hall.around(out, wet, stop_);
        return !(stop_ && *stop_);
    }
    // (once, when all the tracks are in it)
    void wholeVolume(Stereo& plain) const {
        size_t c = 0;
        for (int64_t i = 0; i < length_; i++) {
            while (c + 1 < whole_.size() && whole_[c + 1].at <= i) c++;
            for (auto& side : plain) side[size_t(i)] *= toGain(whole_[c].level);
        }
    }

private:
    int64_t sampleAt(int32_t tick) const { return std::llround(song_.seconds(tick) * kRate); }
    void goOn(std::vector<Curve>& c) const {  // the loop's part again, as far as the file goes
        if (!song_.loops) return;
        std::vector<Curve> part;
        std::copy_if(c.begin(), c.end(), std::back_inserter(part), [&](const Curve& v) { return v.at >= from_; });
        for (int64_t k = 1; from_ + round_ * k < length_; k++)
            for (Curve v : part) v.at += round_ * k, c.push_back(v);
    }

    // The note's sample from its start: `pitch(k)` source samples a sample in the kth step.
    template <class Pitch>
    void read(const Sample& s, std::vector<float>& to, size_t n, const Pitch& pitch) const {
        const int64_t size = int64_t(s.x.size()), again = s.loop < 0 ? 0 : std::max<int64_t>(size - s.loop, 1);
        const auto at = [&](int64_t i) {
            if (i < 0) i = 0;
            if (i >= size) {
                if (s.loop < 0) return 0.0f;
                i = s.loop + (i - s.loop) % again;
            }
            return s.x[size_t(i)];
        };
        double place = 0;
        for (size_t i = 0; i < n;) {
            const double step = pitch(i / kStep);
            for (const size_t to_end = std::min(n, i + kStep); i < to_end; i++, place += step) {
                if (s.loop >= 0 && place >= double(size + again)) place -= double(again) * std::floor((place - double(size)) / double(again));
                const int64_t w = int64_t(place);
                const float t = float(place - double(w));
                float a, b, c, d;
                if (w >= 1 && w + 2 < size) {
                    const float* p = &s.x[size_t(w - 1)];
                    a = p[0], b = p[1], c = p[2], d = p[3];
                } else {
                    a = at(w - 1), b = at(w), c = at(w + 1), d = at(w + 2);
                }
                to[i] = b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
            }
        }
    }
    void addTo(Stereo& to, const std::vector<float>& x, size_t n, int64_t at, float gain, float aside) const {
        const size_t count = at >= length_ ? 0 : size_t(std::min<int64_t>(int64_t(n), length_ - at));
        for (size_t i = 0; i < count;) {
            const size_t k = i / kStep;
            const float pan = std::clamp(pan_[k] + aside, 0.0f, 1.0f), l = (1 - pan) * gain, r = pan * gain;
            float* left = &to[0][size_t(at)];
            float* right = &to[1][size_t(at)];
            for (const size_t end = std::min(count, i + kStep); i < end; i++) left[i] += x[i] * l, right[i] += x[i] * r;
        }
    }
    void shape(std::vector<float>& x, size_t n) const {
        for (size_t i = 0; i < n;) {
            const size_t k = i / kStep;
            float g = gain_[k];
            const float slope = (gain_[k + 1] - g) / kStep;
            for (const size_t end = std::min(n, i + kStep); i < end; i++, g += slope) x[i] *= g;
        }
    }
    static float level(const std::vector<float>& x, size_t n) {
        double sum = 0;
        for (size_t i = 0; i < n; i++) sum += double(x[i]) * x[i];
        return float(std::sqrt(sum / double(std::max<size_t>(n, 1)))) + 1e-9f;
    }
    // One turn of a bowed string at this pitch, with the overtones the console's samples lack.
    const std::vector<float>& bowed(int key, double f0) {
        std::vector<float>& t = strings_[key];
        if (!t.empty()) return t;
        std::vector<double> sum(2048);
        const int most = int(std::min(40.0, 16000 / f0));
        for (int h = 1; h <= most; h++) {
            const double f = h * f0, peak = (f - 2900) / 1200;
            const double loud = 1.0 / h * (1 + 1.1 * std::exp(-peak * peak)) / (1 + (f / 9500) * (f / 9500));
            for (size_t i = 0; i < 2048; i++) sum[i] += loud * std::sin(2 * kPi * double(h * i % 2048) / 2048);
        }
        t.assign(sum.begin(), sum.end());
        return t.push_back(t[0]), t;
    }

    void note(const SongNote& n, int64_t at) {
        if (at >= length_) return;
        const std::vector<Region>& program = instruments_.program(n.program);
        const auto region = std::find_if(program.begin(), program.end(), [&](const Region& r) { return r.low <= n.key && n.key <= r.high; });
        if (region == program.end()) return;
        const Sample& s = instruments_.sample(*region);
        if (s.x.size() < 2) return;
        const double hold = std::max(0.01, song_.seconds(n.tick + n.length) - song_.seconds(n.tick));
        std::array<int, 4> adsr;
        for (uint32_t i = 0; i < 4; i++) adsr[i] = n.envelope[i] >= 0 ? n.envelope[i] : region->envelope[i];
        const std::vector<float> own = envelope(adsr, hold);
        const double semitones = region->kind == 1 ? n.key - region->base : region->kind == 2 ? n.key - 69 : (n.key - 60) * 1.0;
        const double ratio = s.rate / kRate * std::pow(2, semitones / 12), f0 = 440 * std::pow(2, (n.key - 69) / 12.0);
        const double natural = s.loop < 0 ? double(s.x.size()) / ratio / kRate : 99;
        size_t count = size_t(std::min(double(own.size()) / kDriver, natural) * kRate);
        count = size_t(std::min<int64_t>(int64_t(count), length_ - at));
        if (count < 32) return;

        // What the note and its track do while it sounds.
        const size_t steps = count / kStep + 2;
        gain_.resize(steps), pan_.resize(steps), bend_.resize(steps);
        const std::vector<Curve>& curve = curves_[n.track];
        size_t c = size_t(std::upper_bound(curve.begin(), curve.end(), at, [](int64_t v, const Curve& x) { return v < x.at; }) - curve.begin());
        c = c ? c - 1 : 0;
        const float loud = squareLevel(n.velocity);
        const double wobble = n.shape == 0 ? n.depth * n.range / 128.0 : 0;
        for (size_t k = 0; k < steps; k++) {
            const int64_t now = at + int64_t(k) * kStep;
            while (c + 1 < curve.size() && curve[c + 1].at <= now) c++;
            const double t = double(k) * kStep / kRate, e = t * kDriver, since = t - n.delay / kDriver;
            const size_t i = std::min(size_t(e), own.size() - 1), j = std::min(i + 1, own.size() - 1);
            gain_[k] = toGain(own[i] + (own[j] - own[i]) * float(e - std::floor(e)) + loud + curve[c].level);
            pan_[k] = std::clamp((curve[c].pan + float(region->pan) - 64) / 127, 0.0f, 1.0f);
            bend_[k] = curve[c].bend + (wobble && since > 0 ? float(wobble * std::sin(2 * kPi * n.speed * kDriver / 512 * since)) : 0.0f);
        }
        const auto pitch = [&](double more) {  // of the note, with its bends, `more` semitones up
            return [this, r = ratio * std::pow(2, more / 12)](size_t k) { return bend_[k] ? r * std::exp2(bend_[k] / 12) : r; };
        };
        note_.resize(count + kStep), more_.resize(count + kStep);
        read(s, note_, count, pitch(0));
        shape(note_, count);
        addTo(*plain_, note_, count, at, 1, 0);

        const bool drum = region->kind == 3 || (s.loop < 0 && natural < 0.45) || program.size() > 6;
        const bool held = s.loop >= 0 && hold > 0.16 && adsr[2] > 40 && !drum;
        if (drum) {
            addTo(*out_, note_, count, at, 1.55f, 0), addTo(*wet_, note_, count, at, 0.08f, 0);
            return;
        }
        const float room = f0 < 140 ? 0.05f : 1.0f;  // (the bass stays out of the hall, or it loses its punch)
        addTo(*out_, note_, count, at, 0.75f, 0), addTo(*wet_, note_, count, at, 0.55f * room, 0);
        const float early = level(note_, std::min<size_t>(count, kRate / 2));
        Dice dice(uint64_t(n.tick) << 16 | uint64_t(n.track) << 8 | n.key);

        // More players: a little out of tune, a little late, and somewhere else in the room.
        const int players = held ? 5 : 2;
        const float each = 0.66f / std::sqrt(float(players));
        for (int q = 0; q < players; q++) {
            const double off = dice.bell(held ? 7 : 4) / 100;
            const int64_t late = int64_t(dice.even(0.004f, held ? 0.028f : 0.012f) * kRate);
            const double speed = dice.even(4.6f, 6.2f), deep = held ? dice.even(0.04f, 0.09f) : 0, start = dice.even(0, 6.28f);
            const auto plainly = pitch(off);
            read(s, more_, count, [&](size_t k) {
                const double t = double(k) * kStep / kRate;
                return deep ? plainly(k) * std::exp2(deep * std::sin(2 * kPi * speed * t + start) * std::clamp((t - 0.15) * 3, 0.0, 1.0) / 12)
                            : plainly(k);
            });
            shape(more_, count);
            const float aside = (float(q) / float(players - 1) - 0.5f) * (held ? 0.95f : 0.8f);
            addTo(*out_, more_, count, at + late, each, aside), addTo(*wet_, more_, count, at + late, each * 0.9f * room, aside);
        }
        if (held && f0 > 150 && f0 < 1900) {
            const std::vector<float>& turn = bowed(n.key, f0);
            for (int q = 0; q < 6; q++) {
                const double step = f0 * std::exp2(dice.bell(9) / 1200) / kRate, speed = dice.even(4.8f, 6);
                double phase = dice.even(0, 1);
                for (size_t i = 0; i < count;) {
                    const size_t k = i / kStep;
                    const double t = double(k) * kStep / kRate;
                    const double now = step * std::exp2((bend_[k] + 0.06 * std::sin(2 * kPi * speed * t + q * 1.7) * std::clamp((t - 0.2) * 3, 0.0, 1.0)) / 12);
                    for (const size_t end = std::min(count, i + kStep); i < end; i++) {
                        phase += now, phase -= double(int64_t(phase));
                        const double x = phase * 2048;  // (not in floats: just under one turn would round up to a whole one)
                        const uint32_t w = uint32_t(x) & 2047;
                        more_[i] = (turn[w] + (turn[w + 1] - turn[w]) * float(x - w)) * std::min(1.0f, float(i) / (0.045f * kRate));
                    }
                }
                shape(more_, count);
                const float same = early / level(more_, std::min<size_t>(count, kRate / 2));
                static constexpr float kSeats[6] = {0.04f, 0.23f, 0.41f, 0.59f, 0.77f, 0.96f};
                std::vector<float> seat(steps, kSeats[q]);
                pan_.swap(seat);
                addTo(*out_, more_, count, at + int64_t((0.008 + 0.005 * q) * kRate), 0.27f * same, 0);
                addTo(*wet_, more_, count, at + int64_t(0.01 * kRate), 0.3f * same, 0);
                pan_.swap(seat);
            }
        }
        if (!held && f0 > 120) {  // plucked and struck notes get a harp's shine
            static constexpr double kBells[6][3] = {{1, 0.5, 3}, {2.001, 0.6, 4}, {3.003, 0.45, 6}, {4.01, 0.3, 8}, {6.03, 0.22, 11}, {9.1, 0.12, 16}};
            const size_t length = std::min<size_t>(count, size_t(1.6 * kRate));
            std::fill(more_.begin(), more_.begin() + std::ptrdiff_t(length), 0.0f);
            for (const auto& [times, high, fades] : kBells) {
                if (f0 * times >= 15000) continue;
                const Complex turn(std::polar(std::exp(-fades / kRate), 2 * kPi * f0 * times / kRate));
                Complex v(float(high), 0);
                for (size_t i = 0; i < length; i++) {
                    more_[i] += v.imag();
                    v = {v.real() * turn.real() - v.imag() * turn.imag(), v.real() * turn.imag() + v.imag() * turn.real()};
                }
            }
            // (it is no longer than the note: it leaves without a click)
            for (size_t i = 0; i < std::min<size_t>(length, 480); i++) more_[length - 1 - i] *= float(i) / 480;
            const float shine = level(note_, std::min<size_t>(count, kRate / 4)) * 1.1f;
            addTo(*out_, more_, length, at, shine, 0.22f), addTo(*wet_, more_, length, at, shine, -0.22f);
        }
        if (f0 < 140) {  // the bass, deeper
            double phase = 0;
            for (size_t i = 0; i < count; i++) {
                phase += f0 * std::exp2(bend_[i / kStep] / 12) / kRate, more_[i] = float(std::sin(2 * kPi * (phase - std::floor(phase))));
            }
            shape(more_, count);
            std::fill(pan_.begin(), pan_.end(), 0.5f);
            addTo(*out_, more_, count, at, level(note_, count) * 0.9f, 0);
        }
    }

    const SongNotes& song_;
    Instruments& instruments_;
    const std::atomic<bool>* stop_;
    int64_t from_ = 0, round_ = 0, settle_ = 0, length_ = 0;
    std::array<std::vector<Curve>, 16> curves_;
    std::vector<Curve> whole_;
    Stereo* out_ = nullptr;
    Stereo* wet_ = nullptr;
    Stereo* plain_ = nullptr;
    std::vector<float> gain_, pan_, bend_, note_, more_;
    std::map<int, std::vector<float>> strings_;
};

// The songs whose tracks a game fades by themselves, and which: these get a file of their own.
uint32_t tracksApart(Bytes rom, uint32_t number) {
    const uint32_t code = readLittle(rom, 0x0C, 3);
    if (code == 0x494B42 && number == 23) return 1u << 0 | 1u << 4 | 1u << 5 | 1u << 9 | 1u << 10;  // "BKI": the train slows
    if (code == 0x494B42 && number == 18) return 1u << 0 | 1u << 5 | 1u << 8 | 1u << 12 | 1u << 13;
    if (code == 0x455A41 && number == 101) return 1u << 0 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 7 | 1u << 10;  // "AZE": the ship lies still
    return 0;
}

// The game's own mix comes out this much quieter than the plain sum above (measured in play on 14 songs, which come within
// 2 dB of it).
constexpr double kGameLevel = 0.94;

}  // namespace

std::vector<SongToMake> songsToMake(Bytes rom, const std::atomic<bool>* stop) {
    std::vector<SongToMake> out;
    const SoundArchive archive(rom);
    std::set<uint64_t> had;
    for (uint32_t n = 0; n < archive.count(SoundArchive::Sequence); n++) {
        if (stop && *stop) break;
        const Bytes file = archive.file(SoundArchive::Sequence, n);
        if (file.size() < 0x1C) continue;
        const uint64_t hash = songHash(partOf(file, 0, readLittle(file, 8, 4)));
        if (!had.insert(hash).second) continue;
        SongNotes song;
        if (!song.read(file)) continue;
        const double seconds = song.seconds(song.end);
        if (song.loops ? seconds >= 7 && song.notes.size() >= 12 : seconds >= 12) out.push_back({n, hash, seconds + kSettle});
    }
    return out;
}

std::vector<std::string> songFiles(Bytes rom, uint32_t number) {
    char name[16];
    std::snprintf(name, sizeof name, "%03u", number);
    std::vector<std::string> out{std::string(name) + ".wav"};
    if (const uint32_t apart = tracksApart(rom, number)) {
        std::string tracks;
        for (uint32_t t = 0; t < 16; t++)
            if (apart >> t & 1) tracks += (tracks.empty() ? "+" : ".") + std::to_string(t);
        out.push_back(name + tracks + ".wav");
    }
    return out;
}

bool makeSong(Bytes rom, uint32_t number, const std::filesystem::path& folder, std::string& error,
              const std::atomic<bool>* stop) {
    error.clear();
    const SoundArchive archive(rom);
    const Bytes record = archive.record(SoundArchive::Sequence, number), file = archive.file(SoundArchive::Sequence, number);
    SongNotes song;
    if (record.empty() || !song.read(file)) return error = song.why, false;
    uint32_t volume = 0;
    if (const auto songs = romSongs(rom); true)
        if (const auto it = songs.find(songHash(partOf(file, 0, readLittle(file, 8, 4)))); it != songs.end()) volume = it->second.volume;
    static const Hall hall;
    Instruments instruments(archive, readLittle(record, 4, 2));
    Maker maker(song, instruments, stop);
    const uint32_t apart = tracksApart(rom, number);
    std::array<Stereo, 2> parts;
    Stereo plain;
    const size_t files = apart ? 2 : 1;
    for (size_t i = 0; i < files; i++)
        if (!maker.play(i ? apart : 0xFFFF & ~apart, hall, parts[i], plain)) return false;
    maker.wholeVolume(plain);

    // As loud as the game's own, so that it sits with the sound effects as the original does.
    const size_t from = song.loops ? size_t(std::min(maker.loopStart(), maker.length() - 1)) : 0, to = size_t(maker.length());
    Stereo sum = files == 1 ? Stereo{} : parts[0];
    if (files > 1)
        for (uint32_t s = 0; s < 2; s++)
            for (size_t i = 0; i < to; i++) sum[s][i] += parts[1][s][i];
    const Stereo& all = files == 1 ? parts[0] : sum;
    const double now = loudness(all, from, to);
    const double wanted = loudness(plain, from, to) * kGameLevel * std::max(volume, 1u) / 127;
    if (now < 1e-9 || wanted < 1e-9) return error = "it is silent", false;
    const float gain = float(wanted / now);
    // At sea and on the train the games play their whole mix through that effect, which makes a song with much on its
    // sides louder (the train's by 4 dB). The files are wide already: they only get louder by as much.
    const float wider = float(20 * std::log10(loudness(widened(plain), from, to) / loudness(plain, from, to)));
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const std::vector<std::string> names = songFiles(rom, number);
    for (size_t i = 0; i < files; i++) {
        for (auto& side : parts[i])
            for (float& v : side) {
                v *= gain;
                if (const float a = std::fabs(v); a > 0.7f) v = std::copysign(0.7f + 0.28f * std::tanh((a - 0.7f) / 0.28f), v);
            }
        const std::filesystem::path path = folder / names[i], part = std::filesystem::path(path).replace_extension(".part");
        const WavMark mark{kSongMakerVersion, song.loops, maker.loopStart(), maker.length(), wider};
        if (!writeAdpcm(part, parts[i][0].data(), parts[i][1].data(), maker.length(), kRate, mark)) {
            std::filesystem::remove(part, ec);
            return error = "could not be written", false;
        }
        std::filesystem::rename(part, path, ec);
        if (ec) return error = "could not be written", false;
    }
    return true;
}

}  // namespace pt::remaster::audio
