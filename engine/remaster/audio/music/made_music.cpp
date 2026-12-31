// SPDX-License-Identifier: GPL-3.0-or-later
#include "made_music.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <utility>

#include "rom_songs.h"
#include "song_maker.h"
#include "wav_adpcm.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace pt::remaster::audio {
namespace {

// Seconds of music being made at once, at 1.1 MB of memory each (a longer song is made alone).
#ifdef __ANDROID__
constexpr int64_t kMostAtOnce = 90;
#else
constexpr int64_t kMostAtOnce = 200;
#endif
constexpr uint64_t kLeaveFree = 500ull << 20;        // bytes of the disk
constexpr uint64_t kBytesPerSecond = 48200;          // of a finished song
std::atomic<bool> g_cancel_all{false};

void giveWay() {  // the game comes first
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__linux__)
    setpriority(PRIO_PROCESS, id_t(syscall(SYS_gettid)), 15);
#endif
}

}  // namespace

void MadeMusic::cancelAll() { g_cancel_all.store(true); }
void MadeMusic::clearCancelAll() { g_cancel_all.store(false); }

MadeMusic::MadeMusic(std::span<const uint8_t> rom, std::filesystem::path folder) : rom_(rom) {
    g_cancel_all.store(false);
    std::string code;
    for (size_t i = 0x0C; i < 0x10 && i < rom.size(); i++)
        code += (rom[i] >= 'A' && rom[i] <= 'Z') || (rom[i] >= '0' && rom[i] <= '9') ? char(rom[i]) : '_';
    folder_ = std::move(folder) / code;
    progress_.working = true;
    first_ = std::thread([this] { run(); });
}

MadeMusic::~MadeMusic() {
    stop_ = true;
    room_.notify_all();
    first_.join();
}

void MadeMusic::want(uint64_t song) {
    std::lock_guard<std::mutex> g(lock_);
    wanted_ = song;
}

std::shared_ptr<const MusicPack> MadeMusic::take() {
    std::lock_guard<std::mutex> g(lock_);
    if (!std::exchange(more_, false)) return nullptr;
    auto pack = std::make_shared<MusicPack>();
    pack->songs = open_;
    return pack;
}

MadeMusic::Progress MadeMusic::progress() const {
    std::lock_guard<std::mutex> g(lock_);
    return progress_;
}

void MadeMusic::show(uint32_t number) {
    const auto pack = MusicPack::open(folder_, rom_, number);
    std::lock_guard<std::mutex> g(lock_);
    for (const auto& [hash, song] : pack->songs) open_[hash] = song, more_ = true;
}

// What was made before: on a slow disk this takes a while, so the song that plays comes first, and each is there at once.
void MadeMusic::openAll() {
    std::map<uint32_t, std::vector<std::filesystem::path>> files;
    std::error_code ec, ignored;
    for (auto it = std::filesystem::directory_iterator(folder_, ec); !ec && it != std::filesystem::directory_iterator();) {
        const std::filesystem::path p = it->path();
        it.increment(ec);
        if (p.extension() == ".part") std::filesystem::remove(p, ignored);  // (half made)
        else if (p.extension() == ".wav") files[uint32_t(std::atoi(reinterpret_cast<const char*>(p.filename().u8string().c_str())))].push_back(p);
    }
    const auto songs = romSongs(rom_);
    while (!files.empty() && !stop_) {
        auto next = files.begin();
        {
            std::lock_guard<std::mutex> g(lock_);
            if (const auto it = songs.find(wanted_); it != songs.end())
                for (const uint32_t n : it->second.numbers)
                    if (const auto f = files.find(n); f != files.end()) next = f;
        }
        for (const std::filesystem::path& p : next->second)
            if (adpcmVersion(p) != kSongMakerVersion) std::filesystem::remove(p, ignored);  // (by another version of the maker)
        show(next->first);
        files.erase(next);
    }
}

void MadeMusic::run() {
    std::error_code ec;
    std::filesystem::create_directories(folder_, ec);
    openAll();
    giveWay();  // (not before: what is made already has to play at once, also on a busy computer)

    std::vector<Job> jobs;
    uint32_t all = 0;
    for (const SongToMake& s : songsToMake(rom_, &stop_)) {
        all++;
        bool there = true;
        for (const std::string& name : songFiles(rom_, s.number)) there = there && std::filesystem::exists(folder_ / name, ec);
        if (!there) jobs.push_back({s.number, s.song, int64_t(s.seconds) + 1});
    }
    {
        std::lock_guard<std::mutex> g(lock_);
        jobs_ = std::move(jobs);
        progress_.all = all, progress_.made = all - uint32_t(jobs_.size());
    }
    // A quarter of the processor, so that the game keeps the fast cores.
    const uint32_t count = std::clamp(std::thread::hardware_concurrency() / 4, 1u, 4u);
    std::vector<std::thread> more;
    if (!jobs_.empty())
        for (uint32_t i = 1; i < count; i++) more.emplace_back([this] { giveWay(), make(); });
    make();
    for (std::thread& t : more) t.join();
    std::lock_guard<std::mutex> g(lock_);
    progress_.working = false;
}

void MadeMusic::make() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> g(lock_);
            Job* next = nullptr;
            room_.wait(g, [&] {
                next = nullptr;
                bool left = false;
                for (Job& j : jobs_) {
                    if (j.begun) continue;
                    left = true;
                    if (under_way_ && under_way_ + j.seconds > kMostAtOnce) continue;
                    if (!next || j.song == wanted_) next = &j;
                }
                return stop_ || g_cancel_all.load() || !progress_.problem.empty() || !left || next;
            });
            if (stop_ || g_cancel_all.load() || !next || !progress_.problem.empty()) return;
            next->begun = true, under_way_ += next->seconds, job = *next;
        }
        std::error_code ec;
        std::string error;
        bool good = false;
        const auto space = std::filesystem::space(folder_, ec);
        if (!ec && space.available < kLeaveFree + uint64_t(job.seconds * 2) * kBytesPerSecond) error = "there is not enough free space";
        else good = makeSong(rom_, job.number, folder_, error, &stop_);
        if (stop_) return;
        {
            std::lock_guard<std::mutex> g(lock_);
            under_way_ -= job.seconds;
            if (good) progress_.made++;
            else if (error.find("space") != std::string::npos || error.find("written") != std::string::npos) progress_.problem = error;
            else progress_.all--;  // (that one stays the game's own)
        }
        room_.notify_all();
        if (good) show(job.number);
    }
}

}  // namespace pt::remaster::audio
