// The player's own music (engine/remaster/audio/music, engine/runtime/src/sound_driver.hpp) without a game: the songs
// of a made-up ROM, a pack of WAV files, playing them, and the sound driver's memory.
#undef NDEBUG  // (a Release test must still run the assertions)
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include <vector>

#include "music/music_player.h"
#include "music/rom_songs.h"
#include "sound_driver.hpp"

using namespace pt::remaster::audio;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<uint8_t>;
void put(Bytes& b, size_t at, uint32_t v, int n = 4) {
    if (b.size() < at + size_t(n)) b.resize(at + size_t(n));
    for (int i = 0; i < n; i++) b[at + size_t(i)] = uint8_t(v >> (8 * i));
}

Bytes sequence(uint8_t what) {
    Bytes b;
    put(b, 0, 0x51455353), put(b, 8, 0x40), put(b, 0x3C, 0);
    for (size_t i = 0x1C; i < 0x40; i++) b[i] = uint8_t(what + i);
    return b;
}

// Songs 0 and 2 are the same file, at volumes 40 and 100; 1 is not there; 3 is another.
Bytes rom() {
    const Bytes a = sequence(1), c = sequence(99);
    Bytes sdat(0x40);
    put(sdat, 0, 0x54414453);
    const size_t info = 0x40, list = 0x40, records = 0x60;
    put(sdat, 0x18, uint32_t(info)), put(sdat, 0x1C, 0x100);
    put(sdat, info + 8, uint32_t(list)), put(sdat, info + list, 4);
    const uint32_t at[4] = {uint32_t(records), 0, uint32_t(records + 12), uint32_t(records + 24)};
    const uint32_t file[4] = {0, 0, 0, 1}, volume[4] = {40, 0, 100, 127};
    for (int i = 0; i < 4; i++) {
        put(sdat, info + list + 4 + size_t(i) * 4, at[i]);
        if (at[i]) put(sdat, info + at[i], file[i]), put(sdat, info + at[i] + 6, volume[i], 1);
    }
    const size_t fat = 0x140, one = 0x200, two = 0x240;
    put(sdat, 0x20, uint32_t(fat)), put(sdat, 0x24, 12 + 2 * 16);
    put(sdat, fat + 12, uint32_t(one)), put(sdat, fat + 16, 0x40), put(sdat, fat + 28, uint32_t(two)), put(sdat, fat + 32, 0x40);
    sdat.resize(0x280);
    std::copy(a.begin(), a.end(), sdat.begin() + one), std::copy(c.begin(), c.end(), sdat.begin() + two);
    Bytes r(0x400);
    put(r, 0x48, 0x200), put(r, 0x4C, 8), put(r, 0x200, 0x400), put(r, 0x204, uint32_t(0x400 + sdat.size()));
    r.insert(r.end(), sdat.begin(), sdat.end());
    return r;
}

// Frame i is value(i) on the left and its negative on the right.
void wav(const fs::path& p, int64_t frames, const std::function<double(int64_t)>& value, uint32_t rate = 48000, int bits = 16,
         int64_t from = -1, int64_t to = -1) {
    Bytes b;
    const uint32_t step = uint32_t(bits / 8), size = uint32_t(frames) * 2 * step;
    put(b, 0, 0x46464952), put(b, 4, 0), put(b, 8, 0x45564157), put(b, 12, 0x20746D66), put(b, 16, 16);
    put(b, 20, 1, 2), put(b, 22, 2, 2), put(b, 24, rate), put(b, 28, rate * 2 * step), put(b, 32, 2 * step, 2), put(b, 34, uint32_t(bits), 2);
    if (from >= 0) {
        const size_t at = b.size();
        put(b, at, 0x6C706D73), put(b, at + 4, 60), put(b, at + 8 + 28, 1), put(b, at + 8 + 44, uint32_t(from));
        put(b, at + 8 + 48, uint32_t(to - 1)), put(b, at + 8 + 56, 0);
    }
    put(b, b.size(), 0x61746164), put(b, b.size(), size);
    const size_t at = b.size();
    b.resize(at + size);
    for (int64_t i = 0; i < frames; i++)
        for (int side = 0; side < 2; side++) {
            const int64_t v = int64_t(std::lround(value(i) * (side ? -1 : 1) * double((1ll << (bits - 1)) - 1)));
            put(b, at + size_t(i * 2 + side) * step, uint32_t(v), int(step));
        }
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}

