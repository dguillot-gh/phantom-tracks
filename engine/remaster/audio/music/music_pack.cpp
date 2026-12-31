// SPDX-License-Identifier: GPL-3.0-or-later
#include "music_pack.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

#include "rom_songs.h"
#include "sound_archive.h"
#include "wav_adpcm.h"

namespace pt::remaster::audio {
namespace {

bool seekTo(std::FILE* f, int64_t at) {
#ifdef _WIN32
    return _fseeki64(f, at, SEEK_SET) == 0;
#else
    return fseeko(f, off_t(at), SEEK_SET) == 0;
#endif
}
uint32_t get(const uint8_t* p, uint32_t bytes) {
    uint32_t v = 0;
    for (uint32_t i = 0; i < bytes; i++) v |= uint32_t(p[i]) << (8 * i);
    return v;
}

struct Line {
    bool hasLoop = false, loops = true;
    int64_t from = 0, to = 0;
    float gain = 1;
};

void readNotes(const std::filesystem::path& file, std::map<uint32_t, Line>& lines, float& all,
               std::vector<std::string>& problems) {
    std::ifstream f(file);
    std::string text;
    for (int n = 1; std::getline(f, text); n++) {
        if (n == 1 && text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
        std::istringstream in(text.substr(0, text.find('#')));
        std::string word;
        Line line;
        long number = -1;
        bool bad = false, any = false;
        while (in >> word) {
            any = true;
            long long a = 0, b = 0;
            char rest = 0;
            float percent = 0;
            if (std::sscanf(word.c_str(), "volume=%f%c", &percent, &rest) == 1 && std::isfinite(percent)) {
                line.gain = std::clamp(percent, 0.0f, 400.0f) / 100;
            } else if (word == "loop=no") {
                line.hasLoop = true, line.loops = false;
            } else if (std::sscanf(word.c_str(), "loop=%lld-%lld%c", &a, &b, &rest) == 2 && a >= 0 && b > a) {
                line.hasLoop = true, line.from = a, line.to = b;
            } else if (number < 0 && std::sscanf(word.c_str(), "%lld%c", &a, &rest) == 1 && a >= 0 && a < 0x10000) {
                number = long(a);
            } else {
                bad = true;
            }
        }
        if (!any) continue;
        if (bad || (number < 0 && line.hasLoop)) problems.push_back("music.txt line " + std::to_string(n) + " is not understood");
        else if (number < 0) all = line.gain;
        else lines[uint32_t(number)] = line;
    }
}

}  // namespace

WavReader::~WavReader() {
    if (file_) std::fclose(file_);
}

bool WavReader::open(const std::filesystem::path& path, std::string& error) {
    const auto bad = [&](const char* why) { return error = why, false; };
    file_ = openFile(path);
    if (!file_) return bad("could not be opened");
    std::error_code ec;
    const int64_t size = int64_t(std::filesystem::file_size(path, ec));
    uint8_t b[64];
    if (ec || std::fread(b, 1, 12, file_) != 12 || std::memcmp(b, "RIFF", 4) || std::memcmp(b + 8, "WAVE", 4))
        return bad("not a WAV file");
    uint32_t tag = 0, bits = 0;
    int64_t length = 0, said = -1;
    for (int64_t at = 12; at + 8 <= size;) {
        if (!seekTo(file_, at) || std::fread(b, 1, 8, file_) != 8) break;
        const uint32_t chunk = get(b + 4, 4);
        const auto is = [&](const char* id) { return std::memcmp(b, id, 4) == 0; };
        if (is("data")) {
            data_ = at + 8, length = std::min<int64_t>(chunk, size - data_);
        } else if (is("fmt ") && chunk >= 16) {
            const size_t got = std::fread(b, 1, std::min<size_t>(chunk, 40), file_);
            if (got < 16) break;
            tag = get(b, 2), channels_ = get(b + 2, 2), rate = get(b + 4, 4), bits = get(b + 14, 2), block_ = get(b + 12, 2);
            if (tag == 0xFFFE && got >= 26) tag = get(b + 24, 2);
        } else if (is("fact") && chunk >= 4 && std::fread(b, 1, 4, file_) == 4) {
            said = get(b, 4);
        } else if (is("smpl") && chunk >= 60 && std::fread(b, 1, 60, file_) == 60 && get(b + 28, 4)) {
            loopStart = get(b + 44, 4), loopEnd = int64_t(get(b + 48, 4)) + 1;
        } else if (is("ptmk") && chunk >= 12 && std::fread(b, 1, 12, file_) == 12) {
            wider = std::clamp(float(int32_t(get(b + 8, 4))) / 1000, -6.0f, 6.0f);
        }
        at += 8 + int64_t(chunk) + (chunk & 1);
    }
    packed_ = tag == 0x11 && bits == 4 && channels_ && channels_ <= 2 && block_ % (4 * channels_) == 0 && block_ >= 8 * channels_;
    real_ = tag == 3 && bits == 32;
    if ((!real_ && !packed_ && !(tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32))) || !channels_ || channels_ > 8 ||
        rate < 8000 || rate > 192000)
        return bad("a kind of WAV not read here (8, 16, 24 or 32 bits or IMA ADPCM, 8 to 192 kHz)");
    bytes_ = bits / 8;
    frames = packed_ ? length / block_ * adpcmFrames(block_, channels_) : length / (int64_t(bytes_) * channels_);
    if (packed_ && said >= 0) frames = std::min(frames, said);
    if (!data_ || frames < 2) return bad("no sound in it");
    return true;
}

// The blocks around it, each from its start.
void WavReader::unpack(int64_t at, int16_t* out, size_t count) {
    const uint32_t each = adpcmFrames(block_, channels_), group = channels_ * 4, right = channels_ > 1 ? 1 : 0;
    while (count) {
        const int64_t block = at < 0 ? -1 : at / each;
        const size_t skip = at < 0 ? 0 : size_t(at % each), run = std::min<size_t>(count, each - skip);
        if (at < 0 || at >= frames) {
            std::fill(out, out + count * 2, int16_t(0));
            return;
        }
        if (block != at_) {
            buffer_.assign(block_, 0), unpacked_.resize(size_t(each) * 2);
            at_ = block;
            if (!seekTo(file_, data_ + block * block_) || std::fread(buffer_.data(), 1, block_, file_) != block_)
                buffer_.assign(block_, 0), at_ = -1;
            for (uint32_t s = 0; s <= right; s++) {
                const uint8_t* p = buffer_.data() + s * 4;
                AdpcmState a{int16_t(get(p, 2)), std::min<int>(p[2], 88)};
                unpacked_[s] = int16_t(a.value);
                for (uint32_t i = 0; i + 1 < each; i++)
                    unpacked_[(i + 1) * 2 + s] = int16_t(a.step(p[group + i / 8 * group + i % 8 / 2] >> (i & 1 ? 4 : 0) & 15, -32768));
            }
            if (!right)
                for (uint32_t i = 0; i < each; i++) unpacked_[i * 2 + 1] = unpacked_[i * 2];
        }
        const size_t there = size_t(std::min<int64_t>(int64_t(run), frames - at));
        std::copy_n(unpacked_.begin() + std::ptrdiff_t(skip * 2), there * 2, out);
        out += there * 2, count -= there, at += int64_t(there);
    }
}

void WavReader::read(int64_t at, int16_t* out, size_t count) {
    if (packed_) return unpack(at, out, count);
    const size_t frame = size_t(bytes_) * channels_;
    const size_t there = at < 0 || at >= frames ? 0 : size_t(std::min<int64_t>(int64_t(count), frames - at));
    size_t got = 0;
    if (there) {
        buffer_.resize(there * frame);
        if (at == at_ || seekTo(file_, data_ + at * int64_t(frame))) got = std::fread(buffer_.data(), frame, there, file_);
        at_ = got == there ? at + int64_t(got) : -1;
    }
    const uint32_t right = channels_ > 1 ? bytes_ : 0;
    for (size_t i = 0; i < got; i++)
        for (uint32_t side = 0; side < 2; side++) {
            const uint8_t* p = buffer_.data() + i * frame + side * right;
            int16_t& to = out[i * 2 + side];
            if (real_) {
                float v;
                std::memcpy(&v, p, 4);
                to = int16_t(std::lround(std::clamp(std::isfinite(v) ? v : 0.0f, -1.0f, 1.0f) * 32767));
            } else {
                to = bytes_ == 1 ? int16_t((int(p[0]) - 128) * 256) : int16_t(get(p + bytes_ - 2, 2));
            }
        }
    std::fill(out + got * 2, out + count * 2, int16_t(0));
}

std::shared_ptr<const MusicPack> MusicPack::open(const std::filesystem::path& folder, std::span<const uint8_t> rom, int64_t only) {
    auto pack = std::make_shared<MusicPack>();
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        pack->problems.push_back("the folder is not there");
        return pack;
    }
    std::map<uint32_t, Line> lines;
    float all = 1;
    readNotes(folder / "music.txt", lines, all, pack->problems);

