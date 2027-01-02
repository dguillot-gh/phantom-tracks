#pragma once
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "opening_video.hpp"
#include "pc_launcher.hpp"
namespace ntr::launcher {
// A trial: the games' openings playing behind their sides of the home page (opening_video.hpp). Made once for each game,
// by the built game itself in a hidden window, one after the other; then only played. Until a video is there, and after
// any failure, there is none and the launcher shows its paintings.
class Openings {
public:
    struct Want {
        std::string game;                    // "ph", "st"
        std::filesystem::path rom, dir, module;
        std::function<std::filesystem::path()> exe;  // the game's program, asked when it is needed
        bool on = false;                     // installed, built for this version, no picture of the player's own
    };
    ~Openings() { stop(); }
    void ensure(const std::array<Want, 2>& want, int mode);  // OpeningMode
    // What plays now: only on the home page of a window in use. In OpeningMode::Chosen the other side stands still.
    void play(bool active, int chosen);
    // Everything ends: what is being made (begun again the next time), the players. A game starts, or the launcher closes.
    void stop();
    OpeningShown shown(int game) const;

private:
    struct Player {
        mutable std::mutex lock;
        std::condition_variable wake;
        std::thread thread;
        std::string key;
        bool quit = false, run = false, failed = false, one = false;  // one: a first picture is wanted though it stands still
        std::shared_ptr<const VideoFrame> now;
        uint64_t serial = 0;
    };
    void make(std::array<Want, 2> want, std::array<std::string, 2> key);
    bool record(const Want& w, const std::string& key);
    void open_player(int i, const std::filesystem::path& file, const std::string& key);
    void close_player(int i);
    void decode(Player& p, std::filesystem::path file, std::string key);
    std::array<Player, 2> players_;
    std::array<Want, 2> want_;
    std::array<std::string, 2> key_, tried_;
    std::thread maker_;
    std::atomic<bool> cancel_{false}, maker_done_{true};
    std::atomic<int> making_{-1};
    int mode_ = 0;
};
}  // namespace ntr::launcher
