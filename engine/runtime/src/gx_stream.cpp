#include "gx_stream.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "GPU.h"
#include "gx_hook.hpp"
#include "ntr/light_capture.h"
#include "ntr/seam_camera.h"
#include "ntr/seam_union.h"
#include "runtime_internal.hpp"

namespace ntr::gx {

namespace {

using melonDS::GPU3D;

// The geometry engine's state is plain data after its two references, in two parts around vertex and polygon RAM
// (which are large, so only the parts in use are copied, by the caller): from the command FIFO up to VertexRAM, and
// from CurVertexRAM to the end. Pointers in it point into the same object, so a copy is only ever loaded back into
// the engine it came from.
std::pair<char*, size_t> head(GPU3D& g) {
    char* b = reinterpret_cast<char*>(&g.CmdFIFO);
    return {b, size_t(reinterpret_cast<char*>(&g.VertexRAM) - b)};
}
std::pair<char*, size_t> tail(GPU3D& g) {
    char* b = reinterpret_cast<char*>(&g.CurVertexRAM);
    return {b, size_t(reinterpret_cast<char*>(&g.FlushAttributes + 1) - b)};
}

void save_state(GPU3D& g, std::vector<uint8_t>& out) {
    const auto [hb, hn] = head(g);
    const auto [tb, tn] = tail(g);
    out.resize(hn + tn);
    std::memcpy(out.data(), hb, hn);
    std::memcpy(out.data() + hn, tb, tn);
}

void load_state(GPU3D& g, const std::vector<uint8_t>& in) {
    const auto [hb, hn] = head(g);
    const auto [tb, tn] = tail(g);
    std::memcpy(hb, in.data(), hn);
    std::memcpy(tb, in.data() + hn, tn);
}

// Pointers in a state are the console's engine's: another one takes its own.
void own_pointers(GPU3D& g) {
    g.CurVertexRAM = &g.VertexRAM[g.CurRAMBank ? 6144 : 0];
    g.CurPolygonRAM = &g.PolygonRAM[g.CurRAMBank ? 2048 : 0];
    g.LastStripPolygon = nullptr;  // (of a list begun before the scene: none)
    g.ClipMatrixDirty = true;
}

Registers registers(const GPU3D& g) {
    Registers r;
    r.disp_cnt = g.RenderDispCnt, r.alpha_ref = g.RenderAlphaRef;
    r.fog_color = g.RenderFogColor, r.fog_offset = g.RenderFogOffset, r.fog_shift = g.RenderFogShift;
    r.clear1 = g.RenderClearAttr1, r.clear2 = g.RenderClearAttr2;
    std::copy_n(g.RenderToonTable, r.toon.size(), r.toon.begin());
    std::copy_n(g.RenderEdgeTable, r.edge.size(), r.edge.begin());
    std::copy_n(g.RenderFogDensityTable, r.fog.size(), r.fog.begin());
    return r;
}

void set_registers(GPU3D& g, const Registers& r) {
    g.RenderDispCnt = r.disp_cnt, g.RenderAlphaRef = r.alpha_ref;
    g.RenderFogColor = r.fog_color, g.RenderFogOffset = r.fog_offset, g.RenderFogShift = r.fog_shift;
    g.RenderClearAttr1 = r.clear1, g.RenderClearAttr2 = r.clear2;
    std::copy(r.toon.begin(), r.toon.end(), g.RenderToonTable);
    std::copy(r.edge.begin(), r.edge.end(), g.RenderEdgeTable);
    std::copy(r.fog.begin(), r.fog.end(), g.RenderFogDensityTable);
}

// The type of a GX FIFO entry (private to GPU3D, but its FIFOs are public).
template <typename T, melonDS::u32 N>
T fifo_entry_type(const melonDS::FIFO<T, N>&);
using CmdEntry = decltype(fifo_entry_type(std::declval<GPU3D&>().CmdPIPE));

// A hash of the render list: everything the renderers read from the polygons and their vertices.
uint64_t hash_render_list(const GPU3D& g) {
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; i++) {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };
    const auto val = [&](auto v) { mix(&v, sizeof v); };
    val(g.RenderNumPolygons);
    for (uint32_t i = 0; i < g.RenderNumPolygons; i++) {
        const melonDS::Polygon& p = *g.RenderPolygonRAM[i];
        val(p.NumVertices);
        mix(p.FinalZ, sizeof(int32_t) * std::min<uint32_t>(p.NumVertices, 10));
        mix(p.FinalW, sizeof(int32_t) * std::min<uint32_t>(p.NumVertices, 10));
        val(p.WBuffer), val(p.Attr), val(p.TexParam), val(p.TexPalette), val(p.Degenerate), val(p.FacingView);
        val(p.Translucent), val(p.IsShadowMask), val(p.IsShadow), val(p.Type), val(p.VTop), val(p.VBottom);
        val(p.YTop), val(p.YBottom), val(p.XTop), val(p.XBottom), val(p.SortKey);
        for (uint32_t v = 0; v < p.NumVertices && v < 10; v++) {
            const melonDS::Vertex& x = *p.Vertices[v];
            mix(x.Position, sizeof x.Position), mix(x.Color, sizeof x.Color), mix(x.TexCoords, sizeof x.TexCoords);
            val(x.Clipped);
            mix(x.FinalPosition, sizeof x.FinalPosition), mix(x.FinalColor, sizeof x.FinalColor);
            mix(x.HiresPosition, sizeof x.HiresPosition);
        }
    }
    return h;
}

}  // namespace

