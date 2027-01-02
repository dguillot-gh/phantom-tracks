#pragma once
// A scripted run of the PC launcher (a test, as the games' --input-script): PT_LAUNCHER_SCRIPT names a text file, and the
// launcher plays it without the real mouse or keyboard. Lines, in order, `ms` from the first picture on:
//   window W H X Y       (first) the window's size and place, not maximized; "hidden" after them: not shown
//   <ms> mouse X Y       the mouse there, in the page's own 720-high units;   <ms> click X Y
//   <ms> key NAME        a key (SDL's name);   <ms> blur / focus   the window is not in use / in use
//   <ms> rec FILE SECONDS   what is drawn, 30 pictures a second, as a row of JPEGs
//   <ms> mark NAME       in the log: pictures drawn since the last mark, and the longest time between two
//   <ms> quit
#include <SDL3/SDL.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "opening_video.hpp"

namespace ntr::launcher {

struct LauncherScript {
    struct Step { uint64_t ms = 0; std::string what, arg; float x = 0, y = 0; };
    std::vector<Step> steps;
    size_t at = 0;
    int w = 1280, h = 720, px = SDL_WINDOWPOS_CENTERED, py = SDL_WINDOWPOS_CENTERED;
    bool hidden = false, used = true;
    uint64_t start = 0, last = 0, worst = 0;
    int drawn_count = 0;

    static std::unique_ptr<LauncherScript> from_env() {
        const char* path = SDL_getenv("PT_LAUNCHER_SCRIPT");
        if (!path || !*path) return nullptr;
        std::ifstream f{std::filesystem::u8path(path)};
        if (!f) return nullptr;
        auto s = std::make_unique<LauncherScript>();
        for (std::string line; std::getline(f, line);) {
            std::istringstream in(line);
            if (line.rfind("window", 0) == 0) {
                std::string word;
                in >> word >> s->w >> s->h >> s->px >> s->py >> word;
                s->hidden = word == "hidden";
                continue;
            }
            Step t;
            if (!(in >> t.ms >> t.what)) continue;
            if (t.what == "mouse" || t.what == "click") in >> t.x >> t.y;
            else if (t.what == "rec") in >> t.arg >> t.x;
            else std::getline(in >> std::ws, t.arg);
            s->steps.push_back(t);
        }
        return s;
    }
    ~LauncherScript() { end_recording(); }
    SDL_Window* window(const char* title) const {
        SDL_Window* win = SDL_CreateWindow(title, w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        if (!win) return nullptr;
        SDL_SetWindowPosition(win, px, py);
        if (!hidden) SDL_ShowWindow(win);
        return win;
    }
    bool in_use() const { return used; }
    void events(SDL_Renderer* r, SDL_Window* win) {
        const uint64_t now = SDL_GetTicks();
        if (!start) start = last = now;
        for (; at < steps.size() && now - start >= steps[at].ms; at++) {
            const Step& s = steps[at];
            SDL_Event e{};
            if (s.what == "mouse" || s.what == "click") {
                float x = s.x, y = s.y;
                SDL_RenderCoordinatesToWindow(r, s.x, s.y, &x, &y);
                e.type = SDL_EVENT_MOUSE_MOTION, e.motion.windowID = SDL_GetWindowID(win), e.motion.x = x, e.motion.y = y;
                SDL_PushEvent(&e);
                if (s.what == "mouse") continue;
                e = {}, e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.windowID = SDL_GetWindowID(win);
                e.button.button = SDL_BUTTON_LEFT, e.button.down = true, e.button.x = x, e.button.y = y;
                SDL_PushEvent(&e);
                e.type = SDL_EVENT_MOUSE_BUTTON_UP, e.button.down = false;
            } else if (s.what == "key") {
                e.type = SDL_EVENT_KEY_DOWN, e.key.windowID = SDL_GetWindowID(win), e.key.down = true;
                e.key.scancode = SDL_GetScancodeFromName(s.arg.c_str());
            } else if (s.what == "blur" || s.what == "focus") {
                used = s.what == "focus";
                continue;
            } else if (s.what == "mark") {
                std::fprintf(stderr, "mark %s: %d pictures, longest wait %llu ms, renderer %s\n", s.arg.c_str(), drawn_count,
                             (unsigned long long)worst, SDL_GetRendererName(r));
                std::fflush(stderr);
                drawn_count = 0, worst = 0;
                continue;
            } else if (s.what == "rec") {
                record(s.arg, int(s.x * 30));
                continue;
            } else if (s.what == "quit") {
                e.type = SDL_EVENT_QUIT;
            } else {
                continue;
            }
            SDL_PushEvent(&e);
        }
    }
    // Before the picture is shown.
    void drawn(SDL_Renderer* r) {
        const uint64_t now = SDL_GetTicks();
        if (start) worst = std::max(worst, now - last), last = now, drawn_count++;
        if (!left) return;
        const int due = int((now - rec_start) * 30 / 1000) + 1 - taken;
        if (due <= 0) return;
        SDL_Surface* s = SDL_RenderReadPixels(r, nullptr);
        if (!s) return;
        const int n = std::min(due, left);
        taken += n, left -= n;
        std::unique_lock<std::mutex> g(lock);
        space.wait(g, [&] { return queue.size() < 20; });
        queue.push_back({s, n});
        ready.notify_one();
    }

private:
    void record(const std::string& path, int count) {
        end_recording();
        if (!file.open(std::filesystem::u8path(path), true)) return;
        left = count, taken = 0, rec_start = SDL_GetTicks(), over = false;
        writer = std::thread([this] {
            std::vector<uint8_t> jpeg;
            for (;;) {
                std::pair<SDL_Surface*, int> job;
                {
                    std::unique_lock<std::mutex> g(lock);
                    ready.wait(g, [&] { return over || !queue.empty(); });
                    if (queue.empty()) return;
                    job = queue.front(), queue.pop_front();
                }
                space.notify_one();
                if (SDL_Surface* c = SDL_ConvertSurface(job.first, SDL_PIXELFORMAT_ARGB8888)) {
                    jpeg.clear();
                    opening_video::encode_jpeg(static_cast<const uint32_t*>(c->pixels), c->w, c->h, c->pitch / 4, 92, jpeg);
                    for (int i = 0; i < job.second; i++) std::fwrite(jpeg.data(), 1, jpeg.size(), file.f);
                    SDL_DestroySurface(c);
                }
                SDL_DestroySurface(job.first);
            }
        });
    }
    void end_recording() {
        left = 0;
        { std::lock_guard<std::mutex> g(lock); over = true; }
        ready.notify_one();
        if (writer.joinable()) writer.join();
        file.close();
    }
    opening_video::File file;
    int left = 0, taken = 0;
    uint64_t rec_start = 0;
    bool over = false;
    std::mutex lock;
    std::condition_variable ready, space;
    std::deque<std::pair<SDL_Surface*, int>> queue;
    std::thread writer;
};

}  // namespace ntr::launcher
