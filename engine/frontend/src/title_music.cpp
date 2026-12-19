#include "title_music.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <utility>

namespace fs = std::filesystem;

namespace gateway {
namespace {

using Bytes = std::vector<uint8_t>;

struct Bad : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Reads that do not go past the end: a damaged file gives an error, not a crash.
uint32_t get(const Bytes& b, size_t at, int bytes) {
    if (at > b.size() || b.size() - at < size_t(bytes)) throw Bad("the sound data is cut short");
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) v |= uint32_t(b[at + size_t(i)]) << (8 * i);
    return v;
}
uint32_t u8(const Bytes& b, size_t at) { return get(b, at, 1); }
uint32_t u16(const Bytes& b, size_t at) { return get(b, at, 2); }
uint32_t u32(const Bytes& b, size_t at) { return get(b, at, 4); }

class Rom {
public:
    explicit Rom(const fs::path& p) : f_(std::fopen(p.string().c_str(), "rb")) {
        if (!f_) throw Bad("the ROM cannot be opened");
        std::fseek(f_, 0, SEEK_END);
        size_ = uint32_t(std::ftell(f_));
    }
    ~Rom() {
        if (f_) std::fclose(f_);
    }
    Rom(const Rom&) = delete;
    Rom& operator=(const Rom&) = delete;
    Bytes read(uint32_t at, uint32_t n) const {
        if (at > size_ || n > size_ - at || n > (64u << 20)) throw Bad("the ROM is cut short");
        Bytes b(n);
        if (n && (std::fseek(f_, long(at), SEEK_SET) != 0 || std::fread(b.data(), 1, n, f_) != n))
            throw Bad("the ROM cannot be read");
        return b;
    }

private:
    std::FILE* f_;
    uint32_t size_ = 0;
};

// The sound archive: where its files are, and what each sequence uses.
class Archive {
public:
    explicit Archive(const Rom& rom) : rom_(rom) {
        const Bytes header = rom.read(0, 0x60);
        const Bytes fat = rom.read(u32(header, 0x48), u32(header, 0x4C));
        // (the first file that starts as one does: no need for its name)
        for (size_t i = 0; i + 8 <= fat.size() && !base_; i += 8) {
            const uint32_t a = u32(fat, i), b = u32(fat, i + 4);
            if (b < a || b - a < 0x40) continue;
            if (const Bytes h = rom.read(a, 4); !std::memcmp(h.data(), "SDAT", 4)) base_ = a;
        }
        if (!base_) throw Bad("the ROM has no sound archive");
        const Bytes h = rom.read(base_, 0x30);
        info_ = rom.read(base_ + u32(h, 0x18), u32(h, 0x1C));
        files_ = rom.read(base_ + u32(h, 0x20), u32(h, 0x24));
    }
    // kind: 0 sequence, 2 bank, 3 wave archive. Where its record is in info().
    size_t record(int kind, uint32_t number) const {
        const size_t table = u32(info_, 8 + size_t(kind) * 4);
        const size_t at = number < u32(info_, table) ? u32(info_, table + 4 + size_t(number) * 4) : 0;
        if (!at) throw Bad("the sound archive has no such entry");
        return at;
    }
    const Bytes& info() const { return info_; }
    Bytes file(uint32_t id) const {
        const size_t at = 12 + size_t(id) * 16;
        return rom_.read(base_ + u32(files_, at), u32(files_, at + 4));
    }

private:
    const Rom& rom_;
    uint32_t base_ = 0;
    Bytes info_, files_;
};

struct Wave {
    std::vector<float> pcm;
    double rate = 0;
    bool loop = false;
    size_t loop_start = 0;
};

constexpr int kAdpcmIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
constexpr int kAdpcmStep[89] = {
    7,    8,    9,    10,   11,   12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,   34,   37,   41,   45,   50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,  143,  157,  173,  190,  209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,  598,  658,  724,  796,  876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272, 2499, 2749, 3024, 3327, 3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

Wave decode_wave(const Bytes& swar, uint32_t number) {
    if (number >= u32(swar, 0x38)) throw Bad("a sample is missing");
    const size_t at = u32(swar, 0x3C + size_t(number) * 4);
    const uint32_t type = u8(swar, at), start = u16(swar, at + 6), words = start + u32(swar, at + 8);
    Wave w;
    w.loop = u8(swar, at + 1) != 0, w.rate = double(u16(swar, at + 2));
    if (words > (16u << 20) / 4) throw Bad("a sample is too long");
    const size_t data = at + 12, bytes = size_t(words) * 4;
    get(swar, data + bytes, 0);
    if (type == 0) {
        for (size_t i = 0; i < bytes; i++) w.pcm.push_back(float(int8_t(swar[data + i])) / 128.f);
        w.loop_start = size_t(start) * 4;
    } else if (type == 1) {
        for (size_t i = 0; i < bytes; i += 2) w.pcm.push_back(float(int16_t(u16(swar, data + i))) / 32768.f);
        w.loop_start = size_t(start) * 2;
    } else {  // IMA ADPCM; the first word is the decoder's start
        int value = int16_t(u16(swar, data)), index = std::clamp(int(u16(swar, data + 2) & 0x7F), 0, 88);
        for (size_t i = 4; i < bytes; i++)
            for (int half = 0; half < 2; half++) {
                const int code = (swar[data + i] >> (4 * half)) & 15, step = kAdpcmStep[index];
                int diff = step / 8;
                if (code & 1) diff += step / 4;
                if (code & 2) diff += step / 2;
                if (code & 4) diff += step;
                value = code & 8 ? std::max(value - diff, -0x7FFF) : std::min(value + diff, 0x7FFF);
                index = std::clamp(index + kAdpcmIndex[code & 7], 0, 88);
                w.pcm.push_back(float(value) / 32768.f);
            }
        w.loop_start = size_t(start ? start - 1 : 0) * 8;
    }
    if (w.pcm.empty() || w.loop_start >= w.pcm.size()) w.loop = false;
    return w;
}

struct Tone {      // one instrument, for one key
    int type = 0;  // 1 a sample, 2 a square wave, 3 noise
    uint32_t wave = 0, archive = 0;
    int key = 60, attack = 127, decay = 127, sustain = 127, release = 127, pan = 64;
};

Tone read_tone(const Bytes& b, size_t at, int type) {
    Tone t;
    t.type = type, t.wave = u16(b, at), t.archive = u16(b, at + 2), t.key = int(u8(b, at + 4));
    t.attack = int(u8(b, at + 5)) & 127, t.decay = int(u8(b, at + 6)) & 127, t.sustain = int(u8(b, at + 7)) & 127;
    t.release = int(u8(b, at + 8)) & 127, t.pan = int(u8(b, at + 9)) & 127;
    return t;
}

// The levels are in tenths of a decibel, as in the games' sound driver: 0 the loudest, -723 silence.
int level(int v) {
    static const std::array<int, 128> table = [] {
        std::array<int, 128> t{};
        t[0] = -723;
        for (int i = 1; i < 128; i++) t[size_t(i)] = std::max(-723, int(std::lround(400.0 * std::log10(i / 127.0))));
        return t;
    }();
    return table[size_t(std::clamp(v, 0, 127))];
}
int attack_rate(int v) {
    static constexpr uint8_t kFast[19] = {0x00, 0x01, 0x05, 0x0E, 0x1A, 0x26, 0x33, 0x3F, 0x49, 0x54,
                                          0x5C, 0x64, 0x6D, 0x74, 0x7B, 0x7F, 0x84, 0x89, 0x8F};
    return v >= 0x6D ? kFast[0x7F - v] : 0xFF - v;
}
int fall_rate(int v) { return v >= 0x7F ? 0xFFFF : v == 0x7E ? 0x3C00 : v < 0x32 ? v * 2 + 1 : 0x1E00 / (0x7E - v); }

constexpr double kDriverRate = 33513982.0 / (64 * 2728);  // the driver's steps a second, about 192
constexpr double kTau = 6.283185307179586;

struct Voice {
    enum Phase { Off, Attack, Decay, Sustain, Release } phase = Off;
    int track = -1, key = 0, velocity = 0, pan = 0;
    int envelope = 0, attack = 0, decay = 0, sustain = 0, release = 0;  // (the envelope in 1/128ths of a level)
    int length = 0;                                                     // ticks to go; -1 held
    int sweep = 0, sweep_length = 0, sweep_at = 0;
    bool sweep_by_tick = false;
    int lfo_wait = 0, lfo = 0;
    unsigned age = 0;
    Tone tone;
    std::shared_ptr<const Wave> wave;
    double position = 0, step = 0;
    float left = 0, right = 0, left_now = 0, right_now = 0;
    uint32_t noise = 0x7FFF;
    float noise_value = 0;
};

struct Track {
    bool on = false;
    size_t at = 0;
    int wait = 0;
    bool note_wait = true, tie = false, porta = false, condition = true;
    int program = 0, volume = 127, expression = 127, pan = 64, transpose = 0, bend = 0, bend_range = 2;
    int attack = -1, decay = -1, sustain = -1, release = -1;
    int mod_type = 0, mod_depth = 0, mod_speed = 16, mod_range = 1, mod_delay = 0;
    int sweep = 0, porta_key = 60, porta_time = 0;
    struct Back {
        size_t at;
        int loops;
    };
    std::vector<Back> stack;
};

class Player {
public:
    Player(const Archive& archive, int number, std::vector<NoteEvent>* notes) : notes_(notes) {
        const size_t at = archive.record(0, uint32_t(number));
        const Bytes& info = archive.info();
        seq_ = archive.file(u16(info, at));
        volume_ = int(u8(info, at + 6));
        load_bank(archive, u16(info, at + 4));
        if (seq_.size() < 0x1C || std::memcmp(seq_.data(), "SSEQ", 4)) throw Bad("the sequence cannot be read");
        base_ = u32(seq_, 0x18);
        variables_.fill(-1);
        tracks_[0].on = true, tracks_[0].at = base_;
    }
    // A sequence archive entry: every effect shares one pool of events, and
    // its record says where it starts, its bank and its volume. Calls and
    // jumps are from the pool's start, exactly as a sequence's are.
    Player(const Archive& archive, int number, int entry, std::vector<NoteEvent>* notes) : notes_(notes) {
        const Bytes& info = archive.info();
        seq_ = archive.file(u16(info, archive.record(1, uint32_t(number))));
        if (seq_.size() < 32 || std::memcmp(seq_.data(), "SSAR", 4)) throw Bad("the sound archive cannot be read");
        base_ = u32(seq_, 24);
        const uint32_t count = u32(seq_, 28);
        if (entry < 0 || uint32_t(entry) >= count || base_ != 32 + size_t(count) * 12 || base_ > seq_.size())
            throw Bad("the sound archive has no such entry");
        const size_t at = 32 + size_t(entry) * 12;
        const int32_t from = int32_t(u32(seq_, at));
        if (from < 0 || base_ + size_t(from) >= seq_.size()) throw Bad("the sound archive has no such entry");
        volume_ = int(u8(seq_, at + 6));
        load_bank(archive, u16(seq_, at + 4));
        variables_.fill(-1);
        tracks_[0].on = true, tracks_[0].at = base_ + size_t(from);
    }

    Song play(const Progress& progress, size_t longest = size_t(kMusicRate) * 60 * 6) {
        Song song;
        const size_t kLongest = longest;
        double next = 0;
        size_t quiet = 0, report = 0;
        while (song.frames() < kLongest) {
            if (progress && song.frames() >= report) {  // (its length is not known before the end: a guess)
                report += size_t(kMusicRate) * 2;
                if (!progress(float(1 - std::exp(-double(song.frames()) / kMusicRate / 90)))) throw Bad("stopped");
            }
            now_ = song.frames();
            step_driver();
            if (looped_) {
                song.loop_start = loop_from_;
                return song;
            }
            next += kMusicRate / kDriverRate;
            mix(song, size_t(next));
            const bool playing = std::any_of(tracks_.begin(), tracks_.end(), [](const Track& t) { return t.on; });
            const bool sound = std::any_of(voices_.begin(), voices_.end(), [](const Voice& v) { return v.phase != Voice::Off; });
            quiet = playing || sound ? 0 : quiet + 1;
            if (double(quiet) > kDriverRate) return song;  // it ended, and has rung out: from the start again
        }
        // No loop found: fades out over the last four seconds, and from the start again.
        const size_t n = song.frames(), fade = std::min(n, size_t(kMusicRate) * 4);
        for (size_t i = n - fade; i < n; i++)
            for (size_t c = 0; c < 2; c++)
                song.samples[i * 2 + c] = int16_t(song.samples[i * 2 + c] * double(n - i) / double(fade));
        return song;
    }

private:
    void load_bank(const Archive& archive, uint32_t number) {
        const Bytes& info = archive.info();
        const size_t bank = archive.record(2, number);
        bank_ = archive.file(u16(info, bank));
        for (size_t i = 0; i < 4; i++)
            if (const uint32_t a = u16(info, bank + 4 + i * 2); a != 0xFFFF)
                waves_[i] = archive.file(u16(info, archive.record(3, a)));
        if (bank_.size() < 0x3C || std::memcmp(bank_.data(), "SBNK", 4)) throw Bad("the sequence cannot be read");
    }
    uint32_t variable_length(Track& t) {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            const uint32_t b = u8(seq_, t.at++);
            v = v << 7 | (b & 0x7F);
            if (!(b & 0x80)) break;
        }
        return v;
    }
    uint32_t u24(Track& t) {
        const uint32_t v = get(seq_, t.at, 3);
        t.at += 3;
        return v;
    }
    int random(int lo, int hi) {
        seed_ = seed_ * 1664525u + 1013904223u;
        return lo + int((uint64_t(seed_ >> 16) * uint64_t(std::max(0, hi - lo) + 1)) >> 16);
    }

    void step_driver() {
        tempo_count_ += tempo_;
        while (tempo_count_ >= 240) {
            tempo_count_ -= 240;
            for (Voice& v : voices_) {
                if (v.phase == Voice::Off) continue;
                if (v.length > 0 && --v.length == 0) v.phase = Voice::Release;
                if (v.sweep_by_tick && v.sweep_at < v.sweep_length) v.sweep_at++;
            }
            for (size_t i = 0; i < tracks_.size() && !looped_; i++) run(int(i));
            if (looped_) return;
        }
        for (Voice& v : voices_) update(v);
    }

    void run(int number) {
        Track& t = tracks_[size_t(number)];
        if (!t.on) return;
        if (t.wait > 0 && --t.wait > 0) return;
        if (t.wait < 0) {  // (until its note has ended)
            for (const Voice& v : voices_)
                if (v.track == number && v.phase != Voice::Off && v.phase != Voice::Release) return;
            t.wait = 0;
        }
        for (int guard = 0; t.on && t.wait == 0 && !looped_; guard++) {
            if (guard > 100000) throw Bad("the sequence does not make sense");
            command(number, t);
        }
    }

    void command(int number, Track& t) {
        const size_t from = t.at;
        uint32_t op = u8(seq_, t.at++);
        bool doit = true;
        if (op == 0xA2) doit = t.condition, op = u8(seq_, t.at++);
        uint32_t kind = 0;  // the last value comes from A0 (random) or A1 (a variable)
        if (op == 0xA0 || op == 0xA1) kind = op, op = u8(seq_, t.at++);
        const auto last = [&](int bytes, bool sign) -> int {
            if (kind == 0xA0) {
                const int lo = int16_t(u16(seq_, t.at)), hi = int16_t(u16(seq_, t.at + 2));
                t.at += 4;
                return random(lo, hi);
            }
            if (kind == 0xA1) return variables_[u8(seq_, t.at++) % variables_.size()];
            const uint32_t v = get(seq_, t.at, bytes);
            t.at += size_t(bytes);
            return sign ? (bytes == 1 ? int(int8_t(v)) : int(int16_t(v))) : int(v);
        };
        if (op < 0x80) {
            const int velocity = int(u8(seq_, t.at++));
            const int length = kind ? last(2, false) : int(variable_length(t));
            if (doit) note(number, t, int(op) + t.transpose, velocity, length);
            return;
        }
        if (op == 0x80 || op == 0x81) {
            const int v = kind ? last(2, false) : int(variable_length(t));
            if (!doit) return;
            if (op == 0x80) t.wait = std::max(v, 0);
            else t.program = v;
            return;
        }
        if (op >= 0xB0 && op <= 0xBD) {
            int& v = variables_[u8(seq_, t.at++) % variables_.size()];
            const int n = last(2, true);
            if (doit) compute(t, op, v, n);
            return;
        }
        switch (op) {
            case 0x93: {
                const uint32_t which = u8(seq_, t.at++), to = u24(t);
                if (!doit || which >= tracks_.size() || int(which) == number) return;
                tracks_[which] = Track();
                tracks_[which].on = true, tracks_[which].at = base_ + to;
                return;
            }
            case 0x94: {
                const size_t to = base_ + u24(t);
                if (!doit) return;
                if (to <= from) jumped(number, from);
                t.at = to;
                return;
            }
            case 0x95: {
                const size_t to = base_ + u24(t);
                if (!doit) return;
                if (t.stack.size() < 8) t.stack.push_back({t.at, -1});
                t.at = to;
                return;
            }
            case 0xFD:
                if (doit && !t.stack.empty()) t.at = t.stack.back().at, t.stack.pop_back();
                return;
            case 0xD4: {
                const int n = last(1, false);
                if (doit && t.stack.size() < 8) t.stack.push_back({t.at, n});
                return;
            }
            case 0xFC:
                if (!doit || t.stack.empty()) return;
                if (Track::Back& b = t.stack.back(); b.loops == 0) jumped(number, from), t.at = b.at;  // (for ever)
                else if (b.loops > 0 && --b.loops == 0) t.stack.pop_back();
                else t.at = b.at;
                return;
            case 0xFE: last(2, false); return;  // (which tracks it uses)
            case 0xFF:
                if (doit) t.on = false;
                return;
            case 0xE0: case 0xE1: case 0xE3: {
                const int v = last(2, op != 0xE1);
                if (!doit) return;
                if (op == 0xE0) t.mod_delay = v;
                else if (op == 0xE1) tempo_ = std::clamp(v, 1, 1023);
                else t.sweep = v;
                return;
            }
            default: break;
        }
        if (op < 0xC0 || op > 0xD6) throw Bad("the sequence has a command this player does not know");
        const int v = last(1, op == 0xC3 || op == 0xC4);
        if (doit) set(number, t, op, v);
    }

    void compute(Track& t, uint32_t op, int& v, int n) {
        switch (op) {
            case 0xB0: v = n; break;
            case 0xB1: v += n; break;
            case 0xB2: v -= n; break;
            case 0xB3: v *= n; break;
            case 0xB4: if (n) v /= n; break;
            case 0xB5: v = n >= 0 ? int(uint32_t(v) << (n & 31)) : v >> (-n & 31); break;
            case 0xB6: v = n >= 0 ? random(0, n) : -random(0, -n); break;
            case 0xB8: t.condition = v == n; break;
            case 0xB9: t.condition = v >= n; break;
            case 0xBA: t.condition = v > n; break;
            case 0xBB: t.condition = v <= n; break;
            case 0xBC: t.condition = v < n; break;
            case 0xBD: t.condition = v != n; break;
            default: break;
        }
        v = int16_t(v);
    }

    void set(int number, Track& t, uint32_t op, int v) {
        switch (op) {
            case 0xC0: t.pan = v; break;
            case 0xC1: t.volume = v; break;
            case 0xC2: master_ = v; break;
            case 0xC3: t.transpose = v; break;
            case 0xC4: t.bend = v; break;
            case 0xC5: t.bend_range = v; break;
            case 0xC7: t.note_wait = v != 0; break;
            case 0xC8:
                t.tie = v != 0;
                for (Voice& x : voices_)
                    if (x.track == number && x.phase != Voice::Off) x.phase = Voice::Release;
                break;
            case 0xC9: t.porta = true, t.porta_key = v + t.transpose; break;
            case 0xCA: t.mod_depth = v; break;
            case 0xCB: t.mod_speed = v; break;
            case 0xCC: t.mod_type = v; break;
            case 0xCD: t.mod_range = v; break;
            case 0xCE: t.porta = v != 0; break;
            case 0xCF: t.porta_time = v; break;
            case 0xD0: t.attack = v & 127; break;
            case 0xD1: t.decay = v & 127; break;
            case 0xD2: t.sustain = v & 127; break;
            case 0xD3: t.release = v & 127; break;
            case 0xD5: t.expression = v; break;
            default: break;
        }
    }

    // A jump back. The second time the same track takes the same one, the song has gone round: from the first time to now
    // is its loop. (The first track to do so decides; a pattern shorter than eight seconds is not taken for it.)
    void jumped(int number, size_t from) {
        size_t& first = jumps_.try_emplace({number, from}, now_).first->second;
        if (now_ - first >= size_t(kMusicRate) * 8) looped_ = true, loop_from_ = first;
    }

    Tone find_tone(int program, int key) const {
        if (program < 0 || uint32_t(program) >= u32(bank_, 0x38)) return {};
        const uint32_t entry = u32(bank_, 0x3C + size_t(program) * 4);
        const int type = int(entry & 0xFF);
        size_t at = entry >> 8 & 0xFFFF;
        if (type >= 1 && type <= 4) return read_tone(bank_, at, type);
        if (type == 16) {
            const int lo = int(u8(bank_, at)), hi = int(u8(bank_, at + 1));
            if (key < lo || key > hi) return {};
            at += 2 + size_t(key - lo) * 12;
            return read_tone(bank_, at + 2, int(u16(bank_, at)));
        }
        if (type == 17)
            for (size_t i = 0; i < 8; i++)
                if (const int top = int(u8(bank_, at + i)); top && key <= top) {
                    at += 8 + i * 12;
                    return read_tone(bank_, at + 2, int(u16(bank_, at)));
                }
        return {};
    }

    std::shared_ptr<const Wave> wave(const Tone& t) {
        std::shared_ptr<const Wave>& w = decoded_[{t.archive, t.wave}];
        if (!w) w = std::make_shared<const Wave>(decode_wave(waves_[t.archive & 3], t.wave));
        return w;
    }

    Voice* free_voice(int type) {  // (square waves and noise have channels of their own)
        const size_t first = type == 2 ? 8 : type == 3 ? 14 : 0, last = type == 2 ? 14 : 16;
        const auto order = [](const Voice& v) {  // the one missed least: silent, then ending and quiet, then old
            const int phase = v.phase == Voice::Off ? 0 : v.phase == Voice::Release ? 1 : 2;
            return std::tuple(phase, phase == 1 ? v.envelope : 0, v.age);
        };
        Voice* best = &voices_[first];
        for (size_t i = first; i < last; i++)
            if (order(voices_[i]) < order(*best)) best = &voices_[i];
        return best;
    }

    void note(int number, Track& t, int key, int velocity, int length) {
        key = std::clamp(key, 0, 127);
        if (notes_) notes_->push_back({double(now_) / kMusicRate, number, key, velocity});
        const Tone tone = find_tone(t.program, key);
        if (tone.type >= 1 && tone.type <= 3) {
            Voice* v = nullptr;
            if (t.tie)
                for (Voice& x : voices_)
                    if (x.track == number && x.phase != Voice::Off && x.phase != Voice::Release) v = &x;
            if (!v) {
                v = free_voice(tone.type);
                *v = Voice();
                v->tone = tone, v->track = number, v->age = ++age_;
                v->phase = Voice::Attack, v->envelope = -723 * 128;
                if (tone.type == 1) v->wave = wave(tone);
            }
            v->key = key, v->velocity = velocity, v->pan = v->tone.pan - 64;
            v->length = length > 0 && !t.tie ? length : -1;
            v->attack = attack_rate(t.attack >= 0 ? t.attack : tone.attack);
            v->decay = fall_rate(t.decay >= 0 ? t.decay : tone.decay);
            v->sustain = level(t.sustain >= 0 ? t.sustain : tone.sustain) * 128;
            v->release = fall_rate(t.release >= 0 ? t.release : tone.release);
            v->lfo = 0, v->lfo_wait = t.mod_delay;
            v->sweep = t.sweep + (t.porta ? (t.porta_key - key) * 64 : 0);
            v->sweep_at = 0, v->sweep_by_tick = t.porta_time == 0;
            v->sweep_length = t.porta_time == 0 ? length : t.porta_time * t.porta_time * std::abs(v->sweep) >> 11;
        }
        t.porta_key = key;
        if (t.note_wait) t.wait = length > 0 ? length : -1;
    }

    void update(Voice& v) {  // one step of the driver for one voice: its level, pitch and place
        if (v.phase == Voice::Off) return;
        const Track& t = tracks_[size_t(v.track)];
        switch (v.phase) {
            case Voice::Attack:
                v.envelope = v.envelope * v.attack / 255;
                if (v.envelope == 0) v.phase = Voice::Decay;
                break;
            case Voice::Decay:
                v.envelope -= v.decay;
                if (v.envelope <= v.sustain) v.envelope = v.sustain, v.phase = Voice::Sustain;
                break;
            case Voice::Release:
                v.envelope -= v.release;
                if (v.envelope <= -723 * 128) v.phase = Voice::Off;
                break;
            default: break;
        }
        double wobble = 0;
        if (v.lfo_wait > 0) {
            v.lfo_wait--;
        } else if (t.mod_depth) {
            wobble = std::sin(kTau * v.lfo / 32768) * 127 * t.mod_depth * t.mod_range / 16384;
            v.lfo = (v.lfo + (t.mod_speed << 6)) & 32767;
        }
        double total = (v.envelope >> 7) + level(v.velocity) + level(t.volume) + level(t.expression) + level(master_) + level(volume_);
        double pitch = (v.key - (v.tone.type == 1 ? v.tone.key : 69)) * 64 + double(t.bend) * t.bend_range / 2;
        double pan = v.pan + t.pan;
        if (v.sweep && v.sweep_at < v.sweep_length) {
            pitch += double(v.sweep) * (v.sweep_length - v.sweep_at) / v.sweep_length;
            if (!v.sweep_by_tick) v.sweep_at++;
        }
        if (t.mod_type == 0) pitch += wobble * 64;
        else if (t.mod_type == 1) total += wobble * 60;
        else pan += wobble * 64;
        pan = std::clamp(pan, 0.0, 127.0) / 127;
        const double loud = total <= -723 || v.phase == Voice::Off ? 0 : std::pow(10.0, std::min(total, 0.0) / 200);
        v.left = float(loud * (1 - pan)), v.right = float(loud * pan);
        v.step = (v.tone.type == 1 ? v.wave->rate : 440.0 * 8) * std::exp2(pitch / 768) / kMusicRate;
    }

    static float next_sample(Voice& v) {
        if (v.tone.type == 1) {
            const std::vector<float>& p = v.wave->pcm;
            size_t i = size_t(v.position);
            if (i >= p.size()) {
                if (!v.wave->loop) return v.phase = Voice::Off, 0.f;
                const double loop = double(p.size() - v.wave->loop_start);
                v.position = double(v.wave->loop_start) + std::fmod(v.position - double(p.size()), loop);
                i = std::min(size_t(v.position), p.size() - 1);
            }
            const float a = p[i], b = i + 1 < p.size() ? p[i + 1] : v.wave->loop ? p[v.wave->loop_start] : 0.f;
            const float s = a + (b - a) * float(v.position - double(i));
            v.position += v.step;
            return s;
        }
        if (v.tone.type == 2) {  // low for 7 - duty eighths, then high
            const int duty = int(v.tone.wave & 7);
            const float s = duty < 7 && int(v.position) % 8 >= 7 - duty ? 1.f : -1.f;
            v.position = std::fmod(v.position + v.step, 8.0);
            return s;
        }
        for (v.position += v.step; v.position >= 1; v.position -= 1) {
            const bool bit = v.noise & 1;
            v.noise >>= 1;
            if (bit) v.noise ^= 0x6000;
            v.noise_value = bit ? -1.f : 1.f;
        }
        return v.noise_value;
    }

    void mix(Song& song, size_t until) {
        const size_t n = until > song.frames() ? until - song.frames() : 0;
        mixed_.assign(n * 2, 0.f);
        for (Voice& v : voices_) {
            if (v.phase == Voice::Off) continue;
            const float dl = (v.left - v.left_now) / 32, dr = (v.right - v.right_now) / 32;  // (no clicks at a step)
            for (size_t i = 0; i < n; i++) {
                if (i < 32) v.left_now += dl, v.right_now += dr;
                const float s = next_sample(v);
                if (v.phase == Voice::Off) break;
                mixed_[i * 2] += s * v.left_now, mixed_[i * 2 + 1] += s * v.right_now;
            }
        }
        for (const float s : mixed_) song.samples.push_back(int16_t(std::clamp(s * 0.5f, -1.f, 1.f) * 32767.f));
    }

    std::vector<NoteEvent>* notes_;
    Bytes seq_, bank_;
    std::array<Bytes, 4> waves_;
    std::map<std::pair<uint32_t, uint32_t>, std::shared_ptr<const Wave>> decoded_;
    std::array<Track, 16> tracks_;
    std::array<Voice, 16> voices_;
    std::array<int, 32> variables_;
    std::vector<float> mixed_;
    std::map<std::pair<int, size_t>, size_t> jumps_;  // a track's jumps back: where from, the song's frame the first time
    size_t base_ = 0, now_ = 0, loop_from_ = 0;
    int tempo_ = 120, tempo_count_ = 0, master_ = 127, volume_ = 127;
    unsigned age_ = 0;
    uint32_t seed_ = 0x12345678;
    bool looped_ = false;
};

void put(Bytes& b, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++) b.push_back(uint8_t(v >> (8 * i)));
}
void put(Bytes& b, const char* four) { b.insert(b.end(), four, four + 4); }

}  // namespace