void replay_other(melonDS::GPU3D& g, const Scene& scene, const std::vector<Entry>& entries) {
    load_state(g, scene.start);
    own_pointers(g);
    g.CmdFIFO.Clear();
    g.CmdPIPE.Clear();
    g.CmdStallQueue.Clear();
    g.ExecParamCount = 0;
    melonDS::FfccOtherIris[0] = melonDS::FfccOtherIris[1] = 0;
    for (const Entry& e : entries) {
        CmdEntry c{};
        c.Command = e.op;
        c.Param = e.param;
        g.CmdPIPE.Write(c);
        g.ExecuteCommand();
    }
    g.VBlank();
}

// ---------------------------------------------------------------------------------------------------------------
// Recording

Streams::Streams(melonDS::GPU3D& gpu3d) : g_(gpu3d), ahead_(gpu3d) {
    const char* obj = reinterpret_cast<const char*>(&g_);
    const auto [hb, hn] = head(g_);
    const auto [tb, tn] = tail(g_);
    if (hb < obj || hb + hn != reinterpret_cast<const char*>(&g_.VertexRAM) ||
        reinterpret_cast<const char*>(&g_.PolygonRAM) + sizeof g_.PolygonRAM > tb || tb + tn > obj + sizeof g_)
        fatal("melonDS's GPU3D layout changed: update runtime/src/gx_stream.cpp");
    melonDS::FfccGxLive = &g_;
    melonDS::FfccGxCommandHookContext = this;
    melonDS::FfccGxCommandHook = &Streams::command_hook;
    melonDS::FfccGxVBlankHook = &Streams::vblank_hook;
}

Streams::~Streams() {
    ahead_.forget();
    if (restore_pending_) restore_real();
    melonDS::FfccGxCommandHook = nullptr;
    melonDS::FfccGxVBlankHook = nullptr;
    melonDS::FfccGxCommandHookContext = nullptr;
    melonDS::FfccGxLive = nullptr;
    melonDS::FfccMaySkip3D = false;
}

void Streams::command_hook(void* self, uint8_t op, uint32_t param) { static_cast<Streams*>(self)->on_command(op, param); }
void Streams::vblank_hook(void* self, bool flushed) {
    static_cast<Streams*>(self)->on_vblank(flushed);
    // The emulated frame's own 3D, drawn a little after this: left out while nothing shows it.
    bool layers = false;  // (a layer picture with the 3D in it)
    for (int k = 0; k < melonDS::FfccLayerJobCount; k++) layers |= melonDS::FfccLayerJobEngine[k] == 0 && (melonDS::FfccLayerJobMask[k] & 1);
    melonDS::FfccMaySkip3D = !layers && !melonDS::FfccLightCapture && static_cast<Streams*>(self)->steady();
}

void Streams::on_command(uint8_t op, uint32_t param) {
    if (current_.entries.empty() && (check || interpolate || display_rate || smooth_cuts)) save_state(g_, current_.start);
    current_.entries.push_back({op, param});
    if (op != 0x50) return;
    // (The flush itself has not run yet; everything before it has.)
    current_.num_vertices = g_.NumVertices;
    current_.num_polygons = g_.NumPolygons;
    done_.push_back(std::move(current_));
    current_ = {};
    current_.entries.reserve(done_.back().entries.size());
}

void Streams::reset() {
    ahead_.forget();
    asked_.clear();
    planned_at_ = 0;
    current_ = {};
    prev_ = older_ = oldest_ = before_ = none();
    done_.clear();
    have_prev_ = prev_flushed_ = have_older_ = have_oldest_ = have_before_ = false;
    capture_seen_ = false;
    for (CameraSteps& s : steps_) s.reset();
    by_hand_ = 0;
    restore_pending_ = false;  // (not restore_real(): the loaded state has its own vertex and polygon RAM)
    real_vertices_.clear();
    real_polygons_.clear();
    build_vertices_.clear();
    build_polygons_.clear();
    real_count_ = 0;
    later_blends_.clear();
    cut_ = {};
    between_x_ = 0;
    drawn_ = 0;
    melonDS::FfccMaySkip3D = false;
    pairs_ = {};
    pacer_.reset();
}