// A value that tells where in the file it is.
double place(int64_t i) { return double(i % 30000) / 32767; }
int64_t frame_of(float v) { return std::lround(double(v) * 32768 * 32767 / 32768.0); }

struct Player {
    MusicPlayer music;
    std::array<DriverPlayer, 16> players{};
    std::vector<float> out;
    int count_ = 0;
    // (a game's frame is slower than this; what is missed would be the test's haste, so it waits for the disk)
    void frames(int n, uint32_t size = 800, uint32_t rate = 48000) {
        for (int i = 0; i < n; i++) {
            music.update(players);
            out.assign(size * 2, 0);
            music.render(out.data(), size, 2, rate, 1);
            if (++count_ % 16 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

}  // namespace

int main() {
    const fs::path dir = fs::temp_directory_path() / ("own-music-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const Bytes game = rom();
    const uint64_t first = songHash(sequence(1)), other = songHash(sequence(99));

    {  // the ROM's songs
        const auto songs = romSongs(game);
        assert(songs.size() == 2);
        assert((songs.at(first).numbers == std::vector<uint32_t>{0, 2}) && songs.at(first).volume == 100);
        assert((songs.at(other).numbers == std::vector<uint32_t>{3}) && songs.at(other).volume == 127);
        assert(romSongs({}).empty() && romSongs(Bytes(0x100)).empty());
        for (size_t cut = 0; cut < game.size(); cut += 7) romSongs({game.data(), cut});  // (a broken ROM: no crash)
    }
    {  // names, formats, loops, notes and what is wrong with them
        wav(dir / "002 Sailing.WAV", 60000, place, 48000, 24, 1000, 50000);
        wav(dir / "3.wav", 40000, place);
        wav(dir / "77.wav", 40000, place);
        wav(dir / "theme.wav", 40000, place);
        std::ofstream(dir / "music.txt") << "\xEF\xBB\xBF# mine\nvolume=50\n3 loop=100-30000 volume=80 # half\n9 lop=1\n";
        const auto pack = MusicPack::open(dir, game);
        assert(pack->songs.size() == 2 && pack->problems.size() == 3);
        const PackSong& a = *pack->songs.at(first);
        assert(a.number == 2 && a.volume == 100 && a.loopStart == 1000 && a.loopEnd == 50000 && a.gain == 0.5f);
        assert(a.head.size() == 48000 && std::abs(a.head[2 * 500] - 500) <= 1 && std::abs(a.head[2 * 500 + 1] + 500) <= 1);
        const PackSong& b = *pack->songs.at(other);
        assert(b.loops && b.loopStart == 100 && b.loopEnd == 30000 && std::fabs(b.gain - 0.4f) < 1e-6f);
        assert(b.place(29999) == 29999 && b.place(30000) == 100 && b.place(30000 + 29900) == 100);

        std::ofstream(dir / "music.txt") << "3 loop=100-90000\n";
        assert(MusicPack::open(dir, game)->songs.size() == 1);  // (the loop is not in the file: the game's song plays)
        std::ofstream(dir / "3.wav") << "not a WAV file";
        std::ofstream(dir / "music.txt") << "";
        assert(MusicPack::open(dir, game)->songs.size() == 1);
        assert(MusicPack::open(dir / "nowhere", game)->songs.empty());
    }
    {  // a song starts at once, at its beginning, and runs through its loop without a seam or a missed sample
        wav(dir / "002 Sailing.WAV", 200000, [](int64_t i) { return place(i); }, 48000, 16, 30000, 180000);
        Player p;
        p.music.setPack(MusicPack::open(dir, game));
        p.players[5] = {first, false, false, 0};
        p.frames(1);
        assert(frame_of(p.out[2 * 10]) == 10 && frame_of(p.out[2 * 10 + 1]) == -10);
        int64_t at = 800;
        for (int i = 0; i < 500; i++) {  // (400000 samples: more than two loops)
            p.frames(1);
            for (int k = 0; k < 800; k += 37) {
                const int64_t want = p.music.pack()->songs.at(first)->place(at + k) % 30000;
                assert(std::llabs(frame_of(p.out[size_t(k) * 2]) - want) <= 1);
            }
            at += 800;
        }
        assert(p.music.missed == 0);

        // the game's volume, without a jump inside a frame
        p.players[5].decibels = -20;
        p.frames(1);
        const float early = p.out[2 * 5] / float(place(at + 5)), late = p.out[2 * 795] / float(place(at + 795));
        assert(early > 0.95f && late < 0.12f);
        p.frames(1), at += 1600;
        assert(std::fabs(p.out[2 * 400] / float(place(at - 400)) - 0.1f) < 0.01f);
        p.players[5].decibels = 0;
        p.frames(2), at += 1600;

        // pause: silence, and it goes on from there
        p.players[5].paused = true;
        p.frames(5);
        for (const float v : p.out) assert(v == 0);
        p.players[5].paused = false;
        p.frames(1);
        assert(std::llabs(frame_of(p.out[0]) - p.music.pack()->songs.at(first)->place(at) % 30000) <= 1);
        at += 800;

        // a state: another player goes on from the same place; one without a place starts the song again
        const auto places = p.music.places();
        assert(places.size() == 1 && places[0].player == 5 && places[0].song == first);
        p.frames(40);
        p.music.restore(places);
        p.frames(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        p.frames(1);
        assert(std::llabs(frame_of(p.out[0]) - p.music.pack()->songs.at(first)->place(at + 800) % 30000) <= 2);
        p.music.restore({});
        p.frames(1);
        assert(frame_of(p.out[2 * 10]) == 10);

        // stopped: gone within a tenth of a second, without a click
        p.frames(10);
        p.players[5] = {};
        p.frames(1);
        assert(p.out[2 * 100] != 0);
        p.frames(6);
        for (const float v : p.out) assert(v == 0);
        assert(!p.music.playing());
    }
    {  // two at once, each with its own volume; another song on the same player; a tail that rings out
        wav(dir / "002 Sailing.WAV", 48000 * 3, [](int64_t) { return 0.25; });
        wav(dir / "3.wav", 48000, [](int64_t) { return 0.5; });
        Player p;
        p.music.setPack(MusicPack::open(dir, game));
        p.players[1].song = first, p.players[2].song = other;
        p.frames(3);
        assert(std::fabs(p.out[800] - 0.75f) < 0.001f);
        p.players[1].decibels = -100;
        p.frames(2);
        assert(std::fabs(p.out[800] - 0.5f) < 0.001f);
        p.players[1] = {}, p.players[2].song = first;
        p.frames(8);
        assert(std::fabs(p.out[800] - 0.25f) < 0.001f);
        p.players[2] = {0, false, true, 0};  // (ended by itself)
        p.frames(30);
        assert(std::fabs(p.out[800] - 0.25f) < 0.001f && p.music.playing());
        p.frames(180);
        assert(!p.music.playing());
        // faded to nothing and stopped between two pieces of sound: it does not hang on
        p.players[2] = {first, false, false, 0};
        p.frames(3);
        p.players[2].decibels = -100;
        p.music.update(p.players);
        p.players[2] = {};
        p.frames(6);
        assert(!p.music.playing());
        // a song in several files: each goes with its own tracks, at the same place, also after a state
        fs::remove(dir / "music.txt");
        wav(dir / "3+0.4.9 melody.wav", 48000, [](int64_t i) { return i < 24000 ? 0.25 : 0.125; });
        p.music.setPack(MusicPack::open(dir, game));
        assert(p.music.pack()->songs.at(other)->tracks == (0xFFFF & ~0x211) &&
               p.music.pack()->songs.at(other)->layers.at(0)->tracks == 0x211);
        p.players[2] = {other, false, false, 0};
        p.frames(3);
        assert(std::fabs(p.out[800] - 0.75f) < 0.001f);
        p.players[2].tracks[0] = p.players[2].tracks[4] = p.players[2].tracks[9] = -3276.8f;  // (the melody goes)
        p.frames(2);
        assert(std::fabs(p.out[800] - 0.5f) < 0.001f);
        p.players[2].tracks[4] = 0;
        p.frames(2);
        assert(std::fabs(p.out[800] - 0.75f) < 0.001f);
        p.players[2].live = 0xFFFF & ~0x211;  // (its tracks are over: the file rings on)
        p.frames(2);
        assert(std::fabs(p.out[800] - 0.75f) < 0.001f);
        p.players[2].live = 0xFFFF;
        p.frames(26);
        assert(std::fabs(p.out[800] - 0.625f) < 0.001f);
        const auto two = p.music.places();
        assert(two.size() == 1);
        p.frames(30);
        p.music.restore(two);
        p.frames(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        p.frames(1);
        assert(std::fabs(p.out[800] - 0.625f) < 0.001f);
        p.players[2] = {};
        p.frames(6);
        assert(!p.music.playing());
        wav(dir / "3+9.wav", 48000, [](int64_t) { return 0.1; });
        wav(dir / "3+16.wav", 48000, [](int64_t) { return 0.1; });
        wav(dir / "3+x.wav", 48000, [](int64_t) { return 0.1; });
        assert(MusicPack::open(dir, game)->problems.size() >= 3);
        for (const char* name : {"3+0.4.9 melody.wav", "3+9.wav", "3+16.wav", "3+x.wav"}) fs::remove(dir / name);
        // a file at another rate, and output at 96 kHz
        wav(dir / "3.wav", 44100, [](int64_t i) { return 0.5 * std::sin(double(i) * 2 * 3.14159265358979 * 441 / 44100); }, 44100);
        p.music.setPack(MusicPack::open(dir, game));
        p.players[2] = {other, false, false, 0};
        p.frames(10, 1600, 96000);
        const double now = (9 * 1600 + 700) / 96000.0;
        assert(std::fabs(p.out[1400] - 0.5 * std::sin(now * 2 * 3.14159265358979 * 441)) < 0.002);
        // more channels: the first two
        std::vector<float> six(600);
        p.music.update(p.players), p.music.render(six.data(), 100, 6, 48000, 1);
        assert(six[6 * 50] != 0 && six[6 * 50 + 1] == -six[6 * 50] && six[6 * 50 + 2] == 0 && six[6 * 50 + 5] == 0);
        p.music.setPack(nullptr);
        assert(!p.music.playing());
    }
    {  // the sound driver's memory
        using D = ntr::SoundDriver;
        std::vector<uint8_t> wram(0x10000);
        D d(wram.data(), uint32_t(wram.size()));
        assert(!d.find());
        const size_t at = 0x7AE4, players = at + D::kPlayersAt, tracks = at + D::kTracksAt;
        for (uint32_t i = 0; i < 16; i++) wram[at + i * 0x54] = uint8_t(i), wram[players + i * 0x24 + 1] = uint8_t(i);
        assert(d.find() && !d.player(3).playing && d.channel_track(4) == -1);
        const auto half = [&](size_t a, int v) { wram[a] = uint8_t(v), wram[a + 1] = uint8_t(v >> 8); };
        const auto word = [&](size_t a, uint32_t v) { half(a, int(v & 0xFFFF)), half(a + 2, int(v >> 16)); };
        std::memset(&wram[players + 3 * 0x24 + 8], 0xFF, 16);
        wram[players + 3 * 0x24] = 1;
        wram[players + 3 * 0x24 + 8] = 7, wram[players + 3 * 0x24 + 9] = 9;
        half(players + 3 * 0x24 + 6, -12);
        for (const uint32_t t : {7u, 9u}) wram[tracks + t * 0x40] = 0x41, word(tracks + t * 0x40 + 0x24, 0x02123458);
        half(tracks + 7 * 0x40 + 0x0A, -85), half(tracks + 9 * 0x40 + 0x0A, -30);
        assert(!d.player(3).playing);  // (prepared, not started)
        wram[players + 3 * 0x24] = 7;
        const auto p = d.player(3);
        assert(p.playing && p.paused && p.sequence == 0x02123458 && p.fader == -42 && p.tracks == (1u << 7 | 1u << 9));
        word(at + 4 * 0x54 + 0x48, 0x038009EC), word(at + 4 * 0x54 + 0x4C, uint32_t(0x03800000 + tracks + 9 * 0x40));
        assert(d.channel_track(4) == 9);
        word(at + 4 * 0x54 + 0x4C, uint32_t(0x03800000 + tracks + 9 * 0x40 + 4));
        assert(d.channel_track(4) == -1);
        word(at + 4 * 0x54 + 0x4C, 0x02000000);
        assert(d.channel_track(4) == -1);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::puts("own music: ok");
}
