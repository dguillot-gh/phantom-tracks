#include "pc_launcher_openings.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include "launcher_art.hpp"
namespace fs = std::filesystem;
namespace ntr::launcher {
namespace {
namespace ov = ntr::opening_video;
std::string u8s(const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); }
fs::path file_of(const fs::path& dir) { return dir / ov::kFolder / ov::kFile; }
std::string key_of(const fs::path& rom) {
    const std::string k = launcher_art::cache_key(rom);
    return k.empty() ? k : k + "|opening " + std::to_string(ov::kVersion);
}
void wake_window() {  // a new picture: the window draws it
    SDL_Event e{};
    e.type = SDL_EVENT_USER;
    SDL_PushEvent(&e);
}
}  // namespace

void Openings::ensure(const std::array<Want, 2>& want, int mode) {
    mode_ = mode;
    std::array<std::string, 2> key;
    if (mode)
        for (size_t i = 0; i < 2; i++)
            if (want[i].on) key[i] = key_of(want[i].rom);
    if (key != key_) {
        cancel_ = true;
        if (maker_.joinable()) maker_.join();
        cancel_ = false, maker_done_ = true;
        for (int i = 0; i < 2; i++)
            if (key[size_t(i)] != key_[size_t(i)]) close_player(i), ready_[size_t(i)] = false, tried_[size_t(i)].clear();
        key_ = key;
    }
    want_ = want;
    if (!maker_done_) return;
    if (maker_.joinable()) maker_.join();
    bool missing = false;
    for (size_t i = 0; i < 2; i++) {
        if (key_[i].empty() || ready_[i]) continue;
        ov::Reader r;
        if (r.open(file_of(want[i].dir), key_[i])) ready_[i] = true;
        else if (tried_[i] != key_[i]) missing = true;
    }
    if (!missing) return;
    maker_done_ = false;
    maker_ = std::thread([this, want, key] { make(want, key); });
}
void Openings::make(std::array<Want, 2> want, std::array<std::string, 2> key) {
    for (size_t i = 0; i < 2 && !cancel_; i++) {
        ov::Reader r;
        if (key[i].empty() || r.open(file_of(want[i].dir), key[i])) continue;
        making_ = int(i);
        const uint64_t t = SDL_GetTicks();
        const bool ok = record(want[i], key[i]);
        if (cancel_) break;
        SDL_Log("openings: %s %s in %.1f s", want[i].game.c_str(), ok ? "made" : "could not be made", double(SDL_GetTicks() - t) / 1000);
        tried_[i] = key[i];  // (once: a failure is not tried again and again)
        ready_[i] = ok;
    }
    making_ = -1;
    maker_done_ = true;
    wake_window();
}
// The game, hidden and without sound, in a folder of its own: it never sees the player's saves or settings.
bool Openings::record(const Want& w, const std::string& key) {
    const fs::path exe = w.exe ? w.exe() : fs::path{};
    if (exe.empty()) return false;
    std::error_code ec;
    const fs::path dir = w.dir / ov::kFolder, work = dir / "work";
    fs::remove_all(work, ec);
    fs::create_directories(work, ec);
    std::ofstream(work / "settings.ini") << "renderer=opengl\nscale=4\nwide=1\nwide_mode=1\nlayout=single\nsingle_one_camera=1\n"
                                            "fps=0\nframe_rate=0\n";
    const std::vector<std::string> args = {u8s(exe), u8s(w.rom), "--no-launcher", "--data-dir", u8s(work), "--module", u8s(w.module),
                                           "--save-file", u8s(work / "none.sav"), "--read-only-save", "--test-settings", "--unpaced",
                                           "--window", std::to_string(ov::kWindowW) + "x" + std::to_string(ov::kWindowH),
                                           "--record-opening", u8s(file_of(w.dir)), "--record-key", key};
    std::vector<const char*> argv;
    for (const auto& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    SDL_Environment* env = SDL_CreateEnvironment(true);
    SDL_SetEnvironmentVariable(env, "SDL_AUDIO_DRIVER", "dummy", true);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(argv.data()));
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
    SDL_Process* p = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    SDL_DestroyEnvironment(env);
    int code = -1;
    if (p) {
        const uint64_t until = SDL_GetTicks() + 180000;
        bool over = false;
        while (!(over = SDL_WaitProcess(p, false, &code)) && !cancel_ && SDL_GetTicks() < until) SDL_Delay(50);
        if (!over) SDL_KillProcess(p, true), SDL_WaitProcess(p, true, &code);
        SDL_DestroyProcess(p);
    }
    fs::remove_all(work, ec);
    fs::remove(fs::path(file_of(w.dir)) += ".part", ec);  // (stopped in the middle)
    ov::Reader r;
    return r.open(file_of(w.dir), key);
}
void Openings::open_player(int i, const fs::path& file, const std::string& key) {
    Player& p = players_[size_t(i)];
    close_player(i);
    p.quit = p.failed = p.restart = false, p.one = true;
    p.key = key;
    p.thread = std::thread([this, &p, file, key] { decode(p, file, key); });
}
void Openings::close_player(int i) {
    Player& p = players_[size_t(i)];
    { std::lock_guard<std::mutex> g(p.lock); p.quit = true; }
    p.wake.notify_all();
    if (p.thread.joinable()) p.thread.join();
    std::lock_guard<std::mutex> g(p.lock);
    p.now.reset();
    p.run = false;
}
void Openings::decode(Player& p, fs::path file, std::string key) {
    ov::Reader r;
    std::vector<uint8_t> jpeg;
    std::array<std::shared_ptr<VideoFrame>, 3> pool;
    using Clock = std::chrono::steady_clock;
    auto next = Clock::now();
    bool ok = r.open(file, key);
    while (ok) {
        {
            std::unique_lock<std::mutex> g(p.lock);
            if (!p.run && !p.one && !p.quit) {
                p.wake.wait(g, [&] { return p.run || p.one || p.quit; });
                next = Clock::now();
            }
            if (p.wake.wait_until(g, next, [&] { return p.quit || p.restart; }) && p.quit) return;
            if (p.restart) p.restart = false, r.rewind(), next = Clock::now();
        }
        std::shared_ptr<VideoFrame> f;
        for (auto& o : pool) {
            if (!o) o = std::make_shared<VideoFrame>();
            if (o.use_count() == 1) { f = o; break; }
        }
        if (!f) f = std::make_shared<VideoFrame>();
        f->w = r.w, f->h = r.h;
        f->nv12.resize(size_t(r.w) * size_t(r.h) * 3 / 2);
        ok = r.next(jpeg) && SDL_ConvertPixels(r.w, r.h, SDL_PIXELFORMAT_MJPG, jpeg.data(), int(jpeg.size()), SDL_PIXELFORMAT_NV12,
                                               f->nv12.data(), r.w);
        if (!ok) break;
        next = std::max(next + std::chrono::microseconds(1000000 / r.fps), Clock::now() - std::chrono::milliseconds(50));
        {
            std::lock_guard<std::mutex> g(p.lock);
            if (p.restart) continue;  // (of before: the start comes next)
            p.now = std::move(f);
            p.serial++;
            p.one = false;
        }
        wake_window();
    }
    const bool damaged = r.at() > 0;  // (some of it played: the next start of the launcher makes it again)
    r.close();
    std::error_code ec;
    if (damaged) fs::remove(file, ec);
    { std::lock_guard<std::mutex> g(p.lock); p.failed = true, p.now.reset(); }
    wake_window();
}
void Openings::play(bool active, int chosen, bool theme_ready) {
    constexpr uint64_t kSettle = 300, kFade = 900, kLongest = 10000;  // ms (kSettle: as the music's)
    const bool strip = mode_ == int(launcher_ux::OpeningMode::Strip);
    const uint64_t now = SDL_GetTicks();
    if (!strip) solo_ = -1, started_ = true;
    else if (chosen != solo_) solo_ = chosen, solo_since_ = now, armed_ = started_ = false;
    const bool settled = now - solo_since_ >= kSettle;
    if (strip && settled) {
        Player& p = players_[size_t(solo_)];
        if (!armed_) {
            armed_ = true;
            std::lock_guard<std::mutex> g(p.lock);
            armed_serial_ = p.serial;
            if (p.thread.joinable()) p.restart = p.one = true, p.run = false, p.wake.notify_all();
        }
        bool there = !ready_[size_t(solo_)];
        if (!there) {
            std::lock_guard<std::mutex> g(p.lock);
            there = p.failed || p.serial > armed_serial_;
        }
        if ((there && theme_ready) || now - solo_since_ > kLongest) started_ = true;
    }
    for (int i = 0; i < 2; i++) {
        Player& p = players_[size_t(i)];
        const bool open = p.thread.joinable();
        if (strip && i != solo_ && open && now - solo_since_ > kFade) close_player(i);
        else if (mode_ && ready_[size_t(i)] && !open && (!strip || (i == solo_ && settled)))
            open_player(i, file_of(want_[size_t(i)].dir), key_[size_t(i)]);
        const bool run = active && mode_ && (strip ? i == solo_ && armed_ && started_ : mode_ == int(launcher_ux::OpeningMode::Both) || i == chosen);
        std::lock_guard<std::mutex> g(p.lock);
        if (p.run == run) continue;
        p.run = run;
        p.wake.notify_all();
    }
}
void Openings::stop() {
    cancel_ = true;
    if (maker_.joinable()) maker_.join();
    cancel_ = false, maker_done_ = true, making_ = -1;
    close_player(0), close_player(1);
    ready_[0] = ready_[1] = false;
    solo_ = -1;
}
OpeningShown Openings::shown(int game) const {
    OpeningShown s;
    const Player& p = players_[size_t(std::clamp(game, 0, 1))];
    s.making = making_ == game;
    std::lock_guard<std::mutex> g(p.lock);
    s.frame = p.now, s.serial = p.serial;
    s.expected = ready_[size_t(std::clamp(game, 0, 1))] && !p.failed;
    s.fresh = game == solo_ && armed_ && p.now && p.serial > armed_serial_;
    return s;
}
}  // namespace ntr::launcher