void Streams::on_vblank(bool flushed) {
    ++vblanks_;
    // The frame after an interpolated one shows the real scene, unless a new scene replaced it already, or (fill) the
    // scene's next blend.
    if (restore_pending_) {
        const bool next_blend = !flushed && !later_blends_.empty();
        if (!flushed) restore_real();
        restore_pending_ = false;
        if (next_blend) {
            replay(*prev_, cut_.on ? viewed(later_blends_.front()) : later_blends_.front(), *prev_);
            later_blends_.erase(later_blends_.begin());
            ++interpolated_;
        } else {
            later_blends_.clear();
        }
    }
    // (Still set at this point of a frame that captured: GPU::StartScanline clears it after GPU3D::VBlank.)
    if (g_.GPU.CaptureEnable) capture_seen_ = true;
    if (done_.empty()) {
        // No new scene this frame: the one shown is the last again, its camera still on the way from the old shot.
        // (The real scene was just put back above, so without this every other frame showed the game's camera.)
        if (!flushed && cut_.on && !display_rate && !restore_pending_ && have_prev_ && prev_flushed_ &&
            !prev_->start.empty())
            replay(*prev_, viewed(prev_->entries), *prev_);
        return;
    }
    Scene scene = std::move(done_.back());
    done_.clear();
    scene.vblank = vblanks_;
    scene.serial = ++serial_;
    scene.swap = g_.GPU.ScreenSwap;
    scene.capture = capture_seen_;
    scene.fade = fade_of(g_.GPU);
    scene.regs = registers(g_);
    capture_seen_ = false;
    // (Known by where the newer scene's commands are: forgotten when that scene goes. At the display's rate the pair being
    // shown is a scene behind, and is still shown after this one arrived.)
    const auto cached = [&](const Scene& s) { return pairs_.b == s.entries.data() && pairs_.nb == s.entries.size(); };
    if (pairs_.b && !(have_prev_ && cached(*prev_)) && !(display_rate && have_older_ && cached(*older_))) pairs_ = {};
    // (Smooth has its own way with cuts: only those it glides over, and the rest as before.)
    if (Camera cam; flushed && scene_camera(scene.entries, cam)) {
        const Scene* before = have_prev_ && prev_->swap == scene.swap ? &*prev_ : nullptr;
        const bool by_hand = by_hand_ && vblanks_ <= by_hand_ + 6;  // (drawn a scene or two after)
        scene.cut = steps_[scene.swap].jumped(cam, vblanks_, before && camera_cut(before->entries, scene.entries), by_hand) &&
                    !smooth_cuts;
    }
    if (have_prev_) {
        if (probe) add_probe(*prev_, scene);
        static const bool camera_log = std::getenv("NTR_CAMERA_LOG") != nullptr;
        if (camera_log) log_camera(*prev_, scene);
        if (dump_at_vblank && scene.vblank >= dump_at_vblank) {
            dump(*prev_, scene);
            dump_at_vblank = 0;
        }
        if (flushed && check && !scene.start.empty()) check_replay(scene);
        else {
            if (flushed && smooth_cuts && !scene.start.empty()) check_cut(*prev_, scene);
            if (flushed && interpolate && !scene.start.empty()) {
                interpolate_scene(*prev_, scene);
                if (!restore_pending_ && cut_.on) replay(scene, viewed(scene.entries), scene);
            } else if (flushed && cut_.on && !display_rate && !scene.start.empty()) {
                replay(scene, viewed(scene.entries), scene);
            }
        }
    }
    if (!flushed && cut_.on && !display_rate && !restore_pending_ && have_prev_ && prev_flushed_ &&
        !prev_->start.empty()) {
        replay(*prev_, viewed(prev_->entries), *prev_);
    }
    if (display_rate) {
        before_ = oldest_;
        have_before_ = have_oldest_;
        oldest_ = older_;
        have_oldest_ = have_older_;
        older_ = prev_;
        have_older_ = have_prev_ && prev_flushed_;
        if (flushed) pacer_.arrived(scene.serial, scene.vblank);
    }
    prev_ = std::make_shared<const Scene>(std::move(scene));
    have_prev_ = true;
    prev_flushed_ = flushed;
    prepare_more();
}

// ---------------------------------------------------------------------------------------------------------------
// Replay