    std::map<uint32_t, std::map<uint32_t, std::filesystem::path>> files;  // song's number, tracks (0: the others)
    for (auto it = std::filesystem::directory_iterator(folder, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const auto u8 = it->path().filename().u8string();
        const std::string name(u8.begin(), u8.end());
        std::string end = name.size() > 4 ? name.substr(name.size() - 4) : std::string();
        for (char& c : end) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
        if (end != ".wav") continue;
        size_t digits = 0;
        while (digits < name.size() && name[digits] >= '0' && name[digits] <= '9') digits++;
        if (!digits || digits > 5) {
            pack->problems.push_back(name + ": its name has to start with the song's number");
            continue;
        }
        if (only >= 0 && std::atoi(name.c_str()) != only) continue;
        uint32_t tracks = 0;
        bool wrong = false;
        for (size_t i = digits; i < name.size() && name[i] == (i == digits ? '+' : '.');) {
            size_t end_of = i + 1;
            while (end_of < name.size() && name[end_of] >= '0' && name[end_of] <= '9') end_of++;
            if (const size_t digits_of = end_of - i - 1; digits_of) {
                const int track = digits_of < 3 ? std::atoi(name.c_str() + i + 1) : 16;
                if (track < 16) tracks |= 1u << track;
                else wrong = true;
            }
            i = end_of;
        }
        if (wrong || (!tracks && name[digits] == '+')) {
            pack->problems.push_back(name + ": after the + come numbers of tracks, 0 to 15, with dots between them");
            continue;
        }
        auto& song = files[uint32_t(std::atoi(name.substr(0, digits).c_str()))];
        bool twice = song.count(tracks) != 0;
        for (const auto& [others, path] : song) twice = twice || (others & tracks);
        if (twice || song.size() >= kSongFiles) {
            pack->problems.push_back(name + (twice ? ": another file is for the same" : ": too many files for one song"));
            continue;
        }
        song.emplace(tracks, it->path());
    }

    std::unordered_map<uint32_t, bool> used;
    for (const auto& [hash, song] : romSongs(rom))
        for (const uint32_t n : song.numbers) {
            const auto found = files.find(n);
            if (found == files.end()) continue;
            used[n] = true;
            if (pack->songs.count(hash)) continue;  // (another number of the same song has a file)
            uint32_t taken = 0;
            for (const auto& [tracks, path] : found->second) taken |= tracks;
            const auto note = lines.find(n);
            std::string error;
            std::vector<std::shared_ptr<PackSong>> parts;
            for (const auto& [tracks, path] : found->second) {
                auto s = std::make_shared<PackSong>();
                WavReader wav;
                if (wav.open(path, error)) {
                    s->file = path, s->number = n, s->rate = wav.rate, s->frames = wav.frames;
                    s->tracks = tracks ? tracks : 0xFFFF & ~taken;
                    s->volume = song.volume ? song.volume : 127;
                    s->gain = all * (note == lines.end() ? 1 : note->second.gain);
                    s->wider = wav.wider;
                    s->loopStart = 0, s->loopEnd = wav.frames;
                    if (note != lines.end() && note->second.hasLoop) {
                        s->loops = note->second.loops;
                        if (s->loops) s->loopStart = note->second.from, s->loopEnd = note->second.to;
                    } else if (wav.loopStart >= 0) {
                        s->loopStart = wav.loopStart, s->loopEnd = wav.loopEnd;
                    }
                    // (a loop shorter than a hundredth of a second is a mistake, not music)
                    if (s->loopEnd > s->frames || s->loopEnd - s->loopStart < int64_t(s->rate / 100))
                        error = "its loop is not in it";
                }
                if (!error.empty()) break;
                s->head.resize(size_t(std::min<int64_t>(s->frames, s->rate / 2)) * 2);
                wav.read(0, s->head.data(), s->head.size() / 2);
                parts.push_back(std::move(s));
            }
            if (!error.empty()) {  // (all of a song's files, or none)
                pack->problems.push_back(std::to_string(n) + ": " + error);
                continue;
            }
            if (adpcmVersion(parts[0]->file)) {
                auto notes = std::make_shared<SongNotes>();
                if (notes->read(SoundArchive(rom).file(SoundArchive::Sequence, n))) {
                    notes->notes = {}, notes->states = {};
                    parts[0]->notes = std::move(notes);
                }
            }
            parts[0]->layers.assign(parts.begin() + 1, parts.end());
            pack->songs[hash] = std::move(parts[0]);
        }
    for (const auto& [n, file] : files)
        if (!used.count(n)) pack->problems.push_back(std::to_string(n) + ": the game has no song with this number");
    return pack;
}

}  // namespace pt::remaster::audio