bool render_sequence(const fs::path& rom, int number, Song& out, std::string& error, const Progress& progress,
                     std::vector<NoteEvent>* notes) {
    try {
        const Rom file(rom);
        const Archive archive(file);
        out = Player(archive, number, notes).play(progress);
        if (out.frames() < size_t(kMusicRate)) throw Bad("the sequence is empty");
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool render_archive_sequence(const fs::path& rom, int archive, int entry, Song& out, std::string& error,
                             std::vector<NoteEvent>* notes) {
    try {
        const Rom file(rom);
        const Archive sounds(file);
        // Four seconds at most: an effect that loops for ever is not a launcher sound.
        out = Player(sounds, archive, entry, notes).play({}, size_t(kMusicRate) * 4);
        while (out.frames() && std::abs(int(out.samples[out.samples.size() - 2])) <= 64 &&
               std::abs(int(out.samples.back())) <= 64)
            out.samples.resize(out.samples.size() - 2);
        if (!out.frames()) throw Bad("the sound is empty");
        out.loop_start = 0;
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

bool render_short_sequence(const fs::path& rom, int number, Song& out, std::string& error) {
    try {
        const Rom file(rom);
        const Archive archive(file);
        // Six seconds of rope: a jingle that ends returns as soon as it has rung out, and one
        // that never ends is cut below rather than played for ever.
        out = Player(archive, number, nullptr).play({}, size_t(kMusicRate) * 6);
        while (out.frames() && std::abs(int(out.samples[out.samples.size() - 2])) <= 64 &&
               std::abs(int(out.samples.back())) <= 64)
            out.samples.resize(out.samples.size() - 2);
        const size_t longest = size_t(kMusicRate) * 9 / 2;  // 4.5 s, the launch wait's cap
        if (out.frames() > longest) {
            out.samples.resize(longest * 2);
            const size_t fade = size_t(kMusicRate) / 20;  // 50 ms, so the cut does not click
            for (size_t i = longest - fade; i < longest; i++)
                for (size_t c = 0; c < 2; c++)
                    out.samples[i * 2 + c] =
                        int16_t(out.samples[i * 2 + c] * double(longest - i) / double(fade));
        }
        if (!out.frames()) throw Bad("the sound is empty");
        out.loop_start = 0;
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

// RIFF: fmt, a "tag " chunk of this program's own, smpl (the loop), data.
bool write_wav(const fs::path& path, const Song& song, const std::string& tag, std::string& error) {
    const uint32_t bytes = uint32_t(song.samples.size() * 2);
    std::string padded = tag;
    if (padded.size() & 1) padded += ' ';
    Bytes h;
    put(h, "RIFF"), put(h, uint32_t(4 + 24 + 8 + padded.size() + 68 + 8 + bytes), 4), put(h, "WAVE");
    put(h, "fmt "), put(h, 16, 4), put(h, 1, 2), put(h, 2, 2), put(h, kMusicRate, 4), put(h, kMusicRate * 4, 4);
    put(h, 4, 2), put(h, 16, 2);
    put(h, "tag "), put(h, uint32_t(tag.size()), 4), h.insert(h.end(), padded.begin(), padded.end());
    put(h, "smpl"), put(h, 60, 4);
    for (const uint32_t v : {0u, 0u, uint32_t(1000000000 / kMusicRate), 60u, 0u, 0u, 0u, 1u, 0u}) put(h, v, 4);
    for (const uint32_t v : {0u, 0u, uint32_t(song.loop_start), uint32_t(song.frames() - 1), 0u, 0u}) put(h, v, 4);
    put(h, "data"), put(h, bytes, 4);

    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const fs::path part = path.string() + ".part";
    std::FILE* f = std::fopen(part.string().c_str(), "wb");
    if (!f) return error = "cannot write to " + path.parent_path().string(), false;
    bool ok = std::fwrite(h.data(), 1, h.size(), f) == h.size();
    ok = ok && std::fwrite(song.samples.data(), 2, song.samples.size(), f) == song.samples.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) {
        fs::remove(path, ec);  // (Horizon does not rename over a file)
        fs::rename(part, path, ec);
        ok = !ec;
    }
    if (!ok) fs::remove(part, ec), error = "the card is full, or cannot be written";
    return ok;
}

bool read_wav(const fs::path& path, WavInfo& info) {
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> f(std::fopen(path.string().c_str(), "rb"), std::fclose);
    if (!f) return false;
    Bytes b(12);
    info = {};
    if (std::fread(b.data(), 1, 12, f.get()) != 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(&b[8], "WAVE", 4))
        return false;
    bool format = false;
    for (b.resize(8); std::fread(b.data(), 1, 8, f.get()) == 8; b.resize(8)) {
        const std::string id(b.begin(), b.begin() + 4);
        const uint32_t n = u32(b, 4);
        if (id == "data") {
            info.data = std::ftell(f.get()), info.frames = format ? n / (2u * info.channels) : 0;
            std::fseek(f.get(), 0, SEEK_END);
            return format && info.loop_start < info.frames && std::ftell(f.get()) >= info.data + long(n);
        }
        if (n > 4096) {  // (a picture, notes)
            if (n > 0x7FFFFFFE || std::fseek(f.get(), long(n + (n & 1)), SEEK_CUR) != 0) return false;
            continue;
        }
        b.resize(n + (n & 1));
        if (std::fread(b.data(), 1, b.size(), f.get()) != b.size()) return false;
        if (id == "tag ") info.tag.assign(b.begin(), b.begin() + std::ptrdiff_t(n));
        if (id == "smpl" && n >= 60) info.loop_start = u32(b, 44);
        if (id == "fmt ") {
            if (n < 16) return false;
            info.channels = u16(b, 2), info.rate = u32(b, 4);
            const bool pcm = u16(b, 0) == 1 || (u16(b, 0) == 0xFFFE && n >= 26 && u16(b, 24) == 1);
            format = pcm && info.channels >= 1 && info.channels <= 2 && info.rate >= 8000 && info.rate <= 192000 && u16(b, 14) == 16;
        }
    }
    return false;
}

}  // namespace gateway