void Streams::replay(const Scene& scene, const std::vector<Entry>& entries, const Scene& real) {
    const auto t0 = std::chrono::steady_clock::now();
    // Keep what the replay overwrites: the engine state, and the real scene in vertex/polygon RAM (it was built in
    // the bank the engine is no longer building in).
    save_state(g_, post_);
    real_bank_ = g_.CurRAMBank ? 0 : 1;
    melonDS::Vertex* vram = &g_.VertexRAM[real_bank_ ? 6144 : 0];
    melonDS::Polygon* pram = &g_.PolygonRAM[real_bank_ ? 2048 : 0];
    real_vertices_.assign(vram, vram + std::min<uint32_t>(real.num_vertices, 6144));
    real_polygons_.assign(pram, pram + std::min<uint32_t>(real.num_polygons, 2048));
    real_list_ = g_.RenderPolygonRAM;
    real_count_ = g_.RenderNumPolygons;
    const uint32_t build_bank = g_.CurRAMBank, build_nv = g_.NumVertices, build_np = g_.NumPolygons;

    // Run the commands from the scene's start, without the console seeing any of it, and swap the result in as the
    // VBlank after a flush does.
    load_state(g_, scene.start);
    // An older scene than the real one builds in the bank the game is building its next scene in: keep that too.
    build_vertices_.clear();
    build_polygons_.clear();
    if (g_.CurRAMBank == build_bank && build_bank != real_bank_) {
        build_bank_ = build_bank;
        const melonDS::Vertex* bv = &g_.VertexRAM[build_bank ? 6144 : 0];
        const melonDS::Polygon* bp = &g_.PolygonRAM[build_bank ? 2048 : 0];
        build_vertices_.assign(bv, bv + std::min<uint32_t>(build_nv, 6144));
        build_polygons_.assign(bp, bp + std::min<uint32_t>(build_np, 2048));
    }
    g_.CmdFIFO.Clear();
    g_.CmdPIPE.Clear();
    g_.CmdStallQueue.Clear();
    g_.ExecParamCount = 0;
    std::copy_n(melonDS::FfccIris, 2, real_iris_);
    int building[3];
    std::copy_n(melonDS::FfccIrisNow, 3, building);
    melonDS::FfccIrisNow[0] = 1, melonDS::FfccIrisNow[1] = melonDS::FfccIrisNow[2] = 0;
    melonDS::FfccGxReplaying = true;
    for (const Entry& e : entries) {
        CmdEntry c{};
        c.Command = e.op;
        c.Param = e.param;
        g_.CmdPIPE.Write(c);
        g_.ExecuteCommand();
    }
    g_.VBlank();
    melonDS::FfccGxReplaying = false;
    std::copy_n(building, 3, melonDS::FfccIrisNow);
    const std::array<melonDS::Polygon*, 2048> list = g_.RenderPolygonRAM;
    const uint32_t count = g_.RenderNumPolygons;

    load_state(g_, post_);
    g_.RenderPolygonRAM = list;
    g_.RenderNumPolygons = count;
    g_.RenderFrameIdentical = false;
    restore_pending_ = true;
    replay_ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

void Streams::restore_real() {
    std::copy_n(real_iris_, 2, melonDS::FfccIris);
    std::copy(real_vertices_.begin(), real_vertices_.end(), &g_.VertexRAM[real_bank_ ? 6144 : 0]);
    std::copy(real_polygons_.begin(), real_polygons_.end(), &g_.PolygonRAM[real_bank_ ? 2048 : 0]);
    std::copy(build_vertices_.begin(), build_vertices_.end(), &g_.VertexRAM[build_bank_ ? 6144 : 0]);
    std::copy(build_polygons_.begin(), build_polygons_.end(), &g_.PolygonRAM[build_bank_ ? 2048 : 0]);
    build_vertices_.clear();
    build_polygons_.clear();
    g_.RenderPolygonRAM = real_list_;
    g_.RenderNumPolygons = real_count_;
    g_.RenderFrameIdentical = false;  // render it again: the last frame showed the replayed list
}

void Streams::check_replay(const Scene& scene) {
    const uint64_t real = hash_render_list(g_);
    const bool identical = g_.RenderFrameIdentical;
    replay(scene, scene.entries, scene);
    const uint64_t replayed = hash_render_list(g_);
    restore_real();
    restore_pending_ = false;
    g_.RenderFrameIdentical = identical;
    // (and in an engine that is not the console's, as the pictures between scenes are made)
    if (!check_engine_) check_engine_ = std::make_unique<melonDS::GPU3D>(g_.GPU);
    Ahead::set_other();
    replay_other(*check_engine_, scene, scene.entries);
    ++checked_;
    if (replayed != real || hash_render_list(*check_engine_) != real) ++check_failed_;
}

// ---------------------------------------------------------------------------------------------------------------
// Interpolation

// Whether two consecutive scenes can be blended at all, whatever their commands. A game that shows 3D on both screens
// draws each screen's scene in turn and keeps the other with a display capture: consecutive scenes are then views for
// different screens (and a blended scene would be captured). And when the 3D moves to the other screen (Phantom
// Hourglass and Spirit Tracks move it between the screens) the scene before may belong to the other screen's view.
bool Streams::blendable(const Scene& a, const Scene& b) {
    return a.swap == b.swap && !a.capture && !b.capture;
}

void Streams::interpolate_scene(const Scene& prev, const Scene& scene) {
    // One frame of latency: this frame shows the time one frame before the new scene, between the two scenes. With
    // the game's usual two-frame step that is the midpoint. (A one-frame step is a catch-up after a late scene, and
    // long gaps are loading or pauses: those show the real scene.)
    const int gap = int(scene.vblank - prev.vblank);
    if (gap < 2 || gap > 4) {
        ++not_interpolated_;
        return;
    }
    if (!blendable(prev, scene)) {
        ++not_interpolated_;
        ++held_;
        return;
    }
    const int first = fill ? 1 : gap - 1;
    later_blends_.clear();
    if (scene.cut) {
        ++cuts_;
        ++not_interpolated_;
        return;
    }
    std::vector<Entry> entries = scene.entries;
    const Blend b = blend(prev.entries, scene.entries, entries, first, gap, &pairs_);
    cuts_ += b.cut;
    snapped_ += int(b.snapped);
    if (b.blended == 0) {
        ++not_interpolated_;
        return;
    }
    for (int k = first + 1; k < gap; k++) {
        std::vector<Entry> later = scene.entries;
        if (blend(prev.entries, scene.entries, later, k, gap, &pairs_).blended)
            later_blends_.push_back(std::move(later));
    }
    replay(scene, cut_.on ? viewed(entries) : entries, scene);
    ++interpolated_;
}

bool Streams::pair_ok(const Scene& a, bool have_a, const Scene& b) const {
    if (!have_a || a.start.empty() || b.start.empty() || a.serial + 1 != b.serial) return false;
    const uint64_t gap = b.vblank - a.vblank;  // (one after the other: a long gap is loading or a pause)
    return b.vblank > a.vblank && gap <= 4 && blendable(a, b);
}

bool Streams::own_engine() const { return !cut_.on && ffcc_seam_k < 0 && !ffcc_seam_union && !melonDS::FfccLightCapture; }

uint32_t Streams::render_made(const Ahead::Picture& p, const std::function<uint32_t()>& render) {
    if (!p.made) return 0;
    const bool identical = g_.RenderFrameIdentical;
    const uint32_t count = g_.RenderNumPolygons;
    int iris[2];
    std::copy_n(melonDS::FfccIris, 2, iris);
    std::copy_n(g_.RenderPolygonRAM.begin(), p.count, real_list_.begin());
    std::copy_n(p.list.begin(), p.count, g_.RenderPolygonRAM.begin());
    std::copy_n(p.iris, 2, melonDS::FfccIris);
    g_.RenderNumPolygons = p.count;
    g_.RenderFrameIdentical = false;
    const uint32_t out = render();
    std::copy_n(real_list_.begin(), p.count, g_.RenderPolygonRAM.begin());
    std::copy_n(iris, 2, melonDS::FfccIris);
    g_.RenderNumPolygons = count;
    g_.RenderFrameIdentical = identical;
    return out;
}

uint32_t Streams::render_whole(const Kept& scene, const Scene& real, const std::function<uint32_t()>& render) {
    if (own_engine()) return render_made(ahead_.make({nullptr, scene, 0}), render);
    ahead_.forget();
    return render_scene(*scene, scene->entries, real, render);
}

uint32_t Streams::render_pair(const Kept& from, const Kept& to, double t, const Scene& real,
                              const std::function<uint32_t()>& render) {
    if (to->cut) return 0;
    if (own_engine()) {
        const Ahead::Want want = picture(from, to, t);
        const Ahead::Picture* p = planned_at_ == vblanks_ ? ahead_.find(want, kNear) : nullptr;
        if (p) ++found_, ++ahead_found_;
        else p = &ahead_.make(want), ++ahead_made_;
        const uint32_t out = render_made(*p, render);
        interpolated_ += out != 0;
        return out;
    }
    ahead_.forget();
    constexpr int kDen = Ahead::kDen;
    const Scene &a = *from, &b = *to;
    std::vector<Entry> entries = b.entries;
    const Blend bl = blend(a.entries, b.entries, entries, int(std::clamp(t, 0.0, 1.0) * kDen), kDen, &pairs_);
    if (bl.cut || !bl.changed()) return 0;
    const uint32_t out = render_scene(b, entries, real, render);
    ++interpolated_;
    return out;
}

uint32_t Streams::render_scene(const Scene& scene, const std::vector<Entry>& entries, const Scene& real,
                               const std::function<uint32_t()>& render) {
    const bool identical = g_.RenderFrameIdentical;
    replay(scene, cut_.on ? viewed(entries) : entries, real);
    const uint32_t out = render();
    restore_real();
    restore_pending_ = false;
    g_.RenderFrameIdentical = identical;
    return out;
}

void Streams::asked(double at, bool dual) {
    if (asked_at_ != vblanks_ || asked_dual_ != dual) asked_.clear();
    asked_at_ = vblanks_, asked_dual_ = dual;
    asked_.push_back(at);
}

Ahead::Want Streams::picture(const Kept& a, const Kept& b, double t) {
    return {a, b, int(std::clamp(t, 0.0, 1.0) * Ahead::kDen)};
}

bool Streams::wanted_at(double c, Ahead::Want& out) const {
    if (c >= double(prev_->serial) - 0.001 || !pair_ok(*older_, have_older_, *prev_)) return false;
    if (c >= double(older_->serial)) return out = picture(older_, prev_, c - double(older_->serial)), true;
    if (!pair_ok(*oldest_, have_oldest_, *older_)) return false;
    return out = picture(oldest_, older_, c - double(oldest_->serial)), true;
}

void Streams::prepare_more() {
    if (planned_at_ != vblanks_ || asked_dual_ || asked_at_ + 1 != vblanks_ || !have_older_ || !prev_flushed_ ||
        !own_engine() || prev_->swap != older_->swap)
        return;
    Pacer clock = pacer_;
    for (const double x : asked_) {
        Ahead::Want w;
        if (wanted_at(clock.shown(double(vblanks_) + x, prev_->serial), w)) ahead_.add(w, kNear);
    }
}

void Streams::prepare_next() {
    // (None of the last ones used: the moments are not the same from frame to frame, or nothing moves. Again in a second.)
    if (planned_at_ == vblanks_ && planned_at_) {
        unused_ = found_ ? 0 : unused_ + 1;
        if (unused_ >= 3) unused_ = 0, rest_ = 60;
    }
    found_ = 0;
    if (rest_ > 0) {
        --rest_;
        return;
    }
    if (!second_thread || !display_rate || asked_at_ != vblanks_ || asked_.empty() || !own_engine() || restore_pending_ ||
        !have_prev_ || !prev_flushed_ || !have_older_ || !have_oldest_)
        return;
    std::vector<Ahead::Want> wants;
    if (asked_dual_) {
        // (the next frame's screen is the one the latest scene is for: render_dual, a scene later)
        if (oldest_->start.empty() || prev_->start.empty() || prev_->vblank != vblanks_ || oldest_->swap != prev_->swap ||
            older_->swap == prev_->swap)
            return;
        for (const double t : asked_) wants.push_back(picture(oldest_, prev_, t));
    } else {
        // (as between() will, with the scenes there are now; it does the rest itself)
        Pacer clock = pacer_;
        for (const double x : asked_) {
            const double c = clock.shown(double(vblanks_ + 1) + x, prev_->serial);
            Ahead::Want w;
            if (wanted_at(c, w)) wants.push_back(std::move(w));
        }
    }
    planned_at_ = vblanks_ + 1;
    ahead_.start(std::move(wants));
}

uint32_t Streams::render_dual(double t, const std::function<uint32_t()>& render) {
    asked(t, true);
    if (!have_prev_ || !prev_flushed_ || restore_pending_ || !have_older_ || !have_oldest_ || !have_before_) return 0;
    // The latest scene is the next frame's (the DS composites the 3D rendered during the frame before): the current
    // frame's is the one before it, and that screen's own before that two further back.
    const Scene &a = *before_, &b = *older_;
    if (a.start.empty() || b.start.empty() || prev_->vblank != vblanks_ || b.vblank + 1 != prev_->vblank ||
        oldest_->vblank + 1 != b.vblank || a.vblank + 1 != oldest_->vblank || a.swap != b.swap || oldest_->swap == b.swap ||
        prev_->swap == b.swap)
        return 0;
    const Registers latest = registers(g_);
    const uint32_t out = render_pair(before_, older_, t, *prev_, [&] {
        set_registers(g_, b.regs);  // (the replay put the engine's own back)
        return render();
    });
    set_registers(g_, latest);
    return out;
}

uint32_t Streams::render_between(double x, const std::function<uint32_t()>& render) {
    asked(std::clamp(x, 0.0, 1.0), false);
    const uint32_t out = between(x, render);
    if (!out) drawn_ = 0;
    else if (drawn_at_ != vblanks_) drawn_ = drawn_at_ + 1 == vblanks_ ? std::min(drawn_ + 1, 1000) : 1;
    drawn_at_ = vblanks_;
    return out;
}

bool Streams::steady() const {
    // (a scene late: perhaps the last for a while, to be drawn while its textures are still there)
    if (vblanks_ > prev_->vblank + 1) return false;
    return display_rate && !probe && !check && drawn_ >= 12 && drawn_at_ + 1 == vblanks_ && have_prev_ && prev_flushed_ &&
           have_older_ && !cut_.on && !capture_seen_ && !g_.GPU.CaptureEnable && blendable(*older_, *prev_) &&
           bool(g_.GPU.ScreenSwap) == bool(prev_->swap);
}

uint32_t Streams::render_shown(const std::function<uint32_t()>& render) {
    drawn_ = 0;
    if (!have_prev_ || !prev_flushed_ || restore_pending_) return 0;
    // (the DS composites the 3D rendered during the frame before: a scene that has just arrived is the next frame's)
    const Kept& shown = prev_->vblank == vblanks_ && have_older_ ? older_ : prev_;
    if (shown->start.empty()) return 0;
    const Registers latest = registers(g_);
    const uint32_t out = render_whole(shown, *prev_, [&] {
        set_registers(g_, shown->regs);
        return render();
    });
    set_registers(g_, latest);
    return out;
}

uint32_t Streams::between(double x, const std::function<uint32_t()>& render) {
    // The render list is the latest scene until the next flush (the game builds the next one in the other bank).
    if (!have_prev_ || !prev_flushed_ || restore_pending_) return 0;
    between_x_ = std::clamp(x, 0.0, 1.0);
    // The 3D goes to the other screen with the next frame: the latest scene is not for the one it is on now.
    if (have_older_ && prev_->vblank == vblanks_ && prev_->swap != older_->swap) return 0;
    // The scene to show, by the game-frame clock (Pacer): B (prev_) itself, between A (older_) and B, or between Z
    // (oldest_) and A. From LinkFarore's PH-PC-Recomp (runtime/src/interp3d.c, interp3d_show; GPL-2.0-or-later).
    const double c = pacer_.shown(double(vblanks_) + between_x_, prev_->serial);
    if (c < double(prev_->serial) - 0.001) {
        uint32_t out = 0;
        if (c >= double(older_->serial)) {
            if (pair_ok(*older_, have_older_, *prev_)) out = render_pair(older_, prev_, c - double(older_->serial), *prev_, render);
        } else if (pair_ok(*older_, have_older_, *prev_)) {
            if (pair_ok(*oldest_, have_oldest_, *older_))
                out = render_pair(oldest_, older_, c - double(oldest_->serial), *prev_, render);
            // Nothing to blend there (nothing moved, a cut, a long gap): A as it is. B now would be a step ahead, and the
            // next pictures, on their way from A to B, a step back: a jolt whenever something starts to move.
            const auto same = [](const Entry& x, const Entry& y) { return x.op == y.op && x.param == y.param; };
            if (!out && !std::equal(older_->entries.begin(), older_->entries.end(), prev_->entries.begin(), prev_->entries.end(), same))
                out = render_whole(older_, *prev_, render);
        }
        if (out) return out;
    }
    if (cut_.on && !prev_->start.empty()) {
        return render_scene(*prev_, prev_->entries, *prev_, render);
    }
    // The latest scene as it is (it is due, or there is nothing to blend: a cut, a long gap, no steady stream of
    // scenes). From the frame after it arrived, that is what the emulated frame shows (the DS composites the 3D
    // rendered during the frame before).
    if (vblanks_ > prev_->vblank) return 0;
    const bool identical = g_.RenderFrameIdentical;
    g_.RenderFrameIdentical = false;
    const uint32_t out = render();
    g_.RenderFrameIdentical = identical;
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Smooth camera cuts

// How far engine A's screen (the 3D's) is faded to black or white, 0 (not) .. 16 (all): its master brightness, or its
// 2D blend's brightness effect on the 3D layer (BG0), whichever is more.
int fade_of(const melonDS::GPU& gpu) {
    int fade = 0;
    const uint16_t mb = gpu.MasterBrightnessA;
    const int mode = (mb >> 14) & 3;
    if (mode == 1 || mode == 2) fade = std::min(int(mb & 0x1F), 16);
    const melonDS::GPU2D& a = gpu.GPU2D_A;
    const int effect = (a.BlendCnt >> 6) & 3;
    if ((effect == 2 || effect == 3) && (a.BlendCnt & 1)) fade = std::max(fade, std::min(int(a.EVY), 16));
    return fade;
}

double Streams::cut_progress() const {
    const double at = display_rate ? double(vblanks_) + between_x_ : double(vblanks_);
    return std::clamp((at - double(cut_.start)) / double(kCutFrames), 0.0, 1.0);
}

void Streams::log_camera(const Scene& prev, const Scene& scene) const {
    Camera a, b;
    if (!scene_camera(scene.entries, b)) return;
    const bool had = scene_camera(prev.entries, a);
    double turn = 0, moved = 0;
    if (had) camera_change(a, b, turn, moved);
    log("gx-cam: %llu gap %d swap %d fade %d lens %.4f m %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f t %.4f %.4f %.4f "
        "moved %.3f turn %.2f same %.2f%s%s%s\n",
        (unsigned long long)scene.vblank, int(scene.vblank - prev.vblank), int(scene.swap), scene.fade,
        lens_height(scene.entries), b.r[0][0], b.r[0][1], b.r[0][2], b.r[1][0], b.r[1][1], b.r[1][2], b.r[2][0], b.r[2][1],
        b.r[2][2], b.t[0], b.t[1], b.t[2], moved, turn, had ? same_place(prev.entries, scene.entries) : 0.0,
        had && camera_cut(prev.entries, scene.entries) ? " CUT" : "", lens_cut(prev.entries, scene.entries) ? " LENS" : "",
        scene.cut ? " JUMP" : "");
}

void Streams::check_cut(const Scene& prev, const Scene& scene) {
    if (!smooth_cuts || prev.swap != scene.swap || prev.capture || scene.capture ||
        !camera_cut(prev.entries, scene.entries))
        return;
    // A cut under a fade (to black or white, half way or more) stays a cut: the fade hides it, and a glide would show
    // as the screen fades back in.
    if (std::max(prev.fade, scene.fade) >= kCutFade) {
        log("gx: camera cut at VBlank %llu, not smoothed (under a fade, %d/16 -> %d/16)\n", (unsigned long long)vblanks_,
            prev.fade, scene.fade);
        cut_.on = false;
        return;
    }
    const double place = same_place(prev.entries, scene.entries);
    Camera from, to;
    const bool cams = scene_camera(prev.entries, from) && scene_camera(scene.entries, to);
    double turn = 0, moved = 0;
    if (!cams || !camera_change(from, to, turn, moved)) turn = moved = std::nan("");
    double from_depth = middle_depth_of(prev.entries), to_depth = middle_depth_of(scene.entries);
    if (std::isnan(from_depth)) from_depth = -12;
    if (std::isnan(to_depth)) to_depth = from_depth;
    // Smooth cuts from 15% of the objects in the same place (7a9281f4: a shot change on the train had 19%).
    if (place < 0.15 || !cams) {
        log("gx: camera cut at VBlank %llu, not smoothed (%.0f%% of the objects in the same place; turn %.0f deg, "
            "eye moved %.1f, depth %.1f -> %.1f)\n",
            (unsigned long long)vblanks_, place * 100, turn, moved, -from_depth, -to_depth);
        cut_.on = false;
        return;
    }
    // (A cut during a transition: from where that one is now.)
    if (cut_.on) from = cut_.last, from_depth = cut_.last_depth;
    // Best, the camera keeps aiming at what it looks at, its eye and that point each in a straight line (a camera move
    // as filmed). Not when that point would pass by the eye (a turn about the same spot): then, as below.
    cut_.look = camera_look_fits(from, from_depth, to, to_depth);
    if (cut_.look) {
        cut_.on = true;
        cut_.start = vblanks_;
        cut_.from = from;
        cut_.from_depth = from_depth;
        cut_.to_depth = to_depth;
        log("gx: camera cut at VBlank %llu smoothed, aimed (%.0f%% of the objects in the same place; turn %.0f deg, eye "
            "moved %.1f, depth %.1f -> %.1f)\n",
            (unsigned long long)vblanks_, place * 100, turn, moved, -from_depth, -to_depth);
        return;
    }
    // Both turn about the nearer of the two depths: with the points looked at far apart, moving from one pivot to the
    // other while turning swung the eye out wide around the subject. The end is still the game's camera exactly.
    if (std::fabs(to_depth) < std::fabs(from_depth)) from_depth = to_depth;
    else to_depth = from_depth;
    // A far turn goes straight from one eye to the other instead: the pivot comes in to the eye between 60 and 120
    // degrees (depth 0: the eye in a straight line, the view turning along the shortest arc).
    if (!std::isnan(turn)) {
        const double k = std::clamp((120.0 - turn) / 60.0, 0.0, 1.0);
        from_depth *= k, to_depth *= k;
    }
    cut_.on = true;
    cut_.start = vblanks_;
    cut_.from = from;
    cut_.from_depth = from_depth;
    cut_.to_depth = to_depth;
    log("gx: camera cut at VBlank %llu smoothed (%.0f%% of the objects in the same place; turn %.0f deg, eye moved "
        "%.1f, depth %.1f -> %.1f)\n",
        (unsigned long long)vblanks_, place * 100, turn, moved, -from_depth, -to_depth);
}

std::vector<Entry> Streams::viewed(const std::vector<Entry>& e) {
    std::vector<Entry> out = e;
    if (!cut_.on) return out;
    const double s = cut_progress();
    Camera game;
    if (s >= 1 || !scene_camera(e, game)) {
        cut_.on = false;
        return out;
    }
    const double ease = s * s * (3 - 2 * s);  // (smoothstep: starts and ends gently)
    const Camera want = cut_.look ? camera_look_between(cut_.from, cut_.from_depth, game, cut_.to_depth, ease)
                                  : camera_between(cut_.from, cut_.from_depth, game, cut_.to_depth, ease);
    cut_.last = want;
    cut_.last_depth = cut_.from_depth + (cut_.to_depth - cut_.from_depth) * ease;
    double rot[3][3], move[3];
    view_from(game, want, rot, move);
    apply_view(out, rot, move);
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Statistics

void Streams::add_probe(const Scene& a_scene, const Scene& scene) {
    ++scenes_;
    entries_ += scene.entries.size();
    for (const Entry& e : scene.entries) {
        matrix_params_ += is_matrix_param_op(e.op);
        vertex_params_ += is_vertex_op(e.op);
    }
    const auto& a = a_scene.entries;
    const auto& b = scene.entries;
    if (same_opcodes(a_scene.entries, scene.entries)) {
        ++identical_;
        pattern_ += '=';
        uint32_t mode = 0;
        for (size_t i = 0; i < b.size(); i++) {
            if (b[i].op == 0x10) mode = b[i].param & 3;
            same_matrix_ += is_matrix_param_op(b[i].op);
            same_vertex_ += is_vertex_op(b[i].op);
            if (a[i].param == b[i].param) continue;
            if (is_matrix_param_op(b[i].op)) {
                ++diff_matrix_;
                diff_projection_ += mode == 0;
            } else if (is_vertex_op(b[i].op)) {
                ++diff_vertex_;
            } else {
                ++diff_other_;
            }
        }
    } else {
        const std::vector<Chunk> ca = chunks(a_scene.entries), cb = chunks(scene.entries);
        size_t matched = 0;
        for (const auto& [i, j] : align(ca, cb)) matched += cb[j].entries;
        chunk_entries_ += b.size();
        chunk_matched_ += matched;
        const size_t tenth = b.empty() ? 0 : std::min<size_t>(matched * 10 / b.size(), 9);
        pattern_ += char('0' + tenth);
    }
}

// One command per line, with the matrix mode and the parameters that differ from the previous scene marked.
void Streams::dump(const Scene& prev, const Scene& scene) {
    FILE* f = std::fopen("gx_scene.txt", "w");
    if (!f) return;
    const bool same = same_opcodes(prev.entries, scene.entries);
    std::fprintf(f, "# scene at VBlank %llu (previous at %llu), %zu entries, %s opcodes as the previous\n",
                 (unsigned long long)scene.vblank, (unsigned long long)prev.vblank, scene.entries.size(),
                 same ? "same" : "different");
    uint32_t mode = 0;
    for (size_t i = 0; i < scene.entries.size();) {
        const uint8_t op = scene.entries[i].op;
        if (op == 0x10) mode = scene.entries[i].param & 3;
        const size_t n = std::min<size_t>(entry_count(op), scene.entries.size() - i);
        std::fprintf(f, "%6zu m%u %02x", i, mode, op);
        for (size_t k = 0; k < n; k++) {
            const uint32_t p = scene.entries[i + k].param;
            const bool changed = same && prev.entries[i + k].param != p;
            std::fprintf(f, " %s%08x", changed ? "*" : "", p);
        }
        std::fprintf(f, "\n");
        i += n;
    }
    std::fclose(f);
    log("gx: wrote gx_scene.txt (VBlank %llu)\n", (unsigned long long)scene.vblank);
}

void Streams::report(uint64_t frame) {
    if (frame % 60) return;
    const auto pct = [](uint64_t a, uint64_t b) { return b ? 100.0 * double(a) / double(b) : 0.0; };
    if (probe) {
        const double s = scenes_ ? double(scenes_) : 1.0;
        log("gx-probe: frame %llu: scenes %d, same opcodes as the previous %d, others chunk-matched %.0f%%; per scene "
            "%.0f entries (%.0f matrix, %.0f vertex); changed params: %.0f%% matrix (%llu projection), %.0f%% vertex, "
            "%llu other  %s\n",
            (unsigned long long)frame, scenes_, identical_, pct(chunk_matched_, chunk_entries_), double(entries_) / s,
            double(matrix_params_) / s, double(vertex_params_) / s, pct(diff_matrix_, same_matrix_),
            (unsigned long long)diff_projection_, pct(diff_vertex_, same_vertex_), (unsigned long long)diff_other_,
            pattern_.c_str());
    }
    if (check)
        log("gx-check: frame %llu: replayed %d scenes, %d differ from the real polygon list, %.2f ms per replay\n",
            (unsigned long long)frame, checked_, check_failed_, checked_ ? replay_ms_ / checked_ : 0.0);
    if (interpolate && probe)
        log("gx-interp: frame %llu: interpolated %d scenes, %d not (%d camera or projection cuts, %d held for a display "
            "capture or a screen swap), %d matrices snapped, %.2f ms per replay\n",
            (unsigned long long)frame, interpolated_, not_interpolated_, cuts_, held_, snapped_,
            interpolated_ ? replay_ms_ / interpolated_ : 0.0);
    pattern_.clear();
    scenes_ = identical_ = checked_ = check_failed_ = interpolated_ = not_interpolated_ = cuts_ = snapped_ = held_ = 0;
    entries_ = matrix_params_ = vertex_params_ = diff_matrix_ = diff_vertex_ = diff_other_ = diff_projection_ = 0;
    chunk_entries_ = chunk_matched_ = same_matrix_ = same_vertex_ = 0;
    replay_ms_ = 0;
}

}  // namespace ntr::gx
