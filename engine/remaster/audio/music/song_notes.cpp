// SPDX-License-Identifier: GPL-3.0-or-later
#include "song_notes.h"

#include <algorithm>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace pt::remaster::audio {
namespace {

constexpr int32_t kLongest = 48 * 2400;  // ticks: far past any song
constexpr uint32_t kMostCommands = 2'000'000;

struct Track {
    bool open = false, over = false;
    uint32_t at = 0;
    int32_t wait = 0;
    std::vector<uint32_t> calls;
    std::vector<std::pair<uint32_t, uint32_t>> repeats;  // where to, how often still (0: for ever)
    SongNote now;      // what a note takes from its track when it starts...
    TrackState state;  // ...and what goes on changing it
    int transpose = 0, bend = 0, bendRange = 2;
    bool noteWaits = true, condition = true;
};

}  // namespace

bool SongNotes::read(Bytes file) {
    const auto bad = [&](const char* what) { return why = what, false; };
    if (readLittle(file, 0, 4) != 0x51455353) return bad("not a sequence");  // "SSEQ"
    const uint32_t base = readLittle(file, 0x18, 4);
    if (base >= file.size()) return bad("not a sequence");
    const Bytes b = file.subspan(base);

    std::array<Track, 16> tracks;
    std::array<int16_t, 32> variables;
    variables.fill(-1);
    uint32_t compared = 0;  // the variables the song looks at (its loop has come round only when they are the same)
    uint32_t random = 0x12345678, commands = 0;
    std::unordered_map<uint64_t, int32_t> been;  // everything that decides what comes next -> when it was so
    been.reserve(1 << 15);
    tracks[0].open = true;
    tempos_ = {{0, 0, 120}};

    for (int32_t tick = 0; tick < kLongest; tick++) {
        bool any = false;
        for (uint32_t n = 0; n < tracks.size(); n++) {
            Track& t = tracks[n];
            if (!t.open || t.over) continue;
            any = true;
            if (t.wait > 0 && --t.wait > 0) continue;
            bool changed = false;
            while (!t.wait && !t.over) {
                if (++commands > kMostCommands || t.at >= b.size()) return bad("its commands run astray");
                const auto byte = [&]() -> uint32_t { return t.at < b.size() ? b[t.at++] : 0xFF; };
                const auto fixed = [&](uint32_t bytes) { return readLittle(b, std::exchange(t.at, t.at + bytes), bytes); };
                const auto length = [&] {
                    uint32_t v = 0, c;
                    do c = byte(), v = v << 7 | (c & 127);
                    while (c & 128 && v < 1u << 24);
                    return v;
                };
                uint32_t c = byte();
                bool runs = true;
                enum { Own, Random, Variable } last = Own;  // where the command's last number comes from
                if (c == 0xA2) runs = t.condition, c = byte();
                if (c == 0xA0) last = Random, c = byte();
                else if (c == 0xA1) last = Variable, c = byte();
                const auto number = [&](uint32_t bytes) -> int32_t {  // bytes 0: of any length
                    if (last == Random) {
                        const int32_t low = int16_t(fixed(2)), high = int16_t(fixed(2));
                        random = random * 1664525 + 1013904223;
                        return low + int32_t((uint64_t(random >> 16) * uint64_t(uint32_t(high - low + 1))) >> 16);
                    }
                    if (last == Variable) {
                        const uint32_t which = byte() & 31;
                        return compared |= 1u << which, variables[which];
                    }
                    return int32_t(bytes ? fixed(bytes) : length());
                };

                if (c < 0x80) {
                    const uint32_t velocity = byte();
                    const int32_t ticks = number(0);
                    if (!runs) continue;
                    if (ticks <= 0) return bad("a note without an end");
                    SongNote note = t.now;
                    note.tick = tick, note.length = ticks, note.track = uint8_t(n), note.velocity = uint8_t(velocity & 127);
                    note.key = uint8_t(std::clamp(int(c) + t.transpose, 0, 127));
                    notes.push_back(note);
                    if (t.noteWaits) t.wait = ticks;
                } else if (c == 0x80) {
                    const int32_t ticks = number(0);
                    if (runs) t.wait = std::max(ticks, 0);
                } else if (c == 0x81) {
                    const int32_t v = number(0);
                    if (runs) t.now.program = uint16_t(v & 0x7FFF);
                } else if (c == 0x93) {
                    const uint32_t which = byte(), to = fixed(3);
                    if (runs && which < 16 && !tracks[which].open) tracks[which].open = true, tracks[which].at = to;
                } else if (c == 0x94) {
                    const uint32_t to = fixed(3);
                    if (runs) t.at = to;
                } else if (c == 0x95) {
                    const uint32_t to = fixed(3);
                    if (!runs) continue;
                    if (t.calls.size() >= 8) return bad("its commands run astray");
                    t.calls.push_back(t.at), t.at = to;
                } else if (c == 0xFD) {
                    if (runs && !t.calls.empty()) t.at = t.calls.back(), t.calls.pop_back();
                } else if (c == 0xD4) {
                    const int32_t times = number(1);
                    if (runs) t.repeats.push_back({t.at, uint32_t(times)});
                } else if (c == 0xFC) {
                    if (!runs || t.repeats.empty()) continue;
                    auto& [to, left] = t.repeats.back();
                    if (left && !--left) t.repeats.pop_back();
                    else t.at = to;
                } else if (c == 0xFE) {
                    fixed(2);
                } else if (c == 0xFF) {
                    if (runs) t.over = true;
                } else if (c >= 0xB0 && c <= 0xBD) {
                    const uint32_t which = byte() & 31;
                    const int32_t v = number(2), value = int16_t(v);
                    if (!runs) continue;
                    int16_t& x = variables[which];
                    if (c >= 0xB8 && which) compared |= 1u << which;  // (0: the game's, for where to start)
                    switch (c) {
                        case 0xB0: x = int16_t(value); break;
                        case 0xB1: x = int16_t(x + value); break;
                        case 0xB2: x = int16_t(x - value); break;
                        case 0xB3: x = int16_t(x * value); break;
                        case 0xB4: x = value ? int16_t(x / value) : x; break;
                        case 0xB8: t.condition = x == value; break;
                        case 0xB9: t.condition = x >= value; break;
                        case 0xBA: t.condition = x > value; break;
                        case 0xBB: t.condition = x <= value; break;
                        case 0xBC: t.condition = x < value; break;
                        case 0xBD: t.condition = x != value; break;
                        default: return bad("an unknown command");
                    }
                } else if (c >= 0xC0 && c < 0xE0) {
                    const int32_t v = number(1) & 0xFF;
                    if (!runs) continue;
                    switch (c) {
                        case 0xC0: t.state.pan = uint8_t(v), changed = true; break;
                        case 0xC1: t.state.volume = uint8_t(v), changed = true; break;
                        case 0xC2: volumes.push_back({tick, uint8_t(v & 127)}); break;
                        case 0xC3: t.transpose = int8_t(v); break;
                        case 0xC4: case 0xC5:
                            (c == 0xC4 ? t.bend : t.bendRange) = c == 0xC4 ? int8_t(v) : v;
                            t.state.bend = float(t.bend * t.bendRange) / 128, changed = true;
                            break;
                        case 0xC7: t.noteWaits = v != 0; break;
                        case 0xC8: if (v) return bad("it ties notes together"); break;
                        case 0xCA: t.now.depth = uint8_t(v); break;
                        case 0xCB: t.now.speed = uint8_t(v); break;
                        case 0xCC: t.now.shape = uint8_t(v); break;
                        case 0xCD: t.now.range = uint8_t(v); break;
                        case 0xCE: if (v) return bad("it slides between notes"); break;
                        case 0xD0: case 0xD1: case 0xD2: case 0xD3: t.now.envelope[c - 0xD0] = int16_t(v); break;
                        case 0xD5: t.state.expression = uint8_t(v), changed = true; break;
                        default: break;  // (priority, and what only the switched-off things above use)
                    }
                } else if (c >= 0xE0 && c < 0xF0) {
                    const int32_t v = number(2);
                    if (!runs) continue;
                    if (c == 0xE0) t.now.delay = uint16_t(v);
                    else if (c == 0xE1) {
                        const Tempo& had = tempos_.back();
                        const double at = had.seconds + (tick - had.tick) * 60.0 / (had.beats * 48.0);
                        tempos_.push_back({tick, at, uint16_t(std::clamp(v, 1, 1023))});
                    } else if (c == 0xE3 && int16_t(v)) return bad("it slides between notes");
                } else {
                    return bad("an unknown command");
                }
            }
            if (changed) t.state.tick = tick, states[n].push_back(t.state);
            if (t.wait) marks_.push_back({t.at, tick + t.wait, uint8_t(n)});
        }
        if (!any) {
            end = tick;
            break;
        }
        // The first moment that is exactly like an earlier one: the song has come round.
        uint64_t now = 1469598103934665603ull;
        const auto add = [&](uint64_t v) { now = (now ^ v) * 1099511628211ull; };
        add(tempos_.back().beats), add(volumes.empty() ? 127 : volumes.back().volume);
        for (const Track& t : tracks) {
            add(t.open | uint64_t(t.over) << 1 | uint64_t(t.condition) << 2);
            if (!t.open || t.over) continue;
            add(t.at), add(uint32_t(t.wait));
            const SongNote& n = t.now;  // (what the song set and never sets back sounds in its second round, not in its first)
            add(uint64_t(n.program) << 32 | uint32_t(n.depth) << 24 | uint32_t(n.speed) << 16 | uint32_t(n.range) << 8 | n.shape);
            add(uint64_t(n.delay) << 32 | uint32_t(t.state.volume) << 16 | uint32_t(t.state.expression) << 8 | t.state.pan);
            for (const int16_t v : n.envelope) add(uint16_t(v));
            add(uint64_t(uint8_t(t.transpose)) << 24 | uint32_t(uint8_t(t.bend)) << 16 | uint32_t(t.bendRange) << 8 | t.noteWaits);
            for (const uint32_t to : t.calls) add(to);
            for (const auto& [to, left] : t.repeats) add(uint64_t(to) << 32 | left);
        }
        for (uint32_t i = 0; i < 32; i++)
            if (compared >> i & 1) add(uint64_t(i) << 32 | uint16_t(variables[i]));
        if (const auto [was, fresh] = been.emplace(now, tick); !fresh) {
            loops = true, loopStart = was->second + 1, end = tick + 1;
            break;
        }
    }
    if (!end) return bad("it has no end");
    std::erase_if(notes, [&](const SongNote& n) { return n.tick >= end; });
    for (auto& list : states) {
        std::erase_if(list, [&](const TrackState& s) { return s.tick >= end; });
        if (list.empty() || list[0].tick) list.insert(list.begin(), TrackState{});
    }
    std::erase_if(volumes, [&](const SongVolume& v) { return v.tick >= end; });
    std::erase_if(marks_, [&](const Mark& m) { return m.tick > end; });
    if (notes.empty()) return bad("it has no notes");
    std::sort(marks_.begin(), marks_.end(), [](const Mark& x, const Mark& y) {
        return std::tie(x.track, x.offset, x.tick) < std::tie(y.track, y.offset, y.tick);
    });
    return true;
}

