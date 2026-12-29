// The pictures between scenes (Streams::render_between, render_dual), made on a second thread: blending two scenes and
// running the result through the geometry engine is most of what a picture costs, and none of it needs OpenGL. The
// scenes the next frame's pictures are made of have nearly always arrived a frame before, so they are made while the
// game thread emulates that frame, each in a geometry engine of its own (a GPU3D that is not the console's); the game
// thread then only draws the polygon lists.
#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "GPU3D.h"
#include "gx_match.hpp"

namespace ntr::gx {

struct Scene;
using Kept = std::shared_ptr<const Scene>;

class Ahead {
public:
    // Which picture: `a` blended towards `b` by num / kDen, or `b` as it is (no `a`).
    static constexpr int kDen = 1 << 12;
    struct Want {
        Kept a, b;
        int num = 0;
    };
    struct Picture {
        Want want;
        Blend blend;         // (nothing changed, or a cut: there is no list)
        bool made = false;   // the list below is this picture's
        std::array<melonDS::Polygon*, 2048> list{};
        uint32_t count = 0;
        int iris[2] = {0, 0};  // FfccIris of it
        std::unique_ptr<melonDS::GPU3D> engine;
    };
    static constexpr size_t kMost = 4;  // pictures made ahead for a frame

    explicit Ahead(melonDS::GPU3D& real) : real_(real) {}
    ~Ahead();
    Ahead(const Ahead&) = delete;
    Ahead& operator=(const Ahead&) = delete;

    // Starts on the pictures of the next frame (up to kMost), forgetting the last ones.
    void start(std::vector<Want> wants);
    // One more for the same frame, unless it is among them (as find() sees it) or there are kMost.
    void add(const Want& want, int within);
    // One of those, waited for if need be: the same two scenes, at most `within` / kDen from `num`. Null: there is none.
    const Picture* find(const Want& want, int within);
    // Makes a picture now, on this thread.
    const Picture& make(const Want& want);
    // Waits until the thread has nothing to do, and forgets what it made.
    void forget();
    // Gives other engines than the console's what they read besides the scene, as it is now.
    static void set_other() { use(setting()); }

private:
    void run();
    size_t nearest(const Want& want, int within) const;  // (kMost: none)
    void wait_idle(std::unique_lock<std::mutex>& lock) { done_.wait(lock, [this] { return next_ >= wanted_; }); }
    void build(Picture& p);
    void keep_cores();

    // What the engine reads besides the scene, as it was when the pictures were started.
    struct Setting {
        bool wide = false;
        int extra = 0, stable = 0;
        bool operator==(const Setting&) const = default;
    };
    static Setting setting();
    static void use(const Setting& s);

    melonDS::GPU3D& real_;
    std::array<Picture, kMost + 1> pictures_;  // (the last: make()'s)
    // The two scenes blended last and how they match, for each screen (two-screen 3D: its scenes come in turn).
    struct Matched {
        Kept a, b;
        Pairs pairs;
    } matched_[2];
    std::vector<Entry> entries_;
    Setting used_;

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable work_, done_;
    size_t wanted_ = 0, next_ = 0;  // pictures_[next_ .. wanted_) are still to be made
    bool quit_ = false;
    int thread_id_ = 0;
    uint32_t starts_ = 0;
};

}  // namespace ntr::gx
