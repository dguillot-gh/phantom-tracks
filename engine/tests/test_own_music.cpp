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

#include "music/made_music.h"
#include "music/music_player.h"
#include "music/rom_songs.h"
#include "music/song_maker.h"
#include "music/wav_adpcm.h"
#include "sound_driver.hpp"

using namespace pt::remaster::audio;
namespace fs = std::filesystem;

namespace {

using Data = std::vector<uint8_t>;
void put(Data& b, size_t at, uint32_t v, int n = 4) {
    if (b.size() < at + size_t(n)) b.resize(at + size_t(n));
    for (int i = 0; i < n; i++) b[at + size_t(i)] = uint8_t(v >> (8 * i));
}

Data sequence(uint8_t what) {
    Data b;
    put(b, 0, 0x51455353), put(b, 8, 0x40), put(b, 0x3C, 0);
    for (size_t i = 0x1C; i < 0x40; i++) b[i] = uint8_t(what + i);
    return b;
}

// Songs 0 and 2 are the same file, at volumes 40 and 100; 1 is not there; 3 is another.
Data rom() {
    const Data a = sequence(1), c = sequence(99);
    Data sdat(0x40);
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
    Data r(0x400);
    put(r, 0x48, 0x200), put(r, 0x4C, 8), put(r, 0x200, 0x400), put(r, 0x204, uint32_t(0x400 + sdat.size()));
    r.insert(r.end(), sdat.begin(), sdat.end());
    return r;
}

// Frame i is value(i) on the left and its negative on the right.
void wav(const fs::path& p, int64_t frames, const std::function<double(int64_t)>& value, uint32_t rate = 48000, int bits = 16,
         int64_t from = -1, int64_t to = -1) {
    Data b;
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
            if (++count_ % 4 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

}  // namespace

// A ROM with a real song for each tempo: a pulse wave plays a held note and three short ones, then the last four beats for ever. Its
// second track joins in later. (At 120 beats a minute, a beat of 48 ticks is half a second.)
Data playable_song(uint8_t tempo) {
    constexpr uint8_t key = 60;
    Data c;
    const auto add = [&](std::initializer_list<int> v) {
        for (const int x : v) c.push_back(uint8_t(x));
    };
    add({0xFE, 3, 0, 0x93, 1, 0, 0, 0, 0xE1, tempo, 0});  // (where track 1 begins is filled in below)
    add({0x81, 0, 0xC1, 100, key, 100, 0x81, 0x40});    // a note of 192 ticks
    const size_t loop = c.size();
    for (int i = 0; i < 16; i++) add({key + i % 5, 90, 48});
    add({0x94, int(loop), 0, 0});
    c[5] = uint8_t(c.size());
    add({0x81, 0, 0xC1, 60, 0x80, 0x81, 0x40});
    const size_t second = c.size();
    for (int i = 0; i < 4; i++) add({0xC1, 60 + i, key - 12, 90, 0x81, 0x40});
    add({0x94, int(second), 0, 0});

    Data seq;
    put(seq, 0, 0x51455353), put(seq, 0x18, 0x1C);
    seq.insert(seq.end(), c.begin(), c.end()), put(seq, 8, uint32_t(seq.size()));
    return seq;
}
Data playable(const std::vector<uint8_t>& tempos) {
    Data bank(0x60);
    put(bank, 0x38, 1), put(bank, 0x3C, 2 | 0x50 << 8);  // one instrument: a pulse wave, described at 0x50
    put(bank, 0x50, 3), put(bank, 0x54, 60 | 127 << 8 | 127 << 16 | 127u << 24), put(bank, 0x58, 120 | 64 << 8, 2);
    Data sdat;
    const uint32_t count = uint32_t(tempos.size());
    assert(count <= 3);
    put(sdat, 0, 0x54414453), put(sdat, 0x18, 0x40), put(sdat, 0x1C, 0x100), put(sdat, 0x20, 0x140), put(sdat, 0x24, 0x60);
    put(sdat, 0x40 + 8, 0x40), put(sdat, 0x40 + 16, 0x54), put(sdat, 0x40 + 0x40, count);
    put(sdat, 0x40 + 0x54, 1), put(sdat, 0x40 + 0x58, 0x90);
    put(sdat, 0x40 + 0x90, count), put(sdat, 0x40 + 0x94, 0xFFFFFFFF), put(sdat, 0x40 + 0x98, 0xFFFFFFFF);
    sdat.resize(0x200);
    const auto file = [&](uint32_t n, const Data& what) {
        put(sdat, 0x140 + 12 + n * 16, uint32_t(sdat.size())), put(sdat, 0x140 + 16 + n * 16, uint32_t(what.size()));
        sdat.insert(sdat.end(), what.begin(), what.end());
    };
    for (uint32_t n = 0; n < count; n++) {
        put(sdat, 0x40 + 0x44 + n * 4, 0x60 + n * 12), put(sdat, 0x40 + 0x60 + n * 12, n);
        put(sdat, 0x40 + 0x66 + n * 12, 127, 1);
        file(n, playable_song(tempos[n]));
    }
    file(count, bank);
    Data r(0x400);
    std::memcpy(r.data() + 0x0C, "TEST", 4);
    put(r, 0x48, 0x200), put(r, 0x4C, 8), put(r, 0x200, 0x400), put(r, 0x204, uint32_t(0x400 + sdat.size()));
    r.insert(r.end(), sdat.begin(), sdat.end());
    return r;
}

void packed_files(const fs::path& dir) {
    std::vector<float> l(10000), r(10000);
    for (size_t i = 0; i < l.size(); i++) l[i] = 0.6f * float(std::sin(double(i) * 0.03)), r[i] = 0.3f * float(std::cos(double(i) * 0.05));
    const fs::path file = dir / "packed.wav";
    assert(writeAdpcm(file, l.data(), r.data(), 10000, 48000, {7, true, 3000, 9000, 3.7f}));
    assert(adpcmVersion(file) == 7);
    WavReader wav;
    std::string error;
    assert(wav.open(file, error) && wav.rate == 48000 && wav.frames == 10000 && wav.loopStart == 3000 && wav.loopEnd == 9000);
    assert(std::fabs(wav.wider - 3.7f) < 0.001f);
    std::vector<int16_t> all(20000), piece(2 * 700);
    wav.read(0, all.data(), 10000);
    for (size_t i = 0; i < 10000; i++)
        assert(std::fabs(all[i * 2] / 32767.0f - l[i]) < 0.02f && std::fabs(all[i * 2 + 1] / 32767.0f - r[i]) < 0.02f);
    for (const int64_t at : {9700, 0, 1900, 4081, 2040, 2041}) {  // from anywhere, and past the end
        wav.read(at, piece.data(), 700);
        for (int64_t i = 0; i < 700; i++) assert(piece[size_t(i) * 2] == (at + i < 10000 ? all[size_t(at + i) * 2] : 0));
    }
}

void notes_of_a_song() {
    const Data rom = playable({120});
    const SoundArchive archive(rom);
    SongNotes song;
    assert(song.read(archive.file(SoundArchive::Sequence, 0)));
    assert(song.loops && song.notes.size() == 1 + 17 + 5 && song.notes[0].length == 192);  // (with the ones on the last tick)
    assert(song.end - song.loopStart == 768 && song.loopStart >= 192 && song.loopStart < 192 + 768);
    assert(std::fabs(song.seconds(96) - 1) < 1e-9);
    // Track 0 waits for the loop's third note, track 1 for its second one.
    std::array<uint32_t, 16> positions{19 + 2 * 3, 0};
    std::array<int32_t, 16> waits{10, 0};
    positions[1] = 19 + 48 + 4 + 7 + 6, waits[1] = 192 - 86;
    const double at = song.secondsAt(positions, waits, 3);
    assert(std::fabs(at - song.seconds(192 + 86)) < 1e-9);
    positions = {0xFFFF, 0xFFFF};
    assert(song.secondsAt(positions, waits, 3) < 0);
    Data broken(archive.file(SoundArchive::Sequence, 0).begin(), archive.file(SoundArchive::Sequence, 0).end());
    for (size_t i = 0x1C; i < broken.size(); i++) {  // (whatever is in there, it ends)
        const uint8_t had = broken[i];
        broken[i] = uint8_t(had * 7 + 0x93);
        SongNotes s;
        s.read(broken), broken[i] = had;
    }
}

void making_songs(const fs::path& dir) {
    const Data rom = playable({120});
    const std::vector<SongToMake> list = songsToMake(rom);
    assert(list.size() == 1 && list[0].number == 0 && list[0].seconds > 10);
    fs::create_directories(dir / "TEST");
    std::ofstream(dir / "TEST" / "000.part") << "half", std::ofstream(dir / "TEST" / "009.wav") << "of an older maker";
    const auto finish = [&] {
        MadeMusic made(rom, dir);
        std::shared_ptr<const MusicPack> pack;
        while (made.progress().working) {
            if (auto p = made.take()) pack = p;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (auto p = made.take()) pack = p;
        assert(made.progress().made == 1 && made.progress().all == 1 && made.progress().problem.empty());
        return pack;
    };
    const auto pack = finish();
    assert(pack && pack->songs.size() == 1 && !fs::exists(dir / "TEST" / "000.part") && !fs::exists(dir / "TEST" / "009.wav"));
    const PackSong& song = *pack->songs.at(list[0].song);
    assert(song.loops && song.loopEnd - song.loopStart == 8 * 48000 && song.notes && song.layers.empty());
    // The loop has no seam: what comes before its end comes before its start.
    WavReader wav;
    std::string error;
    assert(wav.open(song.file, error));
    std::vector<int16_t> a(4800 * 2), b(4800 * 2);
    wav.read(song.loopStart - 4800, a.data(), 4800), wav.read(song.loopEnd - 4800, b.data(), 4800);
    double off = 0, loud = 0;
    for (size_t i = 0; i < a.size(); i++) off += std::pow(a[i] - b[i], 2), loud += std::pow(b[i], 2);
    assert(loud > 0 && off < loud / 50);
    const auto time = fs::last_write_time(song.file);
    assert(finish()->songs.size() == 1 && fs::last_write_time(song.file) == time);  // (it is not made again)
    assert(MusicPack::open(dir / "TEST", rom, 0)->songs.size() == 1 && MusicPack::open(dir / "TEST", rom, 1)->songs.empty());
    {  // several at once, one of them so long that it is made alone
        const Data more = playable({113, 5, 97});
        assert(songsToMake(more).size() == 3 && songsToMake(more)[1].seconds > 200);
        MadeMusic made(more, dir / "more");
        while (made.progress().working) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        assert(made.progress().made == 3 && made.progress().problem.empty());
    }
    std::atomic<bool> stop{true};
    assert(!makeSong(rom, 0, dir / "stopped", error, &stop) && error.empty() && !fs::exists(dir / "stopped" / "000.wav"));
}

int main() {
    const fs::path dir = fs::temp_directory_path() / ("own-music-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const Data game = rom();
    const uint64_t first = songHash(sequence(1)), other = songHash(sequence(99));

    {  // the ROM's songs
        const auto songs = romSongs(game);
        assert(songs.size() == 2);
        assert((songs.at(first).numbers == std::vector<uint32_t>{0, 2}) && songs.at(first).volume == 100);
        assert((songs.at(other).numbers == std::vector<uint32_t>{3}) && songs.at(other).volume == 127);
        assert(romSongs({}).empty() && romSongs(Data(0x100)).empty());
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
        // the game's surround effect: a song made here gets louder by what its file says, any other stays
        p.players[5].wide = true;
        p.frames(2), at += 1600;
        assert(std::fabs(p.out[2 * 400] / float(place(at - 400)) - 0.1f) < 0.01f);
        auto louder = std::make_shared<PackSong>(*p.music.pack()->songs.at(first));
        louder->wider = 6;
        auto pack = std::make_shared<MusicPack>();
        pack->songs[first] = louder;
        Player q;
        q.music.setPack(pack);
        q.players[5] = {first, false, false, -20};
        q.frames(2);
        assert(std::fabs(q.out[2 * 400] / float(place(1200)) - 0.1f) < 0.01f);
        q.players[5].wide = true;
        q.frames(2);
        assert(std::fabs(q.out[2 * 400] / float(place(2800)) - 0.2f) < 0.01f);
        p.players[5].wide = false;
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
    packed_files(dir);
    notes_of_a_song();
    making_songs(dir / "made");
    {  // a song the game starts in the middle, and one that gets its file while it plays
        wav(dir / "002 Sailing.WAV", 200000, place, 48000, 16, 30000, 180000);
        Player p;
        p.music.setPack(MusicPack::open(dir, game));
        p.players[5] = {first, false, false, 0, 250000};
        p.frames(1);
        assert(frame_of(p.out[2 * 10]) == 12010);
        p.music.addTo(MusicPack::open(dir, game));  // (more songs: what plays goes on)
        p.frames(1);
        assert(frame_of(p.out[2 * 10]) == 12810);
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
        word(tracks + 9 * 0x40 + 0x28, 0x02123458 + 77), word(tracks + 9 * 0x40 + 0x20, 31);
        std::array<uint32_t, 16> positions{};
        std::array<int32_t, 16> waits{};
        d.where(3, positions, waits);
        assert(positions[1] == 77 && waits[1] == 31);
        word(at + 4 * 0x54 + 0x4C, uint32_t(0x03800000 + tracks + 9 * 0x40 + 4));
        assert(d.channel_track(4) == -1);
        word(at + 4 * 0x54 + 0x4C, 0x02000000);
        assert(d.channel_track(4) == -1);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::puts("own music: ok");
}