double SongNotes::seconds(double tick) const {
    size_t i = tempos_.size();
    while (i > 1 && tempos_[i - 1].tick > tick) i--;
    const Tempo& t = tempos_[i - 1];
    return t.seconds + (tick - t.tick) * 60.0 / (t.beats * 48.0);
}

double SongNotes::secondsAt(const std::array<uint32_t, 16>& positions, const std::array<int32_t, 16>& waits,
                            uint32_t tracks) const {
    std::map<int32_t, int> votes;  // (a repeated phrase is at several times: the one most tracks agree on)
    for (uint8_t t = 0; t < 16; t++) {
        if (!(tracks >> t & 1)) continue;
        auto it = std::lower_bound(marks_.begin(), marks_.end(), std::pair(t, positions[t]), [](const Mark& m, const auto& v) {
            return std::pair(m.track, m.offset) < v;
        });
        int32_t had = -1;
        for (; it != marks_.end() && it->track == t && it->offset == positions[t]; ++it)
            if (const int32_t tick = it->tick - waits[t]; tick >= 0 && tick != had) votes[tick]++, had = tick;
    }
    int32_t best = -1;
    int most = 0;
    for (const auto& [tick, n] : votes)
        if (n > most) best = tick, most = n;
    return best < 0 ? -1 : seconds(best);
}

}  // namespace pt::remaster::audio
