#include "gx_ahead.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#ifdef __ANDROID__
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#endif

#include "gx_hook.hpp"
#include "gx_stream.hpp"

extern "C" int ffcc_wide_scene;
extern "C" int ffcc_wide_block;

namespace ntr::gx {

Ahead::~Ahead() {
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
    }
    work_.notify_all();
    if (thread_.joinable()) thread_.join();
}

Ahead::Setting Ahead::setting() {
    return {ffcc_wide_scene > 0 && ffcc_wide_block == 0, melonDS::FfccWideExtra, melonDS::FfccStableUV};
}

void Ahead::use(const Setting& s) {
    melonDS::FfccOtherWide = s.wide;
    melonDS::FfccOtherBase[0] = melonDS::FfccSceneBase[0], melonDS::FfccOtherBase[1] = melonDS::FfccSceneBase[1];
}

void Ahead::start(std::vector<Want> wants) {
    wants.resize(std::min(wants.size(), kMost));
    {
        std::unique_lock lock(mutex_);
        wait_idle(lock);
        for (size_t i = 0; i < kMost; i++) {
            pictures_[i].want = i < wants.size() ? std::move(wants[i]) : Want{};
            pictures_[i].made = false;
        }
        use(used_ = setting());
        next_ = 0;
        wanted_ = wants.size();
        if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    }
    keep_cores();
    work_.notify_one();
}

void Ahead::add(const Want& want, int within) {
    {
        std::lock_guard lock(mutex_);
        if (wanted_ == kMost || nearest(want, within) != kMost || !(used_ == setting())) return;
        pictures_[wanted_].want = want;
        pictures_[wanted_].made = false;
        ++wanted_;
    }
    work_.notify_one();
}

size_t Ahead::nearest(const Want& want, int within) const {
    size_t best = kMost;
    int off = within + 1;
    for (size_t i = 0; i < wanted_; i++) {
        const Want& w = pictures_[i].want;
        if (w.a != want.a || w.b != want.b || std::abs(w.num - want.num) >= off) continue;
        // (before half way and after it are drawn differently: what only one of the scenes has)
        if ((w.num * 2 >= kDen) != (want.num * 2 >= kDen)) continue;
        best = i, off = std::abs(w.num - want.num);
    }
    return best;
}

const Ahead::Picture* Ahead::find(const Want& want, int within) {
    std::unique_lock lock(mutex_);
    const size_t best = nearest(want, within);
    if (best == kMost || !(used_ == setting())) return nullptr;
    done_.wait(lock, [&] { return next_ > best; });
    return &pictures_[best];
}

const Ahead::Picture& Ahead::make(const Want& want) {
    std::unique_lock lock(mutex_);
    wait_idle(lock);
    use(setting());
    Picture& p = pictures_[kMost];
    p.want = want;
    build(p);
    return p;
}

void Ahead::forget() {
    std::unique_lock lock(mutex_);
    wait_idle(lock);
    wanted_ = next_ = 0;
    for (Picture& p : pictures_) p.want = {}, p.made = false;
    for (Matched& m : matched_) m = {};
}

void Ahead::run() {
#ifdef __ANDROID__
    pthread_setname_np(pthread_self(), "pictures");
#endif
    std::unique_lock lock(mutex_);
#ifdef __ANDROID__
    thread_id_ = gettid();
#endif
    for (;;) {
        work_.wait(lock, [this] { return quit_ || next_ < wanted_; });
        if (quit_) return;
        Picture& p = pictures_[next_];
        lock.unlock();
        build(p);
        lock.lock();
        ++next_;
        done_.notify_all();
    }
}

// The thread keeps to the cores the game thread is kept to (fast_cores.hpp): the game thread may wait for it.
void Ahead::keep_cores() {
#ifdef __ANDROID__
    if (starts_++ % 60 != 1) return;
    int id = 0;
    {
        std::lock_guard lock(mutex_);
        id = thread_id_;
    }
    // (Read from /proc: sched_getaffinity leaves out the cores that rest at that moment.)
    unsigned long long mask = 0;
    if (std::FILE* f = std::fopen("/proc/thread-self/status", "r")) {
        char line[256];
        while (std::fgets(line, sizeof line, f))
            if (std::sscanf(line, "Cpus_allowed: %llx", &mask) == 1) break;
        std::fclose(f);
    }
    cpu_set_t cores;
    CPU_ZERO(&cores);
    for (int i = 0; i < 64; i++)
        if ((mask >> i) & 1) CPU_SET(i, &cores);
    if (id && mask) sched_setaffinity(id, sizeof cores, &cores);
#endif
}

void Ahead::build(Picture& p) {
    const Scene& scene = *p.want.b;
    p.made = false;
    p.blend = {};
    entries_ = scene.entries;
    if (p.want.a) {
        Matched& m = matched_[scene.swap ? 1 : 0];
        // (The scenes are held here, so what is known of them by where their commands are stays true.)
        p.blend = blend(p.want.a->entries, scene.entries, entries_, p.want.num, kDen, &m.pairs);
        m.a = p.want.a, m.b = p.want.b;
        if (p.blend.cut || !p.blend.changed()) return;
    }
    if (!p.engine) p.engine = std::make_unique<melonDS::GPU3D>(real_.GPU);
    replay_other(*p.engine, scene, entries_);
    std::copy_n(p.engine->RenderPolygonRAM.begin(), p.engine->RenderNumPolygons, p.list.begin());
    p.count = p.engine->RenderNumPolygons;
    std::copy_n(melonDS::FfccOtherIris, 2, p.iris);
    p.made = true;
}

}  // namespace ntr::gx
