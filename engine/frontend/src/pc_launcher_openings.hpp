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
    // What plays now: only on the home page of a window in use; asked every turn of the window's loop. Split: both, or the
    // chosen side and the other stands still. Strip: one video at a time. A pick closes the other one after its fade, and the
    // new one starts from its beginning when it and the theme (`theme_ready`) are both there. Picks that come quickly are
    // passed over: only the last one is opened.
    void play(bool active, int chosen, bool theme_ready);
    bool started() const { return started_; }        // (Strip) the theme may begin
    bool picked(int game) const { return solo_ == game; }
    // Everything ends: what is being made (begun again the next time), the players. A game starts, or the launcher closes.
    void stop();
    OpeningShown shown(int game) const;

private:
    struct Player {
        mutable std::mutex lock;
        std::condition_variable wake;
        std::thread thread;
        std::string key;
        bool quit = false, run = false, failed = false, restart = false, one = false;  // one: a first picture is wanted though it stands still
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
    std::array<std::atomic<bool>, 2> ready_{};  // the file is there and whole
    int mode_ = 0;
    int solo_ = -1;               // (Strip) the game picked, since when, and whether its opening has been set going
    uint64_t solo_since_ = 0, armed_serial_ = 0;
    bool armed_ = false, started_ = true;
};
}  // namespace ntr::launcher
